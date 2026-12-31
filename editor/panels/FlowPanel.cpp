#include "FlowPanel.h"

#include "../app/CodeTheme.h"
#include "../app/FlowWatch.h"
#include "flow/FlowOwn.h"

#include "CodePanel.h"
#include "GraphParts.h"

#include "../app/Icons.h"

#include <ayana/assets/Project.h>
#include <ayana/core/Log.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <format>
#include <utility>

namespace ayana::editor {

using flow::Graph;
using flow::Node;
using flow::NodeKind;
using flow::Type;
using flow::Value;

namespace {
constexpr float kSide = 300.0f, kWide = 760.0f;

const Color& colorOf(Type t) {
    const ThemeColors& c = colors();
    switch (t) {
    case Type::Bool: return c.wireBool;
    case Type::Text: return c.wireText;
    case Type::Vector: return c.wirePair;
    case Type::Color: return c.wireColor;
    case Type::Object:
    case Type::Objects: return c.wireFour;
    default: return c.wireNumber;
    }
}

const char* nameOf(Type t) { // as people say it
    switch (t) {
    case Type::Bool: return "Yes or no";
    case Type::Number: return "Number";
    case Type::Text: return "Text";
    case Type::Vector: return "Vector";
    case Type::Color: return "Color";
    case Type::Object: return "Object";
    default: return "Nothing";
    }
}

// A value while the game runs, short enough to be beside its pin.
std::string liveText(const EditorContext& ctx, const scripting::api::CallbackValue& v) {
    using K = scripting::api::CallbackValue::Kind;
    switch (v.kind) {
    case K::Nil: return "nothing";
    case K::Bool: return v.number != 0.0 ? "yes" : "no";
    case K::Number: return std::format("{:.4g}", v.number);
    case K::Vector: return std::format("{:.3g}, {:.3g}, {:.3g}", v.vector.x, v.vector.y, v.vector.z);
    case K::Entity: return ctx.scene->exists(v.entity) ? ctx.scene->name(v.entity) : "nothing";
    case K::String: break;
    }
    if (v.text.size() <= 24) return v.text;
    usize end = 22;
    while (end > 0 && (static_cast<unsigned char>(v.text[end]) & 0xC0) == 0x80) --end; // not inside a letter
    return v.text.substr(0, end) + "\u2026";
}
std::string shortText(const Value& v) { // on a box
    switch (v.type) {
    case Type::Bool: return v.flag ? "yes" : "no";
    case Type::Number: return std::format("{:.6g}", v.number);
    case Type::Text: return "\"" + v.text + "\"";
    case Type::Vector: return std::format("{:.3g}, {:.3g}, {:.3g}", v.vector.x, v.vector.y, v.vector.z);
    case Type::Color: {
        const auto byte = [](float f) { return static_cast<int>(std::lround(std::clamp(f, 0.0f, 1.0f) * 255.0f)); };
        return std::format("#{:02X}{:02X}{:02X}", byte(v.vector.x), byte(v.vector.y), byte(v.vector.z));
    }
    default: return {};
    }
}

// The field for a value, after the row's label. True once it's changed.
bool valueRow(const char* label, Value& v, std::string_view tooltip, double lo = -1e6, double hi = 1e6, double step = 0.0) {
    switch (v.type) {
    case Type::Bool: return switchRow(label, v.flag, tooltip);
    case Type::Number: {
        auto f = static_cast<float>(v.number);
        if (!inspector::floatRow(label, f, step > 0.0 ? static_cast<float>(step) : 0.05f, static_cast<float>(lo), static_cast<float>(hi), "%.6g", tooltip)) return false;
        v.number = std::strtod(std::format("{:.6g}", f).c_str(), nullptr); // 0.1, not 0.10000000149
        return true;
    }
    case Type::Text: return textRow(label, v.text, "", tooltip);
    case Type::Vector: return inspector::vectorRow(label, &v.vector.x, 3, 0.05f, "%.6g", tooltip);
    case Type::Color: {
        math::vec3 rgb{v.vector.x, v.vector.y, v.vector.z};
        if (!inspector::colorRow(label, rgb)) return false;
        v.vector = {rgb.x, rgb.y, rgb.z, v.vector.w};
        return true;
    }
    default: return false;
    }
}

bool typeRow(const char* label, Type& type, std::initializer_list<Type> types, std::string_view tooltip = {}) {
    ImGui::PushID(label);
    inspector::propertyLabel(label, tooltip);
    ImGui::SetNextItemWidth(-FLT_MIN);
    bool changed = false;
    {
        const inspector::ComboStyle style;
        if (ui::beginCombo("##type", nameOf(type))) {
            for (const Type t : types)
                if (ui::comboItem(nameOf(t), t == type) && t != type) type = t, changed = true;
            ui::endCombo();
        }
    }
    ImGui::PopID();
    return changed;
}

} // namespace

FlowPanel::FlowPanel() : Panel("Flow", "Flow", icons::kNetwork) { open = false; }

bool FlowPanel::locked(const EditorContext& ctx) const { return !m_errors.empty() || ctx.playing || !ctx.flow.save; }

void FlowPanel::tell(std::string notice) {
    m_notice = std::move(notice);
    m_noticeUntil = ImGui::GetTime() + 4.0;
}

std::vector<const NodeKind::Input*> FlowPanel::pinsIn(const NodeKind& kind) {
    std::vector<const NodeKind::Input*> pins;
    for (const NodeKind::Input& i : kind.inputs)
        if (!i.setting) pins.push_back(&i);
    return pins;
}


void FlowPanel::follow(EditorContext& ctx) {
    if (ctx.selectedAsset == m_lastAsset) return;
    m_lastAsset = ctx.selectedAsset;
    if (m_lastAsset == m_path || !m_lastAsset.ends_with(".flow")) return;
    flush(ctx);
    m_path = m_lastAsset;
    m_revision = ~0ull;
    m_canvas.selected.clear();
    m_canvas.showAll(0.6f); // large enough to read
    if (m_view == View::Settings) m_view = View::Graph;
}

bool FlowPanel::reload(EditorContext& ctx) {
    const u64 revision = revisionOf(ctx, m_path);
    if (revision == m_revision) return true;
    const auto text = readAsset(ctx, m_path);
    if (!text) return false;
    m_revision = revision;
    flow::ReadGraph read = flow::readGraph(*text);
    m_graph = std::move(read.graph);
    m_errors = std::move(read.problems);
    m_change.clear();
    m_trouble.clear();
    m_byHand = false;
    if (ctx.flow.look && m_errors.empty()) {
        const EditorContext::FlowWritten there = ctx.flow.look(m_path, m_graph);
        m_trouble = ctx.flow.trouble(there);
        m_byHand = there.state == EditorContext::FlowWritten::State::ByHand;
    }
    rewrite(ctx);
    return true;
}

void FlowPanel::rewrite(EditorContext& ctx) {
    const std::string name = std::filesystem::path(m_path).stem().string();
    m_copy = ctx.playing && watching(ctx); // what runs is what's shown
    m_nodes = ctx.flow.nodes;
    m_script = m_copy ? flow::writeWatched(m_graph, ctx.flow.catalog(), name, m_path) : flow::writeScript(m_graph, ctx.flow.catalog(), name);
    m_lines.clear();
    for (usize at = 0; at < m_script.text.size();) {
        const usize end = std::min(m_script.text.find('\n', at), m_script.text.size());
        m_lines.push_back(m_script.text.substr(at, end - at));
        at = end + 1;
    }
    m_colors.reset(m_graph.language == flow::Language::Lua ? CodeLanguage::Lua : m_graph.language == flow::Language::CSharp ? CodeLanguage::CSharp : CodeLanguage::Cpp);
}

void FlowPanel::save(EditorContext& ctx, const std::string& what, bool overHand) {
    m_change.clear();
    const EditorContext::FlowWritten done = ctx.flow.save(m_path, m_graph, std::format("{} in {}", what, std::filesystem::path(m_path).filename().string()), overHand);
    m_trouble = ctx.flow.trouble(done);
    m_byHand = done.state == EditorContext::FlowWritten::State::ByHand;
    m_revision = revisionOf(ctx, m_path);
    rewrite(ctx);
}

void FlowPanel::flush(EditorContext& ctx) {
    if (!m_change.empty() && !m_path.empty() && !locked(ctx)) save(ctx, std::string(m_change));
    m_change.clear();
}

void FlowPanel::draw(EditorContext& ctx) {
    if (!m_change.empty() && !ImGui::IsAnyItemActive()) flush(ctx);
    follow(ctx);
    if (m_path.empty() || !reload(ctx)) {
        const int pressed = ui::emptyState(icon(), m_path.empty() ? "No Flow graph open" : "This graph is gone", "A graph says what an object does, and writes a script in the language you choose.",
                                           {{"##newLua", icons::kPlus, "New, in Lua"}, {"##newCs", icons::kPlus, "New, in C#"}, {"##newCpp", icons::kPlus, "New, in C++"}});
        if (pressed >= 0 && ctx.flow.create)
            if (std::string p = ctx.flow.create(ctx.currentAssetFolder, static_cast<flow::Language>(pressed)); !p.empty()) ctx.selectedAsset = p;
        return;
    }
    if (m_copy != (ctx.playing && watching(ctx)) || m_nodes != ctx.flow.nodes) rewrite(ctx);
    if (const int node = std::exchange(m_wanted, 0); m_graph.find(node)) {
        m_canvas.selected = {node};
        m_canvas.show(node);
    }
    const float width = ImGui::GetContentRegionAvail().x;
    const bool wide = width >= kWide;
    if (wide && m_view != View::Graph) m_side = m_view, m_view = View::Graph;
    drawTop(ctx, wide);
    drawNotes(ctx);
    const float side = !wide ? 0.0f : m_side == View::Code ? std::clamp(width * 0.42f, kSide, 640.0f) : kSide;
    drawMakeNode(ctx);
    if (m_view == View::Graph) drawGraph(ctx, {ImGui::GetContentRegionAvail().x - (wide ? side + 10.0f : 0.0f), ImGui::GetContentRegionAvail().y});
    if (wide) ImGui::SameLine(0.0f, 10.0f);
    const View other = wide ? m_side : m_view;
    if (other == View::Code) drawCode(ctx);
    if (other == View::Settings) {
        ImGui::BeginChild("##side");
        drawSettings(ctx);
        ImGui::EndChild();
    }
}

bool FlowPanel::watching(const EditorContext& ctx) const { return ctx.flow.seen && ctx.flow.seen->watched.contains(m_path); }

// The game can stop at an event or a step, once it's done with the frame. That takes watching.
void FlowPanel::toggleStop(EditorContext& ctx) {
    if (!ctx.flow.seen || !ctx.flow.watch) return;
    std::set<int> nodes;
    for (const int id : m_canvas.selected)
        if (const Node* n = m_graph.find(id))
            if (const NodeKind* k = ctx.flow.catalog().find(n->kind); k && k->role != NodeKind::Role::Value) nodes.insert(id);
    std::set<int>& stops = ctx.flow.seen->stops[m_path];
    const bool all = !nodes.empty() && std::ranges::all_of(nodes, [&](int id) { return stops.contains(id); });
    if (ui::menuItem(all ? "Don't Stop Here" : "Stop Here", nullptr, false, !nodes.empty())) {
        for (const int id : nodes) all ? static_cast<void>(stops.erase(id)) : static_cast<void>(stops.insert(id));
        if (!all && !watching(ctx)) ctx.flow.watch(m_path, true);
    }
    ui::debugRect("flow.stop-here");
}

// What the watched graph just did is lit, and what its values are is beside them.
void FlowPanel::drawLive(EditorContext& ctx, std::vector<NodeCanvas::Box>& boxes, std::vector<NodeCanvas::Wire>& wires) {
    if (!ctx.flow.seen) return;
    const FlowWatch& watch = *ctx.flow.seen;
    if (const auto stops = watch.stops.find(m_path); stops != watch.stops.end())
        for (NodeCanvas::Box& b : boxes) b.stop = stops->second.contains(b.id);
    const FlowWatch::Object* o = ctx.playing && watching(ctx) ? watch.seen(m_path, ctx.selected) : nullptr;
    if (!o) return;
    constexpr double kLit = 0.3; // seconds of the game: what's done once can be seen
    const auto lit = [&](double at) { return watch.clock - at < kLit; };
    const auto came = [&](int id) -> const FlowWatch::Object::Came* {
        const auto n = o->nodes.find(id);
        return n != o->nodes.end() && lit(n->second.at) ? &n->second : nullptr;
    };
    const flow::Catalog& catalog = ctx.flow.catalog();
    std::set<std::pair<int, int>> given; // outputs with a value that's new
    for (NodeCanvas::Box& b : boxes) {
        b.live = came(b.id) != nullptr;
        const Node* n = m_graph.find(b.id);
        const NodeKind* k = n ? catalog.find(n->kind) : nullptr;
        if (!k) continue;
        for (usize i = 0; i < k->outputs.size(); ++i) {
            const auto v = o->values.find(std::pair(b.id, k->outputs[i].name));
            const usize pin = k->ways.size() + i;
            if (v == o->values.end() || pin >= b.outputs.size()) continue;
            b.outputs[pin].shows = liveText(ctx, v->second.value);
            if (lit(v->second.at)) given.insert({b.id, static_cast<int>(pin)});
        }
    }
    for (NodeCanvas::Wire& w : wires) {
        const Node* n = m_graph.find(w.from);
        const NodeKind* k = n ? catalog.find(n->kind) : nullptr;
        if (!k) continue;
        if (static_cast<usize>(w.output) >= k->ways.size()) {
            w.live = given.contains({w.from, w.output});
            continue;
        }
        const auto *a = came(w.from), *b = came(w.to);
        w.live = a && b && b->order > a->order;
    }
}

void FlowPanel::drawTop(EditorContext& ctx, bool wide) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    static constexpr const char* kFew[] = {"Settings", "Code"};
    static constexpr const char* kAll[] = {"Graph", "Settings", "Code"};
    if (m_view == View::Graph) {
        if (ui::secondaryButton("##add", icons::kPlus, "Node", {74.0f, m.inputHeight}, locked(ctx))) {
            m_loose.reset();
            askAdd({m_canvas.middle().x - 86.0f, m_canvas.middle().y}, false);
        }
        ui::debugRect("flow.add");
        ImGui::SameLine(0.0f, 4.0f);
        if (ui::iconButton("##fit", icons::kMaximize, m.inputHeight, "Show all of it", false, true)) m_canvas.showAll();
        ImGui::SameLine(0.0f, 10.0f);
    }
    if (ctx.flow.watch && !flow::isNode(m_graph)) { // a node runs in the graphs that use it
        const bool on = watching(ctx);
        if (ui::iconButton("##watch", icons::kEye, m.inputHeight, on ? "Stop watching" : "Watch it run: what it does lights up while the game plays, with its values", on, true)) ctx.flow.watch(m_path, !on);
        ui::debugRect("flow.watch");
        ImGui::SameLine(0.0f, 10.0f);
    }
    if (ctx.flow.ask) {
        drawAsk(ctx);
        ImGui::SameLine(0.0f, 10.0f);
    }
    ImGui::SetNextItemWidth(72.0f);
    ImGui::BeginDisabled(locked(ctx));
    {
        const inspector::ComboStyle style;
        const bool opened = ui::beginCombo("##language", flow::languageName(m_graph.language));
        if (!opened) ui::debugRect("flow.language");
        if (opened) {
            for (const flow::Language l : {flow::Language::Lua, flow::Language::CSharp, flow::Language::Cpp}) {
                if (ui::comboItem(flow::languageName(l), l == m_graph.language) && l != m_graph.language) {
                    flush(ctx);
                    m_graph.language = l;
                    save(ctx, std::string("Write ") + flow::languageName(l));
                }
                ui::debugRect(std::string("flow.language.") + flow::languageId(l));
            }
            ui::endCombo();
        }
    }
    ImGui::EndDisabled();
    ImGui::SameLine(0.0f, 10.0f);
    const float right = wide ? 2 * 74.0f : 3 * 68.0f;
    const float room = ImGui::GetContentRegionAvail().x - right - 10.0f;
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::PushClipRect(at, {at.x + std::max(room, 0.0f), at.y + m.inputHeight}, true);
    ImGui::AlignTextToFramePadding();
    if (!m_notice.empty() && ImGui::GetTime() < m_noticeUntil) ImGui::TextColored(c.statusWarning.vec4(), "%s", m_notice.c_str());
    else if (ctx.playing && watching(ctx)) { // whose run it is
        scene::EntityId who = scene::kNoEntity;
        const bool any = ctx.flow.seen->seen(m_path, ctx.selected, &who);
        const std::string name = any && ctx.scene->exists(who) ? ctx.scene->name(who) : std::string();
        ImGui::TextColored((any ? c.statusOk : c.textMuted).vec4(), "%s", (!any ? "Nothing runs it yet" : name.empty() ? "Watching an object that's gone" : "Watching " + name).c_str());
    } else {
        ui::PathFont font;
        ImGui::TextColored(c.textMuted.vec4(), "%s", std::filesystem::path(m_path).filename().string().c_str());
    }
    ImGui::PopClipRect();
    ImGui::SetCursorScreenPos({at.x + std::max(room, 0.0f) + 10.0f, at.y});
    if (wide) {
        int which = m_side == View::Code ? 1 : 0;
        if (ui::segmented("##side", kFew, which, m.inputHeight, 74.0f)) m_side = which ? View::Code : View::Settings;
    } else {
        int which = static_cast<int>(m_view);
        if (ui::segmented("##view", kAll, which, m.inputHeight, 68.0f)) m_view = static_cast<View>(which);
    }
    ui::debugRect("flow.views");
    drawAddMenu(ctx);
}

