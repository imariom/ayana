#pragma once

// Ayana MCP's listener (M3-B0, D-164): 127.0.0.1 only, a port the OS picks, and a token. `ayana-mcp` (the relay agents
// start) finds both in <project>/Library/mcp.json, sends "AYANA-MCP <token>" as its first line, then relays MCP's
// newline-delimited JSON-RPC both ways.
//
// Sockets are read on background threads; messages wait in a queue until poll() hands them to their McpSession on the
// thread that calls it (the editor's main thread, which owns the scene).

#include "Mcp.h"

#include <atomic>
#include <deque>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace ayana::editor::assist {

class McpServer {
public:
    McpServer(McpHost& host, std::string serverVersion);
    ~McpServer();
    McpServer(const McpServer&) = delete;
    McpServer& operator=(const McpServer&) = delete;

    // Listens and writes `endpointFile` (port, token, process id). A new token each time.
    bool start(const std::filesystem::path& endpointFile, std::string& error);
    // Closes every connection and removes the endpoint file.
    void stop();
    bool running() const { return m_running; }
    int port() const { return m_port; }
    const std::string& token() const { return m_token; }

    // Handles the messages that arrived since the last call. Call on the main thread, every frame.
    void poll();

    struct ConnectionInfo {
        u64 id = 0;
        McpClient client; // empty until the client says who it is
    };
    std::vector<ConnectionInfo> connections() const;
    // Closes one connection (the banner's Disconnect).
    void disconnect(u64 id);

private:
    struct Connection;
    void acceptLoop();
    void readLoop(std::shared_ptr<Connection> c);

    McpHost& m_host;
    std::string m_serverVersion;
    std::filesystem::path m_endpointFile;
    std::string m_token;
    int m_port = 0;
    std::atomic<bool> m_running{false};
    std::intptr_t m_listen = -1; // the listening socket (net::Socket)
    std::thread m_acceptThread;

    mutable std::mutex m_mutex; // guards m_connections and m_queue
    std::vector<std::shared_ptr<Connection>> m_connections;
    std::deque<std::pair<std::shared_ptr<Connection>, std::string>> m_queue;
    u64 m_nextId = 1;
};

} // namespace ayana::editor::assist
