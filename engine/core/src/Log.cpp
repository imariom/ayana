#include "ayana/core/Log.h"

#include <atomic>

#include <algorithm>
#include <cstdio>
#include <ctime>

#if defined(_WIN32)
#include <io.h>
#define AYANA_ISATTY _isatty
#define AYANA_FILENO _fileno
#else
#include <unistd.h>
#define AYANA_ISATTY isatty
#define AYANA_FILENO fileno
#endif

namespace ayana {

const char* toString(LogLevel level) {
    switch (level) {
    case LogLevel::Debug: return "DEBUG";
    case LogLevel::Info: return "INFO";
    case LogLevel::Warn: return "WARN";
    case LogLevel::Error: return "ERROR";
    }
    return "?";
}

// --- LogRingBuffer ---------------------------------------------------------

bool sameMessage(const LogEntry& a, const LogEntry& b) {
    return a.level == b.level && a.message == b.message && a.diagnostic == b.diagnostic;
}

LogRingBuffer::LogRingBuffer(usize capacity, bool collapseRepeats)
    : m_entries(capacity > 0 ? capacity : 1), m_collapse(collapseRepeats) {}

void LogRingBuffer::endRepeats() {
    std::scoped_lock lock(m_mutex);
    m_open = false;
}

void LogRingBuffer::write(const LogEntry& entry) {
    std::scoped_lock lock(m_mutex);
    if (m_collapse && m_open && m_count) {
        LogEntry& newest = m_entries[(m_head + m_entries.size() - 1) % m_entries.size()];
        if (sameMessage(newest, entry)) {
            newest.sequence = entry.sequence;
            newest.time = entry.time;
            ++newest.repeats;
            return;
        }
    }
    m_open = true;
    m_entries[m_head] = entry;
    m_entries[m_head].first = entry.sequence;
    m_entries[m_head].repeats = 1;
    m_head = (m_head + 1) % m_entries.size();
    m_count = std::min(m_count + 1, m_entries.size());
}

u64 LogRingBuffer::copySince(u64 afterSequence, std::vector<LogEntry>& out) const {
    std::scoped_lock lock(m_mutex);
    u64 newest = afterSequence;
    const usize cap = m_entries.size();
    const usize start = (m_head + cap - m_count) % cap; // oldest entry
    for (usize i = 0; i < m_count; ++i) {
        const LogEntry& e = m_entries[(start + i) % cap];
        if (e.sequence > afterSequence) {
            out.push_back(e);
            newest = e.sequence;
        }
    }
    return newest;
}

usize LogRingBuffer::size() const {
    std::scoped_lock lock(m_mutex);
    return m_count;
}

void LogRingBuffer::clear() {
    std::scoped_lock lock(m_mutex);
    m_head = 0;
    m_count = 0;
    m_open = false;
}

// --- ConsoleLogSink ----------------------------------------------------------

namespace {
std::atomic<bool> g_consoleToStderr{false};
}

void ConsoleLogSink::sendAllToStderr(bool on) { g_consoleToStderr = on; }

void ConsoleLogSink::write(const LogEntry& entry) {
    const std::time_t t = std::chrono::system_clock::to_time_t(entry.time);
    std::tm tm{};
#if defined(_WIN32)
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    FILE* stream = entry.level >= LogLevel::Warn || g_consoleToStderr ? stderr : stdout;
    const bool colored = AYANA_ISATTY(AYANA_FILENO(stream)) != 0;
    const char* color = "";
    const char* reset = "";
    if (colored) {
        reset = "\x1b[0m";
        switch (entry.level) {
        case LogLevel::Debug: color = "\x1b[90m"; break;
        case LogLevel::Info: color = "\x1b[36m"; break;
        case LogLevel::Warn: color = "\x1b[33m"; break;
        case LogLevel::Error: color = "\x1b[31m"; break;
        }
    }
    std::fprintf(stream, "[%02d:%02d:%02d] %s%-5s%s %s\n", tm.tm_hour, tm.tm_min, tm.tm_sec, color,
                 toString(entry.level), reset, entry.message.c_str());
    std::fflush(stream);
}

// --- Logger ----------------------------------------------------------------

Logger::Logger() : m_ring(std::make_shared<LogRingBuffer>(2048, true)) {
    m_sinks.push_back(m_ring);
    m_sinks.push_back(std::make_shared<ConsoleLogSink>());
}

Logger& Logger::get() {
    static Logger instance;
    return instance;
}

void Logger::addSink(std::shared_ptr<LogSink> sink) {
    std::scoped_lock lock(m_mutex);
    m_sinks.push_back(std::move(sink));
}

void Logger::removeSink(const LogSink* sink) {
    std::scoped_lock lock(m_mutex);
    std::erase_if(m_sinks, [sink](const auto& s) { return s.get() == sink; });
}

void Logger::write(LogLevel level, std::string message, std::optional<Diagnostic> diagnostic) {
    if (level < m_minLevel) return;
    std::scoped_lock lock(m_mutex);
    LogEntry entry;
    entry.sequence = ++m_sequence;
    entry.level = level;
    entry.time = std::chrono::system_clock::now();
    entry.message = std::move(message);
    entry.diagnostic = std::move(diagnostic);
    for (const auto& sink : m_sinks) sink->write(entry);
}

namespace log {

void diagnostic(std::string text, Diagnostic d) {
    const LogLevel level = d.severity == DiagnosticSeverity::Error     ? LogLevel::Error
                           : d.severity == DiagnosticSeverity::Warning ? LogLevel::Warn
                                                                       : LogLevel::Info;
    Logger::get().write(level, std::move(text), std::move(d));
}

void scriptError(std::string text) {
    std::optional<Diagnostic> d = parseLuaError(text);
    Logger::get().write(LogLevel::Error, std::move(text), std::move(d));
}

} // namespace log
} // namespace ayana
