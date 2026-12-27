// The Animator's graph (D-338): the states of an animator as boxes to drag, its transitions as arrows between them, the
// parameters beside them on the left and the selected one's settings on the right.
#include "AnimatorPanel.h"
#include "AnimatorFields.h"
#include "InspectorFields.h"

#include "../app/Fonts.h"
#include "../app/Icons.h"
#include "../app/Widgets.h"

#include <ayana/assets/Aseprite.h>
#include <ayana/assets/AssetDatabase.h>
#include <ayana/assets/SpineFile.h>
#include <ayana/render/TextureCache.h>

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <format>

namespace ayana::editor {

using scene::AnimatorController2D;
using State = AnimatorController2D::State;
using Transition = AnimatorController2D::Transition;
using Condition = AnimatorController2D::Condition;
using Param = AnimatorController2D::Param;

namespace {

constexpr ImVec2 kNode{156.0f, 44.0f}, kSmall{64.0f, 26.0f}; // a state; Start and Any
constexpr float kSideLeft = 220.0f, kSideRight = 280.0f, kWide = 700.0f;

ImVec2 operator+(ImVec2 a, ImVec2 b) { return {a.x + b.x, a.y + b.y}; }
ImVec2 operator-(ImVec2 a, ImVec2 b) { return {a.x - b.x, a.y - b.y}; }
ImVec2 operator*(ImVec2 a, float s) { return {a.x * s, a.y * s}; }
float dot(ImVec2 a, ImVec2 b) { return a.x * b.x + a.y * b.y; }

// Where the line from the middle of a box to `to` leaves it.
ImVec2 leaves(ImVec2 middle, ImVec2 half, ImVec2 to) {
    const ImVec2 d = to - middle;
    const float x = d.x != 0.0f ? half.x / std::fabs(d.x) : FLT_MAX, y = d.y != 0.0f ? half.y / std::fabs(d.y) : FLT_MAX;
    const float t = std::min({x, y, 1.0f});
    return middle + d * t;
}

float distanceToLine(ImVec2 p, ImVec2 a, ImVec2 b) {
    const ImVec2 d = b - a;
    const float t = std::clamp(dot(p - a, d) / std::max(dot(d, d), 1e-4f), 0.0f, 1.0f);
    const ImVec2 off = p - (a + d * t);
    return std::sqrt(dot(off, off));
}

// Gives each state without a place one: in columns, by how many transitions it is from the start.
void placeStates(std::vector<State>& states, const std::vector<Transition>& transitions, const std::string& start) {
    if (std::ranges::all_of(states, &State::placed)) return;
    std::vector<int> depth(states.size(), -1);
    const auto at = [&](const std::string& name) {
        const auto s = std::ranges::find(states, name, &State::name);
        return s == states.end() ? -1 : static_cast<int>(s - states.begin());
    };
    if (const int s = at(start); s >= 0) depth[static_cast<usize>(s)] = 0;
    for (usize pass = 0; pass < states.size(); ++pass)
        for (const Transition& t : transitions) {
            const int from = at(t.from), to = at(t.to);
            if (from >= 0 && to >= 0 && depth[static_cast<usize>(from)] >= 0 && depth[static_cast<usize>(to)] < 0) depth[static_cast<usize>(to)] = depth[static_cast<usize>(from)] + 1;
        }
    std::vector<int> used;
    for (usize i = 0; i < states.size(); ++i) {
        const usize column = static_cast<usize>(std::max(depth[i], depth[i] < 0 ? 1 : 0));
        if (used.size() <= column) used.resize(column + 1);
        ImVec2 p{static_cast<float>(column) * 230.0f, static_cast<float>(used[column]++) * 90.0f};
        if (states[i].placed) continue;
        // Not onto one that's there.
        while (std::ranges::any_of(states, [&](const State& s) { return s.placed && std::fabs(s.x - p.x) < kNode.x && std::fabs(s.y - p.y) < kNode.y + 10.0f; })) p.y += 90.0f;
        states[i].x = p.x;
        states[i].y = p.y;
        states[i].placed = true;
    }
}

} // namespace

AnimatorPanel::Graph AnimatorPanel::graphOf(int run) {
    if (run > 0 && static_cast<usize>(run) <= m_animator.layers.size()) {
        AnimatorController2D::Layer& l = m_animator.layers[static_cast<usize>(run) - 1];
        return {l.states, l.start, l.transitions};
    }
    return {m_animator.states, m_animator.start, m_animator.transitions};
}

std::string AnimatorPanel::newStateName(const std::string& wanted) const {
    const auto in = [](const auto& list, const std::string& n) { return std::ranges::any_of(list, [&](const auto& s) { return s.name == n; }); };
    std::string name = wanted;
    for (int n = 2; in(m_animator.states, name) || std::ranges::any_of(m_animator.layers, [&](const auto& l) { return in(l.states, name); }); ++n) name = std::format("{}{}", wanted, n);
    return name;
}

void AnimatorPanel::addState(EditorContext& ctx, ImVec2 at, const std::string& clip) {
    Graph g = graphOf(m_run);
    std::string wanted = "State";
    if (!clip.empty()) { // named by its clip, as far as a name can be
        wanted.clear();
        for (const char ch : std::filesystem::path(clip).stem().string())
            if (std::isalnum(static_cast<unsigned char>(ch)) || ch == '_') wanted += wanted.empty() ? static_cast<char>(std::toupper(static_cast<unsigned char>(ch))) : ch;
        if (wanted.empty() || std::isdigit(static_cast<unsigned char>(wanted[0]))) wanted = "State";
    }
    placeStates(g.states, g.transitions, g.start);
    State s{newStateName(wanted), clip, 1.0f};
    s.x = std::round(at.x);
    s.y = std::round(at.y);
    s.placed = true;
    if (g.start.empty()) g.start = s.name;
    select(s.name);
    g.states.push_back(std::move(s));
    saveAnimator(ctx, "Add State");
}

void AnimatorPanel::select(const std::string& state) {
    m_selectedState = state;
    m_transition = -1;
}

void AnimatorPanel::removeSelected(EditorContext& ctx) {
    Graph g = graphOf(m_run);
    if (m_transition >= 0 && static_cast<usize>(m_transition) < g.transitions.size()) {
        g.transitions.erase(g.transitions.begin() + m_transition);
        m_transition = -1;
        saveAnimator(ctx, "Remove Transition");
        return;
    }
    const std::string name = m_selectedState;
    if (!std::erase_if(g.states, [&](const State& s) { return s.name == name; })) return;
    std::erase_if(g.transitions, [&](const Transition& t) { return t.from == name || t.to == name; }); // they'd lead nowhere
    if (g.start == name) g.start = g.states.empty() ? std::string() : g.states.front().name;
    select({});
    saveAnimator(ctx, "Remove State");
}

// A clip for a 2D state: the project's, and the animations in files made in Aseprite (D-282) and Spine (D-378).
bool AnimatorPanel::clipCombo(EditorContext& ctx, const char* id, std::string& clip, float width) {
    ImGui::SetNextItemWidth(width);
    if (!ui::beginCombo(id, clip.empty() ? "None" : clip.c_str(), ImGuiComboFlags_HeightLarge)) return false;
    bool changed = false;
    const auto choose = [&](const std::string& path) {
        if (!ui::comboItem(path.empty() ? "None" : path.c_str(), path == clip) || path == clip) return;
        clip = path;
        changed = true;
    };
    choose({});
    if (ctx.assets)
        for (const assets::AssetInfo* a : ctx.assets->all()) {
            if (a->type == assets::AssetType::Animation) choose(a->path);
            const bool spine = a->type == assets::AssetType::Prefab && a->extension == "json";
            if (!spine && a->extension != "aseprite" && a->extension != "ase") continue;
            Within& w = m_within[a->path];
            if (w.revision != a->revision) {
                w = {a->revision, {}};
                const std::string bytes = readAsset(ctx, a->path).value_or(std::string());
                if (spine) {
                    if (const auto file = assets::readSpineFile(bytes))
                        for (const assets::SpineAnimation& s : file->animations) w.names.push_back(s.name);
                } else if (const auto file = assets::readAseprite({reinterpret_cast<const u8*>(bytes.data()), bytes.size()})) {
                    for (const assets::AsepriteFile::Tag& t : file->tags) w.names.push_back(t.name);
                }
            }
            for (const std::string& name : w.names) choose(a->path + "#" + name);
        }
    ui::endCombo();
    return changed;
}

const render::CachedTexture* AnimatorPanel::pictureOf(EditorContext& ctx, const std::string& path, math::vec4& uv, ImVec2& size) {
    const assets::AssetInfo* a = ctx.assets ? ctx.assets->find(path) : nullptr;
    if (!a || a->type != assets::AssetType::Animation || !ctx.textures) return nullptr;
    Shown& s = m_shown[path];
    if (s.revision != a->revision) {
        std::vector<std::string> ignored;
        s = {a->revision, scene::parseClip(readAsset(ctx, path).value_or(std::string()), ignored)};
    }
    std::string sheet = s.clip.texture;
    if (sheet.empty() && ctx.scene && ctx.scene->exists(ctx.selected))
        if (const scene::SpriteRenderer* sr = ctx.scene->get<scene::SpriteRenderer>(ctx.selected)) sheet = sr->texture;
    if (sheet.empty() || !s.clip.pictures || s.clip.frames.empty() || s.clip.columns < 1 || s.clip.rows < 1) return nullptr;
    const render::CachedTexture* tex = ctx.textures->get(sheet);
    if (!tex) return nullptr;
    const render::FrameView v = render::frameView(*tex, s.clip.columns, s.clip.rows, s.clip.frames.front());
    uv = v.uv;
    size = {v.size.x, v.size.y};
    return tex;
}

void AnimatorPanel::drawAnimator(EditorContext& ctx) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    AnimatorController2D& a = m_animator;
    // What the selected object says: whether it's 3D, its model's clips and joints, and what it's playing.
    m_live = {};
    m_live.in3D = !a.layers.empty() || !a.events.empty() || std::ranges::any_of(a.states, [](const State& s) { return !s.blend.empty() || (!s.clip.empty() && !s.clip.ends_with(".anim") && s.clip.find('#') == std::string::npos); });
    if (ctx.scene && ctx.scene->exists(ctx.selected)) {
        if (const scene::Animator2D* an = ctx.scene->get<scene::Animator2D>(ctx.selected); ctx.playing && an && an->loaded == m_path) {
            m_live.states.push_back(an->state);
            m_live.params = an->params;
        }
        const scene::Animator3D* an = ctx.scene->get<scene::Animator3D>(ctx.selected);
        if (an && an->animator == m_path) {
            m_live.in3D = true;
            const scene::MeshRenderer* mesh = ctx.scene->get<scene::MeshRenderer>(ctx.selected);
            if (mesh && ctx.models)
                if (const render::CachedModel* model = ctx.models->animated(mesh->model)) {
                    m_live.clips = model->clips;
                    for (const assets::ModelNode& n : model->nodes) m_live.joints.push_back(n.name);
                }
            if (ctx.playing && an->loaded == m_path) {
                for (const scene::Animator3D::Run& run : an->runs) m_live.states.push_back(run.state);
                m_live.params = an->params;
            }
        }
    }
    m_run = std::clamp(m_run, 0, static_cast<int>(a.layers.size()));
    const Graph g = graphOf(m_run);
    const auto chosen = std::ranges::find(g.states, m_selectedState, &State::name);
    if (chosen == g.states.end()) m_selectedState.clear();
    if (m_transition >= static_cast<int>(g.transitions.size())) m_transition = -1;

