#pragma once

#include "ayana/core/Diagnostic.h"
#include "ayana/core/Types.h"

#include <chrono>
#include <format>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ayana {

enum class LogLevel : u8 { Debug, Info, Warn, Error };

const char* toString(LogLevel level);

struct LogEntry {
    u64 sequence = 0; // monotonically increasing, starts at 1
    LogLevel level = LogLevel::Info;
    std::chrono::system_clock::time_point time;
    std::string message;
    std::optional<Diagnostic> diagnostic; // set for located errors (Console rows open the file)
    // Where a ring buffer collapses repeats (D-098): how many times in a row, and the first one's sequence
    // (it stays while `sequence` and `time` follow the latest).
    u64 first = 0;
    u32 repeats = 1;
};

// The same message again: level, text and location.
bool sameMessage(const LogEntry& a, const LogEntry& b);

// Receives every log entry. Implementations must be thread-safe or rely on
// the logger's lock (sinks are always called with the logger lock held).
class LogSink {
public:
    virtual ~LogSink() = default;
    virtual void write(const LogEntry& entry) = 0;
};

// Fixed-capacity ring of recent log entries. The editor Console reads it.
class LogRingBuffer final : public LogSink {
public:
    // `collapseRepeats`: a message that repeats the newest entry is counted on it (repeats) instead of added,
    // so a message printed every frame doesn't push everything else out. The entry takes the new sequence, so
    // copySince returns it again.
    explicit LogRingBuffer(usize capacity, bool collapseRepeats = false);
    // The next message starts a new entry, even if it repeats the newest.
    void endRepeats();

    void write(const LogEntry& entry) override;

    // Appends to `out` every stored entry with sequence > afterSequence, oldest
    // first. Returns the sequence number of the newest entry (or afterSequence
    // if there was nothing new).
    u64 copySince(u64 afterSequence, std::vector<LogEntry>& out) const;

    usize capacity() const { return m_entries.size(); }
    usize size() const;
    void clear();

private:
    mutable std::mutex m_mutex;
    std::vector<LogEntry> m_entries;
    bool m_collapse = false;
    bool m_open = false; // the newest entry may still be counted on
    usize m_head = 0;  // next write position
    usize m_count = 0; // number of valid entries
};

// Writes "[HH:MM:SS] LEVEL message" to stdout/stderr, colored on terminals.
class ConsoleLogSink final : public LogSink {
public:
    void write(const LogEntry& entry) override;
    // Every level to stderr (stdout stays free for machine output, e.g. ayana-player --report json).
    static void sendAllToStderr(bool on);
};

class Logger {
public:
    static Logger& get();

    void addSink(std::shared_ptr<LogSink> sink);
    void removeSink(const LogSink* sink);
    void setMinLevel(LogLevel level) { m_minLevel = level; }
    LogLevel minLevel() const { return m_minLevel; }

    // The ring buffer installed by default (2048 entries, repeats collapsed).
    LogRingBuffer& ring() { return *m_ring; }

    void write(LogLevel level, std::string message, std::optional<Diagnostic> diagnostic = std::nullopt);

private:
    Logger();

    std::mutex m_mutex;
    std::vector<std::shared_ptr<LogSink>> m_sinks;
    std::shared_ptr<LogRingBuffer> m_ring;
    u64 m_sequence = 0;
    LogLevel m_minLevel = LogLevel::Debug;
};

namespace log {

template <typename... Args>
void write(LogLevel level, std::format_string<Args...> fmt, Args&&... args) {
    Logger& logger = Logger::get();
    if (level < logger.minLevel()) return;
    logger.write(level, std::format(fmt, std::forward<Args>(args)...));
}

template <typename... Args>
void debug(std::format_string<Args...> fmt, Args&&... args) { write(LogLevel::Debug, fmt, std::forward<Args>(args)...); }
template <typename... Args>
void info(std::format_string<Args...> fmt, Args&&... args) { write(LogLevel::Info, fmt, std::forward<Args>(args)...); }
template <typename... Args>
void warn(std::format_string<Args...> fmt, Args&&... args) { write(LogLevel::Warn, fmt, std::forward<Args>(args)...); }
template <typename... Args>
void error(std::format_string<Args...> fmt, Args&&... args) { write(LogLevel::Error, fmt, std::forward<Args>(args)...); }

// Logs `text` (shown as is) with a located diagnostic attached; the level follows its severity.
void diagnostic(std::string text, Diagnostic d);
// Logs a Luau error message; when it names a script file the entry carries a Diagnostic.
void scriptError(std::string text);

} // namespace log
} // namespace ayana
