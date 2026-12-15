// HTTP on Windows: WinHTTP (D-197), in synchronous mode on the request's own thread. Cancel closes the request
// handle, which makes the call in progress return.

#include "HttpBackend.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winhttp.h>

#include <atomic>
#include <cstdlib>
#include <cstring>
#include <format>

namespace ayana::editor::assist::detail {

namespace {

std::wstring widen(std::string_view s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

std::string narrow(std::wstring_view s) {
    if (s.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n, nullptr, nullptr);
    return out;
}

std::string trimmed(std::string_view s) {
    while (!s.empty() && (s.back() == '\r' || s.back() == ' ' || s.back() == '\t')) s.remove_suffix(1);
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    return std::string(s);
}

std::string describe(DWORD code, const std::string& host) {
    switch (code) {
    case ERROR_WINHTTP_TIMEOUT: return "The connection timed out.";
    case ERROR_WINHTTP_NAME_NOT_RESOLVED:
    case ERROR_WINHTTP_CANNOT_CONNECT: return std::format("Couldn't connect to {}.", host);
    case ERROR_WINHTTP_CONNECTION_ERROR: return "The connection closed before the reply was complete.";
    case ERROR_WINHTTP_SECURE_FAILURE: return "The secure connection failed (certificate or TLS).";
    case ERROR_WINHTTP_INVALID_URL:
    case ERROR_WINHTTP_UNRECOGNIZED_SCHEME: return "The address isn't valid.";
    default: return std::format("The request failed (WinHTTP error {}).", code);
    }
}

struct Handle {
    HINTERNET h = nullptr;
    ~Handle() {
        if (h) WinHttpCloseHandle(h);
    }
};

} // namespace

const char* backendName() { return "WinHTTP"; }

std::string perform(const HttpRequest& request, HttpSink& sink) {
    const std::wstring url = widen(request.url);
    URL_COMPONENTS parts{};
    parts.dwStructSize = sizeof(parts);
    parts.dwHostNameLength = static_cast<DWORD>(-1);
    parts.dwUrlPathLength = static_cast<DWORD>(-1);
    parts.dwExtraInfoLength = static_cast<DWORD>(-1);
    if (!WinHttpCrackUrl(url.c_str(), static_cast<DWORD>(url.size()), 0, &parts)) return "The address isn't valid: " + request.url;
    const std::wstring host(parts.lpszHostName, parts.dwHostNameLength);
    std::wstring path(parts.lpszUrlPath, parts.dwUrlPathLength);
    if (parts.lpszExtraInfo) path.append(parts.lpszExtraInfo, parts.dwExtraInfoLength);
    const bool secure = parts.nScheme == INTERNET_SCHEME_HTTPS;
    const std::string hostName = narrow(host);

    Handle session{WinHttpOpen(L"Ayana-Editor", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                               WINHTTP_NO_PROXY_BYPASS, 0)};
    if (!session.h) return describe(GetLastError(), hostName);
    const int connectMs = request.connectTimeoutSeconds * 1000, idleMs = request.idleTimeoutSeconds * 1000;
    WinHttpSetTimeouts(session.h, connectMs, connectMs, idleMs, idleMs);
    Handle connection{WinHttpConnect(session.h, host.c_str(), parts.nPort, 0)};
    if (!connection.h) return describe(GetLastError(), hostName);
    const std::wstring method = widen(request.method);
    HINTERNET req = WinHttpOpenRequest(connection.h, method.c_str(), path.c_str(), nullptr, WINHTTP_NO_REFERER,
                                       WINHTTP_DEFAULT_ACCEPT_TYPES, secure ? WINHTTP_FLAG_SECURE : 0);
    if (!req) return describe(GetLastError(), hostName);

    // Cancel closes the handle (under the sink's lock); otherwise it's closed here once abort can't run any more.
    std::atomic<bool> closed{false};
    sink.setAbort([req, &closed] {
        if (!closed.exchange(true)) WinHttpCloseHandle(req);
    });
    const auto finish = [&](std::string error) {
        sink.setAbort({});
        if (!closed.exchange(true)) WinHttpCloseHandle(req);
        return sink.cancelled() ? std::string() : error;
    };
    if (sink.cancelled()) return finish({});

    std::wstring headers;
    for (const auto& [name, value] : request.headers) headers += widen(name) + L": " + widen(value) + L"\r\n";
    if (!WinHttpSendRequest(req, headers.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : headers.c_str(),
                            headers.empty() ? 0 : static_cast<DWORD>(-1L),
                            request.body.empty() ? WINHTTP_NO_REQUEST_DATA : const_cast<char*>(request.body.data()),
                            static_cast<DWORD>(request.body.size()), static_cast<DWORD>(request.body.size()), 0) ||
        !WinHttpReceiveResponse(req, nullptr))
        return finish(describe(GetLastError(), hostName));

    DWORD status = 0, size = sizeof(status);
    WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                        &status, &size, WINHTTP_NO_HEADER_INDEX);
    HttpHeaders replyHeaders;
    DWORD rawSize = 0;
    WinHttpQueryHeaders(req, WINHTTP_QUERY_RAW_HEADERS_CRLF, WINHTTP_HEADER_NAME_BY_INDEX, WINHTTP_NO_OUTPUT_BUFFER,
                        &rawSize, WINHTTP_NO_HEADER_INDEX);
    if (rawSize > 0) {
        std::wstring raw(rawSize / sizeof(wchar_t), L'\0');
        if (WinHttpQueryHeaders(req, WINHTTP_QUERY_RAW_HEADERS_CRLF, WINHTTP_HEADER_NAME_BY_INDEX, raw.data(), &rawSize,
                                WINHTTP_NO_HEADER_INDEX)) {
            const std::string text = narrow(raw);
            size_t start = text.find("\r\n"); // after the status line
            while (start != std::string::npos && start + 2 < text.size()) {
                start += 2;
                const size_t end = text.find("\r\n", start);
                const std::string_view line(text.data() + start, (end == std::string::npos ? text.size() : end) - start);
                if (const auto colon = line.find(':'); colon != std::string_view::npos)
                    replyHeaders.emplace_back(trimmed(line.substr(0, colon)), trimmed(line.substr(colon + 1)));
                start = end;
            }
        }
    }
    // WinHTTP ends a reply cut off by a closed connection as if it were complete: the length tells.
    long long expected = -1;
    for (const auto& [name, value] : replyHeaders)
        if (_stricmp(name.c_str(), "content-length") == 0) expected = std::strtoll(value.c_str(), nullptr, 10);
    sink.head(static_cast<int>(status), std::move(replyHeaders));

    std::string buffer;
    long long received = 0;
    for (;;) {
        DWORD available = 0;
        if (!WinHttpQueryDataAvailable(req, &available)) return finish(describe(GetLastError(), hostName));
        if (available == 0) break; // the whole reply
        buffer.resize(available);
        DWORD read = 0;
        if (!WinHttpReadData(req, buffer.data(), available, &read)) return finish(describe(GetLastError(), hostName));
        if (read == 0) break;
        received += read;
        sink.data(std::string_view(buffer.data(), read));
    }
    if (expected >= 0 && received < expected) return finish("The connection closed before the reply was complete.");
    return finish({});
}

} // namespace ayana::editor::assist::detail