// What's wrong with the files, over whatever's shown.
void FlowPanel::drawNotes(EditorContext& ctx) {
    const ThemeColors& c = colors();
    if (!m_errors.empty()) {
        wrapped(std::format("Some of this graph can't be read, so it isn't changed here. Line {}: {}", m_errors.front().line, m_errors.front().text), c.statusError);
        return;
    }
    if (m_trouble.empty()) return;
    wrapped(m_trouble + ".", c.statusWarning);
    if (!m_byHand) return;
    if (ui::secondaryButton("##overHand", icons::kNetwork, "Write It from the Graph", {192.0f, metrics().inputHeight}, locked(ctx))) save(ctx, "Write the Script", true);
    ui::debugRect("flow.over-hand");
}

void FlowPanel::drawGraph(EditorContext& ctx, ImVec2 size) {
    const flow::Catalog& catalog = ctx.flow.catalog();
    const ThemeColors& c = colors();
    std::vector<NodeCanvas::Box> boxes;
    std::vector<NodeCanvas::Wire> wires;
    for (const Node& n : m_graph.nodes) {
        const NodeKind* k = catalog.find(n.kind);
        NodeCanvas::Box b{.id = n.id, .title = k ? k->title : n.kind, .at = {n.at.x, n.at.y}, .accent = c.wireNumber, .tip = k ? k->hint : std::string()};
        if (k) {
            for (const NodeKind::Input& i : k->inputs) // what's chosen in the node is its second line
                if (i.setting)
                    if (const std::string text = flow::valueOf(n, i).text; !text.empty()) b.line += (b.line.empty() ? "" : ", ") + text;
            if ((k->field || k->api) && b.line.empty() && k->group != "Object") b.line = k->group; // "Play" what
            if (comesTo(*k)) {
                const bool wired = std::ranges::any_of(m_graph.nodes, [&](const Node& o) { return std::ranges::any_of(o.then, [&](const auto& t) { return t.second == n.id; }); });
                b.inputs.push_back({.label = {}, .color = c.wireStep, .wired = wired, .value = {}, .step = true});
            }
            for (const NodeKind::Input* i : pinsIn(*k)) {
                const Type t = flow::typeOf(m_graph, catalog, n, *i);
                NodeCanvas::Pin p{.label = i->title.empty() ? flow::titleOf(i->name) : i->title, .color = colorOf(t), .wired = n.from.contains(i->name), .value = {}};
                if (i->self) p.value = "this";
                else if (!i->needed && (!i->open || n.values.contains(i->name))) p.value = shortText(flow::valueOf(n, *i));
                b.inputs.push_back(std::move(p));
            }
            for (const NodeKind::Way& w : k->ways) b.outputs.push_back({.label = k->ways.size() > 1 ? w.title : std::string(), .color = c.wireStep, .wired = n.then.contains(w.name), .value = {}, .step = true});
            for (const NodeKind::Output& o : k->outputs) b.outputs.push_back({.label = o.title, .color = colorOf(flow::typeOf(m_graph, catalog, n, o)), .wired = true, .value = {}});
            if (k->role == NodeKind::Role::Event) b.accent = c.brand;
            else if (k->role == NodeKind::Role::Step) b.accent = c.wireStep;
            else if (!k->outputs.empty()) b.accent = b.outputs.front().color;
            // Its wires: each belongs to where it ends.
            const int first = comesTo(*k) ? 1 : 0;
            const auto pins = pinsIn(*k);
            for (usize i = 0; i < pins.size(); ++i) {
                const auto from = n.from.find(pins[i]->name);
                if (from == n.from.end()) continue;
                const Node* other = m_graph.find(from->second.node);
                const NodeKind* ok = other ? catalog.find(other->kind) : nullptr;
                const NodeKind::Output* out = ok ? ok->output(from->second.output) : nullptr;
                if (out) wires.push_back({.from = other->id, .output = static_cast<int>(ok->ways.size()) + static_cast<int>(out - ok->outputs.data()), .to = n.id, .input = first + static_cast<int>(i)});
            }
            for (usize w = 0; w < k->ways.size(); ++w)
                if (const auto next = n.then.find(k->ways[w].name); next != n.then.end()) wires.push_back({.from = n.id, .output = static_cast<int>(w), .to = next->second, .input = 0});
        }
        if (!n.note.empty()) b.tip = n.note + (b.tip.empty() ? "" : "\n" + b.tip);
        if (const auto wrong = std::ranges::find(m_script.problems, n.id, &flow::Problem::node); wrong != m_script.problems.end()) {
            b.wrong = true;
            b.tip = wrong->text;
        }
        boxes.push_back(std::move(b));
    }
    drawLive(ctx, boxes, wires);
    const NodeCanvas::Happened did = m_canvas.draw("##canvas", size, boxes, wires, "flow");
    if (const Node* n = did.opened ? m_graph.find(did.opened) : nullptr; n && ctx.flow.nodeFile)
        if (const std::string file = ctx.flow.nodeFile(n->kind); !file.empty()) { // one of one's own: what's in it
            ctx.selectedAsset = file;
            return;
        }
    if (did.opened && ImGui::GetWindowWidth() < kWide) m_view = View::Settings;
    if (did.opened) m_side = View::Settings;
    if (locked(ctx)) { // it can't be changed now, but the game can be told to stop
        if (did.menu && !m_canvas.selected.empty() && ctx.flow.watch) {
            const ImVec2 mouse = ImGui::GetIO().MousePos;
            ui::openMenu("##stopMenu", mouse, mouse);
        }
        if (ui::beginPopup("##stopMenu")) {
            toggleStop(ctx);
            ui::endPopup();
        }
        return;
    }

    if (!did.moved.empty()) {
        for (const int id : did.moved)
            if (Node* n = m_graph.find(id)) n->at = {std::round(n->at.x + did.by.x), std::round(n->at.y + did.by.y)};
        save(ctx, did.moved.size() == 1 ? "Move Node" : "Move Nodes");
    }
    wireUp(ctx, did);
    if (did.loose) { // a wire let go over nothing: a node to put at its end
        m_loose = did.loose;
        askAdd({did.loose->at.x - (did.loose->output ? 0.0f : 172.0f), did.loose->at.y - 40.0f}, true);
    }
    if (did.menu) {
        if (m_canvas.selected.empty()) {
            m_loose.reset();
            askAdd(*did.menu, true);
        } else {
            const ImVec2 mouse = ImGui::GetIO().MousePos;
            ui::openMenu("##nodeMenu", mouse, mouse);
        }
    }
    if (ui::beginPopup("##nodeMenu")) {
        if (ui::menuItem("Duplicate")) duplicateSelected(ctx);
        if (ctx.flow.makeNode && ui::menuItem("Make a Node...")) {
            m_making = m_canvas.selected;
            m_nodeName.clear(), m_whyNot.clear();
        }
        ui::debugRect("flow.make-node");
        if (ui::menuItem("Disconnect")) {
            const Graph before = m_graph;
            for (Node& n : m_graph.nodes) {
                const bool mine = m_canvas.selected.contains(n.id);
                std::erase_if(n.from, [&](const auto& f) { return mine || m_canvas.selected.contains(f.second.node); });
                std::erase_if(n.then, [&](const auto& t) { return mine || m_canvas.selected.contains(t.second); });
            }
            if (!(m_graph == before)) save(ctx, "Disconnect Nodes");
        }
        toggleStop(ctx);
        ui::menuSeparator();
        if (ui::menuItem("Delete", "Del")) removeSelected(ctx);
        ui::endPopup();
    }
    if (ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows)) {
        ctx.panelCommands.remove = [this, &ctx] { removeSelected(ctx); };
        ctx.panelCommands.selectAll = [this] {
            for (const Node& n : m_graph.nodes) m_canvas.selected.insert(n.id);
        };
    }
}

