#include "ayana/core/Paths.h"

#include <algorithm>
#include <cstdlib>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

namespace ayana {

namespace fs = std::filesystem;

namespace {

fs::path executablePath() {
    std::error_code ec;
#if defined(_WIN32)
    std::wstring buffer(32768, L'\0');
    const DWORD n = ::GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    buffer.resize(n);
    const fs::path path(buffer);
#elif defined(__APPLE__)
    uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size); // the size it needs
    std::string buffer(size, '\0');
    if (_NSGetExecutablePath(buffer.data(), &size) != 0) return {};
    const fs::path path(buffer.c_str());
#else
    const fs::path path = fs::read_symlink("/proc/self/exe", ec);
#endif
    const fs::path real = fs::canonical(path, ec);
    return ec ? path : real;
}

bool isFile(const fs::path& p) {
    std::error_code ec;
    return fs::is_regular_file(p, ec);
}

} // namespace

const fs::path& executableDir() {
    static const fs::path dir = [] {
        const fs::path exe = executablePath();
        std::error_code ec;
        return exe.empty() ? fs::current_path(ec) : exe.parent_path();
    }();
    return dir;
}

const fs::path& installedData() {
    static const fs::path dir = [] {
        const fs::path root = executableDir().parent_path();
        std::error_code ec;
        for (const fs::path& data : {root / "share" / "ayana", root / "Resources" / "ayana"}) // the second in Ayana.app
            if (fs::is_directory(data, ec)) return data;
        return fs::path{};
    }();
    return dir;
}

fs::path resourceRoot(const fs::path& sourceDir) { return installedData().empty() ? sourceDir : installedData(); }

std::string findTool(const std::string& configured, std::string_view name) {
    if (!configured.empty() && isFile(configured)) return configured;
    std::vector<fs::path> folders;
#if defined(_WIN32)
    constexpr char kSeparator = ';';
    const std::string file = std::string(name) + ".exe";
#else
    constexpr char kSeparator = ':';
    const std::string file(name);
#endif
    if (const char* path = std::getenv("PATH")) {
        const std::string_view all = path;
        for (std::size_t at = 0; at <= all.size();) {
            const std::size_t end = std::min(all.find(kSeparator, at), all.size());
            if (end > at) folders.emplace_back(all.substr(at, end - at));
            at = end + 1;
        }
    }
    // An app started from the desktop gets a short PATH without these.
    if (name == "dotnet") {
        if (const char* root = std::getenv("DOTNET_ROOT")) folders.insert(folders.begin(), root);
#if defined(_WIN32)
        if (const char* files = std::getenv("ProgramFiles")) folders.push_back(fs::path(files) / "dotnet");
#else
        if (const char* home = std::getenv("HOME")) folders.push_back(fs::path(home) / ".dotnet");
        folders.insert(folders.end(), {"/usr/local/share/dotnet", "/usr/share/dotnet", "/usr/lib/dotnet"});
#endif
    }
#if !defined(_WIN32)
    folders.insert(folders.end(), {"/opt/homebrew/bin", "/usr/local/bin", "/usr/bin"});
#endif
    for (const fs::path& folder : folders)
        if (isFile(folder / file)) return (folder / file).string();
    return std::string(name);
}

} // namespace ayana
