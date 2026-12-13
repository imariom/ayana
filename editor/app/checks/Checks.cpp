#include "Checks.h"

#include <ayana/core/Log.h>

#include <utility>

namespace ayana::editor {

namespace {
constexpr std::string_view kFailed = "check failed: ";
}

// Collects errors logged during the run. Sinks are called with the logger's lock held, so this one never logs.
class CheckRun::Sink final : public LogSink {
public:
    void write(const LogEntry& e) override {
        if (e.level != LogLevel::Error) return;
        std::lock_guard lock(mutex);
        if (e.message.starts_with(kFailed)) {
            failures.push_back(e.message.substr(kFailed.size()));
        } else if (allowing) {
            ++allowed;
        } else if (expected > 0) {
            --expected;
        } else {
            failures.push_back("error logged: " + e.message);
        }
    }
    std::mutex mutex;
    std::vector<std::string> failures;
    int expected = 0;
    bool allowing = false;
    int allowed = 0; // errors logged while allowing
};

CheckRun::~CheckRun() {
    if (m_sink) Logger::get().removeSink(m_sink.get());
}

void CheckRun::begin(std::string name) {
    if (m_sink) return;
    m_name = std::move(name);
    m_sink = std::make_shared<Sink>();
    Logger::get().addSink(m_sink);
}

bool CheckRun::check(bool ok, std::string_view what) {
    if (ok) {
        ++m_passed;
        log::info("check ok: {}", what);
    } else {
        log::error("{}{}", kFailed, what);
    }
    return ok;
}

void CheckRun::expectErrors(int count) {
    if (!m_sink) return;
    std::lock_guard lock(m_sink->mutex);
    m_sink->expected += count;
}

int CheckRun::allowErrors(bool on) {
    if (!m_sink) return 0;
    std::lock_guard lock(m_sink->mutex);
    m_sink->allowing = on;
    return std::exchange(m_sink->allowed, 0);
}

std::vector<std::string> CheckRun::failures() const {
    if (!m_sink) return {};
    std::lock_guard lock(m_sink->mutex);
    return m_sink->failures;
}

int CheckRun::finish() {
    if (!m_sink) return 0;
    const std::vector<std::string> failed = failures();
    Logger::get().removeSink(m_sink.get());
    if (failed.empty()) {
        log::info("checks '{}': all {} passed", m_name, m_passed);
    } else {
        log::warn("checks '{}': {} passed, {} FAILED:", m_name, m_passed, failed.size());
        for (const std::string& f : failed) log::warn("  - {}", f);
    }
    m_sink.reset();
    return static_cast<int>(failed.size());
}

} // namespace ayana::editor
