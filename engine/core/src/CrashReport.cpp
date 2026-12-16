#include "ayana/core/CrashReport.h"

#include "ayana/core/Assert.h"
#include "ayana/core/Log.h"
#include "ayana/core/Types.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <exception>
#include <format>
#include <memory>
#include <span>
#include <string>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
// After windows.h.
#include <dbghelp.h>
#include <fcntl.h>
#include <io.h>
#include <sys/stat.h>
#else
#include <execinfo.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#if defined(__SANITIZE_ADDRESS__)
#define AYANA_SANITIZED 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define AYANA_SANITIZED 1
#endif
#endif

namespace ayana {

namespace fs = std::filesystem;

namespace {

// Everything the handler reads is prepared beforehand in fixed storage: a crashed program may hold the allocator's or
// the logger's lock, so the handler allocates nothing and takes no lock.
constexpr usize kLines = 100, kLineLength = 400;

struct Line {
    std::array<char, kLineLength> text{};
    std::atomic<u32> length{0};
};

struct State {
    std::array<char, 2048> file{}; // the report to write
    std::array<char, 2048> dump{}; // Windows: the minidump
    std::array<char, 2048> folder{}, parent{}; // made by the handler when they are missing
    std::array<char, 512> head{};  // program, version, system
    std::array<Line, kLines> lines{};
    std::atomic<u64> next{0}; // the lines written so far
    std::atomic<bool> crashed{false};
};

State& state() {
    static State s;
    return s;
}

void copyText(std::span<char> to, std::string_view from) {
    const usize n = std::min(from.size(), to.size() - 1);
    std::memcpy(to.data(), from.data(), n);
    to[n] = '\0';
}

// Keeps the last log lines where the handler can read them. The logger calls it with its lock held, one at a time.
class RecentLines final : public LogSink {
public:
    void write(const LogEntry& entry) override {
        State& s = state();
        Line& line = s.lines[s.next.load(std::memory_order_relaxed) % kLines];
        line.length.store(0, std::memory_order_relaxed); // a crash now skips the half-written line
        const std::string text = std::format("{} {}", toString(entry.level), entry.message);
        copyText(line.text, text);
        line.length.store(static_cast<u32>(std::min(text.size(), kLineLength - 1)), std::memory_order_release);
        s.next.fetch_add(1, std::memory_order_release);
    }
};

#if defined(_WIN32)
void makeFolder(const char* path) { (void)::CreateDirectoryA(path, nullptr); }
int openReport(const char* path) { return _open(path, _O_CREAT | _O_TRUNC | _O_WRONLY | _O_TEXT, _S_IREAD | _S_IWRITE); }
void put(int file, const char* text, usize n) { (void)_write(file, text, static_cast<unsigned>(n)); }
#else
void makeFolder(const char* path) { (void)::mkdir(path, 0700); }
int openReport(const char* path) { return ::open(path, O_CREAT | O_TRUNC | O_WRONLY, 0600); }
void put(int file, const char* text, usize n) {
    while (n > 0) {
        const ssize_t wrote = ::write(file, text, n);
        if (wrote <= 0) return;
        text += wrote;
        n -= static_cast<usize>(wrote);
    }
}
#endif
void put(int file, const char* text) { put(file, text, std::strlen(text)); }

void putHex(int file, u64 value) {
    char digits[19] = "0x0000000000000000";
    for (int i = 17; i >= 2; --i, value >>= 4) digits[i] = "0123456789abcdef"[value & 15];
    put(file, digits);
}

void putLog(int file) {
    State& s = state();
    put(file, "\nLast log lines, oldest first:\n");
    const u64 end = s.next.load(std::memory_order_acquire);
    for (u64 i = end > kLines ? end - kLines : 0; i < end; ++i) {
        const Line& line = s.lines[i % kLines];
        const u32 n = line.length.load(std::memory_order_acquire);
        if (n == 0) continue;
        put(file, "  ");
        put(file, line.text.data(), n);
        put(file, "\n");
    }
}

#if defined(_WIN32)

void writeReport(const char* what, EXCEPTION_POINTERS* info) {
    State& s = state();
    if (s.crashed.exchange(true)) return;
    makeFolder(s.parent.data());
    makeFolder(s.folder.data());
    const int file = openReport(s.file.data());
    if (file < 0) return;
    put(file, s.head.data());
    put(file, "Crash: ");
    put(file, what);
    if (info && info->ExceptionRecord) {
        put(file, ", code ");
        putHex(file, info->ExceptionRecord->ExceptionCode);
        put(file, " at ");
        putHex(file, reinterpret_cast<u64>(info->ExceptionRecord->ExceptionAddress));
    }
    put(file, "\n\nStack (module + offset; the .dmp file beside this one has the rest):\n");
    void* frames[64];
    const USHORT count = ::CaptureStackBackTrace(0, 64, frames, nullptr);
    for (USHORT i = 0; i < count; ++i) {
        HMODULE module = nullptr;
        char name[MAX_PATH] = "?";
        if (::GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                 static_cast<const char*>(frames[i]), &module))
            ::GetModuleFileNameA(module, name, MAX_PATH);
        const char* slash = std::strrchr(name, '\\');
        put(file, "  ");
        put(file, slash ? slash + 1 : name);
        put(file, " + ");
        putHex(file, reinterpret_cast<u64>(frames[i]) - reinterpret_cast<u64>(module));
        put(file, "\n");
    }
    putLog(file);
    _close(file);
    const HANDLE dump = ::CreateFileA(s.dump.data(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (dump != INVALID_HANDLE_VALUE) {
        MINIDUMP_EXCEPTION_INFORMATION e{::GetCurrentThreadId(), info, FALSE};
        ::MiniDumpWriteDump(::GetCurrentProcess(), ::GetCurrentProcessId(), dump, MiniDumpNormal, info ? &e : nullptr,
                            nullptr, nullptr);
        ::CloseHandle(dump);
    }
}

LONG WINAPI onException(EXCEPTION_POINTERS* info) {
    writeReport("unhandled exception", info);
    return EXCEPTION_CONTINUE_SEARCH;
}

void onAbort(int) { writeReport("abort (a failed check or an uncaught C++ exception)", nullptr); } // abort() ends the program

[[maybe_unused]] void installHandlers() {
    ::SetUnhandledExceptionFilter(onException);
#if defined(_DEBUG)
    // The debug runtime's abort() first shows a message box and waits for a click, so nothing would be written until then.
    ::_set_abort_behavior(0, _WRITE_ABORT_MSG);
#endif
    std::signal(SIGABRT, onAbort);
}

#else

constexpr int kSignals[] = {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT, SIGTRAP};
struct sigaction g_previous[std::size(kSignals)];

const char* signalName(int sig) {
    switch (sig) {
    case SIGSEGV: return "invalid memory access (SIGSEGV)";
    case SIGBUS: return "invalid memory access (SIGBUS)";
    case SIGILL: return "illegal instruction (SIGILL)";
    case SIGFPE: return "arithmetic error (SIGFPE)";
    case SIGABRT: return "abort (SIGABRT: a failed check or an uncaught C++ exception)";
    case SIGTRAP: return "trap (SIGTRAP: a failed check in a debug build)";
    default: return "signal";
    }
}

void onSignal(int sig, siginfo_t* info, void*) {
    State& s = state();
    if (!s.crashed.exchange(true)) {
        makeFolder(s.parent.data());
        makeFolder(s.folder.data());
        if (const int file = openReport(s.file.data()); file >= 0) {
            put(file, s.head.data());
            put(file, "Crash: ");
            put(file, signalName(sig));
            if (info && (sig == SIGSEGV || sig == SIGBUS)) {
                put(file, " at ");
                putHex(file, reinterpret_cast<u64>(info->si_addr));
            }
            put(file, "\n\nStack:\n");
            void* frames[64];
            const int count = ::backtrace(frames, 64);
            ::backtrace_symbols_fd(frames, count, file);
            putLog(file);
            ::close(file);
        }
    }
    // What would have happened without us: the earlier handler (or the system's), when the fault comes again.
    for (usize i = 0; i < std::size(kSignals); ++i)
        if (kSignals[i] == sig) ::sigaction(sig, &g_previous[i], nullptr);
    ::raise(sig);
}

[[maybe_unused]] void installHandlers() {
    void* warm[4]; // the first backtrace() may load a library: not something to do in the handler
    (void)::backtrace(warm, 4);
    static std::array<char, 64 * 1024> stack; // a stack overflow leaves no room on the thread's own
    stack_t alternate{};
    alternate.ss_sp = stack.data();
    alternate.ss_size = stack.size();
    ::sigaltstack(&alternate, nullptr);
    struct sigaction action {};
    action.sa_sigaction = onSignal;
    action.sa_flags = SA_SIGINFO | SA_ONSTACK;
    sigemptyset(&action.sa_mask);
    for (usize i = 0; i < std::size(kSignals); ++i) ::sigaction(kSignals[i], &action, &g_previous[i]);
}

#endif

std::vector<fs::path> reportsIn(const fs::path& folder) { // newest first
    std::vector<std::pair<fs::file_time_type, fs::path>> found;
    std::error_code ec;
    for (auto it = fs::directory_iterator(folder, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
        const std::string name = it->path().filename().string();
        std::error_code tec;
        if (name.starts_with("crash-") && it->path().extension() == ".txt")
            found.emplace_back(fs::last_write_time(it->path(), tec), it->path());
    }
    std::sort(found.rbegin(), found.rend());
    std::vector<fs::path> out;
    for (auto& [time, path] : found) out.push_back(std::move(path));
    return out;
}

} // namespace

void installCrashReports(const fs::path& where, std::string_view program) {
#if defined(AYANA_SANITIZED)
    (void)where, (void)program;
#else
    std::error_code ec;
    const fs::path folder = fs::absolute(where, ec);
    State& s = state();
    const std::time_t now = std::time(nullptr);
    std::tm local{};
#if defined(_WIN32)
    localtime_s(&local, &now);
    const unsigned long process = ::GetCurrentProcessId();
    constexpr std::string_view system = "Windows";
#else
    localtime_r(&now, &local);
    const long process = static_cast<long>(::getpid());
#if defined(__APPLE__)
    constexpr std::string_view system = "macOS";
#else
    constexpr std::string_view system = "Linux";
#endif
#endif
    char date[32];
    std::strftime(date, sizeof(date), "%Y%m%d-%H%M%S", &local);
    const fs::path base = folder / std::format("crash-{}-{}", date, process);
    copyText(s.folder, folder.string());
    copyText(s.parent, folder.parent_path().string());
    copyText(s.file, base.string() + ".txt");
    copyText(s.dump, base.string() + ".dmp");
    copyText(s.head, std::format("{} {} ({}), started {}\n", program, versionString(), system, date));
    [[maybe_unused]] static const bool installed = [] {
        auto recent = std::make_shared<RecentLines>();
        std::vector<LogEntry> earlier; // what was logged before this call
        Logger::get().ring().copySince(0, earlier);
        for (const LogEntry& entry : earlier) recent->write(entry);
        Logger::get().addSink(std::move(recent));
        installHandlers();
        return true;
    }();
#endif
}

fs::path newestCrashReport(const fs::path& folder, const fs::path& since) {
    constexpr usize kKeep = 20;
    const std::vector<fs::path> all = reportsIn(folder);
    std::error_code ec;
    for (usize i = kKeep; i < all.size(); ++i) {
        fs::remove(all[i], ec);
        fs::remove(fs::path(all[i]).replace_extension(".dmp"), ec);
    }
    if (all.empty()) return {};
    const auto mark = fs::last_write_time(since, ec);
    if (ec) return all.front();
    return fs::last_write_time(all.front(), ec) > mark ? all.front() : fs::path{};
}

bool crashOnPurpose(std::string_view how) {
    if (how == "segv") {
        volatile int* nowhere = nullptr;
        *nowhere = 1;
        return true;
    }
    if (how == "abort") std::abort();
    if (how == "assert") {
        AYANA_VERIFY(how.empty(), "crashing on purpose");
        return true;
    }
    if (how == "exception") {
        std::set_terminate([] { std::abort(); });
        std::terminate();
    }
    return false;
}

} // namespace ayana
