#include "SystemInfo.h"

#include <SDL3/SDL.h>

#include <chrono>
#include <cstdio>
#include <fstream>

#if defined(__APPLE__)
#include <mach/mach.h>
#elif defined(__linux__)
#include <unistd.h>
#elif defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>
#endif

namespace ayana::editor {

std::uint64_t processMemoryBytes() {
#if defined(__APPLE__)
    mach_task_basic_info info{};
    mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;
    if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO, reinterpret_cast<task_info_t>(&info), &count) ==
        KERN_SUCCESS)
        return info.resident_size;
    return 0;
#elif defined(__linux__)
    std::ifstream f("/proc/self/statm");
    std::uint64_t pages = 0, resident = 0;
    f >> pages >> resident;
    return resident * static_cast<std::uint64_t>(sysconf(_SC_PAGESIZE));
#elif defined(_WIN32)
    // The working set is the resident size, as above. K32GetProcessMemoryInfo is in kernel32 (no psapi.lib).
    PROCESS_MEMORY_COUNTERS counters{};
    counters.cb = sizeof(counters);
    if (K32GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters)))
        return static_cast<std::uint64_t>(counters.WorkingSetSize);
    return 0;
#else
    return 0;
#endif
}

std::string gitBranch() {
    std::ifstream head(".git/HEAD");
    std::string line;
    if (!std::getline(head, line)) return {};
    const std::string prefix = "ref: refs/heads/";
    if (line.rfind(prefix, 0) == 0) return line.substr(prefix.size());
    return line.substr(0, 7); // detached HEAD: short hash
}

namespace {
// Runs a shell command and returns its stdout (empty on failure).
std::string run(const char* cmd) {
#if defined(_WIN32)
    FILE* p = _popen(cmd, "r");
#else
    FILE* p = popen(cmd, "r");
#endif
    if (!p) return {};
    std::string out;
    char buf[512];
    while (std::fgets(buf, sizeof(buf), p)) out += buf;
#if defined(_WIN32)
    _pclose(p);
#else
    pclose(p);
#endif
    return out;
}
} // namespace

GitStatus::GitStatus() {
    m_info.branch = gitBranch(); // cheap first value from .git/HEAD
    m_thread = std::jthread([this](std::stop_token stop) {
        std::mutex waitMutex;
        while (!stop.stop_requested()) {
            poll();
            std::unique_lock lock(waitMutex);
            m_cv.wait_for(lock, stop, std::chrono::seconds(5), [] { return false; });
        }
    });
}

GitStatus::~GitStatus() {
    m_thread.request_stop();
    m_cv.notify_all();
}

GitStatus::Info GitStatus::info() const {
    std::scoped_lock lock(m_mutex);
    return m_info;
}

void GitStatus::poll() {
    // "## branch...upstream" header followed by one line per changed/untracked file.
#if defined(_WIN32)
    const std::string out = run("git status --porcelain=v1 -b 2>nul"); // cmd.exe has no /dev/null
#else
    const std::string out = run("git status --porcelain=v1 -b 2>/dev/null");
#endif
    Info info;
    if (out.rfind("## ", 0) == 0) {
        const std::size_t eol = out.find('\n');
        std::string head = out.substr(3, eol - 3);
        if (const std::size_t dots = head.find("..."); dots != std::string::npos) head.resize(dots);
        if (head.rfind("No commits yet on ", 0) == 0) head = head.substr(18);
        info.branch = head;
        int lines = 0;
        for (std::size_t i = eol; i != std::string::npos && i + 1 < out.size(); i = out.find('\n', i + 1)) ++lines;
        info.changes = lines;
    } else {
        info.branch = gitBranch();
    }
    std::scoped_lock lock(m_mutex);
    m_info = info;
}

std::string userSettingsDir() {
    char* path = SDL_GetPrefPath("Ayana", "Editor");
    std::string s = path ? path : "";
    SDL_free(path);
    return s;
}

} // namespace ayana::editor
