// ayana-mcp (M3-B0, D-164): the program AI agents start as their Ayana MCP server. It speaks MCP over stdio
// (newline-delimited JSON-RPC) and relays it to the running editor, found through <project>/Library/mcp.json
// (127.0.0.1, a port and a token, written while Project Settings > AI is on).
//
// It stays useful when the editor isn't there: it answers the handshake itself, offers one tool that says what to do,
// and keeps looking. Once the editor is up it connects, replays the agent's handshake, and tells the agent the tool
// list changed. If the editor goes away mid-call, the agent gets an error instead of waiting forever.
//
//   claude mcp add ayana -- ayana-mcp --project /path/to/MyGame
//
// Editor-only (D-043): never shipped with a game.

#include "assist/Socket.h"

#include <nlohmann/json.hpp>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#if defined(_WIN32)
#include <fcntl.h>
#include <io.h>
#else
#include <csignal>
#endif

namespace fs = std::filesystem;
using Json = nlohmann::json;
namespace net = ayana::editor::net;

namespace {

constexpr const char* kVersion = "0.1.0";
constexpr const char* kReplayId = "ayana-mcp-replayed-initialize";
constexpr const char* kVersionKey = "io.modelcontextprotocol/protocolVersion";
constexpr const char* kServerInfoKey = "io.modelcontextprotocol/serverInfo";
const char* const kHandshakeVersions[] = {"2025-11-25", "2025-06-18", "2025-03-26"};
constexpr const char* kLatest = "2026-07-28";

void say(const std::string& line) { std::fprintf(stderr, "ayana-mcp: %s\n", line.c_str()); }

// The project folder: --project, AYANA_PROJECT, or the working folder and its parents (the first with project.ayana).
std::optional<fs::path> findProject(const std::string& given) {
    std::error_code ec;
    if (!given.empty()) return fs::absolute(given, ec);
    if (const char* env = std::getenv("AYANA_PROJECT"); env && *env) return fs::absolute(env, ec);
    for (fs::path dir = fs::current_path(ec); !dir.empty(); dir = dir.parent_path()) {
        if (fs::exists(dir / "project.ayana", ec)) return dir;
        if (dir == dir.parent_path()) break;
    }
    return std::nullopt;
}

class Relay {
public:
    Relay(std::optional<fs::path> project, std::string projectError)
        : m_project(std::move(project)), m_projectError(std::move(projectError)) {}

    int run() {
        m_watcher = std::thread([this] { watch(); });
        std::string line;
        while (std::getline(std::cin, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.find_first_not_of(" \t") == std::string::npos) continue;
            fromAgent(line);
        }
        // The agent closed stdin: done.
        m_stop = true;
        {
            std::lock_guard lock(m_mutex);
            if (m_socket != net::kNoSocket) net::shutdown(m_socket);
        }
        if (m_watcher.joinable()) m_watcher.join();
        if (m_reader.joinable()) m_reader.join();
        std::lock_guard lock(m_mutex);
        if (m_socket != net::kNoSocket) net::close(m_socket);
        return 0;
    }

private:
    // --- To the agent -------------------------------------------------------------------------------------------
    void toAgent(const Json& message) { toAgent(message.dump()); }
    void toAgent(const std::string& line) {
        std::lock_guard lock(m_outMutex);
        std::fwrite(line.data(), 1, line.size(), stdout);
        std::fputc('\n', stdout);
        std::fflush(stdout);
    }
    static Json result(const Json& id, Json r) { return {{"jsonrpc", "2.0"}, {"id", id}, {"result", std::move(r)}}; }
    static Json error(const Json& id, int code, const std::string& message) {
        return {{"jsonrpc", "2.0"}, {"id", id}, {"error", {{"code", code}, {"message", message}}}};
    }
    Json serverInfo() const { return {{"name", "ayana-mcp"}, {"title", "Ayana (editor not connected)"}, {"version", kVersion}}; }

    std::string offlineReason() const {
        if (!m_project) return m_projectError;
        return "The Ayana editor isn't connected. Open " + m_project->string() +
               " in the Ayana editor and turn on Project Settings > AI; the editor's tools appear once it connects.";
    }

