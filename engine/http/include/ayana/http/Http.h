#pragma once

// HTTP(S) (D-197, D-383): one request whose reply streams back, on a background thread, through the OS's own client: NSURLSession on macOS,
// WinHTTP on Windows, the system libcurl on Linux, loaded when it's first used. TLS, certificates and proxies are theirs. The caller polls on
// its own thread. Assist's providers use it in the editor, and in a game only analytics does, once the player agreed.

#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace ayana::http {

// Header names as sent; on a reply they're lowercase.
using HttpHeaders = std::vector<std::pair<std::string, std::string>>;

// The value of a header (names compared without case), "" if it isn't there.
std::string_view findHeader(const HttpHeaders& headers, std::string_view name);

// Standard base64 (RFC 4648, with padding), for pictures sent inside JSON.
std::string base64(std::string_view bytes);

struct HttpRequest {
    std::string method = "POST";
    std::string url;
    HttpHeaders headers;
    std::string body;
    int connectTimeoutSeconds = 15;
    int idleTimeoutSeconds = 120; // no byte for this long ends the request with an error
};

// What a request streams back: one Head (any status; a 4xx or 5xx is not an Error, its body follows as Data), Data
// as it arrives, then exactly one Done or Error. Error is for when no complete reply came: no connection, a time-out,
// a reply cut off (a reply whose length is known; a chunked stream cut between two chunks may end as Done on some
// platforms, so the providers also check that their stream's own last event came). A cancelled request ends without
// either.
struct HttpEvent {
    enum class Kind { Head, Data, Done, Error };
    Kind kind = Kind::Data;
    int status = 0;      // Head
    HttpHeaders headers; // Head
    std::string data;    // Data: the bytes; Error: what went wrong, for the user
};

class HttpStream {
public:
    // Starts the request at once.
    explicit HttpStream(HttpRequest request);
    // Cancels it if it's still running, and waits for its thread (cancelling is immediate on every platform).
    ~HttpStream();
    HttpStream(const HttpStream&) = delete;
    HttpStream& operator=(const HttpStream&) = delete;

    // Ends the request now: no more events. Safe to call more than once.
    void cancel();
    // Done, Error or cancelled; the last events may still wait in poll().
    bool finished() const;
    // The events that arrived since the last call, in order.
    std::vector<HttpEvent> poll();

    // The client in use: "NSURLSession", "WinHTTP" or "libcurl".
    static const char* backend();

private:
    struct State;
    std::shared_ptr<State> m_state;
    std::thread m_thread;
};

} // namespace ayana::http
