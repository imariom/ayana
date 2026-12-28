#pragma once

// Packages a project as a game for the system this runs on (D-207):
//   macOS            <output>/<Name>.app
//   Windows, Linux   <output>/<Name>/ with the program, game.pak and the code libraries
// It holds the player, the assets in one pack file, and C# and C++ code compiled for this system. Nothing else is
// needed to play it.

#include "ayana/core/Types.h"

#include <filesystem>
#include <functional>
#include <string>

namespace ayana::packaging {

struct Options {
    std::filesystem::path project;
    std::filesystem::path output; // made if it's missing. Empty: <project>/Builds/<system>
    std::filesystem::path player; // empty: ayana-player next to this program
    std::string version;          // the game's; empty: the project's
    std::function<void(const std::string& step)> progress; // "Packing 24 assets", ...; called from the same thread
};

struct Result {
    bool ok = false;
    std::string error;
    std::filesystem::path game; // the .app, or the folder
    std::string name, version;
    u64 bytes = 0;              // its size on disk
    usize assets = 0;
    double seconds = 0.0;
};

// "macOS", "Windows" or "Linux".
const char* hostSystem();

// Builds the code that's out of date and writes the package. An earlier package of the same name is replaced, once
// the new one is complete; anything else in its place is an error. Takes seconds, or minutes when C# or C++ code has to
// be compiled.
Result packageGame(const Options& options);

// What to open to play it: the .app itself on macOS, or else the program in its folder.
std::filesystem::path programOf(const std::filesystem::path& game);

// The program's file name in a game called `game`, for a file name.
std::string programName(const std::string& game);

// Writes `folder` (a packaged game) and what's in it to a .zip, with the programs still marked as programs for macOS and Linux.
bool writeZip(const std::filesystem::path& folder, const std::filesystem::path& zip, std::string& error);

// Plays a packaged game's start scene for `seconds` of its own time, with no window or sound: true when nothing was logged as an error.
// `said`: what it wrote.
bool checkGame(const std::filesystem::path& game, double seconds, std::string& said);

// Writes the GitHub Actions workflow that builds the project for macOS, Windows and Linux (D-384), a file to read and change:
// <repository>/.github/workflows/build-game.yml. Never replaces one. Empty with `error` when it can't.
std::filesystem::path setUpGithub(const std::filesystem::path& project, std::string& error);

} // namespace ayana::packaging