// A wire that was taken off, put on, or both.
void FlowPanel::wireUp(EditorContext& ctx, const NodeCanvas::Happened& did) {
    if (!did.unplugged && !did.wired) return;
    const flow::Catalog& catalog = ctx.flow.catalog();
    const Graph before = m_graph;
    const auto kindOf = [&](int id) { return catalog.find(m_graph.find(id)->kind); };
    if (did.unplugged) {
        const NodeCanvas::Wire& w = *did.unplugged;
        const NodeKind &a = *kindOf(w.from), &b = *kindOf(w.to);
        if (static_cast<usize>(w.output) < a.ways.size()) m_graph.find(w.from)->then.erase(a.ways[static_cast<usize>(w.output)].name);
        else m_graph.find(w.to)->from.erase(pinsIn(b)[static_cast<usize>(w.input - (comesTo(b) ? 1 : 0))]->name);
    }
    if (did.wired) {
        const NodeCanvas::Wire& w = *did.wired;
        const NodeKind &a = *kindOf(w.from), &b = *kindOf(w.to);
        const auto out = static_cast<usize>(w.output);
        const std::string why = out < a.ways.size() ? flow::follow(m_graph, catalog, w.from, a.ways[out].name, w.to)
                                                    : flow::connect(m_graph, catalog, w.from, a.outputs[out - a.ways.size()].name, w.to, pinsIn(b)[static_cast<usize>(w.input - (comesTo(b) ? 1 : 0))]->name);
        if (!why.empty()) {
            m_graph = before;
            tell(why);
        }
    }
    if (!(m_graph == before)) save(ctx, did.wired ? "Connect Nodes" : "Disconnect Nodes");
}

