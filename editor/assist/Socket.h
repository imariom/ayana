#pragma once

// The few socket calls Ayana MCP needs (D-164), over Winsock and BSD sockets: a listener and connections on
// 127.0.0.1 only. Shared by the editor's server and the ayana-mcp relay; depends on nothing else.

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace ayana::editor::net {

using Socket = std::intptr_t;
inline constexpr Socket kNoSocket = -1;

// Starts the socket library once (Winsock); true when sockets can be used.
bool ready();
// A listening socket on 127.0.0.1 at a free port, which `port` receives. kNoSocket on failure.
Socket listenLocal(int& port);
// Waits for a connection; kNoSocket when the listener was closed.
Socket accept(Socket listener);
// Connects to 127.0.0.1:port; kNoSocket on failure.
Socket connectLocal(int port);
bool sendAll(Socket s, std::string_view data);
// Waits up to `ms` for data (or the other end closing): 1 readable, 0 timed out, -1 error. A reader that loops on
// this can stop when asked; a blocked receive() isn't woken by shutdown() on every OS (Windows).
int waitReadable(Socket s, int ms);
// Reads what's there (blocking); 0 or less: closed.
long receive(Socket s, char* buffer, std::size_t size);
// Ends reads and writes (wakes a blocked receive / accept), then close() frees it.
void shutdown(Socket s);
void close(Socket s);
int processId();

} // namespace ayana::editor::net
