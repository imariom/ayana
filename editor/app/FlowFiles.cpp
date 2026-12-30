// Flow graphs in a project (TODO 8.6, D-427): the script of a graph is written beside it when the graph changes, here or on disk, and goes along when
// the graph is renamed or moved. It's never written over a file that isn't the graph's, or that was changed by hand.

#include "EditorApp.h"

#include "flow/FlowScript.h"

#include <ayana/core/Files.h>
#include <ayana/core/Log.h>
#include <ayana/core/Paths.h>
#include <ayana/scene/ScriptList.h>

#include <algorithm>
#include <filesystem>
#include <format>
#include <fstream>

namespace ayana::editor {
namespace fs = std::filesystem;

namespace {

constexpr flow::Language kLanguages[] = {flow::Language::Lua, flow::Language::CSharp, flow::Language::Cpp};

scene::ScriptLanguage scriptLanguage(flow::Language l) {
    return l == flow::Language::Lua ? scene::ScriptLanguage::Lua : l == flow::Language::CSharp ? scene::ScriptLanguage::CSharp : scene::ScriptLanguage::Cpp;
}

// Whether Flow wrote it from the graph of this name.
bool isOf(std::string_view script, const std::string& graph) {
    return flow::writtenByFlow(script) && script.substr(0, script.find('\n')).find(std::format(" from {}.flow. ", graph)) != std::string_view::npos;
}

bool put(const fs::path& file, const std::string& text) {
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out << text;
    out.flush();
    return static_cast<bool>(out);
}

u32 lineOf(std::string_view graph, int node) {
    const usize at = graph.find(std::format("\nnode {} ", node));
    return node == 0 || at == std::string_view::npos ? 1 : static_cast<u32>(std::ranges::count(graph.substr(0, at + 1), '\n')) + 1;
}

} // namespace

const flow::Catalog& EditorApp::flowCatalog() {
    if (!m_flowCatalog) {
        m_flowCatalog = std::make_unique<flow::Catalog>();
        const fs::path manifest = installedData().empty() ? fs::path(AYANA_ENGINE_MANIFEST) : installedData() / "ayana-manifest.json";
        if (const auto text = readTextFile(manifest); !text || !m_flowCatalog->addManifest(*text)) log::error("Flow has only its own nodes: {} can't be read", manifest.string());
    }
    return *m_flowCatalog;
}

// Lua and C# are beside the graph, C++ is with the project's module. C# and C++ files have their class's name.
fs::path EditorApp::flowScript(const fs::path& graph, flow::Language language) const {
    const std::string name = graph.stem().string();
    if (language == flow::Language::Lua) return graph.parent_path() / (name + ".lua");
    if (language == flow::Language::CSharp) return graph.parent_path() / (flow::className(name) + ".cs");
    return m_project ? m_project->root / "Source" / (flow::className(name) + ".cpp") : fs::path();
}

EditorContext::FlowWritten EditorApp::writeFlowScript(const fs::path& file, const flow::Graph& graph, bool overHand) {
    using State = EditorContext::FlowWritten::State;
    const std::string name = file.stem().string();
    flow::Script script = flow::writeScript(graph, flowCatalog(), name);
    EditorContext::FlowWritten out;
    out.script = flowScript(file, graph.language);
    out.problems = std::move(script.problems);
    if (!out.problems.empty()) { // the last one that worked stays
        out.state = State::Problems;
        return out;
    }
    const std::optional<std::string> before = readTextFile(out.script);
    if (before == script.text) return out;
    if (before && !isOf(*before, name)) out.state = State::Taken;
    else if (before && flow::changedByHand(*before) && !overHand) out.state = State::ByHand;
    if (out.state != State::Written) return out;
    const bool undoable = m_commands.inStep();
    std::error_code ec;
    if (graph.language == flow::Language::Cpp) makeCppModule(undoable);
    else fs::create_directories(out.script.parent_path(), ec);
    if (!put(out.script, script.text)) {
        out.state = State::Failed;
        return out;
    }
    if (undoable && before) m_commands.recordWrite(out.script, before, script.text);
    else if (undoable) m_commands.recordCreated(out.script);
    return out;
}

std::string EditorApp::flowTrouble(const EditorContext::FlowWritten& w) const {
    using State = EditorContext::FlowWritten::State;
    const std::string file = w.script.filename().string();
    switch (w.state) {
    case State::Written:
    case State::Problems: return {};
    case State::ByHand: return std::format("{} was changed by hand, so the graph doesn't write it", file);
    case State::Taken: return std::format("There's a {} that isn't this graph's, so its script isn't written: give the graph another name", file);
    case State::Failed: return std::format("{} couldn't be written", file);
    }
    return {};
}

void EditorApp::installFlowOps() {
    auto& ops = m_ctx.flow;
    ops.catalog = [this]() -> const flow::Catalog& { return flowCatalog(); };
    ops.trouble = [this](const EditorContext::FlowWritten& w) { return flowTrouble(w); };
    ops.script = [this](const std::string& path) -> std::optional<std::pair<scene::ScriptLanguage, std::string>> {
        const fs::path file = m_assets.absolutePath(path);
        const auto text = readTextFile(file);
        if (!text) return std::nullopt;
        const flow::Language l = flow::readGraph(*text).graph.language;
        const fs::path script = flowScript(file, l);
        std::error_code ec;
        if (!fs::exists(script, ec)) return std::nullopt;
        return std::pair(scriptLanguage(l), l == flow::Language::Lua ? m_assets.assetPath(script) : script.stem().string());
    };
    ops.save = [this](const std::string& path, const flow::Graph& graph, const std::string& step, bool overHand) {
        EditorContext::FlowWritten out;
        const fs::path file = m_assets.absolutePath(path);
        const std::optional<std::string> before = readTextFile(file);
        const std::string text = flow::write(graph);
        m_commands.beginStep(step);
        if (before != text) {
            if (!put(file, text)) {
                m_commands.endStep();
                out.script = file;
                out.state = EditorContext::FlowWritten::State::Failed;
                return out;
            }
            m_commands.recordWrite(file, before, text);
        }
        out = writeFlowScript(file, graph, overHand);
        m_commands.endStep();
        m_flowSaved = path; // what's wrong with it is for the caller to say
        applyAssetChanges(m_assets.refresh());
        m_flowSaved.clear();
        return out;
    };
    ops.create = [this](const std::string& folder, flow::Language language) -> std::string {
        if (!m_assets.isOpen()) return {};
        const fs::path dir = m_assets.absolutePath(folder);
        const auto taken = [&](const fs::path& p) {
            std::error_code ec;
            return fs::exists(p, ec) || std::ranges::any_of(kLanguages, [&](flow::Language l) { return fs::exists(flowScript(p, l), ec); });
        };
        fs::path file = dir / "NewFlow.flow";
        for (int i = 2; taken(file); ++i) file = dir / std::format("NewFlow{}.flow", i);
        flow::Graph graph;
        graph.language = language;
        graph.add("start", {0.0f, 0.0f});
        graph.add("update", {0.0f, 160.0f});
        const std::string text = flow::write(graph);
        if (!put(file, text)) return {};
        m_commands.beginStep("New Flow Graph " + file.filename().string());
        m_commands.recordCreated(file);
        const auto written = writeFlowScript(file, graph, false);
        m_commands.endStep();
        applyAssetChanges(m_assets.refresh());
        log::info("Created {}, which writes {}", m_assets.assetPath(file), written.script.filename().string());
        return m_assets.assetPath(file);
    };
}

// Graphs that changed on disk: fetched with Git, or written in another editor. One saved here has its script already.
void EditorApp::flowsChanged(const std::vector<assets::AssetChange>& changes) {
    using Kind = assets::AssetChange::Kind;
    for (const assets::AssetChange& c : changes) {
        if (c.type != assets::AssetType::Flow || (c.kind != Kind::Added && c.kind != Kind::Modified)) continue;
        const fs::path file = m_assets.absolutePath(c.path);
        if (c.path == m_flowSaved || m_commands.takeRestored(file)) continue; // its script came with it
        const auto text = readTextFile(file);
        if (!text) continue;
        const flow::ReadGraph read = flow::readGraph(*text);
        const auto say = [&](u32 line, const std::string& what) {
            Diagnostic d;
            d.file = c.path, d.line = line, d.message = what;
            log::diagnostic(std::format("{}:{}: {}", c.path, line, what), d);
        };
        for (const flow::Problem& p : read.problems) say(static_cast<u32>(std::max(p.line, 1)), p.text);
        if (!read.problems.empty()) continue;
        const auto written = writeFlowScript(file, read.graph, false);
        for (const flow::Problem& p : written.problems) say(lineOf(*text, p.node), p.text);
        if (const std::string trouble = flowTrouble(written); !trouble.empty()) log::warn("{}: {}", c.path, trouble);
    }
}

// Inside the step that renamed it. The script gets the new name too, and what uses it in the open scene.
void EditorApp::flowRenamed(const fs::path& from, const fs::path& to, const std::function<std::string(const fs::path&, const fs::path&)>& move) {
    const auto text = readTextFile(to);
    if (!text) return;
    const flow::Graph graph = flow::readGraph(*text).graph;
    const fs::path old = flowScript(from, graph.language), now = flowScript(to, graph.language);
    const auto script = readTextFile(old);
    if (!script || !isOf(*script, from.stem().string())) return;
    std::error_code ec;
    if (old != now && fs::exists(now, ec) && !fs::equivalent(old, now, ec)) return log::warn("{} keeps its name: there's a {} already", old.filename().string(), now.filename().string());
    if (old != now)
        if (const std::string error = move(old, now); !error.empty()) return log::error("{}", error);
    if (!flow::changedByHand(*script))
        if (const auto w = writeFlowScript(to, graph, true); w.state == EditorContext::FlowWritten::State::Taken) { // its first line has the old name
            const std::string again = flow::writeScript(graph, flowCatalog(), to.stem().string()).text;
            if (put(now, again)) m_commands.recordWrite(now, *script, again);
        }
    if (graph.language == flow::Language::Lua) return; // found by its id (D-034)
    const std::string was = old.stem().string(), is = now.stem().string();
    if (was == is) return;
    usize changed = 0;
    for (const scene::EntityId e : m_scene.all())
        if (auto* list = m_scene.get<scene::Scripts>(e))
            for (scene::ScriptEntry& entry : list->entries)
                if (entry.language == scriptLanguage(graph.language) && entry.className == was) entry.className = is, ++changed;
    if (changed) log::info("{} is {} now: {} object(s) follow", was, is, changed);
    warnOfUsers(was);
}

// Scenes and prefabs that aren't open name a C# or C++ class: it's said which, and they're left as they are.
void EditorApp::warnOfUsers(const std::string& className) {
    const std::string wanted = std::format("\"{}\"", className);
    std::string files;
    for (const assets::AssetInfo* a : m_assets.all()) {
        if (a->type != assets::AssetType::Scene && a->type != assets::AssetType::Prefab) continue;
        const fs::path file = m_assets.absolutePath(a->path);
        if (file.string() == m_scenePath) continue;
        if (const auto text = readTextFile(file); text && text->find(wanted) != std::string::npos) files += (files.empty() ? "" : ", ") + a->path;
    }
    if (!files.empty()) log::warn("{} may still be used in {}: open them, and choose the script again", className, files);
}

} // namespace ayana::editor