void FlowPanel::removeSelected(EditorContext& ctx) {
    if (locked(ctx) || m_canvas.selected.empty()) return;
    const usize before = m_graph.nodes.size();
    for (const int id : std::set<int>(m_canvas.selected)) m_graph.remove(id);
    save(ctx, before - m_graph.nodes.size() == 1 ? "Delete Node" : "Delete Nodes");
}

void FlowPanel::duplicateSelected(EditorContext& ctx) {
    const std::map<int, int> made = flow::duplicate(m_graph, m_canvas.selected);
    if (made.empty()) return;
    m_canvas.selected.clear();
    for (const auto& [from, to] : made) m_canvas.selected.insert(to);
    save(ctx, made.size() == 1 ? "Duplicate Node" : "Duplicate Nodes");
}

void FlowPanel::askAdd(ImVec2 at, bool atMouse) {
    m_addAt = at;
    m_search[0] = '\0';
    m_focusSearch = true;
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    if (atMouse) ui::openMenu("##addNode", mouse, mouse);
    else ui::openMenu("##addNode");
}

void FlowPanel::add(EditorContext& ctx, const NodeKind& kind, const std::string& variable) {
    const flow::Catalog& catalog = ctx.flow.catalog();
    const int id = m_graph.add(kind.id, {std::round(m_addAt.x), std::round(m_addAt.y)});
    if (!variable.empty()) m_graph.find(id)->values["variable"] = Value::of(variable);
    if (m_loose) {
        const Node* other = m_graph.find(m_loose->node);
        const NodeKind* k = other ? catalog.find(other->kind) : nullptr;
        const auto pin = static_cast<usize>(m_loose->pin);
        if (k && m_loose->output && pin < k->ways.size()) {
            const auto after = other->then.find(k->ways[pin].name); // what came next comes after the new one
            const int next = after == other->then.end() ? 0 : after->second;
            flow::follow(m_graph, catalog, other->id, k->ways[pin].name, id);
            if (next && !kind.ways.empty()) flow::follow(m_graph, catalog, id, kind.ways.back().name, next);
        } else if (k && m_loose->output) {
            const NodeKind::Output& out = k->outputs[pin - k->ways.size()];
            if (const auto* in = flow::inputFor(kind, flow::typeOf(m_graph, catalog, *other, out))) flow::connect(m_graph, catalog, other->id, out.name, id, in->name);
        } else if (k && comesTo(*k) && pin == 0) {
            if (!kind.ways.empty()) flow::follow(m_graph, catalog, id, kind.ways.front().name, other->id);
        } else if (k) {
            const NodeKind::Input& in = *pinsIn(*k)[pin - (comesTo(*k) ? 1 : 0)];
            if (const auto* out = flow::outputFor(kind, flow::typeOf(m_graph, catalog, *other, in))) flow::connect(m_graph, catalog, id, out->name, other->id, in.name);
        }
        m_loose.reset();
    }
    m_canvas.selected = {id};
    m_canvas.show(id);
    save(ctx, "Add " + kind.title);
    ImGui::CloseCurrentPopup();
}

