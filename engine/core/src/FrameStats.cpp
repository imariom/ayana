#include "ayana/core/FrameStats.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <fstream>

#if defined(__APPLE__)
#include <mach/mach.h>
#include <malloc/malloc.h>
#elif defined(__linux__)
#include <malloc.h>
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

void releaseFreedMemory() {
#if defined(__APPLE__)
    malloc_zone_pressure_relief(nullptr, 0);
#elif defined(__linux__) && defined(__GLIBC__)
    malloc_trim(0);
#endif
}

void FrameStats::frame() {
    const auto now = std::chrono::steady_clock::now();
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
                       "\"endMemoryMB\": {:.1f}}}\n",
                       app, escaped, s.frames, s.meanMs, s.p50Ms, s.p99Ms, s.worstMs, s.fps,
                       static_cast<f64>(s.peakMemory) / kMB, static_cast<f64>(s.endMemory) / kMB);
}

bool FrameStats::write(const std::string& path, std::string_view app, std::string_view scene) const {
    std::ofstream out(path, std::ios::binary);
    out << json(app, scene);
    return static_cast<bool>(out);
}

} // namespace ayana
