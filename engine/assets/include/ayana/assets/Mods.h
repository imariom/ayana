#pragma once

#include "ayana/assets/Package.h"

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

// What players add to a finished game that allows it (Project::mods, TODO 7.2 e, D-408). A mod is a folder like a package's:
//
//   <the player's folder for the game>/Mods/<id>/package.ayana
//   .../Assets/     its files: "Mods/<id>/Textures/a.png" to scripts. Scripts/main.lua runs when the game starts
//   .../Replace/    files used instead of the game's, by their path in its Assets: Textures/player.png
//
// Only what the game itself reads safely counts: Lua in its sandbox, scenes, pictures, sounds, models (.glb), data. C#, C++, shaders
// and links to other files don't.

namespace ayana::assets {

struct Mod {
    Package package;
    bool enabled = true;
    std::string problem; // why it isn't used, or ""
    bool used = false;   // in this run of the game
};

class Mods {
public:
    // The mods in a folder, which is made when there isn't one: that's where players put them.
    void open(const std::filesystem::path& folder, std::string_view engineVersion);
    const std::filesystem::path& folder() const { return m_folder; }
    const std::vector<Mod>& all() const { return m_all; } // by id
    std::vector<Package> used() const;
    // Kept in the folder, for the next time the game starts. False when there's no such mod.
    bool setEnabled(std::string_view id, bool on);
    // A number for the ones used and their versions, the same on every computer: players with others can't join each other's games.
    // "": none.
    std::string fingerprint() const;

private:
    std::filesystem::path m_folder;
    std::vector<Mod> m_all;
};

// Whether a mod's file is one that a game reads from it.
bool allowedInMod(const std::filesystem::path& file);

} // namespace ayana::assets