// What it should do instead, in one's own words: Assist answers with a Proposal (D-431). The graph is sent only by this.
void FlowPanel::drawAsk(EditorContext& ctx) {
    const ThemeMetrics& m = metrics();
    ImGui::BeginDisabled(locked(ctx));
    if (ui::iconButton("##ask", icons::kSparkles, m.inputHeight, "Change it with AI: say what it should do", false, true)) ImGui::OpenPopup("##askAssist");
    ui::debugRect("flow.ask");
    ImGui::EndDisabled();
    if (!ui::beginPopup("##askAssist", 320.0f)) return;
    wrapped("What should this graph do?", colors().textSecondary);
    char text[512];
    std::snprintf(text, sizeof text, "%s", m_asking.c_str());
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    ImGui::SetNextItemWidth(-FLT_MIN);
    const bool enter = ImGui::InputTextWithHint("##wanted", "Such as: wait a second first", text, sizeof text, ImGuiInputTextFlags_EnterReturnsTrue);
    m_asking = text;
    ui::debugRect("flow.ask-text");
    wrapped("You see the change before it's made.", colors().textMuted);
    const bool send = ui::primaryButton("##send", icons::kSparkles, "Ask Assist", {110.0f, m.inputHeight}) || enter;
    ui::debugRect("flow.ask-send");
    if (send && m_asking.find_first_not_of(' ') != std::string::npos) {
        flush(ctx);
        if (const std::string why = ctx.flow.ask(m_path, flow::write(m_graph), m_asking); !why.empty()) tell(why);
        else m_asking.clear();
        ImGui::CloseCurrentPopup();
    }
    ui::endPopup();
}

// Its name, and then the selected nodes are one, in a file of its own.
void FlowPanel::drawMakeNode(EditorContext& ctx) {
    constexpr const char* kTitle = "Make a Node";
    if (!m_making.empty() && !ImGui::IsPopupOpen(kTitle)) ImGui::OpenPopup(kTitle);
    ImGui::SetNextWindowSize({380.0f, 0.0f});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {16.0f, 14.0f});
    const bool visible = ui::beginDialog(kTitle, nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings, false);
    ImGui::PopStyleVar();
    if (!visible) return;
    wrapped("The selected nodes become one that every graph of this project can use. It's a file beside this one.", colors().textSecondary);
    ImGui::Dummy({0.0f, 4.0f});
    char name[128];
    std::snprintf(name, sizeof name, "%s", m_nodeName.c_str());
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
    const bool enter = ImGui::InputTextWithHint("##name", "Its name, such as Bounce", name, sizeof name, ImGuiInputTextFlags_EnterReturnsTrue);
    m_nodeName = name;
    ui::debugRect("flow.node-name");
    if (!m_whyNot.empty()) wrapped(m_whyNot, colors().statusError);
    ImGui::Dummy({0.0f, 4.0f});
    const float h = metrics().inputHeight;
    const bool make = ui::primaryButton("##make", nullptr, "Make", {110.0f, h}) || enter;
    ui::debugRect("flow.node-make");
    ImGui::SameLine();
    const bool cancel = ui::secondaryButton("##cancel", nullptr, "Cancel", {110.0f, h}) || ImGui::IsKeyPressed(ImGuiKey_Escape, false);
    if (make) m_whyNot = ctx.flow.makeNode(m_path, m_graph, m_making, m_nodeName);
    if (cancel || (make && m_whyNot.empty())) {
        m_making.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
    if (make && m_making.empty()) {
        m_revision = revisionOf(ctx, m_path);
        rewrite(ctx);
        if (!m_graph.nodes.empty()) select(m_graph.nodes.back().id);
    }
}

