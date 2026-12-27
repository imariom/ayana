#include "MaterialGraphPanel.h"
#include "AnimatorFields.h"
#include "InspectorFields.h"

#include "../app/Fonts.h"
#include "../app/Icons.h"
#include "../app/Widgets.h"

#include <ayana/assets/AssetDatabase.h>
#include <ayana/core/Log.h>
#include <ayana/render/MaterialCache.h>
#include <ayana/render/TextureCache.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <format>
#include <map>

namespace ayana::editor {

using Kind = ShaderNodeKind;
using Holds = Kind::Holds;
using Node = ShaderGraph::Node;

namespace {
constexpr float kSide = 290.0f, kWide = 720.0f;

u64 revisionOf(EditorContext& ctx, const std::string& path) {
    const assets::AssetInfo* a = ctx.assets ? ctx.assets->find(path) : nullptr;
    return a ? a->revision : 0;
}

const Color& colorOf(int width) {
    const ThemeColors& c = colors();
    return width == 1 ? c.wireNumber : width == 2 ? c.wirePair : width == 3 ? c.wireColor : c.wireFour;
}

std::string valueText(const math::vec4& v, int width) {
    std::string out = std::format("{:.3g}", v.x);
    for (int i = 1; i < width; ++i) out += std::format(", {:.3g}", (&v.x)[i]);
    return out;
}
std::string hexText(const math::vec4& v) {
    const auto byte = [](float f) { return static_cast<int>(std::lround(std::clamp(f, 0.0f, 1.0f) * 255.0f)); };
    return std::format("#{:02X}{:02X}{:02X}", byte(v.x), byte(v.y), byte(v.z));
}

std::string lower(std::string_view s) {
    std::string out(s);
    std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

void heading(const char* text) {
    ImGui::Dummy({0.0f, 6.0f});
    ui::text(text, fonts().semibold, metrics().fontUi, colors().textPrimary.u32());
    ImGui::Dummy({0.0f, 2.0f});
}
void wrapped(const std::string& text, const Color& color) {
    ImGui::PushStyleColor(ImGuiCol_Text, color.vec4());
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted(text.c_str());
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
}
// A text row; true when it's done.
bool textRow(const char* label, std::string& value, const char* hint, std::string_view tooltip = {}) {
    ImGui::PushID(label);
    inspector::propertyLabel(label, tooltip);
    const bool done = textField("##text", value, ImGui::GetContentRegionAvail().x, hint);
    ImGui::PopID();
    return done;
}
bool switchRow(const char* label, bool& value, std::string_view tooltip = {}) {
    ImGui::PushID(label);
    inspector::propertyLabel(label, tooltip);
    const bool changed = ui::checkboxField("##on", value);
    ImGui::PopID();
    return changed;
}
} // namespace

MaterialGraphPanel::MaterialGraphPanel() : Panel("MaterialGraph", "Material Graph", icons::kNetwork) { open = false; }

bool MaterialGraphPanel::locked(const EditorContext& ctx) const { return m_edited || !m_errors.empty() || ctx.playing || !ctx.assetOps.writeText; }

void MaterialGraphPanel::tell(std::string notice) {
    m_notice = std::move(notice);
    m_noticeUntil = ImGui::GetTime() + 4.0;
}

void MaterialGraphPanel::follow(EditorContext& ctx) {
    if (ctx.selectedAsset == m_lastAsset) return;
    m_lastAsset = ctx.selectedAsset;
    std::string path = m_lastAsset;
    if (path.ends_with(".material") && ctx.materials)
        if (const render::GpuMaterial* m = ctx.materials->get(path)) path = m->asset.shader;
    if (path == m_path || !path.ends_with(".shader")) return;
    if (const auto text = readAsset(ctx, path); !text || !readShaderGraph(*text)) return; // one without a graph: the last stays
    flush(ctx);
    m_path = path;
    m_revision = ~0ull;
    m_canvas.selected.clear();
    m_canvas.showAll();
    if (m_view == View::Settings) m_view = View::Graph;
}

bool MaterialGraphPanel::reload(EditorContext& ctx) {
    const u64 revision = revisionOf(ctx, m_path);
    if (revision == m_revision) return true;
    const auto text = readAsset(ctx, m_path);
    auto file = text ? readShaderGraph(*text) : std::nullopt;
    if (!file) return false;
    m_revision = revision;
    m_text = *text;
    m_graph = std::move(file->graph);
    m_errors = std::move(file->errors);
    m_edited = file->edited;
    m_change.clear();
    m_problems.clear();
    shaderGraphCode(m_graph, m_problems);
    return true;
}

void MaterialGraphPanel::save(EditorContext& ctx, const std::string& what) {
    m_change.clear();
    m_problems.clear();
    m_text = writeShaderGraph(m_graph, m_problems);
    const std::string name = std::format("{} in {}", what, std::filesystem::path(m_path).filename().string());
    if (const std::string e = ctx.assetOps.writeText(m_path, m_text, name); !e.empty()) log::error("{}", e);
    m_revision = revisionOf(ctx, m_path);
}

void MaterialGraphPanel::flush(EditorContext& ctx) {
    if (!m_change.empty() && !m_path.empty() && !locked(ctx)) save(ctx, std::string(m_change));
    m_change.clear();
}

void MaterialGraphPanel::draw(EditorContext& ctx) {
    if (!m_change.empty() && !ImGui::IsAnyItemActive()) flush(ctx);
    follow(ctx);
    if (m_path.empty() || !reload(ctx)) {
        const int pressed = ui::emptyState(icon(), m_path.empty() ? "No material graph open" : "This shader has no graph now",
                                           "Select a graph in Assets, or a material that's drawn by one.", {{"##newGraph", icons::kPlus, "New Material Graph"}});
        if (pressed == 0 && ctx.assetOps.newShaderGraph)
            if (std::string p = ctx.assetOps.newShaderGraph(ctx.currentAssetFolder); !p.empty()) ctx.selectedAsset = p;
        return;
    }
    const bool wide = ImGui::GetContentRegionAvail().x >= kWide;
    if (wide && m_view == View::Settings) m_view = View::Graph;
    drawTop(ctx, wide);
    drawNotes(ctx);
    if (m_view == View::Code) return drawCode(ctx);
    if (m_view == View::Graph) drawGraph(ctx, {ImGui::GetContentRegionAvail().x - (wide ? kSide + 10.0f : 0.0f), ImGui::GetContentRegionAvail().y});
    if (wide) ImGui::SameLine(0.0f, 10.0f);
    if (wide || m_view == View::Settings) {
        ImGui::BeginChild("##side");
        drawSettings(ctx);
        ImGui::EndChild();
    }
}

void MaterialGraphPanel::drawTop(EditorContext& ctx, bool wide) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    static constexpr const char* kFew[] = {"Graph", "Code"};
    static constexpr const char* kAll[] = {"Graph", "Settings", "Code"};
    static constexpr View kFewViews[] = {View::Graph, View::Code};
    static constexpr View kAllViews[] = {View::Graph, View::Settings, View::Code};
    const std::span<const char* const> labels = wide ? std::span<const char* const>(kFew) : std::span<const char* const>(kAll);
    const std::span<const View> views = wide ? std::span<const View>(kFewViews) : std::span<const View>(kAllViews);
    int at = static_cast<int>(std::ranges::find(views, m_view) - views.begin());
    if (ui::segmented("##view", labels, at, m.inputHeight, 68.0f)) m_view = views[static_cast<usize>(at)];
    ui::debugRect("material-graph.views");
    ImGui::SameLine(0.0f, 10.0f);
    if (m_view == View::Graph) {
        if (ui::secondaryButton("##add", icons::kPlus, "Node", {74.0f, m.inputHeight}, locked(ctx))) {
            m_loose.reset();
            m_addAt = {m_canvas.middle().x - 86.0f, m_canvas.middle().y};
            m_search[0] = '\0';
            m_focusSearch = true;
            ui::openMenu("##addNode");
        }
        ui::debugRect("material-graph.add");
        ImGui::SameLine(0.0f, 4.0f);
        if (ui::iconButton("##fit", icons::kMaximize, m.inputHeight, "Show all of it", false, true)) m_canvas.showAll();
        ImGui::SameLine(0.0f, 10.0f);
    }
    ImGui::AlignTextToFramePadding();
    if (!m_notice.empty() && ImGui::GetTime() < m_noticeUntil) ImGui::TextColored(c.statusWarning.vec4(), "%s", m_notice.c_str());
    else {
        ui::PathFont font;
        ImGui::TextColored(c.textMuted.vec4(), "%s", std::filesystem::path(m_path).filename().string().c_str());
    }
    drawAddMenu(ctx);
}

// What's wrong, over whatever's shown.
void MaterialGraphPanel::drawNotes(EditorContext& ctx) {
    const ThemeColors& c = colors();
    const float h = metrics().inputHeight;
    if (!m_errors.empty()) {
        wrapped(std::format("Some of this graph can't be read, so it isn't changed here: {}", m_errors.front()), c.statusError);
    } else if (m_edited) {
        wrapped("The code was changed by hand, so it isn't what the graph draws. Keep one of the two:", c.statusWarning);
        ImGui::BeginDisabled(ctx.playing || !ctx.assetOps.writeText);
        if (ui::secondaryButton("##keepCode", icons::kFileCode, "The Code, Without a Graph", {214.0f, h})) {
            if (const std::string e = ctx.assetOps.writeText(m_path, withoutShaderGraph(m_text), "Remove Graph from " + std::filesystem::path(m_path).filename().string()); !e.empty()) log::error("{}", e);
        }
        ui::debugRect("material-graph.keep-code");
        ImGui::SameLine(0.0f, 6.0f);
        if (ui::secondaryButton("##keepGraph", icons::kNetwork, "The Graph", {110.0f, h})) {
            m_edited = false;
            save(ctx, "Write the Graph's Code");
        }
        ui::debugRect("material-graph.keep-graph");
        ImGui::EndDisabled();
    }
}

void MaterialGraphPanel::drawGraph(EditorContext& ctx, ImVec2 size) {
    std::vector<NodeCanvas::Box> boxes;
    for (const Node& n : m_graph.nodes) {
        const Kind* k = findShaderNodeKind(n.kind);
        NodeCanvas::Box b{.id = n.id, .title = k->title, .at = {n.at.x, n.at.y}, .tip = k->hint};
        if (k->isSetting()) b.line = n.name;
        else if (k->holds == Holds::Number || k->holds == Holds::Vector) b.line = valueText(n.value, k->holds == Holds::Number ? 1 : 4);
        else if (k->holds == Holds::Color) b.line = hexText(n.value);
        else if (k->holds == Holds::Code) b.line = n.code;
        int widest = 1;
        for (usize i = 0; i < k->inputs.size(); ++i)
            if (const auto* l = m_graph.into(n.id, static_cast<int>(i)); l && k->inputs[i].width == 0) widest = std::max(widest, m_graph.widthOf(l->from, l->output));
        for (usize i = 0; i < k->inputs.size(); ++i) {
            const Kind::Input& in = k->inputs[i];
            NodeCanvas::Pin p{.label = in.name, .color = colorOf(in.width == 0 ? widest : in.width), .wired = m_graph.into(n.id, static_cast<int>(i)) != nullptr};
            if (!in.needed) p.value = in.own ? "" : in.color ? hexText(n.inputs[i]) : valueText(n.inputs[i], std::max(in.width, 1));
            b.inputs.push_back(std::move(p));
        }
        for (usize i = 0; i < k->outputs.size(); ++i) b.outputs.push_back({.label = k->outputs[i].name, .color = colorOf(m_graph.widthOf(n.id, static_cast<int>(i))), .wired = true, .value = {}});
        b.accent = b.outputs.empty() ? colors().textPrimary : b.outputs.front().color;
        if (const auto wrong = std::ranges::find(m_problems, n.id, &ShaderGraphProblem::node); wrong != m_problems.end()) {
            b.wrong = true;
            b.tip = wrong->text;
        }
        boxes.push_back(std::move(b));
    }
    std::vector<NodeCanvas::Wire> wires;
    for (const ShaderGraph::Link& l : m_graph.links) wires.push_back({l.from, l.output, l.to, l.input});
    const NodeCanvas::Happened did = m_canvas.draw("##canvas", size, boxes, wires, "graph");
    if (locked(ctx)) return;

    if (!did.moved.empty()) {
        for (const int id : did.moved)
            if (Node* n = m_graph.find(id)) n->at = {std::round(n->at.x + did.by.x), std::round(n->at.y + did.by.y)};
        save(ctx, did.moved.size() == 1 ? "Move Node" : "Move Nodes");
    }
    if (did.unplugged || did.wired) {
        const ShaderGraph before = m_graph;
        if (did.unplugged) m_graph.disconnect(did.unplugged->first, did.unplugged->second);
        if (did.wired && !m_graph.connect({did.wired->from, did.wired->output, did.wired->to, did.wired->input})) {
            m_graph = before;
            tell("That would go round in a circle");
        }
        if (!(m_graph == before)) save(ctx, did.wired ? "Connect Nodes" : "Disconnect Nodes");
    }
    if (did.loose) { // a wire let go over nothing: a node to put at its end
        m_loose = did.loose;
        m_addAt = {did.loose->at.x - (did.loose->output ? 0.0f : 172.0f), did.loose->at.y - 40.0f};
        m_search[0] = '\0';
        m_focusSearch = true;
        const ImVec2 mouse = ImGui::GetIO().MousePos;
        ui::openMenu("##addNode", mouse, mouse);
    }
    if (did.menu) {
        const ImVec2 mouse = ImGui::GetIO().MousePos;
        m_addAt = *did.menu;
        if (m_canvas.selected.empty()) {
            m_loose.reset();
            m_search[0] = '\0';
            m_focusSearch = true;
            ui::openMenu("##addNode", mouse, mouse);
        } else {
            ui::openMenu("##nodeMenu", mouse, mouse);
        }
    }
    if (did.opened && ImGui::GetContentRegionAvail().x < kWide && ImGui::GetWindowWidth() < kWide) m_view = View::Settings;
    if (ui::beginPopup("##nodeMenu")) {
        if (ui::menuItem("Duplicate")) duplicateSelected(ctx);
        if (ui::menuItem("Disconnect", nullptr, false, std::ranges::any_of(m_graph.links, [&](const auto& l) { return m_canvas.selected.contains(l.from) || m_canvas.selected.contains(l.to); }))) {
            std::erase_if(m_graph.links, [&](const auto& l) { return m_canvas.selected.contains(l.from) || m_canvas.selected.contains(l.to); });
            save(ctx, "Disconnect Nodes");
        }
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

void MaterialGraphPanel::removeSelected(EditorContext& ctx) {
    if (locked(ctx)) return;
    const usize before = m_graph.nodes.size();
    for (const int id : std::set<int>(m_canvas.selected)) m_graph.remove(id);
    if (const usize gone = before - m_graph.nodes.size()) save(ctx, gone == 1 ? "Delete Node" : "Delete Nodes");
    else if (!m_canvas.selected.empty()) tell("A graph always has its Surface");
}

void MaterialGraphPanel::duplicateSelected(EditorContext& ctx) {
    std::map<int, int> made;
    for (const int id : m_canvas.selected) {
        const Node from = *m_graph.find(id);
        const int copy = m_graph.add(from.kind, {from.at.x + 30.0f, from.at.y + 30.0f});
        if (!copy) continue; // the Surface
        Node* n = m_graph.find(copy);
        const std::string name = n->name;
        const math::vec2 at = n->at;
        *n = from;
        n->id = copy;
        n->at = at;
        if (!name.empty()) n->name = m_graph.freeName(from.name, copy);
        made[id] = copy;
    }
    if (made.empty()) return tell("A graph has only one of those");
    for (const ShaderGraph::Link l : std::vector(m_graph.links)) // those from outside stay, those between them are copied
        if (made.contains(l.to)) m_graph.connect({made.contains(l.from) ? made[l.from] : l.from, l.output, made[l.to], l.input});
    m_canvas.selected.clear();
    for (const auto& [from, to] : made) m_canvas.selected.insert(to);
    save(ctx, made.size() == 1 ? "Duplicate Node" : "Duplicate Nodes");
}

void MaterialGraphPanel::drawAddMenu(EditorContext& ctx) {
    if (!ui::beginPopup("##addNode", 230.0f)) return;
    const auto fits = [&](const Kind& k) {
        if (std::string_view(k.id) == ShaderGraph::kSurface || (std::string_view(k.id) == ShaderGraph::kCorners && std::ranges::find(m_graph.nodes, k.id, &Node::kind) != m_graph.nodes.end())) return false;
        return !m_loose || !(m_loose->output ? k.inputs.empty() : k.outputs.empty());
    };
    const auto add = [&](const Kind& k) {
        const int id = m_graph.add(k.id, {std::round(m_addAt.x), std::round(m_addAt.y)});
        if (!id) return;
        if (m_loose && m_loose->output) m_graph.connect({m_loose->node, m_loose->pin, id, 0});
        else if (m_loose) m_graph.connect({id, 0, m_loose->node, m_loose->pin});
        m_loose.reset();
        m_canvas.selected = {id};
        save(ctx, std::string("Add ") + k.title);
        ImGui::CloseCurrentPopup();
    };
    const auto item = [&](const Kind& k) {
        const bool chosen = ui::menuItem(k.title);
        ui::debugRect(std::string("graph.add.") + k.id);
        if (*k.hint && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", k.hint);
        return chosen;
    };
    if (m_focusSearch) {
        ImGui::SetKeyboardFocusHere();
        m_focusSearch = false;
    }
    ui::searchField("##search", m_search, sizeof m_search, "Search nodes", 218.0f, metrics().inputHeight);
    ui::debugRect("graph.add-search");
    const std::string wanted = lower(m_search);
    if (wanted.empty()) {
        const char* group = nullptr;
        for (const Kind& k : shaderNodeKinds()) {
            if (group && std::string_view(group) == k.group) continue;
            group = k.group;
            const auto in = [&](const Kind& o) { return std::string_view(o.group) == group && fits(o); };
            if (!std::ranges::any_of(shaderNodeKinds(), in)) continue;
            if (ui::beginMenu(group)) {
                for (const Kind& o : shaderNodeKinds())
                    if (in(o) && item(o)) add(o);
                ui::endMenu();
            }
        }
    } else {
        // Those whose name starts so first, then those that have it anywhere, then those that say it.
        std::vector<std::pair<int, const Kind*>> found;
        for (const Kind& k : shaderNodeKinds()) {
            if (!fits(k)) continue;
            const std::string title = lower(k.title);
            const int rank = title.starts_with(wanted) ? 0 : title.find(wanted) != std::string::npos ? 1 : lower(k.hint).find(wanted) != std::string::npos ? 2 : 3;
            if (rank < 3) found.emplace_back(rank, &k);
        }
        std::ranges::stable_sort(found, {}, &std::pair<int, const Kind*>::first);
        if (found.empty()) ImGui::TextColored(colors().textMuted.vec4(), "No node is called that");
        const bool enter = ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false);
        const Kind* chosen = enter && !found.empty() ? found.front().second : nullptr;
        for (usize i = 0; i < std::min<usize>(found.size(), 12); ++i)
            if (item(*found[i].second)) chosen = found[i].second;
        if (chosen) add(*chosen);
    }
    ui::endPopup();
}

void MaterialGraphPanel::drawSettings(EditorContext& ctx) {
    const ThemeColors& c = colors();
    drawPreview(ctx);
    if (ctx.materials)
        if (const std::string& wrong = ctx.materials->shaders.errors(m_path); !wrong.empty()) wrapped(wrong, c.statusError);
    for (const ShaderGraphProblem& p : m_problems) {
        const Node* n = m_graph.find(p.node);
        wrapped((n ? std::string(findShaderNodeKind(n->kind)->title) + ": " : std::string()) + p.text, c.statusError);
    }
    ImGui::BeginDisabled(locked(ctx));
    if (m_canvas.selected.size() == 1) {
        if (Node* n = m_graph.find(*m_canvas.selected.begin())) {
            ImGui::PushID(n->id);
            drawNode(*n);
            ImGui::PopID();
        }
    } else if (m_canvas.selected.size() > 1) {
        heading(std::format("{} nodes", m_canvas.selected.size()).c_str());
    }
    if (m_canvas.selected.empty()) drawWhole();
    ImGui::EndDisabled();
    ImGui::Dummy({0.0f, 8.0f});
}

void MaterialGraphPanel::drawPreview(EditorContext& ctx) {
    static constexpr const char* kShapes[] = {"Ball", "Cube", "Sprite"};
    const ThemeMetrics& m = metrics();
    m_shape = !m_graph.mesh ? 2 : !m_graph.sprite ? std::min(m_shape, 1) : m_shape;
    const float width = ImGui::GetContentRegionAvail().x, side = std::min(width, 200.0f);
    const ImVec2 at = ImGui::GetCursorScreenPos(), from{at.x + (width - side) * 0.5f, at.y}, to{from.x + side, from.y + side};
    auto& p = ctx.shaderPreview;
    const auto pixels = static_cast<u32>(std::lround(side * ImGui::GetIO().DisplayFramebufferScale.x));
    if (ctx.device && (!p.texture || p.size != pixels)) {
        if (p.texture) ctx.device->destroy(p.texture);
        p.texture = ctx.device->createTexture({.width = pixels, .height = pixels, .format = rhi::Format::BGRA8Unorm, .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::Sampled, .debugName = "ShaderPreview"});
        p.size = pixels;
    }
    p.path = m_path; // EditorApp draws it, before the panels
    p.shape = m_shape;
    const Node* surface = nullptr;
    for (const Node& n : m_graph.nodes)
        if (n.kind == ShaderGraph::kSurface) surface = &n;
    p.seeThrough = surface && m_graph.into(surface->id, 1) && !m_graph.cutout;
    p.frame = ImGui::GetFrameCount();
    ImGui::Dummy({width, side});
    ui::debugRect("material-graph.preview", from, to);
    if (const ImTextureID tex = ui::texture(p.texture)) ImGui::GetWindowDrawList()->AddImageRounded(tex, from, to, {0, 0}, {1, 1}, IM_COL32_WHITE, m.radiusButton);
    ImGui::Dummy({0.0f, 2.0f});
    if (m_graph.mesh) {
        const std::span<const char* const> labels = std::span<const char* const>(kShapes).first(m_graph.sprite ? 3 : 2);
        const float each = 62.0f;
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, (width - each * static_cast<float>(labels.size())) * 0.5f));
        ui::segmented("##shape", labels, m_shape, m.inputHeight, each);
        ui::debugRect("material-graph.shape");
    }
}

// The selected node: what it does, its setting, and its inputs that nothing is connected to.
void MaterialGraphPanel::drawNode(Node& n) {
    const ThemeColors& c = colors();
    const Kind& k = *findShaderNodeKind(n.kind);
    heading(k.title);
    if (*k.hint) wrapped(k.hint, c.textMuted);
    ImGui::Dummy({0.0f, 2.0f});
    const auto changed = [&](const char* what) { m_change = std::string("Change ") + what; };
    const auto color = [&](const char* label, math::vec4& v) {
        math::vec3 rgb{v.x, v.y, v.z};
        if (!inspector::colorRow(label, rgb)) return false;
        v = {rgb.x, rgb.y, rgb.z, v.w};
        return true;
    };
    const auto number = [&](const char* label, float& v) { return inspector::floatRow(label, v, 0.01f, -100000.0f, 100000.0f, "%.3f"); };
    if (k.isSetting()) {
        std::string name = n.name;
        if (textRow("Name", name, "name", "What materials and scripts call it. A new name loses what they had set") && name != n.name) {
            n.name = m_graph.freeName(name, n.id);
            changed("Setting's Name");
        }
        ui::debugRect("material-graph.name");
        if (textRow("Tooltip", n.hint, "what it does", "Shown in the Inspector")) changed("Tooltip");
    }
    switch (k.holds) {
    case Holds::Number:
        if (number("Value", n.value.x)) changed("Value");
        ui::debugRect("material-graph.value");
        break;
    case Holds::NumberSetting:
        if (n.max > n.min ? inspector::floatRow("Usually", n.value.x, (n.max - n.min) * 0.005f, n.min, n.max, "%.3f", "What it is when a material doesn't say") : number("Usually", n.value.x)) changed("Value");
        ui::debugRect("material-graph.value");
        if (number("From", n.min)) changed("Limits");
        if (number("To", n.max)) changed("Limits");
        break;
    case Holds::Color:
    case Holds::ColorSetting:
        if (color(k.holds == Holds::Color ? "Color" : "Usually", n.value)) changed("Color");
        break;
    case Holds::Vector:
    case Holds::VectorSetting:
        if (inspector::vectorRow(k.holds == Holds::Vector ? "Value" : "Usually", &n.value.x, 4, 0.01f, "%.3f")) changed("Vector");
        break;
    case Holds::Toggle: {
        bool on = n.value.x > 0.5f;
        if (switchRow("Usually", on)) {
            n.value.x = on ? 1.0f : 0.0f;
            changed("Toggle");
        }
        break;
    }
    case Holds::Texture:
        if (switchRow("Holds data", n.raw, "Read as it is, not as colors: a mask, a height or a normal map")) changed("Texture");
        break;
    case Holds::Code:
        if (textRow("Code", n.code, "a * b", "Slang with a, b, c and d, four numbers each")) changed("Code");
        ui::debugRect("material-graph.code");
        break;
    case Holds::Nothing: break;
    }
    for (usize i = 0; i < k.inputs.size(); ++i) {
        const Kind::Input& in = k.inputs[i];
        const std::string label(in.name);
        if (m_graph.into(n.id, static_cast<int>(i))) inspector::readonlyRow(in.name, nullptr, "Connected");
        else if (in.needed) inspector::readonlyRow(in.name, nullptr, "As the material has it");
        else if (in.own) inspector::readonlyRow(in.name, nullptr, "The picture's own");
        else {
            math::vec4& v = n.inputs[i];
            if (in.color ? color(in.name, v) : in.width <= 1 ? number(in.name, v.x) : inspector::vectorRow(in.name, &v.x, in.width, 0.01f, "%.3f")) changed(in.name);
            ui::debugRect("material-graph.input." + label);
        }
    }
}

// Nothing selected: the shader as a whole.
void MaterialGraphPanel::drawWhole() {
    heading("Shader");
    int draws = m_graph.sprite && m_graph.mesh ? 0 : m_graph.sprite ? 1 : 2;
    if (inspector::choiceRow("Draws", draws, {"Sprites and meshes", "Sprites", "Meshes"})) {
        m_graph.sprite = draws != 2;
        m_graph.mesh = draws != 1;
        m_change = "Change What It Draws";
    }
    if (m_graph.mesh && switchRow("Holes", m_graph.cutout, "Where Alpha is low there's a hole, as in a leaf or a fence. For meshes with an opaque material")) m_change = "Change Holes";
    if (m_graph.sprite && inspector::floatRow("Margin", m_graph.margin, 0.2f, 0.0f, 64.0f, "%.0f", "Room around a sprite to draw in, in its picture's pixels")) {
        m_graph.margin = std::round(m_graph.margin);
        m_change = "Change Margin";
    }
    ImGui::Dummy({0.0f, 6.0f});
    wrapped("Select a node to change it. Drag from a pin to connect it, or let go over nothing to add a node there. Shift and drag selects several.", colors().textMuted);
}

void MaterialGraphPanel::drawCode(EditorContext& ctx) {
    const ThemeMetrics& m = metrics();
    if (ui::secondaryButton("##openCode", icons::kExternalLink, "Open in Code Editor", {176.0f, m.inputHeight}, !ctx.assetOps.openExternally)) ctx.assetOps.openExternally(m_path);
    ImGui::SameLine(0.0f, 6.0f);
    if (ui::secondaryButton("##copyCode", icons::kCopy, "Copy", {76.0f, m.inputHeight})) ImGui::SetClipboardText(withoutShaderGraph(m_text).c_str());
    ImGui::PushStyleColor(ImGuiCol_ChildBg, colors().bgInput.vec4());
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, m.radiusButton);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {10.0f, 8.0f});
    ImGui::BeginChild("##code", {0.0f, 0.0f}, ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_HorizontalScrollbar);
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
    ImGui::PushFont(fonts().mono, m.fontCaption);
    const std::string code = m_text.substr(0, m_text.find("//# graph "));
    ImGui::TextUnformatted(code.c_str(), code.c_str() + code.size());
    ImGui::PopFont();
    ImGui::EndChild();
    ui::debugRect("material-graph.code-view");
}

} // namespace ayana::editor
