#pragma once

#include <ayana/assets/Package.h>
#include <ayana/math/Math.h>
#include <ayana/scene/Scene.h>

#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

struct lua_State;

namespace ayana::scripting {
class ScriptSystem;
}

namespace ayana::editor {

struct EditorContext;
struct ViewInfo;

// What packages, and the project itself, add to the editor (TODO 7.2 d, D-407): panels, menu items, Inspector sections,
// importers and Scene view tools, in Lua.
//
//   <project>/Packages/<id>/Editor/*.lua   a package's
//   <project>/Editor/*.lua                 the project's own
//
// They're outside Assets, so a game never has them. Each package has a Lua of its own, in the same sandbox as a game's scripts:
// no files but the project's assets, no programs, no network. What it changes in the scene or in the project's files is undoable.
// A function that raises an error is paused until its files change. docs/EXTENSIONS.md has the library.
class Extensions {
public:
    explicit Extensions(EditorContext& ctx);
    ~Extensions();
    Extensions(const Extensions&) = delete;
    Extensions& operator=(const Extensions&) = delete;

    // Reads what's new or changed, twice a second. Waits while a game runs. `root` empty: no project.
    void update(double now, const std::filesystem::path& root, const std::vector<assets::Package>& packages);
    // The scene is another one: they start again, since they may hold objects of the old one.
    void sceneChanged();
    // Another number each time what they add may be different.
    u64 version() const { return m_version; }

    struct Function { // a Lua function, by its reference
        int ref = 0;
        std::string error; // it raised this, and isn't called again
    };
    struct PanelInfo {
        std::string id, title;
        const char* icon = nullptr;
        Function draw;
    };
    struct MenuEntry {
        std::string path, keys; // "Tools/Fence/Close It", "Mod+Alt+F"
        Function run, enabled;
    };
    struct Section { // in the Inspector, for objects with a component or a script
        std::string title, component, script;
        const char* icon = nullptr;
        Function draw;
        bool open = true;
    };
    struct Importer {
        std::vector<std::string> files; // "csv": extensions, in lower case
        Function run;
    };
    struct Tool {
        std::string id, name, help;
        const char* icon = nullptr;
        Function press, drag, release, draw;
    };
    struct Extension {
        Extension();
        ~Extension();
        std::string id;   // its package's; "": the project's own
        std::string name;
        std::filesystem::path folder;
        std::string seen; // its files, as they were when it was read
        std::string problem;
        std::vector<PanelInfo> panels;
        std::vector<MenuEntry> menus;
        std::vector<Section> sections;
        std::vector<Importer> importers;
        std::vector<Tool> tools;

        EditorContext* ctx = nullptr;
        bool loading = false; // editor.panel and its like work only while its files run
        bool drawing = false; // the ui table works only inside a draw function
        bool acted = false;   // what's running may have changed the scene
        std::map<std::string, int, std::less<>> labels; // the controls drawn so far in this call: two may have the same label
        int rowLeft = 0;
        float rowWidth = 0.0f;
        const ViewInfo* view = nullptr; // a tool's drawing
        std::unique_ptr<scripting::ScriptSystem> vm; // the last member: it goes first
    };
    const std::vector<std::unique_ptr<Extension>>& all() const { return m_all; }
    // The first error of a package's ("": the project's own), or "".
    std::string problem(std::string_view package) const;

    // "a panel, 2 menu items": what a package adds, or "".
    std::string adds(std::string_view package) const;

    void drawPanel(const std::string& id);
    void runMenu(Extension& x, usize index);
    bool menuEnabled(Extension& x, usize index);
    void drawSections(scene::EntityId id); // after an object's components
    bool imports(const std::filesystem::path& file) const;
    // Files made from one from outside, in `folder`: part of the undo step that's open. False when it couldn't.
    bool import(const std::filesystem::path& file, const std::filesystem::path& folder, std::vector<std::filesystem::path>& made);

    struct Hit { // where the mouse is in the scene
        math::vec3 point{}, normal{0.0f, 1.0f, 0.0f};
        scene::EntityId object = scene::kNoEntity;
    };
    std::vector<const Tool*> tools() const;
    enum class Mouse { Over, Press, Drag, Release };
    void useTool(const std::string& id, const ViewInfo& view, const std::optional<Hit>& hit, Mouse mouse);

private:
    void load(Extension& x);
    static std::string filesOf(const std::filesystem::path& folder, std::vector<std::filesystem::path>& files);
    bool call(Extension& x, Function& f, const std::function<int(lua_State*)>& arguments, const char* step, bool acts,
              const std::function<void(lua_State*)>& result = {});

    EditorContext& m_ctx;
    std::vector<std::unique_ptr<Extension>> m_all;
    std::filesystem::path m_root;
    double m_looked = -1.0;
    u64 m_version = 1;
};

} // namespace ayana::editor