void FlowPanel::drawAddMenu(EditorContext& ctx) {
    if (!ui::beginPopup("##addNode", 250.0f)) return;
    const flow::Catalog& catalog = ctx.flow.catalog();
    const Node* other = m_loose ? m_graph.find(m_loose->node) : nullptr;
    const NodeKind* from = other ? catalog.find(other->kind) : nullptr;
    // Only what the loose wire can go to.
    enum class Wants : u8 { Anything, Step, Before, Takes, Gives } wants = Wants::Anything;
    Type type = Type::Any;
    if (from) {
        const auto pin = static_cast<usize>(m_loose->pin);
        if (m_loose->output) {
            wants = pin < from->ways.size() ? Wants::Step : Wants::Takes;
            if (wants == Wants::Takes) type = flow::typeOf(m_graph, catalog, *other, from->outputs[pin - from->ways.size()]);
        } else {
            wants = comesTo(*from) && pin == 0 ? Wants::Before : Wants::Gives;
            if (wants == Wants::Gives) type = flow::typeOf(m_graph, catalog, *other, *pinsIn(*from)[pin - (comesTo(*from) ? 1 : 0)]);
        }
    }
    const auto fits = [&](const NodeKind& k) {
        switch (wants) {
        case Wants::Anything: return true;
        case Wants::Step: return comesTo(k);
        case Wants::Before: return !k.ways.empty();
        case Wants::Takes: return flow::inputFor(k, type) != nullptr;
        case Wants::Gives: return flow::outputFor(k, type) != nullptr;
        }
        return true;
    };
    const auto item = [&](const NodeKind& k, const std::string& label) {
        const bool chosen = ui::menuItem(label.c_str());
        ui::debugRect("flow.add." + k.id);
        if (!k.hint.empty() && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", k.hint.c_str());
        return chosen;
    };
    const auto variableItems = [&](std::string_view wanted) {
        for (const flow::Variable& v : m_graph.variables) {
            if (!wanted.empty() && lower(v.name).find(wanted) == std::string::npos) continue;
            for (const char* id : {"get", "set"}) {
                const NodeKind& k = *catalog.find(id);
                const bool gives = id[0] == 'g';
                if (!fits(k) || (gives ? wants == Wants::Gives && !flow::fits(v.type, type) && type != Type::Any : wants == Wants::Takes && !flow::fits(type, v.type) && type != Type::Any)) continue;
                const std::string label = gives ? v.name : "Set " + v.name;
                if (ui::menuItem(label.c_str())) return add(ctx, k, v.name);
                ui::debugRect(std::format("flow.add.{}.{}", id, v.name));
            }
        }
    };
    if (m_focusSearch) {
        ImGui::SetKeyboardFocusHere();
        m_focusSearch = false;
    }
    ui::searchField("##search", m_search, sizeof m_search, "Search nodes", 238.0f, metrics().inputHeight);
    ui::debugRect("flow.add-search");
    const std::string wanted = lower(m_search);
    const NodeKind* chosen = nullptr;
    if (wanted.empty()) {
        // Flow's own at the top; the script API and the components have a menu each.
        const auto place = [](const NodeKind& k) { return k.field ? 2 : k.api ? 1 : 0; };
        const auto groups = [&](int which) {
            std::vector<std::string_view> list;
            for (const NodeKind& k : catalog.kinds())
                if (place(k) == which && fits(k) && std::ranges::find(list, k.group) == list.end()) list.push_back(k.group);
            if (which) std::ranges::sort(list);
            return list;
        };
        const auto menus = [&](int which) {
            for (const std::string_view g : groups(which)) {
                if (!ui::beginMenu(std::string(g).c_str())) continue;
                if (which == 0 && g == "Variables") {
                    variableItems({});
                    if (!m_graph.variables.empty()) ui::menuSeparator();
                }
                for (const NodeKind& k : catalog.kinds())
                    if (place(k) == which && k.group == g && fits(k) && item(k, k.title)) chosen = &k;
                ui::endMenu();
            }
        };
        menus(0);
        ui::menuSeparator();
        if (ui::beginMenu("Script Functions", !groups(1).empty())) {
            menus(1);
            ui::endMenu();
        }
        if (ui::beginMenu("Components", !groups(2).empty())) {
            menus(2);
            ui::endMenu();
        }
    } else {
        variableItems(wanted);
        // Those whose name starts so first, then those that have it anywhere, then a group's, then those that say it. Flow's own before others.
        std::vector<std::pair<int, const NodeKind*>> found;
        for (const NodeKind& k : catalog.kinds()) {
            if (!fits(k)) continue;
            const std::string title = lower(k.title), whole = lower(k.group + " " + k.title);
            const int rank = title.starts_with(wanted) ? 0 : title.find(wanted) != std::string::npos ? 1 : whole.find(wanted) != std::string::npos ? 2 : lower(k.hint).find(wanted) != std::string::npos ? 3 : 4;
            if (rank < 4) found.emplace_back(rank * 2 + (k.api || k.field ? 1 : 0), &k);
        }
        std::ranges::stable_sort(found, {}, &std::pair<int, const NodeKind*>::first);
        if (found.empty()) ImGui::TextColored(colors().textMuted.vec4(), "No node is called that");
        const bool enter = ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false);
        if (enter && !found.empty()) chosen = found.front().second;
        for (usize i = 0; i < std::min<usize>(found.size(), 14); ++i) {
            const NodeKind& k = *found[i].second;
            ImGui::PushID(k.id.c_str());
            if (item(k, k.api || k.field ? k.title + "  (" + k.group + ")" : k.title)) chosen = &k;
            ImGui::PopID();
        }
    }
    if (chosen) add(ctx, *chosen);
    ui::endPopup();
}

void FlowPanel::drawSettings(EditorContext& ctx) {
    drawProblems(ctx);
    ImGui::BeginDisabled(locked(ctx));
    Node* n = m_canvas.selected.size() == 1 ? m_graph.find(*m_canvas.selected.begin()) : nullptr;
    if (n) {
        ImGui::PushID(n->id);
        if (const NodeKind* k = ctx.flow.catalog().find(n->kind)) drawNode(ctx, *n, *k);
        else wrapped(std::format("There's no node \"{}\" in this version.", n->kind), colors().statusError);
        ImGui::PopID();
    } else if (m_canvas.selected.size() > 1) {
        heading(std::format("{} nodes", m_canvas.selected.size()).c_str());
    } else {
        drawVariables(ctx);
    }
    ImGui::EndDisabled();
    ImGui::Dummy({0.0f, 8.0f});
}

void FlowPanel::drawProblems(EditorContext& ctx) {
    if (m_script.problems.empty()) return;
    const ThemeColors& c = colors();
    wrapped(m_script.problems.size() == 1 ? "This keeps the graph from writing its script:" : "These keep the graph from writing its script:", c.textSecondary);
    for (usize i = 0; i < m_script.problems.size(); ++i) {
        const flow::Problem& p = m_script.problems[i];
        const Node* n = m_graph.find(p.node);
        const NodeKind* k = n ? ctx.flow.catalog().find(n->kind) : nullptr;
        const ImVec2 at = ImGui::GetCursorScreenPos();
        wrapped((k ? k->title + ": " : std::string()) + p.text, c.statusError);
        const ImVec2 after = ImGui::GetCursorScreenPos();
        if (!n) continue;
        ImGui::SetCursorScreenPos(at);
        ImGui::PushID(static_cast<int>(i));
        const bool pressed = ImGui::InvisibleButton("##problem", {std::max(ImGui::GetContentRegionAvail().x, 1.0f), std::max(after.y - at.y, 1.0f)});
        ui::debugRect(std::format("flow.problem.{}", i));
        if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        ImGui::PopID();
        ImGui::SetCursorScreenPos(after);
        ImGui::Dummy({0.0f, 0.0f});
        if (pressed) return select(p.node); // what's wrong is another list then
    }
}

// The selected node: what it does, and its values that nothing is connected to.
void FlowPanel::drawNode(EditorContext& ctx, Node& n, const NodeKind& k) {
    heading(k.title.c_str());
    if (!k.hint.empty()) wrapped(k.hint, colors().textMuted);
    ImGui::Dummy({0.0f, 2.0f});
    for (const NodeKind::Input& i : k.inputs) {
        ImGui::PushID(i.name.c_str());
        drawInput(ctx, n, k, i);
        ui::debugRect("flow.input." + i.name);
        ImGui::PopID();
    }
    if (textRow("Note", n.note, "why it's here", "Written over its line in the script")) m_change = "Change Note";
    ui::debugRect("flow.note");
}

