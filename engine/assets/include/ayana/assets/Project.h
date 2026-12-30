#pragma once

#include "ayana/core/Types.h"
#include "ayana/math/Math.h"

#include <array>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace ayana::assets {

// A physics material (Project Settings > Physics, M3-G step 15, D-187): colliders that name it take its values.
//   material.Ice = 0.02 0 1      (friction, bounciness, density)
struct PhysicsMaterialSetting {
    std::string name;
    float friction = 0.6f;
    float bounciness = 0.0f;
    float density = 1.0f;
    bool operator==(const PhysicsMaterialSetting&) const = default;
};

// An input action (Project Settings > Input, M3-G step 10, D-182), as project.ayana keeps it:
//   action.jump = button: space, pad_a
// The kind is "button", "axis" or "vector"; the bindings are checked where they're used (platform/InputActions.h).
struct InputActionSetting {
    std::string name;
    std::string kind = "button";
    std::vector<std::string> bindings;
    bool operator==(const InputActionSetting&) const = default;
};

// A sorting layer (Project Settings > Sorting Layers, D-214): what a sprite, tile layer, particle emitter, water surface
// or world canvas names to be drawn behind or in front of the others. Listed from the back to the front:
//   sorting_layer.Background = order
//   sorting_layer.Default = order
//   sorting_layer.Characters = y      (within an order, what's lower on the screen is drawn in front)
struct SortingLayer {
    std::string name;
    bool byY = false;
    bool operator==(const SortingLayer&) const = default;
};

// A game project on disk:
//   <root>/project.ayana   key = value settings (name, start scene, ...)
//   <root>/Assets/         everything the asset database manages
//   <root>/Packages/       packages, each with an Assets folder of its own
struct Project {
    std::string name;
    std::string startScene;               // asset path, may be empty
    std::string engineVersion;            // the engine version that last saved the project ("" = unknown)
    std::vector<std::string> targets;     // build targets ("macOS", "Windows", ...)
    // Collision layers (D-041): names (0 is "Default"; empty = unused) and, per layer, a bit mask
    // of the layers it collides with. Kept symmetric by setLayersCollide().
    std::array<std::string, 16> layerNames{"Default"};
    std::array<u16, 16> layerMasks = [] {
        std::array<u16, 16> m;
        m.fill(0xFFFF);
        return m;
    }();
    bool layersCollide(int a, int b) const { return (layerMasks[static_cast<usize>(a)] >> b) & 1u; }
    void setLayersCollide(int a, int b, bool collide);
    bool antiAlias = true;            // 3D scenes: smooth edges, with 4 samples a pixel (TODO 2.6)
    math::vec2 gravity{0.0f, -20.0f}; // 2D physics, world units per second squared (D-132)
    math::vec3 gravity3D{0.0f, -9.81f, 0.0f}; // 3D physics (TODO 2.8)
    std::vector<InputActionSetting> inputActions; // in the order they're listed
    std::vector<PhysicsMaterialSetting> physicsMaterials;
    std::vector<SortingLayer> sortingLayers{{"Default"}}; // back to front; always has Default
    std::string scripting; // the scripting language chosen at New project: "csharp", "cpp" or "lua" ("": not set; D-300)
    std::string language; // the default language's code (its Localization/<code>.strings), M3-G step 19
    // The game that Build Game makes, and the player's window (D-333).
    std::string gameVersion = "1.0";
    std::string icon; // a texture's asset path; empty: none
    u32 windowWidth = 1280, windowHeight = 720; // in points
    bool startFullscreen = false;
    std::string analyticsUrl; // where analytics.event goes, with the player's consent (D-383); empty: nowhere
    bool mods = false; // players can add to the finished game (assets/Mods.h, D-408)
    std::filesystem::path root;

    std::filesystem::path assetsDir() const { return root / "Assets"; }
    std::filesystem::path packagesDir() const { return root / "Packages"; } // what was added to it (assets/Package.h)
    std::filesystem::path cacheDir() const { return root / "Library" / "Cache"; } // import results (D-205)
    std::filesystem::path thumbnail() const { return root / "thumbnail.png"; } // optional, shown by the Hub
};

// Reads <dir>/project.ayana. Returns nullopt (and logs) if it is missing or invalid.
std::optional<Project> openProject(const std::filesystem::path& dir);
// Writes <project.root>/project.ayana. Returns false on failure.
bool saveProject(const Project& project);

// Copies a project folder (a template) to `to`, skipping hidden files, and sets
// its name and engine version. `to` must not exist or be empty. Empty on success.
std::string copyProjectFolder(const std::filesystem::path& from, const std::filesystem::path& to,
                              const std::string& name, const std::string& engineVersion);

// A template overlay (D-063): copies every file under `overlay` into the project at `to` (replacing what's there),
// then deletes the project paths listed in `overlay`/remove.txt (one per line, '#' comments) with their .meta
// sidecars. remove.txt itself isn't copied. Empty on success.
std::string applyProjectOverlay(const std::filesystem::path& overlay, const std::filesystem::path& to);

// "0.1.0" < "0.10.0": compares dotted numbers. -1, 0 or 1.
int compareVersions(std::string_view a, std::string_view b);

// Projects the user opened, most recent first (the Project Hub, D-038), kept in a text file:
//   <unix seconds> <tab> <project folder>
class RecentProjects {
public:
    struct Entry {
        std::filesystem::path path;
        i64 lastOpened = 0; // unix seconds
    };

    explicit RecentProjects(std::filesystem::path file) : m_file(std::move(file)) {}
    void load();
    bool save() const;

    // Records an opening (moves the project to the top). Saves.
    void touch(const std::filesystem::path& path, i64 now);
    void remove(const std::filesystem::path& path);
    const std::vector<Entry>& entries() const { return m_entries; } // most recent first

private:
    std::filesystem::path m_file;
    std::vector<Entry> m_entries;
};

} // namespace ayana::assets
