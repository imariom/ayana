#pragma once

// The Project Hub (D-038; redesigned in D-300, docs/design/mockups/hub): recent projects, templates, New Project.
// A fixed 920 x 600 window.
// Drawn by EditorApp (ProjectHub.cpp) in place of the editor UI.

#include <ayana/assets/Project.h>
#include <ayana/rhi/Device.h>

#include <filesystem>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace ayana::editor {

struct HubTemplate {
    std::string name;
    std::vector<std::string> tags;     // chips on the card ("2D", "Lua")
    std::filesystem::path source;      // a project folder to copy (empty for the Empty Project)
    std::string startScene;            // overrides the source's start scene
    std::filesystem::path thumbnail;   // card image (none: the dashed box)
    std::filesystem::path overlay;     // applied over the copy (assets::applyProjectOverlay; D-063)
};

struct HubState {
    enum class Page : u8 { Projects, Templates };
    Page page = Page::Projects;
    char search[128] = {};
    bool sortByName = false;

    // Recent projects with their settings read once (refreshed when the list changes).
    struct Row {
        std::filesystem::path path;
        i64 lastOpened = 0;
        std::optional<assets::Project> project; // nullopt: missing or not a project any more
    };
    std::vector<Row> rows;
    bool rowsDirty = true;
    std::filesystem::path selected;  // the chosen row (Enter opens it, Cmd+R runs it, Cmd+D duplicates it)
    std::filesystem::path renaming;  // the row whose name is being edited
    char renameBuffer[128] = {};
    bool renameFocus = false;
    int templateSelected = 0;        // the chosen card on the Templates page
    std::string notice;              // a line in the status bar after an action ("Couldn't duplicate ...")
    // Motion (D-304): the page shown (0 Projects, 1 Templates, 2 New project, 3 Open project), when it came, from
    // which side (1: from the right, -1: from the left), and how far it still has to slide; when the Hub opened.
    int screen = -1;
    double screenStart = -1e9;
    int screenDir = 0;
    float shift = 0.0f;
    double shownAt = -1e9;

    // The New project page (D-300).
    bool newOpen = false;
    int newLanguage = 0; // 0 C#, 1 C++, 2 Lua: saved as the project's scripting language
    bool newFocus = false;
    int newTemplate = -1; // -1: Empty Project (New Project); a card picks its own
    bool newEmpty3D = false;
    char newName[128] = {};
    char newLocation[512] = {};
    bool newGit = false;     // start a Git repository in it (D-308)
    char newRemote[512] = {}; // and, when given, its remote ("origin")
    std::string newError;
    // The Open project page: a folder to open, and the projects found in the usual folders.
    bool openOpen = false;
    char openPath[512] = {};
    struct Found {
        std::string name;
        std::filesystem::path path;
    };
    std::vector<Found> openFound;
    bool openScanned = false;

    // Thumbnails (PNG files) uploaded once, reloaded when the file changes.
    struct Thumb {
        i64 modified = 0;
        rhi::TextureHandle texture;
        u32 width = 0, height = 0;
    };
    std::unordered_map<std::string, Thumb> thumbs;
};

} // namespace ayana::editor