void FlowPanel::drawInput(EditorContext& ctx, Node& n, const NodeKind& k, const NodeKind::Input& i) {
    const std::string label = i.title.empty() ? flow::titleOf(i.name) : i.title;
    const auto changed = [&] { m_change = "Change " + label; };
    if (n.from.contains(i.name)) return inspector::readonlyRow(label.c_str(), nullptr, "Connected");
    if (i.self) return inspector::readonlyRow(label.c_str(), nullptr, "This object");
    if (i.needed) return inspector::readonlyRow(label.c_str(), nullptr, "Connect something");
    Value v = flow::valueOf(n, i);
    const auto put = [&] { // what it starts as isn't written
        if (v == i.value && !i.open) n.values.erase(i.name);
        else n.values[i.name] = v;
        changed();
    };
    // One of a few.
    const auto names = [&](const std::vector<std::string>& list) {
        inspector::propertyLabel(label.c_str());
        if (nameCombo("##name", v.text, list, i.open ? "None" : nullptr, ImGui::GetContentRegionAvail().x)) {
            v.type = Type::Text;
            if (i.open && v.text.empty()) n.values.erase(i.name), changed();
            else put();
        }
    };
    if (n.kind == "node_input" && i.name != "name") {
        const Type is = flow::typeOf(m_graph, ctx.flow.catalog(), n, ctx.flow.catalog().find(n.kind)->outputs.front());
        if (i.name == "type") {
            Type want = is;
            if (typeRow(label.c_str(), want, {Type::Number, Type::Text, Type::Bool, Type::Vector, Type::Color, Type::Object, Type::Objects})) {
                n.values["type"] = Value::of(std::string(flow::typeId(want)));
                n.values.erase("value");
                changed();
            }
        } else if (is != Type::Object && is != Type::Objects) {
            if (v.type != is) v = flow::blank(is);
            if (valueRow(label.c_str(), v, {})) put();
        }
        return;
    }
    if (!i.choices.empty()) return names(i.choices);
    if (i.name == "variable" && i.setting) {
        std::vector<std::string> list;
        for (const flow::Variable& var : m_graph.variables) list.push_back(var.name);
        if (list.empty()) return inspector::readonlyRow(label.c_str(), nullptr, "This graph has none yet");
        const std::string was = v.text;
        names(list);
        const flow::Variable *a = m_graph.variable(was), *b = m_graph.variable(v.text);
        if (was != v.text && n.kind == "set" && (!a || !b || a->type != b->type)) n.values.erase("value"); // of another type
        return;
    }
    if (n.kind == "run" && i.name == "name") {
        std::vector<std::string> list;
        for (const Node& o : m_graph.nodes)
            if (const NodeKind* f = o.kind == "function" ? ctx.flow.catalog().find(o.kind) : nullptr) list.push_back(flow::valueOf(o, *f->input("name")).text);
        if (list.empty()) return inspector::readonlyRow(label.c_str(), nullptr, "This graph has none yet");
        return names(list);
    }
    if (n.kind == "action_pressed" && ctx.project && !ctx.project->inputActions.empty()) {
        std::vector<std::string> list;
        for (const auto& a : ctx.project->inputActions) list.push_back(a.name);
        return names(list);
    }
    if (const auto asset = k.group == "Audio" && i.name == "path" ? assets::AssetType::Audio : i.name == "prefab" ? assets::AssetType::Prefab : assets::AssetType::Unknown; asset != assets::AssetType::Unknown && i.type == Type::Text) {
        if (inspector::assetField(ctx, label.c_str(), v.text, asset)) put();
        return;
    }
    Type type = flow::typeOf(m_graph, ctx.flow.catalog(), n, i);
    const bool free = i.type == Type::Any && n.kind != "set" && std::ranges::none_of(k.inputs, [&](const NodeKind::Input& o) { return o.type == Type::Any && n.from.contains(o.name); });
    if (free) { // nothing connected says what it is
        Type want = n.values.contains(i.name) ? v.type : type == Type::Any ? Type::Nothing : type;
        if (typeRow((label + " is").c_str(), want, {Type::Nothing, Type::Number, Type::Text, Type::Bool, Type::Vector})) {
            for (const NodeKind::Input& o : k.inputs)
                if (o.type == Type::Any && (o.name == i.name || (n.values.contains(o.name) && n.values[o.name].type != want))) n.values.erase(o.name);
            if (want != Type::Nothing) n.values[i.name] = flow::blank(want);
            return changed();
        }
        if (want == Type::Nothing || !n.values.contains(i.name)) return;
        type = want;
    }
    if (type == Type::Any || type == Type::Object || type == Type::Objects || type == Type::Nothing) return inspector::readonlyRow(label.c_str(), nullptr, "Connect something");
    if (i.open && !free) {
        if (type == Type::Text) { // empty: left out
            v.type = Type::Text;
            if (textRow(label.c_str(), v.text, "left out")) {
                if (v.text.empty()) n.values.erase(i.name), changed();
                else put();
            }
            return;
        }
        bool on = n.values.contains(i.name);
        if (switchRow((label + "?").c_str(), on, "Off: it's left out")) {
            if (on) n.values[i.name] = i.value.type == type ? i.value : flow::blank(type);
            else n.values.erase(i.name);
            changed();
        }
        if (!on) return;
    }
    if (v.type != type) v = flow::blank(type);
    if (valueRow(label.c_str(), v, {})) put();
}

