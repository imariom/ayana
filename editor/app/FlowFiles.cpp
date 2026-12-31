// Flow graphs in a project (TODO 8.6, D-427): the script of a graph is written beside it when the graph changes, here or on disk, and goes along when
// the graph is renamed or moved. It's never written over a file that isn't the graph's, or that was changed by hand.

#include "EditorApp.h"

#include "assist/GraphHelp.h"
#include "flow/FlowOwn.h"
#include "flow/FlowScript.h"
#include "../panels/FlowPanel.h"

#include <ayana/core/Files.h>
#include <ayana/core/Log.h>
#include <ayana/core/Paths.h>
#include <ayana/scene/ScriptList.h>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>

namespace ayana::editor {
namespace fs = std::filesystem;

namespace {
bool usesOwn(const flow::Graph& g) {
    return std::ranges::any_of(g.nodes, [](const flow::Node& n) { return n.kind.starts_with("own."); });
}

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
    if (flow::isNode(graph)) return {State::Node, {}, flow::writeScript(graph, flowCatalog(), name).problems};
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
    case State::Node:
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
    ops.look = [this](const std::string& path, const flow::Graph& graph) {
        EditorContext::FlowWritten out;
        const fs::path file = m_assets.absolutePath(path);
        if (flow::isNode(graph)) {
            out.state = EditorContext::FlowWritten::State::Node;
            return out;
        }
        out.script = flowScript(file, graph.language);
        const auto there = readTextFile(out.script);
        if (there && !isOf(*there, file.stem().string())) out.state = EditorContext::FlowWritten::State::Taken;
        else if (there && flow::changedByHand(*there)) out.state = EditorContext::FlowWritten::State::ByHand;
        return out;
    };
    ops.seen = &m_flowWatch;
    ops.watch = [this](const std::string& path, bool on) { watchFlow(path, on); };
    ops.trouble = [this](const EditorContext::FlowWritten& w) { return flowTrouble(w); };
    ops.script = [this](const std::string& path) -> std::optional<std::pair<scene::ScriptLanguage, std::string>> {
        const fs::path file = m_assets.absolutePath(path);
        const auto text = readTextFile(file);
        if (!text) return std::nullopt;
        const flow::Graph graph = flow::readGraph(*text).graph;
        if (flow::isNode(graph)) return std::nullopt;
        const flow::Language l = graph.language;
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
        const flow::Graph was = before ? flow::readGraph(*before).graph : graph;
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
        if (out.state == EditorContext::FlowWritten::State::Written) flowReplaced(file, was, graph);
        if (out.state == EditorContext::FlowWritten::State::Node && !flow::isNode(was)) dropFlowScript(file, was.language);
        m_commands.endStep();
        m_flowSaved = path; // what's wrong with it is for the caller to say
        applyAssetChanges(m_assets.refresh());
        m_flowSaved.clear();
        return out;
    };
    ops.put = [this](const std::string& from, const std::string& text) -> std::string {
        if (!m_project) return "no project";
        const fs::path file = (m_project->root / from).lexically_normal();
        const std::string path = m_assets.assetPath(file), name = file.filename().string();
        const flow::ReadGraph read = flow::readGraph(text);
        if (!read.problems.empty()) return read.problems.front().text;
        std::error_code ec;
        if (fs::exists(file, ec)) return flowTrouble(m_ctx.flow.save(path, read.graph, "Change " + name, false));
        fs::create_directories(file.parent_path(), ec);
        if (!put(file, flow::write(read.graph))) return "it couldn't be written";
        m_commands.beginStep("Make " + name);
        m_commands.recordCreated(file);
        const auto written = writeFlowScript(file, read.graph, false);
        m_commands.endStep();
        m_flowSaved = path;
        applyAssetChanges(m_assets.refresh());
        m_flowSaved.clear();
        return flowTrouble(written);
    };
    ops.nodeFile = [this](std::string_view kind) {
        const auto at = m_ownFiles.find(kind);
        return at == m_ownFiles.end() ? std::string() : at->second;
    };
    ops.makeNode = [this](const std::string& path, flow::Graph& graph, const std::set<int>& nodes, const std::string& name) -> std::string {
        if (name.empty() || name.front() == '.' || name.find_first_of("/\\:*?\"<>|") != std::string::npos) return "A name can't be empty or hold / \\ : * ? \" < > |";
        const fs::path file = m_assets.absolutePath(path), own = file.parent_path() / (name + ".flow");
        std::error_code ec;
        if (fs::exists(own, ec)) return "There's already a file with that name";
        flow::Graph changed = graph, node;
        if (std::string why = flow::makeNode(changed, flowCatalog(), nodes, name, node); !why.empty()) return why;
        node.language = graph.language; // what its code is shown in
        m_commands.beginStep("Make Node " + name);
        const bool made = put(own, flow::write(node));
        if (made) {
            m_commands.recordCreated(own);
            applyAssetChanges(m_assets.refresh()); // so that it's known when the graph's script is written
            findOwnNodes();
            m_ctx.flow.save(path, changed, "Make Node " + name, false);
            graph = std::move(changed);
        }
        m_commands.endStep();
        return made ? std::string() : std::format("{} couldn't be written", own.filename().string());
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

// Inside the step that saved it: when the graph writes another language now, or its variables have other names, the objects of the open scene keep
// what they had set. The script in the language before goes, unless something else may still use it.
void EditorApp::flowReplaced(const fs::path& file, const flow::Graph& was, const flow::Graph& now) {
    const std::string name = file.stem().string();
    std::map<std::string, std::string, std::less<>> called; // in the script: before, now
    if (was.variables.size() == now.variables.size()) {
        const auto before = flow::writeScript(was, flowCatalog(), name).shown, after = flow::writeScript(now, flowCatalog(), name).shown;
        for (usize i = 0; i < was.variables.size(); ++i) { // a variable keeps its place
            const auto a = before.find(was.variables[i].name), b = after.find(now.variables[i].name);
            if (a != before.end() && b != after.end() && a->second != b->second) called[a->second] = b->second;
        }
    }
    if (was.language == now.language && called.empty()) return;
    const fs::path old = flowScript(file, was.language), script = flowScript(file, now.language);
    const auto source = [&](const fs::path& p, flow::Language l) { return l == flow::Language::Lua ? m_assets.assetPath(p) : p.stem().string(); };
    const std::string from = source(old, was.language), to = source(script, now.language);
    for (const scene::EntityId e : m_scene.all())
        if (auto* list = m_scene.get<scene::Scripts>(e))
            for (scene::ScriptEntry& entry : list->entries) {
                if (entry.language != scriptLanguage(was.language) || scene::scriptSource(entry) != from) continue;
                entry.language = scriptLanguage(now.language);
                entry.path = now.language == flow::Language::Lua ? to : std::string();
                entry.className = now.language == flow::Language::Lua ? std::string() : to;
                for (scene::ScriptProperty& p : entry.properties)
                    if (const auto n = called.find(p.name); n != called.end()) p.name = n->second;
            }
    if (was.language != now.language) dropFlowScript(file, was.language);
}

void EditorApp::dropFlowScript(const fs::path& file, flow::Language language) {
    const std::string name = file.stem().string();
    const fs::path old = flowScript(file, language);
    const std::string from = language == flow::Language::Lua ? m_assets.assetPath(old) : old.stem().string();
    const auto text = readTextFile(old);
    if (!text || !isOf(*text, name) || flow::changedByHand(*text)) return;
    std::string wanted = from;
    if (language == flow::Language::Lua)
        if (const assets::AssetInfo* a = m_assets.find(from)) wanted = a->guid.toString(); // as scenes name it (D-034)
    for (const scene::EntityId e : m_scene.all())
        if (const auto* list = m_scene.get<scene::Scripts>(e))
            for (const scene::ScriptEntry& entry : list->entries)
                if (entry.language == scriptLanguage(language) && scene::scriptSource(entry) == from) return log::warn("{} runs {}, which its graph doesn't write any more", m_scene.name(e), from);
    if (warnOfUsers(wanted, from)) return;
    if (const std::string error = m_commands.removeToStaging(old); !error.empty()) log::warn("{}: {}", old.filename().string(), error);
}

// Graphs that changed on disk: fetched with Git, or written in another editor. One saved here has its script already.
void EditorApp::flowsChanged(const std::vector<assets::AssetChange>& changes) {
    using Kind = assets::AssetChange::Kind;
    for (const assets::AssetChange& c : changes) {
        if (c.type == assets::AssetType::Flow) m_ownDirty = true;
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
        if (usesOwn(read.graph) && !flow::isNode(read.graph)) {
            m_ownUsers.insert(c.path);
            continue;
        }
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
    if (flow::isNode(graph)) { // the graphs that use it name it by its file
        const std::string was = flow::ownId(from.stem().string()), is = flow::ownId(to.stem().string());
        m_ownDirty = true;
        if (was == is) return;
        for (const assets::AssetInfo* a : m_assets.all()) {
            const fs::path file = m_assets.absolutePath(a->path);
            const auto other = a->type == assets::AssetType::Flow && file != from ? readTextFile(file) : std::nullopt;
            if (!other) continue;
            flow::ReadGraph read = flow::readGraph(*other);
            if (!read.problems.empty() || !flow::uses(read.graph, was)) continue;
            flow::renameKind(read.graph, was, is);
            const std::string changed = flow::write(read.graph);
            if (put(file, changed)) m_commands.recordWrite(file, *other, changed);
        }
        return;
    }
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
    warnOfUsers(was, was);
}

// Scenes and prefabs that aren't open name a C# or C++ class: it's said which, and they're left as they are.
// True when there are any.
bool EditorApp::warnOfUsers(const std::string& wanted, const std::string& script) {
    std::string files;
    for (const assets::AssetInfo* a : m_assets.all()) {
        if (a->type != assets::AssetType::Scene && a->type != assets::AssetType::Prefab) continue;
        const fs::path file = m_assets.absolutePath(a->path);
        if (file.string() == m_scenePath) continue;
        if (const auto text = readTextFile(file); text && text->find(wanted) != std::string::npos) files += (files.empty() ? "" : ", ") + a->path;
    }
    if (!files.empty()) log::warn("{} may still be used in {}: open them, and choose the script again", script, files);
    return !files.empty();
}

assist::GraphLook EditorApp::lookAtGraph(const std::string& file, const std::string& text) {
    assist::GraphLook out;
    if (!m_project || !m_assets.isOpen()) {
        out.error = "no project is open";
        return out;
    }
    const fs::path path = (m_project->root / file).lexically_normal();
    assist::GraphRead read = assist::readProposed(file, text, flowCatalog());
    std::error_code ec;
    out.there = fs::exists(path, ec);
    out.error = std::move(read.error), out.script = std::move(read.script), out.nodes = read.nodes;
    if (!out.error.empty() || read.part) return out;
    const auto there = m_ctx.flow.look(m_assets.assetPath(path), flow::readGraph(text).graph);
    out.error = flowTrouble(there);
    out.scriptFile = there.script.lexically_relative(m_project->root).generic_string();
    out.before = readTextFile(there.script);
    return out;
}

bool EditorApp::findOwnNodes() {
    std::vector<std::pair<std::string, flow::Graph>> all;
    std::map<std::string, std::string, std::less<>> files;
    for (const assets::AssetInfo* a : m_assets.all()) {
        const auto text = a->type == assets::AssetType::Flow ? readTextFile(m_assets.absolutePath(a->path)) : std::nullopt;
        if (!text) continue;
        flow::ReadGraph read = flow::readGraph(*text);
        if (!read.problems.empty() || !flow::isNode(read.graph)) continue;
        const std::string name = fs::path(a->path).stem().string();
        if (const auto [at, fresh] = files.emplace(flow::ownId(name), a->path); !fresh) {
            log::warn("{} and {} are nodes of the same name: the first is used", at->second, a->path);
            continue;
        }
        all.emplace_back(name, std::move(read.graph));
    }
    if (all == m_ownNodes && files == m_ownFiles) return false;
    m_ownNodes = std::move(all);
    m_ownFiles = std::move(files);
    flowCatalog();
    m_flowCatalog->setOwn(m_ownNodes);
    ++m_ctx.flow.nodes;
    return true;
}

// Between frames: the panel holds on to nodes' kinds while it draws. The scripts are looked at after any graph changed, not only a node: undo can bring
// back one that was written when a node was still another.
void EditorApp::updateOwnNodes() {
    if (!m_assets.isOpen() || !m_project) return;
    if (m_ownRoot != m_project->root) m_ownRoot = m_project->root, m_ownDirty = true;
    if (!std::exchange(m_ownDirty, false)) return;
    const bool changed = findOwnNodes();
    const auto users = std::exchange(m_ownUsers, {});
    if (m_ownNodes.empty() && !changed && users.empty()) return;
    bool any = false;
    for (const assets::AssetInfo* a : m_assets.all()) {
        if (a->type != assets::AssetType::Flow) continue;
        const fs::path file = m_assets.absolutePath(a->path);
        const auto text = readTextFile(file);
        if (!text) continue;
        const flow::ReadGraph read = flow::readGraph(*text);
        if (!read.problems.empty() || flow::isNode(read.graph) || !usesOwn(read.graph)) continue;
        const auto before = readTextFile(flowScript(file, read.graph.language));
        const auto written = writeFlowScript(file, read.graph, false);
        any |= written.state == EditorContext::FlowWritten::State::Written && readTextFile(written.script) != before;
        if (changed || users.contains(a->path)) {
            if (const std::string trouble = flowTrouble(written); !trouble.empty()) log::warn("{}: {}", a->path, trouble);
            for (const flow::Problem& p : written.problems) {
                Diagnostic d;
                d.file = a->path, d.line = lineOf(*text, p.node), d.message = p.text;
                log::diagnostic(std::format("{}:{}: {}", a->path, d.line, p.text), d);
            }
        }
    }
    if (any) applyAssetChanges(m_assets.refresh());
}

// In the Flow panel; `line` of the file: the node that's there is selected.
void EditorApp::openFlow(const std::string& path, u32 line) {
    m_ctx.selectedAsset = path;
    showPanel("Flow");
    if (!line || !m_flowPanel) return;
    const auto text = readTextFile(m_assets.absolutePath(path));
    if (!text) return;
    int node = 0;
    usize at = 0;
    for (u32 i = 1; i <= line && at < text->size(); ++i) {
        const usize end = std::min(text->find('\n', at), text->size());
        const std::string_view words = std::string_view(*text).substr(at, end - at);
        if (words.starts_with("node ")) node = std::atoi(std::string(words.substr(5)).c_str());
        else if (!words.empty() && words[0] != ' ') node = 0;
        at = end + 1;
    }
    if (node) m_flowPanel->select(node);
}

} // namespace ayana::editor
