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
    std::function<void(const std::string& step)> progress; // "Packing 24 assets", ...; called from the same thread
};

struct Result {
    bool ok = false;
    std::string error;
    std::filesystem::path game; // the .app, or the folder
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

} // namespace ayana::packaging
