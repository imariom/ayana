// HTTP on Linux: the system libcurl (curl license, MIT-style; D-197), through its multi interface so a cancel wakes
// the request at once.

#include "HttpBackend.h"

#include <curl/curl.h>
#include <dlfcn.h>

#include <format>
#include <type_traits>

namespace ayana::http::detail {

namespace {

// libcurl's functions that are used, found when the first request is made.
struct Curl {
    decltype(&::curl_global_init) globalInit = nullptr;
    decltype(&::curl_easy_init) easyInit = nullptr;
    decltype(&::curl_easy_cleanup) easyCleanup = nullptr;
    decltype(&::curl_easy_setopt) set = nullptr;
    decltype(&::curl_easy_getinfo) info = nullptr;
    decltype(&::curl_easy_strerror) errorText = nullptr;
    decltype(&::curl_multi_init) multiInit = nullptr;
    decltype(&::curl_multi_cleanup) multiCleanup = nullptr;
    decltype(&::curl_multi_add_handle) add = nullptr;
    decltype(&::curl_multi_remove_handle) remove = nullptr;
    decltype(&::curl_multi_perform) perform = nullptr;
    decltype(&::curl_multi_poll) poll = nullptr;
    decltype(&::curl_multi_wakeup) wakeup = nullptr;
    decltype(&::curl_multi_info_read) read = nullptr;
    decltype(&::curl_slist_append) append = nullptr;
    decltype(&::curl_slist_free_all) freeAll = nullptr;
    bool ok = false;

    Curl() {
        void* lib = nullptr;
        for (const char* name : {"libcurl.so.4", "libcurl-gnutls.so.4", "libcurl.so"})
            if ((lib = dlopen(name, RTLD_NOW | RTLD_LOCAL))) break;
        if (!lib) return;
        ok = true;
        const auto find = [&](auto& f, const char* name) {
            f = reinterpret_cast<std::remove_reference_t<decltype(f)>>(dlsym(lib, name));
            ok &= f != nullptr;
        };
        find(globalInit, "curl_global_init");
        find(easyInit, "curl_easy_init");
        find(easyCleanup, "curl_easy_cleanup");
        find(set, "curl_easy_setopt");
        find(info, "curl_easy_getinfo");
        find(errorText, "curl_easy_strerror");
        find(multiInit, "curl_multi_init");
        find(multiCleanup, "curl_multi_cleanup");
        find(add, "curl_multi_add_handle");
        find(remove, "curl_multi_remove_handle");
        find(perform, "curl_multi_perform");
        find(poll, "curl_multi_poll");
        find(wakeup, "curl_multi_wakeup");
        find(read, "curl_multi_info_read");
        find(append, "curl_slist_append");
        find(freeAll, "curl_slist_free_all");
        if (ok) globalInit(CURL_GLOBAL_DEFAULT);
    }
};
const Curl& curl() {
    static const Curl c;
    return c;
}

struct Transfer {
    HttpSink& sink;
    CURL* easy = nullptr;
    HttpHeaders headers;
    bool headSent = false;

    void sendHead() {
        if (headSent) return;
        headSent = true;
        long status = 0;
        curl().info(easy, CURLINFO_RESPONSE_CODE, &status);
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
    const Curl& c = curl();
    if (!c.ok) return "libcurl isn't installed on this system.";

    CURL* easy = c.easyInit();
    CURLM* multi = c.multiInit();
    if (!easy || !multi) {
        if (easy) c.easyCleanup(easy);
        if (multi) c.multiCleanup(multi);
        return "libcurl couldn't start.";
    }
    Transfer t{sink, easy, {}, false};
    char errorText[CURL_ERROR_SIZE] = {};

    curl_slist* headers = nullptr;
    for (const auto& [name, value] : request.headers) headers = c.append(headers, (name + ": " + value).c_str());
    headers = c.append(headers, "Expect:"); // no 100 Continue round trip

    c.set(easy, CURLOPT_URL, request.url.c_str());
    if (request.method == "GET") {
        c.set(easy, CURLOPT_HTTPGET, 1L);
    } else {
        c.set(easy, CURLOPT_POST, 1L);
        c.set(easy, CURLOPT_POSTFIELDS, request.body.data());
        c.set(easy, CURLOPT_POSTFIELDSIZE_LARGE, static_cast<curl_off_t>(request.body.size()));
        if (request.method != "POST") c.set(easy, CURLOPT_CUSTOMREQUEST, request.method.c_str());
    }
    c.set(easy, CURLOPT_HTTPHEADER, headers);
    c.set(easy, CURLOPT_HEADERFUNCTION, onHeader);
    c.set(easy, CURLOPT_HEADERDATA, &t);
    c.set(easy, CURLOPT_WRITEFUNCTION, onData);
    c.set(easy, CURLOPT_WRITEDATA, &t);
    c.set(easy, CURLOPT_ERRORBUFFER, errorText);
    c.set(easy, CURLOPT_NOSIGNAL, 1L);
    c.set(easy, CURLOPT_CONNECTTIMEOUT, static_cast<long>(request.connectTimeoutSeconds));
    // Idle time-out: less than a byte a second for that long ends it.
    c.set(easy, CURLOPT_LOW_SPEED_LIMIT, 1L);
    c.set(easy, CURLOPT_LOW_SPEED_TIME, static_cast<long>(request.idleTimeoutSeconds));

    c.add(multi, easy);
    sink.setAbort([multi, &c] { c.wakeup(multi); });
    int running = 1;
    while (running && !sink.cancelled()) {
        if (c.perform(multi, &running) != CURLM_OK) break;
        if (running) c.poll(multi, nullptr, 0, 1000, nullptr);
    }
    sink.setAbort({}); // after this, nothing calls curl_multi_wakeup

    CURLcode result = CURLE_OK;
    int left = 0;
    while (CURLMsg* msg = c.read(multi, &left))
        if (msg->msg == CURLMSG_DONE) result = msg->data.result;
    c.remove(multi, easy);

    std::string error;
    if (!sink.cancelled()) {
        if (running) {
            error = "The request failed.";
        } else if (result == CURLE_OK) {
            t.sendHead();
        } else {
            const std::string detail = errorText[0] ? errorText : c.errorText(result);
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
    c.freeAll(headers);
    c.easyCleanup(easy);
    c.multiCleanup(multi);
    return error;
}

} // namespace ayana::http::detail
