#include "ayana/core/FrameStats.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <fstream>
#include <iterator>
#include <sstream>

#if defined(__APPLE__)
#include <mach/mach.h>
#include <malloc/malloc.h>
#include <sys/sysctl.h>
#include <sys/time.h>
#include <unistd.h>
#elif defined(__linux__)
#include <malloc.h>
#include <time.h>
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

namespace ayana {

u64 processMemoryBytes() {
#if defined(__APPLE__)
    mach_task_basic_info info{};
    mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;
    if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO, reinterpret_cast<task_info_t>(&info), &count) ==
        KERN_SUCCESS)
        return info.resident_size;
    return 0;
#elif defined(__linux__)
    std::ifstream f("/proc/self/statm");
    u64 pages = 0, resident = 0;
    f >> pages >> resident;
    return resident * static_cast<u64>(sysconf(_SC_PAGESIZE));
#elif defined(_WIN32)
    // The working set is the resident size, as above. K32GetProcessMemoryInfo is in kernel32 (no psapi.lib).
    PROCESS_MEMORY_COUNTERS counters{};
    counters.cb = sizeof(counters);
    if (K32GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters)))
        return static_cast<u64>(counters.WorkingSetSize);
    return 0;
#else
    return 0;
#endif
}

f64 processAgeMs() {
#if defined(__APPLE__)
    int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PID, getpid()};
    kinfo_proc info{};
    size_t size = sizeof(info);
    timeval now{};
    if (sysctl(mib, 4, &info, &size, nullptr, 0) != 0 || gettimeofday(&now, nullptr) != 0) return -1.0;
    const timeval& start = info.kp_proc.p_starttime;
    return static_cast<f64>(now.tv_sec - start.tv_sec) * 1000.0 + static_cast<f64>(now.tv_usec - start.tv_usec) / 1000.0;
#elif defined(__linux__)
    // Field 22 of /proc/self/stat is when the process started, in ticks since boot; the command (field 2) may hold
    // spaces, so the fields are counted from its closing parenthesis.
    std::ifstream f("/proc/self/stat");
    std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    const auto close = text.rfind(')');
    timespec boot{};
    if (close == std::string::npos || clock_gettime(CLOCK_BOOTTIME, &boot) != 0) return -1.0;
    std::istringstream rest(text.substr(close + 2)); // field 3 on
    std::string field;
    for (int i = 3; i < 22 && rest >> field; ++i) {}
    unsigned long long ticks = 0;
    if (!(rest >> ticks)) return -1.0;
    const f64 bootMs = static_cast<f64>(boot.tv_sec) * 1000.0 + static_cast<f64>(boot.tv_nsec) / 1e6;
    return bootMs - static_cast<f64>(ticks) * 1000.0 / static_cast<f64>(sysconf(_SC_CLK_TCK));
#elif defined(_WIN32)
    FILETIME created{}, exited{}, kernel{}, user{}, now{};
    if (!GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user)) return -1.0;
    GetSystemTimePreciseAsFileTime(&now);
    const auto ticks = [](const FILETIME& t) { return (static_cast<u64>(t.dwHighDateTime) << 32) | t.dwLowDateTime; };
    return static_cast<f64>(ticks(now) - ticks(created)) / 10000.0; // 100 ns units
#else
    return -1.0;
#endif
}

void releaseFreedMemory() {
#if defined(__APPLE__)
    malloc_zone_pressure_relief(nullptr, 0);
#elif defined(__linux__) && defined(__GLIBC__)
    malloc_trim(0);
#endif
}

void FrameStats::frame() {
    const auto now = std::chrono::steady_clock::now();
    if (m_seen == 1) m_startupMs = processAgeMs(); // the first frame has been shown
    if (m_seen++ > m_warmup) { // the first counted frame needs the time of the one before it
        m_ms.push_back(std::chrono::duration<f32, std::milli>(now - m_last).count());
        m_endMemory = processMemoryBytes();
        m_peakMemory = std::max(m_peakMemory, m_endMemory);
    }
    m_last = now;
}

FrameStats::Summary FrameStats::summary() const {
    Summary s;
    s.frames = m_ms.size();
    s.peakMemory = m_peakMemory;
    s.endMemory = m_endMemory;
    s.startupMs = m_startupMs;
    if (m_ms.empty()) return s;
    std::vector<f32> sorted = m_ms;
    std::ranges::sort(sorted);
    const auto at = [&](f64 q) { // nearest rank
        const usize i = static_cast<usize>(std::ceil(q * static_cast<f64>(sorted.size()))) - 1;
        return static_cast<f64>(sorted[std::min(i, sorted.size() - 1)]);
    };
    f64 sum = 0.0;
    for (const f32 v : sorted) sum += v;
    s.meanMs = sum / static_cast<f64>(sorted.size());
    s.p50Ms = at(0.50);
    s.p99Ms = at(0.99);
    s.worstMs = sorted.back();
    s.fps = s.meanMs > 0.0 ? 1000.0 / s.meanMs : 0.0;
    return s;
}

std::string FrameStats::json(std::string_view app, std::string_view scene) const {
    const Summary s = summary();
    std::string escaped;
    for (const char c : scene) {
        if (c == '"' || c == '\\') escaped += '\\';
        escaped += c;
    }
    constexpr f64 kMB = 1024.0 * 1024.0;
    return std::format("{{\"app\": \"{}\", \"scene\": \"{}\", \"frames\": {}, \"meanMs\": {:.3f}, \"p50Ms\": {:.3f}, "
                       "\"p99Ms\": {:.3f}, \"worstMs\": {:.3f}, \"fps\": {:.1f}, \"peakMemoryMB\": {:.1f}, "
                       "\"endMemoryMB\": {:.1f}, \"startupMs\": {:.1f}{}}}\n",
                       app, escaped, s.frames, s.meanMs, s.p50Ms, s.p99Ms, s.worstMs, s.fps,
                       static_cast<f64>(s.peakMemory) / kMB, static_cast<f64>(s.endMemory) / kMB, s.startupMs, size3D > 0.0 ? std::format(", \"size3D\": {:.2f}", size3D) : "");
}

bool FrameStats::write(const std::string& path, std::string_view app, std::string_view scene) const {
    std::ofstream out(path, std::ios::binary);
    out << json(app, scene);
    return static_cast<bool>(out);
}

} // namespace ayana
