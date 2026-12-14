#include "Socket.h"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <process.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace ayana::editor::net {

namespace {

#if defined(_WIN32)
using Native = SOCKET;
#else
using Native = int;
#endif

Native native(Socket s) { return static_cast<Native>(s); }

#if defined(_WIN32)
struct WinsockInit {
    bool ok = false;
    WinsockInit() {
        WSADATA data;
        ok = WSAStartup(MAKEWORD(2, 2), &data) == 0;
    }
    ~WinsockInit() {
        if (ok) WSACleanup();
    }
    WinsockInit(const WinsockInit&) = delete;
    WinsockInit& operator=(const WinsockInit&) = delete;
};
#endif

sockaddr_in loopback(int port) {
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK); // this computer only
    addr.sin_port = htons(static_cast<unsigned short>(port));
    return addr;
}

void noSigpipe([[maybe_unused]] Socket s) {
#if defined(SO_NOSIGPIPE)
    const int one = 1;
    setsockopt(native(s), SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#endif
}

} // namespace

bool ready() {
#if defined(_WIN32)
    static WinsockInit init;
    return init.ok;
#else
    return true;
#endif
}

Socket listenLocal(int& port) {
    if (!ready()) return kNoSocket;
    const Socket s = static_cast<Socket>(::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
    if (s == kNoSocket) return kNoSocket;
    sockaddr_in addr = loopback(0);
    socklen_t len = sizeof(addr);
    if (::bind(native(s), reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 || ::listen(native(s), 8) != 0 ||
        ::getsockname(native(s), reinterpret_cast<sockaddr*>(&addr), &len) != 0) {
        close(s);
        return kNoSocket;
    }
    port = ntohs(addr.sin_port);
    return s;
}

Socket accept(Socket listener) {
    const Socket s = static_cast<Socket>(::accept(native(listener), nullptr, nullptr));
    if (s != kNoSocket) noSigpipe(s);
    return s;
}

Socket connectLocal(int port) {
    if (!ready()) return kNoSocket;
    const Socket s = static_cast<Socket>(::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
    if (s == kNoSocket) return kNoSocket;
    const sockaddr_in addr = loopback(port);
    if (::connect(native(s), reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0) {
        close(s);
        return kNoSocket;
    }
    noSigpipe(s);
    return s;
}

bool sendAll(Socket s, std::string_view data) {
    std::size_t sent = 0;
    while (sent < data.size()) {
#if defined(_WIN32)
        const int n = ::send(native(s), data.data() + sent, static_cast<int>(data.size() - sent), 0);
#elif defined(MSG_NOSIGNAL)
        const auto n = ::send(native(s), data.data() + sent, data.size() - sent, MSG_NOSIGNAL);
#else
        const auto n = ::send(native(s), data.data() + sent, data.size() - sent, 0);
#endif
        if (n <= 0) return false;
        sent += static_cast<std::size_t>(n);
    }
    return true;
}

int waitReadable(Socket s, int ms) {
    fd_set set;
    FD_ZERO(&set);
    FD_SET(native(s), &set);
    timeval tv{};
    tv.tv_sec = ms / 1000;
    tv.tv_usec = (ms % 1000) * 1000;
    const int r = ::select(static_cast<int>(native(s)) + 1, &set, nullptr, nullptr, &tv);
    return r > 0 ? 1 : r == 0 ? 0 : -1;
}

long receive(Socket s, char* buffer, std::size_t size) {
#if defined(_WIN32)
    return ::recv(native(s), buffer, static_cast<int>(size), 0);
#else
    return static_cast<long>(::recv(native(s), buffer, size, 0));
#endif
}

void shutdown(Socket s) {
#if defined(_WIN32)
    ::shutdown(native(s), SD_BOTH);
#else
    ::shutdown(native(s), SHUT_RDWR);
#endif
}

void close(Socket s) {
#if defined(_WIN32)
    ::closesocket(native(s));
#else
    ::close(native(s));
#endif
}

int processId() {
#if defined(_WIN32)
    return _getpid();
#else
    return static_cast<int>(::getpid());
#endif
}

} // namespace ayana::editor::net
