#include "Http.h"

#include "HttpBackend.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>

namespace ayana::editor::assist {

std::string base64(std::string_view bytes) {
    static constexpr char kDigits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((bytes.size() + 2) / 3 * 4);
    for (std::size_t i = 0; i < bytes.size(); i += 3) {
        const std::size_t n = std::min<std::size_t>(3, bytes.size() - i);
        std::uint32_t v = 0;
        for (std::size_t k = 0; k < 3; ++k) v = (v << 8) | (k < n ? static_cast<unsigned char>(bytes[i + k]) : 0u);
        for (std::size_t k = 0; k < 4; ++k) out += k <= n ? kDigits[(v >> (18 - 6 * k)) & 63u] : '=';
    }
    return out;
}

std::string_view findHeader(const HttpHeaders& headers, std::string_view name) {
    const auto same = [](std::string_view a, std::string_view b) {
        return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
                   return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
               });
    };
    for (const auto& [key, value] : headers)
        if (same(key, name)) return value;
    return {};
}

// Shared by the stream and its thread, so a thread that outlives a moved-from stream still has somewhere to write.
struct HttpStream::State final : detail::HttpSink {
    mutable std::mutex mutex;
    std::deque<HttpEvent> events;
    std::function<void()> abort;
    std::atomic<bool> cancelledFlag{false};
    std::atomic<bool> finishedFlag{false};
    bool headSent = false;

    bool cancelled() const override { return cancelledFlag.load(); }
    void setAbort(std::function<void()> f) override {
        std::lock_guard lock(mutex);
        abort = std::move(f);
    }
    void head(int status, HttpHeaders headers) override {
        std::lock_guard lock(mutex);
        if (headSent || cancelledFlag) return;
        headSent = true;
        for (auto& [key, value] : headers)
            std::ranges::transform(key, key.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        events.push_back({HttpEvent::Kind::Head, status, std::move(headers), {}});
    }
    void data(std::string_view bytes) override {
        if (bytes.empty()) return;
        std::lock_guard lock(mutex);
        if (cancelledFlag) return;
        // Pieces that arrive between two polls are joined: fewer, larger events.
        if (!events.empty() && events.back().kind == HttpEvent::Kind::Data) events.back().data.append(bytes);
        else events.push_back({HttpEvent::Kind::Data, 0, {}, std::string(bytes)});
    }
    void end(std::string error) {
        std::lock_guard lock(mutex);
        if (!cancelledFlag) {
            if (error.empty()) events.push_back({HttpEvent::Kind::Done, 0, {}, {}});
            else events.push_back({HttpEvent::Kind::Error, 0, {}, std::move(error)});
        }
        finishedFlag = true;
    }
};

HttpStream::HttpStream(HttpRequest request) : m_state(std::make_shared<State>()) {
    m_thread = std::thread([state = m_state, request = std::move(request)] {
        std::string error;
        try {
            error = detail::perform(request, *state);
        } catch (const std::exception& e) {
            error = e.what();
        }
        state->setAbort({});
        state->end(std::move(error));
    });
}

HttpStream::~HttpStream() {
    cancel();
    if (m_thread.joinable()) m_thread.join();
}

void HttpStream::cancel() {
    std::lock_guard lock(m_state->mutex);
    if (m_state->cancelledFlag.exchange(true)) return;
    m_state->events.clear();
    if (m_state->abort) m_state->abort();
}

bool HttpStream::finished() const { return m_state->finishedFlag.load() || m_state->cancelledFlag.load(); }

std::vector<HttpEvent> HttpStream::poll() {
    std::lock_guard lock(m_state->mutex);
    std::vector<HttpEvent> out(std::make_move_iterator(m_state->events.begin()),
                               std::make_move_iterator(m_state->events.end()));
    m_state->events.clear();
    return out;
}

const char* HttpStream::backend() { return detail::backendName(); }

} // namespace ayana::editor::assist