// Nothing selected: what the graph remembers.
void FlowPanel::drawVariables(EditorContext& ctx) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    heading("Variables");
    if (m_graph.variables.empty()) wrapped("What the graph remembers: a speed, a score, whether a door is open.", c.textMuted);
    usize gone = SIZE_MAX;
    for (usize i = 0; i < m_graph.variables.size(); ++i) {
        flow::Variable& v = m_graph.variables[i];
        ImGui::PushID(static_cast<int>(i));
        std::string name = v.name;
        inspector::propertyLabel("Name");
        if (textField("##name", name, ImGui::GetContentRegionAvail().x - m.inputHeight - 4.0f, "name") && name != v.name) {
            const std::string was = v.name;
            if (flow::renameVariable(m_graph, was, name) != was) m_change = "Rename Variable";
        }
        ui::debugRect(std::format("flow.variable.{}.name", i));
        ImGui::SameLine(0.0f, 4.0f);
        if (ui::iconButton("##remove", icons::kTrash, m.inputHeight, "Delete it", false, true)) gone = i;
        Type type = v.type;
        if (typeRow("Is", type, {Type::Number, Type::Text, Type::Bool, Type::Vector, Type::Color, Type::Object})) {
            flow::setVariableType(m_graph, v, type);
            m_change = "Change Variable's Type";
        }
        if (v.type == Type::Object) inspector::readonlyRow("Starts as", nullptr, "None");
        else if (v.max > v.min ? valueRow("Starts as", v.value, {}, v.min, v.max, v.step) : valueRow("Starts as", v.value, {})) m_change = "Change Variable";
        ui::debugRect(std::format("flow.variable.{}.value", i));
        if (v.type != Type::Object && v.type != Type::Color) {
            if (switchRow("In Inspector", v.shown, "Each object can have its own")) m_change = "Change Variable";
            ui::debugRect(std::format("flow.variable.{}.shown", i));
        }
        if (v.shown) {
            if (textRow("Tooltip", v.hint, "what it does", "Shown in the Inspector")) m_change = "Change Tooltip";
            if (v.type == Type::Number) {
                bool range = v.max > v.min;
                if (switchRow("Slider", range, "Between two values, in the Inspector")) {
                    v.min = 0.0, v.max = range ? std::max(10.0, v.value.number) : 0.0, v.step = 0.0;
                    m_change = "Change Variable";
                }
                if (range) {
                    Value lo = Value::of(v.min), hi = Value::of(v.max);
                    if (valueRow("From", lo, {}) && lo.number < v.max) v.min = lo.number, m_change = "Change Limits";
                    if (valueRow("To", hi, {}) && hi.number > v.min) v.max = hi.number, m_change = "Change Limits";
                }
            }
        }
        ImGui::Dummy({0.0f, 4.0f});
        inspector::sectionDivider();
        ImGui::PopID();
    }
    if (ui::secondaryButton("##addVariable", icons::kPlus, "Variable", {96.0f, m.inputHeight})) {
        flow::Variable v;
        v.name = flow::freeVariableName(m_graph, "speed");
        v.value = Value::of(0.0);
        m_graph.variables.push_back(std::move(v));
        save(ctx, "Add Variable");
    }
    ui::debugRect("flow.add-variable");
    if (gone < m_graph.variables.size()) { // nodes that name it say what's missing
        m_graph.variables.erase(m_graph.variables.begin() + static_cast<std::ptrdiff_t>(gone));
        save(ctx, "Delete Variable");
    }
    ImGui::Dummy({0.0f, 6.0f});
    wrapped("Select a node to change it. Drag from a pin to connect it, or let go over nothing to add a node there. Shift and drag selects several.", c.textMuted);
}

// The script, colored. A click on a line selects the node it's from, and the selected nodes' lines are marked.
void FlowPanel::drawCode(EditorContext& ctx) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const CodePalette& k = codeColors(); // as in the Code panel
    ImGui::BeginGroup();
    const std::filesystem::path file = ctx.flow.look ? ctx.flow.look(m_path, m_graph).script : std::filesystem::path();
    if (ui::secondaryButton("##openCode", icons::kFileCode, "Open", {76.0f, m.inputHeight}, file.empty() || !ctx.openFile)) ctx.openFile(file.string());
    ImGui::SameLine(0.0f, 6.0f);
    if (ui::secondaryButton("##copyCode", icons::kCopy, "Copy", {76.0f, m.inputHeight})) ImGui::SetClipboardText(m_script.text.c_str());
    ImGui::SameLine(0.0f, 10.0f);
    ImGui::AlignTextToFramePadding();
    if (m_script.problems.empty()) {
        ui::PathFont font;
        ImGui::TextColored(c.textMuted.vec4(), "%s", m_copy ? "What runs while it's watched" : flow::isNode(m_graph) ? (m_graph.nodes.end() != std::ranges::find(m_graph.nodes, "node_start", &Node::kind) ? "What this node does" : "Only values: they're in the scripts of what uses it") : file.filename().string().c_str());
    } else {
        ImGui::TextColored(c.statusError.vec4(), "%s", "Not written: see Settings");
    }
    ImGui::PushStyleColor(ImGuiCol_ChildBg, k.background.vec4());
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, m.radiusButton);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {10.0f, 8.0f});
    ImGui::BeginChild("##code", {0.0f, 0.0f}, ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_HorizontalScrollbar);
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
    ImFont* font = fonts().code;
    const float fs = m.fontCaption + 1.0f, letter = ui::textSize(font, fs, "0").x, row = std::round(fs * 1.55f);
    const ImVec2 at = ImGui::GetCursorScreenPos();
    usize longest = 0;
    for (const std::string& l : m_lines) longest = std::max(longest, l.size());
    const float gutter = letter * 4.0f, width = std::max(gutter + static_cast<float>(longest) * letter, ImGui::GetContentRegionAvail().x);
    const bool pressed = ImGui::InvisibleButton("##lines", {width, std::max(row * static_cast<float>(m_lines.size()), 1.0f)});
    ui::debugRect("flow.code");
    const bool over = ImGui::IsItemHovered();
    const int under = over ? static_cast<int>((ImGui::GetIO().MousePos.y - at.y) / row) + 1 : 0;
    if (pressed && m_script.nodeAt(under)) {
        m_shownNode = m_script.nodeAt(under); // its lines are here
        m_canvas.selected = {m_shownNode};
        m_canvas.show(m_shownNode);
    } else if (pressed) {
        m_canvas.selected.clear();
    }
    const int one = m_canvas.selected.size() == 1 ? *m_canvas.selected.begin() : 0;
    if (one != m_shownNode && !ImGui::IsWindowAppearing()) { // selected in the graph: its first line comes into view, once there's something to scroll
        m_shownNode = one;
        const auto line = std::ranges::find(m_script.nodes, one);
        if (one && line != m_script.nodes.end()) {
            const float y = static_cast<float>(line - m_script.nodes.begin()) * row;
            if (y < ImGui::GetScrollY() || y > ImGui::GetScrollY() + ImGui::GetWindowHeight() - row * 3.0f) ImGui::SetScrollY(std::max(0.0f, y - ImGui::GetWindowHeight() * 0.35f));
        }
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 lo = ImGui::GetWindowPos(), hi{lo.x + ImGui::GetWindowWidth(), lo.y + ImGui::GetWindowHeight()};
    for (usize i = 0; i < m_lines.size(); ++i) {
        const float y = at.y + row * static_cast<float>(i);
        if (y + row < lo.y || y > hi.y) continue;
        const int number = static_cast<int>(i) + 1, node = m_script.nodeAt(number);
        if (node && m_canvas.selected.contains(node)) dl->AddRectFilled({lo.x, y}, {hi.x, y + row}, k.selection.u32());
        else if (number == under && node) dl->AddRectFilled({lo.x, y}, {hi.x, y + row}, k.line.u32());
        const float ty = y + (row - fs) * 0.5f;
        const std::string digits = std::to_string(number);
        ui::drawText(dl, font, fs, {at.x + letter * (3.0f - static_cast<float>(digits.size())), ty}, k.lineNumber.u32(), digits);
        const std::string& line = m_lines[i];
        const auto part = [&](int a, int b, const Color& color) {
            if (b > a) dl->AddText(font, fs, {at.x + gutter + letter * static_cast<float>(a), ty}, color.u32(), line.data() + a, line.data() + b);
        };
        int done = 0;
        for (const CodeSpan& s : m_colors.of(m_lines, static_cast<int>(i))) {
            part(done, s.from, k.text);
            part(s.from, s.to, CodePanel::tokenColor(s.token));
            done = s.to;
        }
        part(done, static_cast<int>(line.size()), k.text);
        ui::debugRect(std::format("flow.code.{}", number), {at.x + gutter, y}, {at.x + gutter + letter * static_cast<float>(line.size()), y + row});
    }
    ImGui::EndChild();
    ImGui::EndGroup();
}

} // namespace ayana::editor
