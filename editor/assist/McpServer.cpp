#include "McpServer.h"

#include <ayana/core/Log.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <fstream>
#include <random>

#include "Socket.h"

namespace ayana::editor::assist {

namespace {

constexpr usize kMaxLine = 16u << 20;   // a message longer than 16 MiB closes the connection
constexpr usize kMaxOutbox = 64u << 20; // an agent this far behind on reading is disconnected

std::string randomToken() {
    std::random_device rd;
    static constexpr char hex[] = "0123456789abcdef";
    std::string t;
    for (int i = 0; i < 32; ++i) t += hex[rd() & 15u];
    return t;
}

// Compares without stopping at the first difference.
bool sameToken(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    unsigned diff = 0;
    for (usize i = 0; i < a.size(); ++i) diff |= static_cast<unsigned>(a[i] ^ b[i]);
    return diff == 0;
}

} // namespace

struct McpServer::Connection {
    u64 id = 0;
    net::Socket socket = net::kNoSocket;
    std::atomic<bool> open{true};
    std::thread reader, writer;
    McpSession session;
    // Replies wait here for the writer thread: the main thread never blocks on an agent that reads slowly.
    std::mutex outMutex;
    std::condition_variable outChanged;
    std::deque<std::string> outbox;
    usize outBytes = 0; // queued or being sent
    bool stopWriting = false;
    Connection(u64 i, net::Socket s, McpHost& host, const std::string& version)
        : id(i), socket(s), session(host, version) {}

    void write(const Json& message) {
        if (!open) return;
        std::string line = message.dump() + "\n";
        std::lock_guard lock(outMutex);
        if (outBytes + line.size() > kMaxOutbox) {
            log::warn("Ayana MCP: {} stopped reading its replies; disconnected", session.client().display());
            open = false;
            net::shutdown(socket);
            return;
        }
        outBytes += line.size();
        outbox.push_back(std::move(line));
        outChanged.notify_all();
    }
    void writeLoop() {
        std::unique_lock lock(outMutex);
        for (;;) {
            outChanged.wait(lock, [this] { return !outbox.empty() || stopWriting; });
            if (outbox.empty()) return; // asked to stop, and everything is sent
            std::string line = std::move(outbox.front());
            outbox.pop_front();
            lock.unlock();
            const bool sent = net::sendAll(socket, line);
            lock.lock();
            outBytes -= line.size();
            if (!sent) {
                open = false;
                outbox.clear();
                outBytes = 0;
            }
            outChanged.notify_all();
            if (!sent) return;
        }
    }
    // Ends the connection. What's queued is sent first, for up to `flush` if the other end reads slowly.
    void close(std::chrono::milliseconds flush = std::chrono::milliseconds(0)) {
        open = false;
        {
            std::unique_lock lock(outMutex);
            stopWriting = true;
            outChanged.notify_all();
            if (flush.count() > 0) outChanged.wait_for(lock, flush, [this] { return outBytes == 0; });
        }
        net::shutdown(socket); // wakes a blocked send
    }
    void join() {
        if (reader.joinable()) reader.join();
        if (writer.joinable()) writer.join();
    }
};

McpServer::McpServer(McpHost& host, std::string serverVersion) : m_host(host), m_serverVersion(std::move(serverVersion)) {}

McpServer::~McpServer() { stop(); }

bool McpServer::start(const std::filesystem::path& endpointFile, std::string& error) {
    stop();
    m_listen = net::listenLocal(m_port);
    if (m_listen == net::kNoSocket) return error = "can't listen on 127.0.0.1", false;
    m_token = randomToken();

    std::error_code ec;
    std::filesystem::create_directories(endpointFile.parent_path(), ec);
    {
        std::ofstream out(endpointFile, std::ios::binary | std::ios::trunc);
        out << Json{{"port", m_port}, {"token", m_token}, {"pid", net::processId()}, {"server", "ayana-editor"},
                    {"version", m_serverVersion}}
                   .dump(2)
            << "\n";
        if (!out) {
            net::close(m_listen);
            m_listen = net::kNoSocket;
            return error = "can't write " + endpointFile.string(), false;
        }
    }
    // Only this user may read the token (Windows: the user's own folders already are).
    std::filesystem::permissions(endpointFile, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write,
                                 std::filesystem::perm_options::replace, ec);
    m_endpointFile = endpointFile;
    m_running = true;
    m_acceptThread = std::thread([this] { acceptLoop(); });
    log::info("Ayana MCP: listening on 127.0.0.1:{} ({})", m_port, endpointFile.string());
    return true;
}

void McpServer::stop() {
    if (!m_running && m_listen == net::kNoSocket) return;
    m_running = false;
    if (m_listen != net::kNoSocket) {
        net::shutdown(m_listen);
        net::close(m_listen);
        m_listen = net::kNoSocket;
    }
    if (m_acceptThread.joinable()) m_acceptThread.join();
    std::vector<std::shared_ptr<Connection>> connections;
    {
        std::lock_guard lock(m_mutex);
        connections.swap(m_connections);
        m_queue.clear();
    }
    for (const auto& c : connections) {
        c->close(std::chrono::milliseconds(500)); // last answers ("the project was closed") go out first
        c->join();
        net::close(c->socket);
    }
    std::error_code ec;
    if (!m_endpointFile.empty()) std::filesystem::remove(m_endpointFile, ec);
    m_endpointFile.clear();
    m_token.clear();
    m_port = 0;
    log::info("Ayana MCP: stopped");
}

void McpServer::acceptLoop() {
    while (m_running) {
        const net::Socket s = net::accept(m_listen);
        if (s == net::kNoSocket) {
            if (!m_running) break;
            continue;
        }
        std::lock_guard lock(m_mutex);
        auto c = std::make_shared<Connection>(m_nextId++, s, m_host, m_serverVersion);
        m_connections.push_back(c);
        c->reader = std::thread([this, c] { readLoop(c); });
        c->writer = std::thread([c] { c->writeLoop(); });
    }
}

void McpServer::readLoop(std::shared_ptr<Connection> c) {
    std::string buffer;
    bool authorized = false;
    char chunk[4096];
    while (c->open) {
        const int ready = net::waitReadable(c->socket, 200); // so close() / stop() end this loop on every OS
        if (ready == 0) continue;
        if (ready < 0) break;
        const long n = net::receive(c->socket, chunk, sizeof(chunk));
        if (n <= 0) break;
        buffer.append(chunk, static_cast<usize>(n));
        usize start = 0;
        for (usize nl; (nl = buffer.find('\n', start)) != std::string::npos; start = nl + 1) {
            std::string line = buffer.substr(start, nl - start);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty()) continue;
            if (!authorized) {
                // "AYANA-MCP <token>": anything else closes the connection.
                const std::string prefix = "AYANA-MCP ";
                if (!line.starts_with(prefix) || !sameToken(line.substr(prefix.size()), m_token)) {
                    log::warn("Ayana MCP: a connection without the right token was closed");
                    c->open = false;
                    break;
                }
                authorized = true;
                continue;
            }
            std::lock_guard lock(m_mutex);
            m_queue.emplace_back(c, std::move(line));
        }
        buffer.erase(0, start);
        if (buffer.size() > kMaxLine) break;
    }
    c->open = false;
}