    // The row on top: what to show, the layer, and the view.
    const float width = ImGui::GetContentRegionAvail().x;
    const bool wide = m_wide = width >= kWide;
    const bool hasClip = !m_live.in3D && chosen != g.states.end() && !chosen->clip.empty();
    {
        static constexpr const char* kFew[] = {"Graph", "Clip"};
        static constexpr const char* kAll[] = {"Graph", "Parameters", "Settings", "Clip"};
        static constexpr View kFewViews[] = {View::Graph, View::Clip};
        static constexpr View kAllViews[] = {View::Graph, View::Parameters, View::Settings, View::Clip};
        if (wide && m_view != View::Clip) m_view = View::Graph;
        if (m_view == View::Clip && !hasClip) m_view = View::Graph;
        const std::span<const char* const> labels = wide ? std::span<const char* const>(kFew) : std::span<const char* const>(kAll);
        const std::span<const View> views = wide ? std::span<const View>(kFewViews) : std::span<const View>(kAllViews);
        const usize count = views.size() - (hasClip ? 0 : 1); // Clip: only when there's one to show
        if (count > 1) {
            int at = static_cast<int>(std::ranges::find(views, m_view) - views.begin());
            if (ui::segmented("##view", labels.first(count), at, m.inputHeight, 78.0f)) m_view = views[static_cast<usize>(at)];
            ui::debugRect("animator.views");
            ImGui::SameLine(0.0f, 10.0f);
        }
        if (m_live.in3D && (m_view == View::Graph || m_view == View::Settings)) {
            ImGui::SetNextItemWidth(130.0f);
            if (ui::beginCombo("##layer", m_run == 0 ? "Body" : a.layers[static_cast<usize>(m_run) - 1].name.c_str())) {
                for (int i = 0; i <= static_cast<int>(a.layers.size()); ++i)
                    if (ui::comboItem(i == 0 ? "Body" : a.layers[static_cast<usize>(i) - 1].name.c_str(), i == m_run)) {
                        m_run = i;
                        select({});
                        m_fit = true;
                    }
                ui::endCombo();
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Layers play over the body, on one joint and those under it");
            ImGui::SameLine(0.0f, 4.0f);
            if (ui::iconButton("##addLayer", icons::kPlus, m.inputHeight, "Add a layer")) {
                const std::string number = a.layers.empty() ? "" : std::to_string(a.layers.size() + 1);
                const std::string first = newStateName("Free");
                a.layers.push_back({.name = "Layer" + number, .joint = m_live.joints.empty() ? "Spine" : m_live.joints.front(), .states = {{first, "", 1.0f}}, .start = first});
                m_run = static_cast<int>(a.layers.size());
                select({});
                m_fit = true;
                saveAnimator(ctx, "Add Layer");
            }
            ui::debugRect("animator.add-layer");
            ImGui::SameLine(0.0f, 10.0f);
        }
        ImGui::AlignTextToFramePadding();
        ui::PathFont font;
        ImGui::TextColored(c.textMuted.vec4(), "%s", std::filesystem::path(m_path).filename().string().c_str());
    }
    for (const std::string& problem : scene::checkAnimator(a)) ImGui::TextColored(c.statusError.vec4(), "%s", problem.c_str());

    if (m_view == View::Clip && hasClip) {
        std::string texture;
        if (ctx.scene && ctx.scene->exists(ctx.selected))
            if (const scene::SpriteRenderer* sr = ctx.scene->get<scene::SpriteRenderer>(ctx.selected)) texture = sr->texture;
        ImGui::BeginChild("##clip");
        drawClip(ctx, chosen->clip, texture);
        ImGui::EndChild();
        return;
    }
    const auto side = [&](const char* id, float w, auto draw) {
        ImGui::BeginChild(id, {w, 0.0f});
        draw();
        ImGui::Dummy({0.0f, 6.0f});
        ImGui::EndChild();
    };
    if (!wide) {
        if (m_view == View::Parameters) return side("##left", 0.0f, [&] { drawParameters(ctx); });
        if (m_view == View::Settings) return side("##right", 0.0f, [&] { drawSettings(ctx); });
        return drawGraph(ctx, ImGui::GetContentRegionAvail());
    }
    side("##left", kSideLeft, [&] { drawParameters(ctx); });
    ImGui::SameLine(0.0f, 10.0f);
    drawGraph(ctx, {ImGui::GetContentRegionAvail().x - kSideRight - 10.0f, ImGui::GetContentRegionAvail().y});
    ImGui::SameLine(0.0f, 10.0f);
    side("##right", 0.0f, [&] { drawSettings(ctx); });
}

void AnimatorPanel::drawGraph(EditorContext& ctx, ImVec2 size) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    Graph g = graphOf(m_run);
    if (m_dragNode.empty()) placeStates(g.states, g.transitions, g.start);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, c.bgInput.vec4());
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, m.radiusButton);
    ImGui::BeginChild("##graph", {std::max(size.x, 60.0f), std::max(size.y, 60.0f)}, ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImGuiIO& io = ImGui::GetIO();
    const ImVec2 lo = ImGui::GetWindowPos(), room = ImGui::GetWindowSize(), hi = lo + room;

    // Start is left of the state it leads to; Any, over all of them.
    ImVec2 low{FLT_MAX, FLT_MAX}, high{-FLT_MAX, -FLT_MAX};
    for (const State& s : g.states) {
        low = {std::min(low.x, s.x), std::min(low.y, s.y)};
        high = {std::max(high.x, s.x + kNode.x), std::max(high.y, s.y + kNode.y)};
    }
    if (g.states.empty()) low = high = {};
    auto first = std::ranges::find(g.states, g.start, &State::name);
    if (m_dragNode.empty()) {
        m_startAt = first != g.states.end() ? ImVec2(first->x - kSmall.x - 50.0f, first->y + (kNode.y - kSmall.y) * 0.5f) : ImVec2(low.x - kSmall.x - 50.0f, low.y);
        m_anyAt = {low.x - kSmall.x - 50.0f, high.y + 36.0f};
    }
    if (m_fit && room.x > 80.0f) {
        const ImVec2 from{std::min(low.x, m_startAt.x), low.y}, to{high.x, m_anyAt.y + kSmall.y};
        const ImVec2 need = to - from;
        m_zoom = std::clamp(std::min((room.x - 40.0f) / std::max(need.x, 1.0f), (room.y - 60.0f) / std::max(need.y, 1.0f)), 0.4f, 1.0f);
        m_pan = (from + to) * 0.5f;
        m_fit = false;
    }
    const auto screen = [&](ImVec2 p) { return lo + room * 0.5f + (p - m_pan) * m_zoom; };
    const auto world = [&](ImVec2 p) { return m_pan + (p - lo - room * 0.5f) * (1.0f / m_zoom); };

    // Dots, for the eye.
    const float step = 24.0f * m_zoom;
    if (step >= 9.0f) {
        const ImVec2 o = screen({0.0f, 0.0f});
        for (float x = lo.x + std::fmod(std::fmod(o.x - lo.x, step) + step, step); x < hi.x; x += step)
            for (float y = lo.y + std::fmod(std::fmod(o.y - lo.y, step) + step, step); y < hi.y; y += step) dl->AddRectFilled({x, y}, {x + 1.0f, y + 1.0f}, c.borderPanel.u32());
    }

    // The canvas itself: drags the view, zooms at the mouse, and clears the selection.
    ImGui::SetCursorScreenPos(lo);
    ImGui::SetNextItemAllowOverlap();
    ImGui::InvisibleButton("##canvas", room, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
    ui::debugRect("animator.graph");
    const bool over = ImGui::IsItemHovered(), held = ImGui::IsItemActive();
    bool pressed = ImGui::IsItemClicked(ImGuiMouseButton_Left);
    if (held && m_connect.empty()) {
        for (const ImGuiMouseButton b : {ImGuiMouseButton_Left, ImGuiMouseButton_Right, ImGuiMouseButton_Middle})
            if (ImGui::IsMouseDragging(b, 3.0f)) {
                m_pan = m_pan - io.MouseDelta * (1.0f / m_zoom);
                break;
            }
    }
    if (ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) && io.MouseWheel != 0.0f) {
        const ImVec2 under = world(io.MousePos);
        m_zoom = std::clamp(m_zoom * std::pow(1.12f, io.MouseWheel), 0.3f, 2.0f);
        m_pan = m_pan + (under - world(io.MousePos));
    }
    bool menu = over && ImGui::IsMouseReleased(ImGuiMouseButton_Right) && !ImGui::IsMouseDragPastThreshold(ImGuiMouseButton_Right, 4.0f);
    if (menu) m_menuAt = world(io.MousePos);
    if (ImGui::BeginDragDropTarget()) { // a clip makes a state that plays it
        if (const ImGuiPayload* p = ImGui::AcceptDragDropPayload(kPayloadAsset)) {
            const std::string path(static_cast<const char*>(p->Data), static_cast<usize>(p->DataSize));
            const assets::AssetInfo* a = ctx.assets ? ctx.assets->find(path) : nullptr;
            if (a && a->type == assets::AssetType::Animation && !m_live.in3D) addState(ctx, world(io.MousePos) - kNode * 0.5f, path);
        }
        ImGui::EndDragDropTarget();
    }

    first = std::ranges::find(g.states, g.start, &State::name); // a new state may have moved them

    // --- Arrows ---
    const auto box = [&](const std::string& name, ImVec2& at, ImVec2& boxSize) {
        if (name == "Any") {
            at = m_anyAt;
            boxSize = kSmall;
            return true;
        }
        const auto s = std::ranges::find(g.states, name, &State::name);
        if (s == g.states.end()) return false;
        at = {s->x, s->y};
        boxSize = kNode;
        return true;
    };
    const auto arrow = [&](ImVec2 a, ImVec2 b, ImU32 color, float thick) {
        dl->AddLine(a, b, color, thick);
        const ImVec2 d = b - a;
        const float length = std::sqrt(dot(d, d));
        if (length < 1.0f) return;
        const ImVec2 along = d * (1.0f / length), across{-along.y, along.x}, tip = a + d * 0.5f + along * (6.0f * m_zoom);
        const float s = std::max(6.0f * m_zoom, 4.0f);
        dl->AddTriangleFilled(tip, tip - along * (s * 1.7f) + across * s, tip - along * (s * 1.7f) - across * s, color);
    };
    if (first != g.states.end()) {
        const ImVec2 a = screen(m_startAt + kSmall * 0.5f), b = screen(ImVec2(first->x, first->y) + kNode * 0.5f);
        arrow(leaves(a, kSmall * (0.5f * m_zoom), b), leaves(b, kNode * (0.5f * m_zoom), a), c.textMuted.u32(), 1.5f);
    }
    int near = -1;
    float nearest = 7.0f;
    struct Line {
        ImVec2 a, b;
    };
    std::vector<Line> lines(g.transitions.size());
    for (usize i = 0; i < g.transitions.size(); ++i) {
        const Transition& t = g.transitions[i];
        ImVec2 at, atSize, to, toSize;
        if (!box(t.from, at, atSize) || !box(t.to, to, toSize)) continue;
        // One line for each between the same two, side by side; those back on the other side.
        int before = 0;
        for (usize k = 0; k < i; ++k) before += g.transitions[k].from == t.from && g.transitions[k].to == t.to;
        ImVec2 a = at + atSize * 0.5f, b = to + toSize * 0.5f;
        const ImVec2 d = b - a;
        const float length = std::max(std::sqrt(dot(d, d)), 1.0f);
        const ImVec2 aside = ImVec2(-d.y, d.x) * ((7.0f + 11.0f * static_cast<float>(before)) / length);
        a = a + aside;
        b = b + aside;
        lines[i] = {screen(leaves(a, {atSize.x * 0.5f - std::fabs(aside.x), atSize.y * 0.5f - std::fabs(aside.y)}, b)), screen(leaves(b, {toSize.x * 0.5f - std::fabs(aside.x), toSize.y * 0.5f - std::fabs(aside.y)}, a))};
        if (const float away = distanceToLine(io.MousePos, lines[i].a, lines[i].b); over && !held && away < nearest) {
            nearest = away;
            near = static_cast<int>(i);
        }
        ui::debugRect(std::format("animator.transition.{}", i), (lines[i].a + lines[i].b) * 0.5f - ImVec2(3.0f, 3.0f), (lines[i].a + lines[i].b) * 0.5f + ImVec2(3.0f, 3.0f));
    }
    if (pressed || menu) {
        if (near < 0 && over) {
            float close = 7.0f; // `held` already: look again
            for (usize i = 0; i < lines.size(); ++i)
                if (const float away = distanceToLine(io.MousePos, lines[i].a, lines[i].b); away < close) {
                    close = away;
                    near = static_cast<int>(i);
                }
        }
        select({});
        m_transition = near;
        if (near >= 0 && !m_wide && pressed && io.MouseDoubleClicked[0]) m_view = View::Settings;
    }
    for (usize i = 0; i < lines.size(); ++i) {
        const bool chosen = m_transition == static_cast<int>(i), hot = near == static_cast<int>(i);
        const bool touches = !m_selectedState.empty() && (g.transitions[i].from == m_selectedState || g.transitions[i].to == m_selectedState);
        arrow(lines[i].a, lines[i].b, (chosen ? c.brand : hot ? c.textPrimary : touches ? c.textSecondary : c.textMuted).u32(), chosen ? 2.5f : 1.5f);
    }

    // --- Boxes ---
    std::string on; // the one under the mouse
    const auto connector = [&](const char* id, ImVec2 a, ImVec2 b, const std::string& from) { // drag it to another state
        const ImVec2 at{b.x, (a.y + b.y) * 0.5f};
        const float r = 6.0f;
        ImGui::SetCursorScreenPos(at - ImVec2(r + 2.0f, r + 2.0f));
        ImGui::InvisibleButton(id, {r * 2.0f + 4.0f, r * 2.0f + 4.0f});
        ui::debugRect("animator.connect." + from);
        const bool hot = ImGui::IsItemHovered() || ImGui::IsItemActive();
        if (ImGui::IsItemActivated()) m_connect = from;
        if (hot) ImGui::SetTooltip("%s", from == kStart ? "Drag to the state it starts in" : "Drag to another state to make a transition");
        dl->AddCircleFilled(at, hot ? r : r - 1.5f, (hot ? c.brand : c.textMuted).u32());
    };
    const auto small = [&](const char* label, const std::string& name, ImVec2 at) {
        const ImVec2 a = screen(at), b = screen(at + kSmall);
        ImGui::PushID(name.c_str());
        ImGui::SetCursorScreenPos(a);
        ImGui::SetNextItemAllowOverlap();
        ImGui::InvisibleButton("##small", b - a);
        const bool hovered = ImGui::IsMouseHoveringRect(a, b + ImVec2(8.0f, 0.0f));
        if (ImGui::IsItemHovered() && m_connect.empty()) ImGui::SetTooltip("%s", name == kStart ? "Where it starts" : "Transitions from here happen in every state");
        dl->AddRectFilled(a, b, c.bgPanel.u32(), (b.y - a.y) * 0.5f);
        dl->AddRect(a, b, c.borderControl.u32(), (b.y - a.y) * 0.5f);
        const float fs = m.fontCaption * m_zoom;
        const ImVec2 ts = ui::textSize(fonts().semibold, fs, label);
        ui::drawText(dl, fonts().semibold, fs, (a + b - ts) * 0.5f, c.textSecondary.u32(), label);
        if (hovered || m_connect == name) connector("##connect", a, b, name);
        ImGui::PopID();
    };
    small("Start", kStart, m_startAt);
    small("Any", "Any", m_anyAt);
    std::string opened;
    for (State& s : g.states) {
        const ImVec2 a = screen({s.x, s.y}), b = a + kNode * m_zoom;
        ImGui::PushID(s.name.c_str());
        ImGui::SetCursorScreenPos(a);
        ImGui::SetNextItemAllowOverlap();
        ImGui::InvisibleButton("##state", b - a, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
        ui::debugRect("animator.state." + s.name);
        const bool hovered = ImGui::IsMouseHoveringRect(a, b + ImVec2(8.0f, 0.0f)) && ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
        if (hovered) on = s.name;
        if (ImGui::IsItemClicked(ImGuiMouseButton_Left) || ImGui::IsItemClicked(ImGuiMouseButton_Right)) select(s.name);
        if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) opened = s.name;
        if (ImGui::IsItemHovered() && ImGui::IsMouseReleased(ImGuiMouseButton_Right)) menu = true;
        if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 3.0f)) {
            m_dragNode = s.name;
            s.x += io.MouseDelta.x / m_zoom;
            s.y += io.MouseDelta.y / m_zoom;
        }
        const bool chosen = s.name == m_selectedState, plays = static_cast<usize>(m_run) < m_live.states.size() && m_live.states[static_cast<usize>(m_run)] == s.name;
        dl->AddRectFilled(a, b, (hovered || chosen ? c.buttonHover : c.button).u32(), m.radiusButton);
        dl->AddRect(a, b, (plays ? c.statusOk : chosen ? c.brand : c.buttonBorder).u32(), m.radiusButton, chosen || plays ? 2.0f : 1.0f);
        // A clip's first picture, its name, and what it plays.
        float x = a.x + 10.0f * m_zoom;
        math::vec4 uv;
        ImVec2 picture;
        if (const render::CachedTexture* tex = pictureOf(ctx, s.clip, uv, picture)) {
            const float side = 34.0f * m_zoom, scale = side / std::max({picture.x, picture.y, 1.0f});
            const ImVec2 at{a.x + 5.0f * m_zoom + (side - picture.x * scale) * 0.5f, (a.y + b.y - picture.y * scale) * 0.5f};
            dl->AddImage(ui::texture(tex->preview), at, at + picture * scale, {uv.x, uv.y}, {uv.z, uv.w});
            x = a.x + 46.0f * m_zoom;
        }
        const std::string what = !s.blend.empty() ? std::format("{} clips by {}", s.points.size(), s.blend) : s.clip.empty() ? "No clip" : s.clip.find('#') != std::string::npos ? s.clip.substr(s.clip.find('#') + 1) : std::filesystem::path(s.clip).stem().string();
        dl->PushClipRect({x, a.y}, {b.x - 8.0f * m_zoom, b.y}, true);
        ui::drawText(dl, fonts().semibold, m.fontUi * m_zoom, {x, a.y + 6.0f * m_zoom}, c.textPrimary.u32(), s.name);
        ui::drawText(dl, fonts().regular, m.fontCaption * m_zoom, {x, a.y + 24.0f * m_zoom}, c.textMuted.u32(), what);
        dl->PopClipRect();
        if (hovered || m_connect == s.name) connector("##connect", a, b, s.name);
        ImGui::PopID();
    }
    if (!m_dragNode.empty() && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) { // moved: one undo step
        for (State& s : g.states) {
            s.x = std::round(s.x);
            s.y = std::round(s.y);
        }
        m_dragNode.clear();
        saveAnimator(ctx, "Move State");
    }
    if (!m_connect.empty()) { // an arrow being made
        ImVec2 at = m_startAt, atSize = kSmall;
        if (m_connect != kStart) box(m_connect, at, atSize);
        const bool good = !on.empty() && on != m_connect;
        const ImVec2 from = screen(at + ImVec2(atSize.x, atSize.y * 0.5f));
        arrow(from, io.MousePos, (good ? c.brand : c.textMuted).u32(), 2.0f);
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            if (good && m_connect == kStart) {
                g.start = on;
                saveAnimator(ctx, "Set Start State");
            } else if (good) {
                g.transitions.push_back({m_connect, on, {}});
                select({});
                m_transition = static_cast<int>(g.transitions.size()) - 1;
                saveAnimator(ctx, "Add Transition");
            }
            m_connect.clear();
        }
    }

    // What a transition needs, where the mouse is or it's selected.
    if (const int tell = near >= 0 ? near : m_transition; tell >= 0 && static_cast<usize>(tell) < g.transitions.size() && m_connect.empty() && static_cast<usize>(tell) < lines.size()) {
        const Transition& t = g.transitions[static_cast<usize>(tell)];
        const std::string text = t.conditions.empty() ? "always" : scene::conditionsText(t.conditions);
        const ImVec2 ts = ui::textSize(fonts().mono, m.fontCaption, text), at = (lines[static_cast<usize>(tell)].a + lines[static_cast<usize>(tell)].b) * 0.5f + ImVec2(-ts.x * 0.5f, 12.0f);
        dl->AddRectFilled(at - ImVec2(6.0f, 3.0f), at + ts + ImVec2(6.0f, 3.0f), c.bgPanel.withAlpha(0.94f).u32(), m.radiusChip);
        dl->AddRect(at - ImVec2(6.0f, 3.0f), at + ts + ImVec2(6.0f, 3.0f), c.borderControl.u32(), m.radiusChip);
        ui::drawText(dl, fonts().mono, m.fontCaption, at, c.textPrimary.u32(), text);
    }

    // Buttons over it, and an empty one's hint.
    if (g.states.empty()) {
        const char* hint = m_live.in3D ? "Right click to add a state" : "Right click to add a state, or drop a clip here";
        const ImVec2 ts = ui::textSize(fonts().regular, m.fontUi, hint);
        ui::drawText(dl, fonts().regular, m.fontUi, {lo.x + (room.x - ts.x) * 0.5f, lo.y + room.y * 0.5f + 40.0f}, c.textMuted.u32(), hint);
    }
    ImGui::SetCursorScreenPos(lo + ImVec2(8.0f, 8.0f));
    if (ui::secondaryButton("##addState", icons::kPlus, "State", {74.0f, 26.0f})) addState(ctx, m_pan - kNode * 0.5f + ImVec2(0.0f, g.states.empty() ? 0.0f : 70.0f), {});
    ui::debugRect("animator.add-state");
    ImGui::SameLine(0.0f, 6.0f);
    if (ui::iconButton("##fit", icons::kMaximize, 26.0f, "Show all of it", false, true)) m_fit = true;

    // --- Menus and keys ---
    if (!opened.empty()) {
        const auto s = std::ranges::find(g.states, opened, &State::name);
        if (s != g.states.end() && !m_live.in3D && !s->clip.empty()) m_view = View::Clip;
        else if (!m_wide) m_view = View::Settings;
    }
    if (menu) ui::openMenu("##graphMenu");
    if (ui::beginPopup("##graphMenu")) {
        if (!m_selectedState.empty()) {
            const std::string name = m_selectedState;
            if (ui::menuItem("Start Here", nullptr, g.start == name) && g.start != name) {
                g.start = name;
                saveAnimator(ctx, "Set Start State");
            }
            if (ui::beginMenu("Transition To", g.states.size() > 1)) {
                for (usize i = 0; i < g.states.size(); ++i)
                    if (g.states[i].name != name && ui::menuItem(g.states[i].name.c_str())) {
                        g.transitions.push_back({name, g.states[i].name, {}});
                        select({});
                        m_transition = static_cast<int>(g.transitions.size()) - 1;
                        saveAnimator(ctx, "Add Transition");
                    }
                ui::endMenu();
            }
            const auto s = std::ranges::find(g.states, name, &State::name);
            if (!m_live.in3D && ui::menuItem("Edit Clip", nullptr, false, s != g.states.end() && !s->clip.empty())) m_view = View::Clip;
            ui::menuSeparator();
            if (ui::menuItem("Delete State", "Del")) removeSelected(ctx);
        } else if (m_transition >= 0) {
            if (ui::menuItem("Delete Transition", "Del")) removeSelected(ctx);
        } else {
            if (ui::menuItem("Add State")) addState(ctx, m_menuAt, {});
            if (ui::menuItem("Show All")) m_fit = true;
        }
        ui::endPopup();
    }
    if (ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows)) ctx.panelCommands.remove = [this, &ctx] { removeSelected(ctx); };
    ImGui::EndChild();
}

