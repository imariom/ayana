// Watching a Flow graph while the game plays (TODO 8.7, D-429). In place of its script runs a copy that also says which nodes it comes to and what
// their values are. The script on disk isn't touched. Lua's copy is given to the game as it loads. C# and C++ have to be built, so theirs are put into a
// copy of the project's code under Library/Watch, which is built like a project of its own: nothing of it can get into a game that's built.

#include "EditorApp.h"

#include "../panels/FlowPanel.h"
#include "flow/FlowScript.h"

#include <ayana/core/Files.h>
#include <ayana/core/Log.h>
#include <ayana/scripting/NativeModule.h>

#include <algorithm>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <set>
#include <utility>
#include <vector>

namespace ayana::editor {
namespace fs = std::filesystem;

namespace {

bool put(const fs::path& file, const std::string& text) {
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out << text;
    return static_cast<bool>(out.flush());
}

// The files under `from` that `wanted` says, as `to` has them afterwards: written only when they're different, and gone when they're gone. True if
// anything changed.
bool mirror(const fs::path& from, const fs::path& to, const std::map<fs::path, std::string>& instead, bool (*wanted)(const fs::path&)) {
    std::error_code ec;
    std::set<fs::path> there;
    bool changed = false;
    for (fs::recursive_directory_iterator it(from, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code fileError;
        if (!it->is_regular_file(fileError) || !wanted(it->path())) continue;
        const fs::path file = to / it->path().lexically_relative(from);
        there.insert(file);
        const auto other = instead.find(it->path());
        const std::optional<std::string> text = other != instead.end() ? std::optional(other->second) : readTextFile(it->path());
        if (!text || readTextFile(file) == text) continue;
        put(file, *text);
        changed = true;
    }
    std::vector<fs::path> gone;
    ec.clear();
    for (fs::recursive_directory_iterator it(to, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code fileError;
        if (it->is_regular_file(fileError) && !there.contains(it->path())) gone.push_back(it->path());
    }
    for (const fs::path& file : gone) changed |= fs::remove(file, ec);
    return changed;
}

} // namespace

// Null when there's nothing to watch: it writes another language, has a problem, or its script is someone's own work.
std::optional<EditorApp::WatchedScript> EditorApp::watchedScript(const std::string& graph, flow::Language language) {
    const fs::path file = m_assets.absolutePath(graph);
    const auto text = readTextFile(file);
    if (!text) return std::nullopt;
    const flow::ReadGraph read = flow::readGraph(*text);
    if (!read.problems.empty() || read.graph.language != language) return std::nullopt;
    const EditorContext::FlowWritten there = m_ctx.flow.look(graph, read.graph);
    std::error_code ec;
    if (there.state != EditorContext::FlowWritten::State::Written || !fs::exists(there.script, ec)) return std::nullopt;
    flow::Script script = flow::writeWatched(read.graph, flowCatalog(), file.stem().string(), graph);
    if (!script.problems.empty()) return std::nullopt;
    return WatchedScript{there.script, std::move(script.text)};
}

fs::path EditorApp::codeRoot(flow::Language language) {
    std::map<fs::path, std::string> instead;
    for (const std::string& graph : m_flowWatch.watched)
        if (auto w = watchedScript(graph, language)) instead[w->file] = std::move(w->text);
    const fs::path root = m_project->root, watch = root / "Library" / "Watch";
    if (instead.empty()) return root;
    std::error_code ec;
    if (language == flow::Language::Cpp) {
        mirror(root / "Source", watch / "Source", instead, [](const fs::path&) { return true; });
        return watch;
    }
    const auto cs = [](const fs::path& p) { return p.extension() == ".cs"; };
    bool changed = mirror(root / "Assets", watch / "Assets", instead, cs);
    std::set<fs::path> packages;
    for (fs::directory_iterator it(root / "Packages", ec), end; !ec && it != end; it.increment(ec)) packages.insert(it->path().filename());
    ec.clear();
    for (fs::directory_iterator it(watch / "Packages", ec), end; !ec && it != end; it.increment(ec)) packages.insert(it->path().filename());
    for (const fs::path& p : packages) changed |= mirror(root / "Packages" / p / "Assets", watch / "Packages" / p / "Assets", instead, cs);
    if (changed) fs::remove(watch / "Library" / "ScriptAssemblies" / "Game.dll", ec); // also when a file only went away
    return watch;
}

void EditorApp::watchFlow(const std::string& path, bool on) {
    if (on ? !m_flowWatch.watched.insert(path).second : !m_flowWatch.watched.erase(path)) return;
    if (!on) m_flowWatch.stops.erase(path);
    const auto text = readTextFile(m_assets.absolutePath(path));
    if (!text) return;
    // At once: a game that's running goes on with the other one, and else it's built by the time Play is pressed.
    const flow::Language language = flow::readGraph(*text).graph.language;
    if (language == flow::Language::CSharp) startCSharpBuild();
    else if (language == flow::Language::Cpp) startCppBuild();
    else if (m_ctx.playing) reloadLuaScripts({m_assets.assetPath(flowScript(m_assets.absolutePath(path), language))});
}

// The frame is finished first: the game pauses with everything in it done, and the values are those the node had.
void EditorApp::stopAtNode() {
    const std::optional<FlowWatch::Stop> stop = std::exchange(m_flowWatch.stopped, std::nullopt);
    if (!stop || !m_ctx.playing) return;
    m_ctx.paused = true;
    openFlow(stop->graph, 0);
    if (m_flowPanel) m_flowPanel->select(stop->node);
    if (m_scene.exists(stop->object)) m_ctx.selectOnly(stop->object);
    log::info("Stopped at a node of {}{}", stop->graph, m_scene.exists(stop->object) ? std::format(", on {}", m_scene.name(stop->object)) : std::string());
}

// `file`, inside the project: for a graph's script, or the copy that's watched, the graph, and in `d` its node's line. Also takes a copy of another script
// back to the script. False: it isn't a graph's.
bool EditorApp::flowPlace(fs::path& file, Diagnostic& d) {
    if (!m_project || !m_assets.isOpen()) return false;
    const fs::path inside = file.lexically_relative(m_project->root / "Library" / "Watch");
    const bool copy = !inside.empty() && *inside.begin() != "..";
    if (copy) file = m_project->root / inside;
    const std::string ending = file.extension().string();
    if (ending != ".lua" && ending != ".cs" && ending != ".cpp") return false;
    const auto script = readTextFile(file);
    if (!script || !flow::writtenByFlow(*script) || flow::changedByHand(*script)) return false;
    for (const assets::AssetInfo* asset : m_assets.all()) {
        const assets::AssetInfo& a = *asset;
        if (a.type != assets::AssetType::Flow) continue;
        const fs::path graph = m_assets.absolutePath(a.path);
        const auto text = readTextFile(graph);
        if (!text) continue;
        const flow::Graph g = flow::readGraph(*text).graph;
        if (flowScript(graph, g.language) != file) continue;
        const bool watched = copy || (g.language == flow::Language::Lua && m_flowWatch.watched.contains(a.path));
        const std::string name = graph.stem().string();
        const int node = (watched ? flow::writeWatched(g, flowCatalog(), name, a.path) : flow::writeScript(g, flowCatalog(), name)).nodeAt(static_cast<int>(d.line));
        if (!node) return false;
        const usize at = text->find(std::format("\nnode {} ", node));
        if (at == std::string::npos) return false;
        file = graph;
        d.line = static_cast<u32>(std::ranges::count(std::string_view(*text).substr(0, at + 1), '\n')) + 1;
        return true;
    }
    return false;
}

} // namespace ayana::editor
