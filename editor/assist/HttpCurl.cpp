// HTTP on Linux: the system libcurl (curl license, MIT-style; D-197), through its multi interface so a cancel wakes
// the request at once.

#include "HttpBackend.h"

#include <curl/curl.h>

#include <format>
#include <mutex>

namespace ayana::editor::assist::detail {

namespace {

struct Transfer {
    HttpSink& sink;
    CURL* easy = nullptr;
    HttpHeaders headers;
    bool headSent = false;

    void sendHead() {
        if (headSent) return;
        headSent = true;
        long status = 0;
        curl_easy_getinfo(easy, CURLINFO_RESPONSE_CODE, &status);
        sink.head(static_cast<int>(status), std::move(headers));
    }
};

std::string trimmed(std::string_view s) {
    while (!s.empty() && (s.back() == '\r' || s.back() == '\n' || s.back() == ' ' || s.back() == '\t')) s.remove_suffix(1);
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    return std::string(s);
}

size_t onHeader(char* data, size_t size, size_t count, void* user) {
    auto& t = *static_cast<Transfer*>(user);
    const std::string_view line(data, size * count);
    if (line.starts_with("HTTP/")) t.headers.clear(); // a new response (after a 100 Continue or a redirect)
    else if (const auto colon = line.find(':'); colon != std::string_view::npos)
        t.headers.emplace_back(trimmed(line.substr(0, colon)), trimmed(line.substr(colon + 1)));
    return size * count;
}

size_t onData(char* data, size_t size, size_t count, void* user) {
    auto& t = *static_cast<Transfer*>(user);
    if (t.sink.cancelled()) return 0; // ends the transfer
    t.sendHead();
    t.sink.data(std::string_view(data, size * count));
    return size * count;
}

} // namespace

const char* backendName() { return "libcurl"; }

std::string perform(const HttpRequest& request, HttpSink& sink) {
    static std::once_flag once;
    std::call_once(once, [] { curl_global_init(CURL_GLOBAL_DEFAULT); });

    CURL* easy = curl_easy_init();
    CURLM* multi = curl_multi_init();
    if (!easy || !multi) {
        if (easy) curl_easy_cleanup(easy);
        if (multi) curl_multi_cleanup(multi);
        return "libcurl couldn't start.";
    }
    Transfer t{sink, easy, {}, false};
    char errorText[CURL_ERROR_SIZE] = {};

    curl_slist* headers = nullptr;
    for (const auto& [name, value] : request.headers) headers = curl_slist_append(headers, (name + ": " + value).c_str());
    headers = curl_slist_append(headers, "Expect:"); // no 100 Continue round trip

    curl_easy_setopt(easy, CURLOPT_URL, request.url.c_str());
    if (request.method == "GET") {
        curl_easy_setopt(easy, CURLOPT_HTTPGET, 1L);
    } else {
        curl_easy_setopt(easy, CURLOPT_POST, 1L);
        curl_easy_setopt(easy, CURLOPT_POSTFIELDS, request.body.data());
        curl_easy_setopt(easy, CURLOPT_POSTFIELDSIZE_LARGE, static_cast<curl_off_t>(request.body.size()));
        if (request.method != "POST") curl_easy_setopt(easy, CURLOPT_CUSTOMREQUEST, request.method.c_str());
    }
    curl_easy_setopt(easy, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(easy, CURLOPT_HEADERFUNCTION, onHeader);
    curl_easy_setopt(easy, CURLOPT_HEADERDATA, &t);
    curl_easy_setopt(easy, CURLOPT_WRITEFUNCTION, onData);
    curl_easy_setopt(easy, CURLOPT_WRITEDATA, &t);
    curl_easy_setopt(easy, CURLOPT_ERRORBUFFER, errorText);
    curl_easy_setopt(easy, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(easy, CURLOPT_CONNECTTIMEOUT, static_cast<long>(request.connectTimeoutSeconds));
    // Idle time-out: less than a byte a second for that long ends it.
    curl_easy_setopt(easy, CURLOPT_LOW_SPEED_LIMIT, 1L);
    curl_easy_setopt(easy, CURLOPT_LOW_SPEED_TIME, static_cast<long>(request.idleTimeoutSeconds));

    curl_multi_add_handle(multi, easy);
    sink.setAbort([multi] { curl_multi_wakeup(multi); });
    int running = 1;
    while (running && !sink.cancelled()) {
        if (curl_multi_perform(multi, &running) != CURLM_OK) break;
        if (running) curl_multi_poll(multi, nullptr, 0, 1000, nullptr);
    }
    sink.setAbort({}); // after this, nothing calls curl_multi_wakeup

    CURLcode result = CURLE_OK;
    int left = 0;
    while (CURLMsg* msg = curl_multi_info_read(multi, &left))
        if (msg->msg == CURLMSG_DONE) result = msg->data.result;
    curl_multi_remove_handle(multi, easy);

    std::string error;
    if (!sink.cancelled()) {
        if (running) {
            error = "The request failed.";
        } else if (result == CURLE_OK) {
            t.sendHead();
        } else {
            const std::string detail = errorText[0] ? errorText : curl_easy_strerror(result);
            switch (result) {
            case CURLE_OPERATION_TIMEDOUT: error = "The connection timed out."; break;
            case CURLE_COULDNT_RESOLVE_HOST:
            case CURLE_COULDNT_CONNECT: error = std::format("Couldn't connect ({}).", detail); break;
            case CURLE_PARTIAL_FILE:
            case CURLE_RECV_ERROR:
            case CURLE_GOT_NOTHING: error = "The connection closed before the reply was complete."; break;
            default: error = detail; break;
            }
        }
    }
    curl_slist_free_all(headers);
    curl_easy_cleanup(easy);
    curl_multi_cleanup(multi);
    return error;
}

} // namespace ayana::editor::assist::detail