void AnimatorPanel::drawParameters(EditorContext& ctx) {
    using Type = Param::Type;
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    AnimatorController2D& a = m_animator;
    static constexpr const char* kTypes[] = {"Number", "Whole number", "Yes or no", "Trigger"};
    const auto heading = [&](const char* title, const char* tip, const char* id) { // with a + at the right
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float w = ImGui::GetContentRegionAvail().x;
        ui::drawText(ImGui::GetWindowDrawList(), fonts().semibold, m.fontUi, {p.x, IM_ROUND(p.y + (24.0f - m.fontUi * 1.2f) * 0.5f)}, c.textPrimary.u32(), title);
        ImGui::SetCursorScreenPos({p.x + w - 24.0f, p.y});
        const bool add = ui::iconButton(id, icons::kPlus, 24.0f, tip);
        ui::debugRect(std::string("animator.") + (std::string_view(id) == "##addParam" ? "add-param" : "add-event"));
        ImGui::SetCursorScreenPos({p.x, p.y + 28.0f});
        ImGui::Dummy({0.0f, 0.0f});
        return add;
    };
    if (heading("Parameters", "Add a parameter: scripts set it, and transitions look at it", "##addParam")) ui::openMenu("##paramTypes");
    if (ui::beginPopup("##paramTypes")) {
        for (int t = 0; t < 4; ++t)
            if (ui::menuItem(kTypes[t])) {
                std::string name = "param";
                for (int n = 2; a.param(name); ++n) name = std::format("param{}", n);
                a.params.push_back({static_cast<Type>(t), name, 0.0f});
                saveAnimator(ctx, "Add Parameter");
            }
        ui::endPopup();
    }
    if (a.params.empty()) ImGui::TextColored(c.textMuted.vec4(), "None yet");
    std::optional<usize> remove;
    for (usize i = 0; i < a.params.size(); ++i) {
        Param& p = a.params[i];
        ImGui::PushID(static_cast<int>(i));
        const float w = ImGui::GetContentRegionAvail().x, valueW = 66.0f;
        const std::string before = p.name;
        if (textField("##name", p.name, w - valueW - 24.0f - 10.0f, "name")) {
            if (p.name.empty() || (a.param(p.name) != &p)) p.name = before; // taken
            const auto follow = [&](std::vector<State>& states, std::vector<Transition>& transitions) {
                for (State& s : states)
                    if (s.blend == before) s.blend = p.name;
                for (Transition& t : transitions)
                    for (Condition& q : t.conditions)
                        if (q.param == before) q.param = p.name;
            };
            follow(a.states, a.transitions);
            for (auto& l : a.layers) {
                follow(l.states, l.transitions);
                if (l.weight == before) l.weight = p.name;
            }
            saveAnimator(ctx, "Rename Parameter");
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", kTypes[static_cast<int>(p.type)]);
        ImGui::SameLine(0.0f, 6.0f);
        const auto live = std::ranges::find(m_live.params, p.name, &std::pair<std::string, float>::first);
        if (live != m_live.params.end()) { // what it is now, in the running game
            const ImVec2 at = ImGui::GetCursorScreenPos();
            ImGui::Dummy({valueW, m.inputHeight});
            const std::string now = p.type == Type::Bool || p.type == Type::Trigger ? (live->second != 0.0f ? "yes" : "no") : p.type == Type::Int ? std::format("{:.0f}", live->second) : std::format("{:.2f}", live->second);
            ui::drawText(ImGui::GetWindowDrawList(), fonts().mono, m.fontMono, {at.x + 8.0f, IM_ROUND(at.y + (m.inputHeight - m.fontMono * 1.2f) * 0.5f)}, c.statusOk.u32(), now);
        } else if (p.type == Type::Bool) {
            bool yes = p.value != 0.0f;
            const float x = ImGui::GetCursorPosX();
            if (ui::checkboxField("##value", yes)) {
                p.value = yes ? 1.0f : 0.0f;
                saveAnimator(ctx, "Change Parameter");
            }
            ImGui::SameLine(0.0f, 0.0f);
            ImGui::SetCursorPosX(x + valueW);
            ImGui::Dummy({0.0f, 0.0f});
        } else if (p.type == Type::Trigger) {
            ImGui::Dummy({valueW, m.inputHeight});
        } else {
            ImGui::SetNextItemWidth(valueW);
            ui::dragFloat("##value", &p.value, 0.05f, -1e6f, 1e6f, p.type == Type::Int ? "%.0f" : "%.2f");
            if (ImGui::IsItemDeactivatedAfterEdit()) saveAnimator(ctx, "Change Parameter");
        }
        ImGui::SameLine(0.0f, 4.0f);
        if (ui::iconButton("##remove", icons::kX, 24.0f, "Remove this parameter")) remove = i;
        ImGui::PopID();
    }
    if (remove) {
        a.params.erase(a.params.begin() + static_cast<std::ptrdiff_t>(*remove));
        saveAnimator(ctx, "Remove Parameter");
    }
    if (!m_live.in3D) return;
    ImGui::Dummy({0.0f, 8.0f});
    const bool add = heading("Events", "Add an event: scripts hear it when a clip gets there", "##addEvent");
    if (add) {
        a.events.push_back({0.0f, "event", m_live.clips.empty() ? "Clip" : m_live.clips.front()});
        saveAnimator(ctx, "Add Event");
    }
    if (a.events.empty()) ImGui::TextColored(c.textMuted.vec4(), "None yet");
    std::optional<usize> removeEvent;
    for (usize i = 0; i < a.events.size(); ++i) { // its name and time, and under them its clip
        AnimatorController2D::ClipEvent& e = a.events[i];
        ImGui::PushID(static_cast<int>(9000 + i));
        const float w = ImGui::GetContentRegionAvail().x;
        if (textField("##name", e.name, w - 66.0f - 24.0f - 10.0f, "event")) saveAnimator(ctx, "Change Event");
        ImGui::SameLine(0.0f, 6.0f);
        ImGui::SetNextItemWidth(66.0f);
        ui::dragFloat("##at", &e.seconds, 0.01f, 0.0f, 1e4f, "%.2f s");
        if (ImGui::IsItemDeactivatedAfterEdit()) saveAnimator(ctx, "Change Event");
        ImGui::SameLine(0.0f, 4.0f);
        if (ui::iconButton("##remove", icons::kX, 24.0f, "Remove this event")) removeEvent = i;
        if (nameCombo("##clip", e.clip, m_live.clips, nullptr, w - 28.0f)) saveAnimator(ctx, "Change Event");
        ImGui::Dummy({0.0f, 2.0f});
        ImGui::PopID();
    }
    if (removeEvent) {
        a.events.erase(a.events.begin() + static_cast<std::ptrdiff_t>(*removeEvent));
        saveAnimator(ctx, "Remove Event");
    }
}

void AnimatorPanel::drawSettings(EditorContext& ctx) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    Graph g = graphOf(m_run);
    const auto title = [&](const std::string& text) {
        ImGui::AlignTextToFramePadding();
        ui::text(text, fonts().semibold, m.fontUi, c.textPrimary.u32());
        ImGui::Dummy({0.0f, 2.0f});
    };
    const auto fill = [] { return ImGui::GetContentRegionAvail().x; };

    if (m_transition >= 0 && static_cast<usize>(m_transition) < g.transitions.size()) {
        title("Transition");
        Transition& t = g.transitions[static_cast<usize>(m_transition)];
        const auto stateRow = [&](const char* label, std::string& value, bool any) {
            inspector::propertyLabel(label);
            std::vector<std::string> names;
            if (any) names.push_back("Any");
            for (const State& s : g.states) names.push_back(s.name);
            if (nameCombo(label, value, names, nullptr, fill())) saveAnimator(ctx, "Change Transition");
        };
        stateRow("From", t.from, true);
        stateRow("To", t.to, false);
        if (m_live.in3D) {
            inspector::propertyLabel("Fade", "Seconds it takes. Below 0: the component's Fade");
            ImGui::SetNextItemWidth(fill());
            ui::dragFloat("##fade", &t.fade, 0.01f, -0.01f, 10.0f, t.fade < 0.0f ? "as the component" : "%.2f s");
            if (ImGui::IsItemDeactivatedAfterEdit()) {
                if (t.fade < 0.0f) t.fade = -1.0f;
                saveAnimator(ctx, "Change Transition");
            }
        }
        ImGui::Dummy({0.0f, 6.0f});
        title("Conditions");
        ImGui::TextColored(c.textMuted.vec4(), "%s", t.conditions.empty() ? "None: it happens at once" : t.conditions.size() > 1 ? "It happens when all of them hold" : "It happens when");
        std::optional<usize> remove;
        for (usize i = 0; i < t.conditions.size(); ++i) {
            ImGui::PushID(static_cast<int>(i));
            if (drawCondition(ctx, t.conditions[i])) saveAnimator(ctx, "Change Transition");
            ImGui::SameLine(0.0f, 4.0f);
            if (ui::iconButton("##remove", icons::kX, 24.0f, "Remove this condition")) remove = i;
            ImGui::PopID();
        }
        if (remove) {
            t.conditions.erase(t.conditions.begin() + static_cast<std::ptrdiff_t>(*remove));
            saveAnimator(ctx, "Change Transition");
        }
        ImGui::Dummy({0.0f, 2.0f});
        if (ui::secondaryButton("##addCondition", icons::kPlus, "Condition", {110.0f, m.inputHeight})) ui::openMenu("##conditions");
        ui::debugRect("animator.add-condition");
        if (ui::beginPopup("##conditions")) {
            const auto add = [&](const char* label, Condition condition) {
                if (ui::menuItem(label)) {
                    t.conditions.push_back(std::move(condition));
                    saveAnimator(ctx, "Change Transition");
                }
                ui::debugRect(std::format("animator.condition.{}", label));
            };
            for (const Param& p : m_animator.params)
                add(p.name.c_str(), {p.type == Param::Type::Float || p.type == Param::Type::Int ? Condition::Op::Greater : Condition::Op::IsTrue, p.name, 0.0f});
            if (!m_animator.params.empty()) ui::menuSeparator();
            add("Clip has ended", {Condition::Op::End, "", 0.0f});
            ui::endPopup();
        }
        return;
    }

    const auto found = std::ranges::find(g.states, m_selectedState, &State::name);
    if (found == g.states.end()) {
        if (m_run > 0) { // the layer itself
            AnimatorController2D::Layer& l = m_animator.layers[static_cast<usize>(m_run) - 1];
            title("Layer");
            inspector::propertyLabel("Name");
            if (textField("##layerName", l.name, fill(), "layer")) saveAnimator(ctx, "Rename Layer");
            inspector::propertyLabel("Joint", "It plays on this joint and those under it");
            if (nameCombo("##joint", l.joint, m_live.joints, nullptr, fill())) saveAnimator(ctx, "Change Layer");
            inspector::propertyLabel("Weight", "How much it counts: a number from 0 to 1, or a parameter's name");
            if (textField("##weight", l.weight, fill(), "1")) saveAnimator(ctx, "Change Layer");
            ImGui::Dummy({0.0f, 6.0f});
            if (ui::secondaryButton("##removeLayer", icons::kTrash, "Remove Layer", {130.0f, m.inputHeight})) {
                m_animator.layers.erase(m_animator.layers.begin() + m_run - 1);
                m_run = 0;
                m_fit = true;
                saveAnimator(ctx, "Remove Layer");
            }
            return;
        }
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextColored(c.textMuted.vec4(), "Select a state or an arrow to change it. Drag from a state's edge to another to make a transition.");
        ImGui::PopTextWrapPos();
        return;
    }
    State& s = *found;
    title("State");
    inspector::propertyLabel("Name");
    const std::string before = s.name;
    if (textField("##name", s.name, fill(), "state")) {
        const auto same = std::ranges::count(g.states, s.name, &State::name);
        if (s.name.empty() || s.name == "Any" || same > 1) {
            s.name = before;
        } else { // the start and the transitions go with it
            if (g.start == before) g.start = s.name;
            for (Transition& t : g.transitions) {
                if (t.from == before) t.from = s.name;
                if (t.to == before) t.to = s.name;
            }
            m_selectedState = s.name;
            saveAnimator(ctx, "Rename State");
        }
    }
    ui::debugRect("animator.name");
    if (s.name != m_selectedState && ImGui::IsItemActive()) m_selectedState = s.name; // as it's typed
    if (s.blend.empty()) {
        inspector::propertyLabel("Clip");
        if (!m_live.in3D ? clipCombo(ctx, "##clip", s.clip, fill()) : nameCombo("##clip", s.clip, m_live.clips, "None: what's under it", fill())) saveAnimator(ctx, "Change State Clip");
    }
    inspector::propertyLabel("Speed");
    ImGui::SetNextItemWidth(fill());
    ui::dragFloat("##speed", &s.speed, 0.01f, 0.0f, 10.0f, "%.2f");
    if (ImGui::IsItemDeactivatedAfterEdit()) saveAnimator(ctx, "Change State Speed");
    inspector::propertyLabel("Loop", m_live.in3D ? "Starts again at its end; else it stays there" : "Starts again at its end, if its clip does; else it stays there");
    if (ui::checkboxField("##loop", s.loop)) saveAnimator(ctx, "Change State Loop");
    ui::debugRect("animator.loop");
    if (m_live.in3D) {
        inspector::propertyLabel("Blend by", "Mixes clips by a number: idle, walk and run by the speed");
        std::vector<std::string> numbers;
        for (const Param& p : m_animator.params)
            if (p.type == Param::Type::Float) numbers.push_back(p.name);
        std::string by = s.blend;
        ImGui::BeginDisabled(numbers.empty());
        if (nameCombo("##blend", by, numbers.empty() ? std::vector<std::string>{""} : numbers, "Nothing", fill())) {
            if (by.empty()) {
                s.clip = s.points.empty() ? s.clip : s.points.front().clip;
                s.points.clear();
            } else if (s.points.empty()) {
                s.points.push_back({0.0f, s.clip.empty() && !m_live.clips.empty() ? m_live.clips.front() : s.clip});
                s.clip.clear();
            }
            s.blend = by;
            saveAnimator(ctx, "Change Blend");
        }
        ImGui::EndDisabled();
        std::optional<usize> remove;
        for (usize k = 0; k < s.points.size() && !s.blend.empty(); ++k) { // the clips along it
            ImGui::PushID(static_cast<int>(k));
            ImGui::SetNextItemWidth(inspector::kLabelWidth - 6.0f);
            ui::dragFloat("##at", &s.points[k].at, 0.05f, -1e6f, 1e6f, "%.2f");
            if (ImGui::IsItemDeactivatedAfterEdit()) {
                std::ranges::stable_sort(s.points, {}, &State::Point::at);
                saveAnimator(ctx, "Change Blend");
            }
            ImGui::SameLine(0.0f, 6.0f);
            if (nameCombo("##clip", s.points[k].clip, m_live.clips, nullptr, fill() - 28.0f)) saveAnimator(ctx, "Change Blend");
            ImGui::SameLine(0.0f, 4.0f);
            if (ui::iconButton("##remove", icons::kX, 24.0f, "Remove this clip") && s.points.size() > 1) remove = k;
            ImGui::PopID();
        }
        if (remove) {
            s.points.erase(s.points.begin() + static_cast<std::ptrdiff_t>(*remove));
            saveAnimator(ctx, "Change Blend");
        }
        if (!s.blend.empty() && ui::secondaryButton("##addPoint", icons::kPlus, "Clip", {80.0f, m.inputHeight})) {
            s.points.push_back({s.points.empty() ? 0.0f : s.points.back().at + 1.0f, s.points.empty() ? std::string() : s.points.back().clip});
            saveAnimator(ctx, "Change Blend");
        }
    }
    // Where it goes from here; a click shows one.
    ImGui::Dummy({0.0f, 6.0f});
    title("Transitions");
    bool any = false;
    int go = -1;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    for (usize i = 0; i < g.transitions.size(); ++i) {
        const Transition& t = g.transitions[i];
        if (t.from != s.name && t.to != s.name) continue;
        any = true;
        ImGui::PushID(static_cast<int>(1000 + i));
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float w = fill(), h = 24.0f;
        if (ImGui::InvisibleButton("##go", {w, h})) go = static_cast<int>(i);
        ui::rowBackground(dl, p, p + ImVec2(w, h), false, ImGui::IsItemHovered());
        const std::string text = t.from == s.name ? "to " + t.to : "from " + t.from, when = t.conditions.empty() ? "always" : scene::conditionsText(t.conditions);
        const float y = IM_ROUND(p.y + (h - m.fontUi * 1.2f) * 0.5f);
        ui::drawText(dl, fonts().regular, m.fontUi, {p.x + 6.0f, y}, c.textPrimary.u32(), text);
        dl->PushClipRect({p.x + 100.0f, p.y}, {p.x + w - 4.0f, p.y + h}, true);
        ui::drawText(dl, fonts().mono, m.fontCaption, {p.x + 100.0f, y + 1.0f}, c.textMuted.u32(), when);
        dl->PopClipRect();
        ImGui::PopID();
    }
    if (!any) ImGui::TextColored(c.textMuted.vec4(), "None: drag from its edge to another state");
    if (go >= 0) {
        select({});
        m_transition = go;
    }
}