    // --- From the agent ------------------------------------------------------------------------------------------
    void fromAgent(const std::string& line) {
        connect(); // the editor may have started since the last message (before recording: no double handshake)
        Json msg = Json::parse(line, nullptr, false);
        const bool object = !msg.is_discarded() && msg.is_object();
        const std::string method = object && msg.contains("method") && msg["method"].is_string() ? msg["method"].get<std::string>() : "";
        const bool request = object && msg.contains("id") && !method.empty();
        if (method == "initialize" && request) {
            std::lock_guard lock(m_mutex);
            m_initialize = msg;
        }
        if (method == "notifications/initialized") {
            std::lock_guard lock(m_mutex);
            m_initialized = true;
        }
        {
            std::lock_guard lock(m_mutex);
            if (m_socket != net::kNoSocket) {
                if (request) m_inFlight[msg["id"].dump()] = {msg["id"], method};
                if (net::sendAll(m_socket, line + "\n")) return;
                if (request) m_inFlight.erase(msg["id"].dump());
                net::shutdown(m_socket); // the reader notices and cleans up
            }
        }
        if (!object) return toAgent(error(nullptr, -32700, "Parse error"));
        if (request) offline(msg, method);
    }

    // Answers a request while the editor isn't there.
    void offline(const Json& msg, const std::string& method) {
        const Json& id = msg["id"];
        const Json params = msg.contains("params") && msg["params"].is_object() ? msg["params"] : Json::object();
        const bool stateless = params.contains("_meta") && params["_meta"].is_object() && params["_meta"].contains(kVersionKey);
        auto done = [&](Json r) {
            if (stateless) {
                r["resultType"] = "complete";
                r["_meta"][kServerInfoKey] = serverInfo();
            }
            toAgent(result(id, std::move(r)));
        };
        if (method == "initialize") {
            std::string version = "2025-11-25";
            if (params.contains("protocolVersion") && params["protocolVersion"].is_string())
                for (const char* v : kHandshakeVersions)
                    if (params["protocolVersion"] == v) version = v;
            return done({{"protocolVersion", version},
                         {"capabilities", {{"tools", {{"listChanged", true}}}}},
                         {"serverInfo", serverInfo()},
                         {"instructions", offlineReason()}});
        }
        if (method == "ping") return done(Json::object());
        if (method == "server/discover") {
            Json versions = Json::array({kLatest});
            for (const char* v : kHandshakeVersions) versions.push_back(v);
            return done({{"supportedVersions", versions},
                         {"capabilities", {{"tools", {{"listChanged", true}}}}},
                         {"instructions", offlineReason()},
                         {"ttlMs", 0}});
        }
        if (method == "tools/list") {
            m_listedOffline = true;
            return done({{"tools", Json::array({{{"name", "editor_status"},
                                                 {"title", "Ayana editor status"},
                                                 {"description", "Says why the Ayana editor's tools aren't available yet and what the "
                                                                 "user needs to do. Its tools appear once the editor connects."},
                                                 {"inputSchema", {{"type", "object"}, {"properties", Json::object()}}},
                                                 {"annotations", {{"readOnlyHint", true}}}}})}});
        }
        if (method == "tools/call") return done({{"content", Json::array({{{"type", "text"}, {"text", offlineReason()}}})}, {"isError", true}});
        toAgent(error(id, -32601, "Method not found: " + method));
    }

    // --- The editor ------------------------------------------------------------------------------------------------
    // Connects if the editor is there and we aren't yet. Replays the agent's handshake so the editor's session matches.
    void connect() {
        std::unique_lock lock(m_mutex);
        if (m_socket != net::kNoSocket || !m_project || m_stop) return;
        std::ifstream in(*m_project / "Library" / "mcp.json");
        if (!in) return;
        const Json ep = Json::parse(in, nullptr, false);
        if (ep.is_discarded() || !ep.contains("port") || !ep.contains("token") || !ep["port"].is_number_integer() ||
            !ep["token"].is_string())
            return;
        const net::Socket s = net::connectLocal(ep["port"].get<int>());
        if (s == net::kNoSocket) return; // left by an editor that didn't close properly
        bool ok = net::sendAll(s, "AYANA-MCP " + ep["token"].get<std::string>() + "\n");
        if (ok && !m_initialize.is_null()) {
            Json replay = m_initialize;
            replay["id"] = kReplayId;
            ok = net::sendAll(s, replay.dump() + "\n");
            if (ok && m_initialized) ok = net::sendAll(s, R"({"jsonrpc":"2.0","method":"notifications/initialized"})" "\n");
        }
        if (!ok) {
            net::close(s);
            return;
        }
        if (m_reader.joinable()) m_reader.join(); // the last connection's reader, already finished
        m_socket = s;
        const bool listed = m_listedOffline.exchange(false);
        m_reader = std::thread([this, s] { read(s); });
        lock.unlock();
        say("connected to the editor");
        if (listed) toAgent(Json{{"jsonrpc", "2.0"}, {"method", "notifications/tools/list_changed"}});
    }

