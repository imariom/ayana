#pragma once

// A packaged game (D-207): the player next to a game.pak plays it, with the game's own name and folders.

#include <ayana/core/Files.h>
#include <ayana/core/Log.h>
#include <ayana/core/Paths.h>

#include <filesystem>
#include <optional>

namespace ayana::runtime {

struct Packaged {
    std::filesystem::path pack;      // acts as the project folder once mounted
    std::filesystem::path libraries; // where the compiled C# and C++ code is
};

// nullopt: there's no pack next to this program. Mounts it; an unreadable one is logged and returned with an empty `pack`.
inline std::optional<Packaged> findPackaged() {
#if defined(__APPLE__)
    const std::filesystem::path contents = executableDir().parent_path(); // <Name>.app/Contents
    Packaged p{contents / "Resources" / "game.pak", contents / "Frameworks"};
#else
    Packaged p{executableDir() / "game.pak", executableDir()};
#endif
    std::error_code ec;
    if (!std::filesystem::is_regular_file(p.pack, ec)) return std::nullopt;
    std::string error;
    if (!mountPack(p.pack, error)) {
        log::error("{}", error);
        p.pack.clear();
    }
    return p;
}

} // namespace ayana::runtime