// parameter, how, value: as wide as there's room, less a button.
bool AnimatorPanel::drawCondition(EditorContext&, Condition& condition) {
    using Op = Condition::Op;
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    const float w = ImGui::GetContentRegionAvail().x - 28.0f;
    if (condition.op == Op::End) {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        ImGui::Dummy({w, m.inputHeight});
        ui::drawText(ImGui::GetWindowDrawList(), fonts().regular, m.fontUi, {p.x + 8.0f, IM_ROUND(p.y + (m.inputHeight - m.fontUi * 1.2f) * 0.5f)}, c.textPrimary.u32(), "The clip has ended");
        return false;
    }
    bool changed = false;
    std::vector<std::string> names;
    for (const Param& p : m_animator.params) names.push_back(p.name);
    const Param* p = m_animator.param(condition.param);
    const bool number = p ? p->type == Param::Type::Float || p->type == Param::Type::Int : condition.op != Op::IsTrue && condition.op != Op::IsFalse;
    const bool trigger = p && p->type == Param::Type::Trigger;
    if (nameCombo("##param", condition.param, names, nullptr, number ? w * 0.42f : w * 0.55f)) {
        const Param* now = m_animator.param(condition.param);
        const bool nowNumber = now && (now->type == Param::Type::Float || now->type == Param::Type::Int);
        if (nowNumber != number) condition.op = nowNumber ? Op::Greater : Op::IsTrue;
        changed = true;
    }
    ImGui::SameLine(0.0f, 4.0f);
    if (trigger) {
        const ImVec2 at = ImGui::GetCursorScreenPos();
        ImGui::Dummy({w * 0.45f - 4.0f, m.inputHeight});
        ui::drawText(ImGui::GetWindowDrawList(), fonts().regular, m.fontUi, {at.x + 6.0f, IM_ROUND(at.y + (m.inputHeight - m.fontUi * 1.2f) * 0.5f)}, c.textSecondary.u32(), "is set off");
        return changed;
    }
    static constexpr std::pair<Op, const char*> kNumber[] = {{Op::Greater, ">"}, {Op::Less, "<"}, {Op::GreaterEqual, ">="}, {Op::LessEqual, "<="}, {Op::Equal, "="}, {Op::NotEqual, "is not"}};
    static constexpr std::pair<Op, const char*> kYes[] = {{Op::IsTrue, "is yes"}, {Op::IsFalse, "is no"}};
    const std::span<const std::pair<Op, const char*>> ops = number ? std::span<const std::pair<Op, const char*>>(kNumber) : std::span<const std::pair<Op, const char*>>(kYes);
    const auto current = std::ranges::find(ops, condition.op, &std::pair<Op, const char*>::first);
    ImGui::SetNextItemWidth(number ? w * 0.26f - 4.0f : w * 0.45f - 4.0f);
    if (ui::beginCombo("##op", current == ops.end() ? "?" : current->second)) {
        for (const auto& [op, label] : ops)
            if (ui::comboItem(label, op == condition.op) && op != condition.op) {
                condition.op = op;
                changed = true;
            }
        ui::endCombo();
    }
    if (number) {
        ImGui::SameLine(0.0f, 4.0f);
        ImGui::SetNextItemWidth(w * 0.32f - 4.0f);
        ui::dragFloat("##value", &condition.value, 0.05f, -1e6f, 1e6f, p && p->type == Param::Type::Int ? "%.0f" : "%.2f");
        changed |= ImGui::IsItemDeactivatedAfterEdit();
    }
    return changed;
}

} // namespace ayana::editor
