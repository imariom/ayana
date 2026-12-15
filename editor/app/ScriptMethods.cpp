// The methods UI events can call (polish 3.17). See ScriptMethods.h.

#include "ScriptMethods.h"

#include "EditorContext.h"

#include <ayana/assets/AssetDatabase.h>
#include <ayana/assets/Project.h>
#include <ayana/scene/Components.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <regex>
#include <sstream>
#include <unordered_map>

namespace ayana::editor {

namespace fs = std::filesystem;

namespace {

// A file's text, read again only when it changes.
const std::string& fileText(const fs::path& file) {
    struct Entry {
        fs::file_time_type time;
        std::string text;
    };
    static std::unordered_map<std::string, Entry> cache;
    std::error_code ec;
    const fs::file_time_type t = fs::last_write_time(file, ec);
    Entry& e = cache[file.string()];
    if (!ec && (e.time != t || e.text.empty())) {
        std::ifstream in(file, std::ios::binary);
        std::ostringstream ss;
        ss << in.rdbuf();
        e.text = ss.str();
        e.time = t;
    }
    return e.text;
}

bool lifecycle(const std::string& name) {
    static const char* kNames[] = {"on_start",  "on_update",        "on_fixed_update",   "on_late_update",   "on_enable",
                                   "on_disable", "on_destroy",      "on_trigger_enter",  "on_trigger_exit",  "on_collision_enter",
                                   "on_collision_exit", "on_scene_loaded", "on_animation_event"};
    return std::find(std::begin(kNames), std::end(kNames), name) != std::end(kNames);
}

void addUnique(std::vector<ScriptMethod>& out, const std::string& script, const std::string& method) {
    for (const ScriptMethod& m : out)
        if (m.script == script && m.method == method) return;
    out.push_back({script, method});
}

} // namespace

std::vector<ScriptMethod> scriptMethods(const EditorContext& ctx, scene::EntityId e) {
    std::vector<ScriptMethod> out;
    const scene::Scene& s = *ctx.scene;
    const scene::Scripts* list = s.exists(e) ? s.get<scene::Scripts>(e) : nullptr;
    if (!list || !ctx.assets || !ctx.assets->isOpen()) return out;
    static const std::regex lua(R"(function\s+([A-Za-z_]\w*)\s*\(\s*self\b)");
    static const std::regex csharp(R"(public\s+void\s+([A-Za-z_]\w*)\s*\(\s*(?:Entity\s+\w+\s*)?\))");
    for (const scene::ScriptEntry& entry : list->entries) {
        if (entry.language == scene::ScriptLanguage::Lua) {
            const std::string& text = fileText(ctx.assets->absolutePath(entry.path));
            const std::string stem = fs::path(entry.path).stem().string();
            for (auto it = std::sregex_iterator(text.begin(), text.end(), lua); it != std::sregex_iterator(); ++it)
                if (!lifecycle((*it)[1].str())) addUnique(out, stem, (*it)[1].str());
        } else if (entry.language == scene::ScriptLanguage::CSharp) {
            // A .cs file's class has the file's name (D-057).
            for (const assets::AssetInfo* a : ctx.assets->all()) {
                if (a->extension != "cs" || a->name != entry.className) continue;
                const std::string& text = fileText(ctx.assets->absolutePath(a->path));
                for (auto it = std::sregex_iterator(text.begin(), text.end(), csharp); it != std::sregex_iterator(); ++it)
                    addUnique(out, entry.className, (*it)[1].str());
            }
        } else {
            // C++: AYANA_METHOD(Class, name) in the project's Source/ (and any .cpp / .h among the assets).
            const std::regex cpp("AYANA_METHOD\\(\\s*" + entry.className + "\\s*,\\s*([A-Za-z_]\\w*)\\s*\\)");
            std::vector<fs::path> files;
            std::error_code ec;
            const fs::path source = ctx.assets->root().parent_path() / "Source";
            if (fs::is_directory(source, ec))
                for (auto it = fs::recursive_directory_iterator(source, ec); it != fs::recursive_directory_iterator(); it.increment(ec)) {
                    const std::string ext = it->path().extension().string();
                    if (ext == ".cpp" || ext == ".h" || ext == ".hpp" || ext == ".cc") files.push_back(it->path());
                }
            for (const assets::AssetInfo* a : ctx.assets->all())
                if (a->extension == "cpp" || a->extension == "h") files.push_back(ctx.assets->absolutePath(a->path));
            for (const fs::path& f : files) {
                const std::string& text = fileText(f);
                for (auto it = std::sregex_iterator(text.begin(), text.end(), cpp); it != std::sregex_iterator(); ++it)
                    addUnique(out, entry.className, (*it)[1].str());
            }
        }
    }
    return out;
}

} // namespace ayana::editor