    void read(net::Socket s) {
        std::string buffer;
        char chunk[16384];
        while (!m_stop) {
            const int ready = net::waitReadable(s, 200);
            if (ready == 0) continue;
            if (ready < 0) break;
            const long n = net::receive(s, chunk, sizeof(chunk));
            if (n <= 0) break;
            buffer.append(chunk, static_cast<std::size_t>(n));
            for (std::size_t nl; (nl = buffer.find('\n')) != std::string::npos;) {
                std::string line = buffer.substr(0, nl);
                buffer.erase(0, nl + 1);
                if (!line.empty() && line.back() == '\r') line.pop_back();
                if (line.empty()) continue;
                const Json msg = Json::parse(line, nullptr, false);
                if (!msg.is_discarded() && msg.is_object() && msg.contains("id") && !msg.contains("method")) {
                    if (msg["id"] == kReplayId) continue; // our replayed handshake's answer
                    std::lock_guard lock(m_mutex);
                    m_inFlight.erase(msg["id"].dump());
                }
                toAgent(line);
            }
        }
        // Gone: answer what was waiting, and go back to looking for the editor.
        std::map<std::string, std::pair<Json, std::string>> waiting;
        {
            std::lock_guard lock(m_mutex);
            if (m_socket == s) m_socket = net::kNoSocket;
            waiting.swap(m_inFlight);
            net::close(s);
        }
        if (m_stop) return;
        say("the editor disconnected");
        const std::string why = "The Ayana editor disconnected (it closed, or Project Settings > AI was turned off).";
        for (const auto& [key, call] : waiting) {
            if (call.second == "tools/call")
                toAgent(result(call.first, {{"content", Json::array({{{"type", "text"}, {"text", why}}})}, {"isError", true}}));
            else toAgent(error(call.first, -32603, why));
        }
    }

    // While the editor isn't there, look for it now and then, so an agent that already listed tools hears of the
    // editor's tools without having to call anything.
    void watch() {
        int ticks = 0;
        while (!m_stop) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            if (++ticks % 20 != 0) continue;
            bool offline = false;
            {
                std::lock_guard lock(m_mutex);
                offline = m_socket == net::kNoSocket && (m_initialized || m_listedOffline);
            }
            if (offline) connect();
        }
    }

    std::optional<fs::path> m_project;
    std::string m_projectError;
    std::mutex m_mutex; // m_socket, m_initialize, m_initialized, m_inFlight
    std::mutex m_outMutex;
    net::Socket m_socket = net::kNoSocket;
    Json m_initialize;
    bool m_initialized = false;
    std::atomic<bool> m_listedOffline{false};
    std::map<std::string, std::pair<Json, std::string>> m_inFlight; // id.dump() -> id, method
    std::atomic<bool> m_stop{false};
    std::thread m_reader, m_watcher;
};

} // namespace

int main(int argc, char** argv) {
#if defined(_WIN32)
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#else
    std::signal(SIGPIPE, SIG_IGN);
#endif
    std::string given;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--project" && i + 1 < argc) given = argv[++i];
        else if (a == "--version") {
            std::printf("ayana-mcp %s\n", kVersion);
            return 0;
        } else if (a == "--help" || a == "-h") {
            std::printf("ayana-mcp [--project <folder>]\n\n"
                        "The Ayana editor's MCP server for AI agents, over stdio. Start it from your agent, e.g.\n"
                        "  claude mcp add ayana -- ayana-mcp --project /path/to/MyGame\n"
                        "Without --project it uses AYANA_PROJECT, or the folder it starts in and its parents.\n"
                        "The editor must have the project open with Project Settings > AI turned on.\n");
            return 0;
        } else {
            say("unknown argument '" + a + "' (try --help)");
            return 2;
        }
    }
    if (!net::ready()) {
        say("sockets aren't available");
        return 1;
    }
    std::optional<fs::path> project = findProject(given);
    std::string projectError;
    if (!project) {
        std::error_code ec;
        projectError = "No Ayana project found from " + fs::current_path(ec).string() +
                       ". Start ayana-mcp with --project <folder>, or in the project's folder.";
        say(projectError);
    } else {
        say("project " + project->string());
    }
    return Relay(std::move(project), std::move(projectError)).run();
}
