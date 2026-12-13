// Ayana MCP's listener (M3-B0, D-164) over real sockets: the endpoint file, the token, replies through poll().

#include "assist/McpServer.h"
#include "assist/Socket.h"

#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using namespace ayana;
using namespace ayana::editor;
using assist::Json;
namespace fs = std::filesystem;

namespace {

struct Host final : assist::McpHost {
    scene::Scene scene{"Test"};
    assist::ToolContext ctx;
    Host() {
        scene.create("Player");
        ctx.scene = &scene;
    }
    void callTool(const assist::Tool& tool, const Json& arguments, const assist::McpClient&,
                  std::function<void(assist::ToolResult)> reply) override {
        reply(assist::runReadTool(tool, arguments, ctx));
    }
};

// A client as ayana-mcp is: connects, sends the token line, then reads lines on its own thread.
struct Client {
    net::Socket socket = net::kNoSocket;
    std::thread reader;
    std::mutex mutex;
    std::vector<std::string> lines;
    bool closed = false;

    explicit Client(int port) {
        socket = net::connectLocal(port);
        REQUIRE(socket != net::kNoSocket);
        reader = std::thread([this] {
            std::string buffer;
            char chunk[4096];
            for (long n; (n = net::receive(socket, chunk, sizeof(chunk))) > 0;) {
                buffer.append(chunk, static_cast<usize>(n));
                for (usize nl; (nl = buffer.find('\n')) != std::string::npos; buffer.erase(0, nl + 1)) {
                    std::lock_guard lock(mutex);
                    lines.push_back(buffer.substr(0, nl));
                }
            }
            std::lock_guard lock(mutex);
            closed = true;
        });
    }
    ~Client() {
        net::shutdown(socket);
        reader.join();
        net::close(socket);
    }
    void send(const std::string& line) { REQUIRE(net::sendAll(socket, line + "\n")); }

    // Polls the server until `count` lines arrived (or the connection closed), for up to 5 s.
    bool waitFor(assist::McpServer& server, usize count) {
        for (int i = 0; i < 500; ++i) {
            server.poll();
            {
                std::lock_guard lock(mutex);
                if (lines.size() >= count || closed) return lines.size() >= count;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        return false;
    }
    bool waitClosed(assist::McpServer& server) {
        for (int i = 0; i < 500; ++i) {
            server.poll();
            {
                std::lock_guard lock(mutex);
                if (closed) return true;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        return false;
    }
    Json line(usize i) {
        std::lock_guard lock(mutex);
        return Json::parse(lines.at(i));
    }
};

} // namespace

TEST_CASE("mcp server: a client with the token talks MCP through poll(); stop removes the endpoint") {
    const fs::path dir = fs::temp_directory_path() / ("ayana-mcp-server-" + std::to_string(std::rand()));
    const fs::path endpoint = dir / "Library" / "mcp.json";
    Host host;
    {
        assist::McpServer server(host, "0.1.0");
        std::string error;
        REQUIRE_MESSAGE(server.start(endpoint, error), error);
        REQUIRE(fs::exists(endpoint));
        std::ifstream in(endpoint);
        const Json info = Json::parse(in);
        CHECK(info["port"] == server.port());
        CHECK(info["token"] == server.token());
        CHECK(std::string(info["token"]).size() == 32);

        Client client(server.port());
        client.send("AYANA-MCP " + server.token());
        client.send(R"({"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {"protocolVersion": "2025-11-25", "clientInfo": {"name": "test-agent", "version": "1"}}})");
        client.send(R"({"jsonrpc": "2.0", "method": "notifications/initialized"})");
        client.send(R"({"jsonrpc": "2.0", "id": 2, "method": "tools/call", "params": {"name": "get_scene"}})");
        REQUIRE(client.waitFor(server, 2));
        CHECK(client.line(0)["result"]["protocolVersion"] == "2025-11-25");
        CHECK(client.line(1)["id"] == 2);
        CHECK(client.line(1)["result"]["structuredContent"]["objects"][0]["name"] == "Player");
        const auto connections = server.connections();
        REQUIRE(connections.size() == 1);
        CHECK(connections[0].client.name == "test-agent");

        // A wrong token closes the connection without an answer.
        Client stranger(server.port());
        stranger.send("AYANA-MCP 00000000000000000000000000000000");
        stranger.send(R"({"jsonrpc": "2.0", "id": 1, "method": "tools/list"})");
        CHECK(stranger.waitClosed(server));
        CHECK(stranger.lines.empty());

        // Disconnect (the banner's button) closes the client's connection.
        server.disconnect(connections[0].id);
        CHECK(client.waitClosed(server));
        server.poll();
        CHECK(server.connections().empty());
    }
    CHECK_FALSE(fs::exists(endpoint)); // stop() (in the destructor) removed it
    std::error_code ec;
    fs::remove_all(dir, ec);
}
