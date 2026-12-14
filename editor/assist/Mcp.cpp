#include "Mcp.h"

#include <algorithm>

namespace ayana::editor::assist {

namespace {

// JSON-RPC 2.0 and MCP error codes.
constexpr int kParseError = -32700;
constexpr int kInvalidRequest = -32600;
constexpr int kMethodNotFound = -32601;
constexpr int kInvalidParams = -32602;
constexpr int kUnsupportedVersion = -32022; // MCP 2026-07-28

constexpr const char* kVersionKey = "io.modelcontextprotocol/protocolVersion";
constexpr const char* kClientKey = "io.modelcontextprotocol/clientInfo";
constexpr const char* kServerKey = "io.modelcontextprotocol/serverInfo";
constexpr int kCacheMs = 60'000; // tools/list and server/discover don't change while the editor runs

Json error(const Json& id, int code, const std::string& message, Json data = nullptr) {
    Json e = {{"code", code}, {"message", message}};
    if (!data.is_null()) e["data"] = std::move(data);
    return {{"jsonrpc", "2.0"}, {"id", id}, {"error", e}};
}

Json response(const Json& id, Json result) { return {{"jsonrpc", "2.0"}, {"id", id}, {"result", std::move(result)}}; }

std::vector<std::string> allVersions() {
    std::vector<std::string> v = {kMcpLatest};
    v.insert(v.end(), mcpHandshakeVersions().begin(), mcpHandshakeVersions().end());
    return v;
}

McpClient clientFrom(const Json& info) {
    McpClient c;
    if (!info.is_object()) return c;
    c.name = info.value("name", std::string());
    c.title = info.value("title", std::string());
    c.version = info.value("version", std::string());
    return c;
}

Json capabilities() { return {{"tools", {{"listChanged", false}}}}; }

Json toolList() {
    Json list = Json::array();
    for (const Tool& t : tools()) {
        Json j = {{"name", t.name}, {"title", t.title}, {"description", t.description}, {"inputSchema", t.inputSchema}};
        j["annotations"] = {{"title", t.title},
                            {"readOnlyHint", t.kind == Tool::Kind::Read},
                            {"destructiveHint", false},
                            {"openWorldHint", false}};
        list.push_back(std::move(j));
    }
    return list;
}

std::string base64(std::string_view bytes) {
    static constexpr char kDigits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((bytes.size() + 2) / 3 * 4);
    for (usize i = 0; i < bytes.size(); i += 3) {
        const usize n = std::min<usize>(3, bytes.size() - i);
        u32 v = 0;
        for (usize k = 0; k < 3; ++k) v = (v << 8) | (k < n ? static_cast<unsigned char>(bytes[i + k]) : 0u);
        for (usize k = 0; k < 4; ++k) out += k <= n ? kDigits[(v >> (18 - 6 * k)) & 63u] : '=';
    }
    return out;
}

Json toolResult(const ToolResult& r) {
    if (!r.error.empty())
        return {{"content", Json::array({{{"type", "text"}, {"text", r.error}}})}, {"isError", true}};
    Json j = {{"content", Json::array({{{"type", "text"}, {"text", r.value.dump()}}})}, {"isError", false}};
    if (!r.imagePng.empty()) j["content"].push_back({{"type", "image"}, {"data", base64(r.imagePng)}, {"mimeType", "image/png"}});
    if (r.value.is_object()) j["structuredContent"] = r.value;
    return j;
}

} // namespace

const char* mcpInstructions() {
    return "Ayana is a 2D/3D game engine; this server is the open Ayana editor. Read the project with get_project, "
           "get_scene and get_entity, and what can be built with get_api. Change the scene only through propose: "
           "batch related operations into one proposal, which the user reviews as one card and can undo in one step. "
           "Objects are named by their Guid, or \"$name\" for one made earlier in the same proposal. Script files can "
           "be edited directly; the editor hot-reloads them: check get_hot_reload afterwards, and get_console for the "
           "game's output and errors. To see a change work, run playtest (headless, measured, uses the saved files) or "
           "play / screenshot / stop in the editor.";
}

void McpSession::handle(std::string_view line, const McpSend& send) {
    const Json message = Json::parse(line, nullptr, false);
    if (message.is_discarded()) return send(error(nullptr, kParseError, "Parse error"));
    if (message.is_array()) return send(error(nullptr, kInvalidRequest, "JSON-RPC batches aren't supported"));
    if (!message.is_object() || message.value("jsonrpc", std::string()) != "2.0")
        return send(error(message.is_object() && message.contains("id") ? message["id"] : Json(nullptr), kInvalidRequest,
                          "Invalid Request"));
    if (!message.contains("method")) return; // a response to us: we send no requests
    if (!message["method"].is_string()) return send(error(message.value("id", Json()), kInvalidRequest, "Invalid Request"));
    if (!message.contains("id")) return; // a notification (initialized, cancelled): nothing to do
    const Json& id = message["id"];
    if (!id.is_string() && !id.is_number_integer()) return send(error(nullptr, kInvalidRequest, "id must be a string or an integer"));
    const Json params = message.contains("params") && message["params"].is_object() ? message["params"] : Json::object();
    request(id, message["method"].get<std::string>(), params, send);
}

Json McpSession::decorate(Json result, bool cacheable) const {
    if (m_handshake) return result; // the 2025 generation has no resultType / _meta serverInfo
    result["resultType"] = "complete";
    result["_meta"] = {{kServerKey, {{"name", "ayana-editor"}, {"title", "Ayana Editor"}, {"version", m_serverVersion}}}};
    if (cacheable) {
        result["ttlMs"] = kCacheMs;
        result["cacheScope"] = "private";
    }
    return result;
}

void McpSession::request(const Json& id, const std::string& method, const Json& params, const McpSend& send) {
    if (method == "initialize") {
        const std::string asked = params.value("protocolVersion", std::string());
        const auto& known = mcpHandshakeVersions();
        m_version = std::ranges::find(known, asked) != known.end() ? asked : known.front();
        m_handshake = true;
        m_client = clientFrom(params.value("clientInfo", Json()));
        return send(response(id, {{"protocolVersion", m_version},
                                  {"capabilities", capabilities()},
                                  {"serverInfo", {{"name", "ayana-editor"}, {"title", "Ayana Editor"}, {"version", m_serverVersion}}},
                                  {"instructions", mcpInstructions()}}));
    }
    if (!m_handshake) {
        // Stateless (2026-07-28): each request names its version. One without (a client that skipped the handshake)
        // is taken as the newest.
        const Json meta = params.value("_meta", Json::object());
        const std::string asked = meta.is_object() ? meta.value(kVersionKey, std::string()) : std::string();
        if (!asked.empty() && asked != kMcpLatest)
            return send(error(id, kUnsupportedVersion, "Unsupported protocol version",
                              {{"supported", allVersions()}, {"requested", asked}}));
        m_version = kMcpLatest;
        if (meta.is_object() && meta.contains(kClientKey)) m_client = clientFrom(meta[kClientKey]);
    }
    if (method == "ping") return send(response(id, Json::object()));
    if (method == "server/discover")
        return send(response(id, decorate({{"supportedVersions", allVersions()},
                                           {"capabilities", capabilities()},
                                           {"instructions", mcpInstructions()}},
                                          true)));
    if (method == "tools/list") return send(response(id, decorate({{"tools", toolList()}}, true)));
    if (method == "tools/call") {
        if (!params.contains("name") || !params["name"].is_string())
            return send(error(id, kInvalidParams, "tools/call needs \"name\""));
        const Tool* tool = findTool(params["name"].get<std::string>());
        if (!tool) return send(error(id, kInvalidParams, "Unknown tool: " + params["name"].get<std::string>()));
        const Json arguments = params.contains("arguments") ? params["arguments"] : Json::object();
        if (!arguments.is_object()) return send(error(id, kInvalidParams, "\"arguments\" must be an object"));
        const bool stateless = !m_handshake;
        const std::string version = m_serverVersion;
        m_host.callTool(*tool, arguments, m_client, [id, send, stateless, version](ToolResult r) {
            Json result = toolResult(r);
            if (stateless) {
                result["resultType"] = "complete";
                result["_meta"] = {{kServerKey, {{"name", "ayana-editor"}, {"title", "Ayana Editor"}, {"version", version}}}};
            }
            send(response(id, std::move(result)));
        });
        return;
    }
    send(error(id, kMethodNotFound, "Method not found: " + method));
}

} // namespace ayana::editor::assist
