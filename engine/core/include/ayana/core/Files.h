#pragma once

// Reading files that may be inside a packaged game's pack file (D-207).
//
// A mounted pack acts as a folder at its own path: with /Game/game.pak mounted, "/Game/game.pak/Assets/a.png" is read
// from it. Code that loads a game's files reads them with readFile() and needs to know nothing else.

#include "ayana/core/Types.h"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace ayana {

// The whole file, from a mounted pack or the disk. nullopt if it can't be read. Safe to call from any thread.
std::optional<std::vector<u8>> readFile(const std::filesystem::path& path);
// A part of it; nullopt too if the file ends before that.
std::optional<std::vector<u8>> readFile(const std::filesystem::path& path, u64 from, u64 size);
std::optional<std::string> readTextFile(const std::filesystem::path& path);

// Its size in bytes. nullopt if there's no such file.
std::optional<u64> fileSize(const std::filesystem::path& path);

struct PackedFile {
    std::string path; // relative to the pack, '/' separators: "Assets/Scenes/Main.scene"
    u64 size = 0;
};

// Makes a pack's files readable for the rest of the run. False, with `error` set, if it isn't a readable pack.
bool mountPack(const std::filesystem::path& pack, std::string& error);
// The files of the mounted pack that `folder` is in (or is), by path. nullopt: `folder` isn't in a pack.
std::optional<std::vector<PackedFile>> packedFiles(const std::filesystem::path& folder);
bool inPack(const std::filesystem::path& path);

struct PackSource {
    std::string path; // in the pack
    std::filesystem::path file;
};
// Writes a pack. Files are stored as they are: pictures and sounds are compressed already.
bool writePack(const std::filesystem::path& pack, std::vector<PackSource> files, std::string& error);

} // namespace ayana
