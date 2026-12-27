#pragma once

// What each platform's HTTP client implements (HttpApple.mm, HttpWin.cpp, HttpCurl.cpp). Internal to Http.cpp.

#include "Http.h"

#include <functional>

namespace ayana::editor::assist::detail {

// Where a backend sends what it receives. Called on the request's thread.
class HttpSink {
public:
    virtual ~HttpSink() = default;
    virtual bool cancelled() const = 0;
    // A function that makes the running request return at once (closes it, wakes it). cancel() calls it, under the
    // same lock as setAbort, so after setAbort({}) returns it won't be called again.
    virtual void setAbort(std::function<void()> abort) = 0;
    virtual void head(int status, HttpHeaders headers) = 0; // once, before any data
    virtual void data(std::string_view bytes) = 0;
};

// Runs the request to its end. "" when the whole reply came (or it was cancelled); otherwise what went wrong.
std::string perform(const HttpRequest& request, HttpSink& sink);
const char* backendName();

} // namespace ayana::editor::assist::detail