void McpServer::poll() {
    std::deque<std::pair<std::shared_ptr<Connection>, std::string>> queue;
    std::vector<std::shared_ptr<Connection>> closed;
    {
        std::lock_guard lock(m_mutex);
        queue.swap(m_queue);
        // Connections whose reader finished: take them out (their pending replies are dropped by write()).
        for (auto it = m_connections.begin(); it != m_connections.end();) {
            if (!(*it)->open) {
                closed.push_back(*it);
                it = m_connections.erase(it);
            } else {
                ++it;
            }
        }
    }
    for (auto& [c, line] : queue) {
        if (!c->open) continue;
        const std::weak_ptr<Connection> weak = c;
        c->session.handle(line, [weak](const Json& m) {
            if (const auto alive = weak.lock()) alive->write(m);
        });
    }
    for (const auto& c : closed) {
        c->close();
        c->join();
        net::close(c->socket);
        log::info("Ayana MCP: {} disconnected", c->session.client().display());
    }
}

std::vector<McpServer::ConnectionInfo> McpServer::connections() const {
    std::lock_guard lock(m_mutex);
    std::vector<ConnectionInfo> out;
    for (const auto& c : m_connections)
        if (c->open) out.push_back({c->id, c->session.client()});
    return out;
}

void McpServer::disconnect(u64 id) {
    std::lock_guard lock(m_mutex);
    for (const auto& c : m_connections)
        if (c->id == id) c->close();
}

} // namespace ayana::editor::assist
