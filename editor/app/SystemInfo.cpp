#include "SystemInfo.h"

#include <SDL3/SDL.h>

#include <fstream>

#if defined(__APPLE__)
#include <mach/mach.h>
#elif defined(__linux__)
#include <unistd.h>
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

std::string userSettingsDir() {
    char* path = SDL_GetPrefPath("Ayana", "Editor");
    std::string s = path ? path : "";
    SDL_free(path);
    return s;
}

} // namespace ayana::editor
