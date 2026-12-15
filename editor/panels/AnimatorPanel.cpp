#include "AnimatorPanel.h"

#include "../app/Fonts.h"
#include "../app/Icons.h"
#include "../app/Widgets.h"

#include <ayana/assets/AssetDatabase.h>
#include <ayana/core/Log.h>
#include <ayana/render/TextureCache.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <format>
#include <fstream>
#include <iterator>
#include <optional>

namespace ayana::editor {

using scene::AnimationClip2D;
using scene::AnimatorController2D;

namespace {
bool endsWith(std::string_view s, std::string_view tail) { return s.size() >= tail.size() && s.substr(s.size() - tail.size()) == tail; }

std::optional<std::string> readAsset(EditorContext& ctx, const std::string& path) {
    if (!ctx.assets || !ctx.assets->isOpen()) return std::nullopt;
    std::ifstream f(ctx.assets->absolutePath(path), std::ios::binary);
    if (!f) return std::nullopt;
    return std::string(std::istreambuf_iterator<char>(f), {});
}

u64 revisionOf(EditorContext& ctx, const std::string& path) {
    const assets::AssetInfo* a = ctx.assets ? ctx.assets->find(path) : nullptr;
    return a ? a->revision : 0;
}

// A text field that edits `value` and says when the edit is done (focus left or Enter).
bool textField(const char* id, std::string& value, float width, const char* hint = "") {
    char buf[256];
    std::snprintf(buf, sizeof(buf), "%s", value.c_str());
    ImGui::SetNextItemWidth(width);
    if (ImGui::InputTextWithHint(id, hint, buf, sizeof(buf))) value = buf;
    return ImGui::IsItemDeactivatedAfterEdit();
}

// A compact asset picker for a row: the project's assets of `type`, and none.
bool assetCombo(EditorContext& ctx, const char* id, std::string& path, assets::AssetType type, float width) {
    bool changed = false;
    ImGui::SetNextItemWidth(width);
    if (ImGui::BeginCombo(id, path.empty() ? "(none)" : path.c_str())) {
        if (ImGui::Selectable("(none)", path.empty()) && !path.empty()) {
            path.clear();
            changed = true;
        }
        if (ctx.assets)
            for (const assets::AssetInfo* a : ctx.assets->all())
                if (a->type == type && ImGui::Selectable(a->path.c_str(), a->path == path) && a->path != path) {
                    path = a->path;
                    changed = true;
                }
        ImGui::EndCombo();
    }
    return changed;
}

void sectionHeading(const char* text) {
    const ThemeColors& c = colors();
    ImGui::Dummy({0.0f, 4.0f});
    ui::text(text, fonts().semibold, metrics().fontUi + 0.5f, c.textPrimary.u32());
    ImGui::Dummy({0.0f, 1.0f});
}
} // namespace

AnimatorPanel::AnimatorPanel() : Panel("Animator", "Animator", icons::kGitBranch) {}

void AnimatorPanel::follow(EditorContext& ctx) {
    // An animator or clip picked in Assets wins; then the selected object's Animator 2D, when the selection changes.
    if (ctx.selectedAsset != m_lastAsset) {
        m_lastAsset = ctx.selectedAsset;
        if (endsWith(m_lastAsset, ".animator") || endsWith(m_lastAsset, ".anim")) m_path = m_lastAsset;
    }
    if (ctx.selected != m_lastEntity) {
        m_lastEntity = ctx.selected;
        const scene::Animator2D* a = ctx.scene && ctx.scene->exists(ctx.selected) ? ctx.scene->get<scene::Animator2D>(ctx.selected) : nullptr;
        if (a && !a->animator.empty()) m_path = a->animator;
    }
}

bool AnimatorPanel::reload(EditorContext& ctx) {
    const u64 rev = revisionOf(ctx, m_path);
    if (rev == m_revision) return true;
    const std::optional<std::string> text = readAsset(ctx, m_path);
    if (!text) return false;
    m_revision = rev;
    m_errors.clear();
    if (endsWith(m_path, ".animator")) {
        m_animator = scene::parseAnimator(*text, m_errors);
        if (!m_animator.state(m_selectedState)) m_selectedState = m_animator.start;
    } else {
        m_clipPath.clear(); // the clip view reads it
    }
    return true;
}

void AnimatorPanel::saveAnimator(EditorContext& ctx, const char* what) {
    if (!ctx.assetOps.writeText) return;
    const std::string name = std::format("{} in {}", what, std::filesystem::path(m_path).filename().string());
    if (std::string e = ctx.assetOps.writeText(m_path, scene::writeAnimator(m_animator), name); !e.empty()) log::error("{}", e);
    m_revision = revisionOf(ctx, m_path);
}

void AnimatorPanel::saveClip(EditorContext& ctx, const char* what) {
    if (!ctx.assetOps.writeText) return;
    const std::string name = std::format("{} in {}", what, std::filesystem::path(m_clipPath).filename().string());
    if (std::string e = ctx.assetOps.writeText(m_clipPath, scene::writeClip(m_clip), name); !e.empty()) log::error("{}", e);
    m_clipRevision = revisionOf(ctx, m_clipPath);
}

void AnimatorPanel::draw(EditorContext& ctx) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    follow(ctx);
    if (m_path.empty() || !reload(ctx)) {
        ImGui::Dummy({0.0f, 6.0f});
        ImGui::TextColored(c.textMuted.vec4(), m_path.empty() ? "Select an object with an Animator 2D, or an animator or clip in Assets."
                                                               : "This file can't be read.");
        ImGui::Dummy({0.0f, 4.0f});
        if (ui::secondaryButton("##newAnimator", icons::kPlus, "New Animator", {130.0f, m.inputHeight}) && ctx.assetOps.newAnimator)
            if (std::string p = ctx.assetOps.newAnimator(""); !p.empty()) m_path = p;
        ImGui::SameLine(0.0f, 6.0f);
        if (ui::secondaryButton("##newClip", icons::kPlus, "New Clip", {110.0f, m.inputHeight}) && ctx.assetOps.newClip)
            if (std::string p = ctx.assetOps.newClip(""); !p.empty()) m_path = p;
        return;
    }
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(c.textSecondary.vec4(), "%s", m_path.c_str());
    for (const std::string& e : m_errors) ImGui::TextColored(c.statusError.vec4(), "%s", e.c_str());
    if (endsWith(m_path, ".animator")) drawAnimator(ctx);
    else drawClip(ctx, m_path, {});
}

void AnimatorPanel::drawAnimator(EditorContext& ctx) {
    using Type = AnimatorController2D::Param::Type;
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    AnimatorController2D& a = m_animator;
    // The state the selected object is in, during Play.
    std::string playing;
    if (ctx.playing && ctx.scene && ctx.scene->exists(ctx.selected))
        if (const scene::Animator2D* an = ctx.scene->get<scene::Animator2D>(ctx.selected); an && an->loaded == m_path) playing = an->state;
    const float w = ImGui::GetContentRegionAvail().x;

    sectionHeading("Parameters");
    std::optional<usize> removeParam;
    static constexpr const char* kTypes[] = {"float", "int", "bool", "trigger"};
    for (usize i = 0; i < a.params.size(); ++i) {
        AnimatorController2D::Param& p = a.params[i];
        ImGui::PushID(static_cast<int>(i));
        if (textField("##name", p.name, std::max(80.0f, w * 0.35f), "name")) saveAnimator(ctx, "Rename Parameter");
        ImGui::SameLine(0.0f, 6.0f);
        ImGui::SetNextItemWidth(90.0f);
        if (ImGui::BeginCombo("##type", kTypes[static_cast<int>(p.type)])) {
            for (int t = 0; t < 4; ++t)
                if (ImGui::Selectable(kTypes[t], static_cast<int>(p.type) == t) && static_cast<int>(p.type) != t) {
                    p.type = static_cast<Type>(t);
                    p.value = 0.0f;
                    saveAnimator(ctx, "Change Parameter");
                }
            ImGui::EndCombo();
        }
        ImGui::SameLine(0.0f, 6.0f);
        if (p.type == Type::Bool) {
            bool on = p.value != 0.0f;
            if (ui::checkbox("##value", on)) {
                p.value = on ? 1.0f : 0.0f;
                saveAnimator(ctx, "Change Parameter");
            }
        } else if (p.type != Type::Trigger) {
            ImGui::SetNextItemWidth(80.0f);
            ui::dragFloat("##value", &p.value, 0.05f, -1e6f, 1e6f, p.type == Type::Int ? "%.0f" : "%.2f");
            if (ImGui::IsItemDeactivatedAfterEdit()) saveAnimator(ctx, "Change Parameter");
        }
        ImGui::SameLine(0.0f, 6.0f);
        if (ui::iconButton("##remove", icons::kTrash, m.inputHeight, "Remove this parameter")) removeParam = i;
        ImGui::PopID();
    }
    if (removeParam) {
        a.params.erase(a.params.begin() + static_cast<std::ptrdiff_t>(*removeParam));
        saveAnimator(ctx, "Remove Parameter");
    }
    if (ui::dashedButton("##addParam", icons::kPlus, "Add Parameter", m.inputHeight)) {
        std::string name = "param";
        for (int n = 2; a.param(name); ++n) name = std::format("param{}", n);
        a.params.push_back({Type::Float, name, 0.0f});
        saveAnimator(ctx, "Add Parameter");
    }

    sectionHeading("States");
    std::optional<usize> removeState;
    for (usize i = 0; i < a.states.size(); ++i) {
        AnimatorController2D::State& s = a.states[i];
        ImGui::PushID(static_cast<int>(100 + i));
        bool start = a.start == s.name;
        if (ui::checkbox("##start", start) && start) {
            a.start = s.name;
            saveAnimator(ctx, "Set Start State");
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("The state it starts in");
        ImGui::SameLine(0.0f, 6.0f);
        const std::string before = s.name;
        if (textField("##name", s.name, 110.0f, "state")) {
            // Renaming keeps the start and the transitions pointing at it.
            if (a.start == before) a.start = s.name;
            for (auto& t : a.transitions) {
                if (t.from == before) t.from = s.name;
                if (t.to == before) t.to = s.name;
            }
            if (m_selectedState == before) m_selectedState = s.name;
            saveAnimator(ctx, "Rename State");
        }
        ImGui::SameLine(0.0f, 6.0f);
        if (assetCombo(ctx, "##clip", s.clip, assets::AssetType::Animation,
                       std::max(120.0f, ImGui::GetContentRegionAvail().x - 60.0f - 2.0f * m.inputHeight - 30.0f)))
            saveAnimator(ctx, "Change State Clip");
        ImGui::SameLine(0.0f, 6.0f);
        ImGui::SetNextItemWidth(60.0f);
        ui::dragFloat("##speed", &s.speed, 0.01f, 0.0f, 10.0f, "x%.2f");
        if (ImGui::IsItemDeactivatedAfterEdit()) saveAnimator(ctx, "Change State Speed");
        ImGui::SameLine(0.0f, 6.0f);
        if (ui::iconButton("##show", icons::kPlay, m.inputHeight, "Show this state's clip below", m_selectedState == s.name))
            m_selectedState = s.name;
        ImGui::SameLine(0.0f, 6.0f);
        if (ui::iconButton("##remove", icons::kTrash, m.inputHeight, "Remove this state")) removeState = i;
        if (playing == s.name) {
            ImGui::SameLine(0.0f, 6.0f);
            ImGui::TextColored(c.statusOk.vec4(), "playing");
        }
        ImGui::PopID();
    }
    if (removeState) {
        a.states.erase(a.states.begin() + static_cast<std::ptrdiff_t>(*removeState));
        saveAnimator(ctx, "Remove State");
    }
    if (ui::dashedButton("##addState", icons::kPlus, "Add State", m.inputHeight)) {
        std::string name = "State";
        for (int n = 2; a.state(name); ++n) name = std::format("State{}", n);
        a.states.push_back({name, "", 1.0f});
        if (a.start.empty()) a.start = name;
        saveAnimator(ctx, "Add State");
    }

    sectionHeading("Transitions");
    ImGui::TextColored(c.textMuted.vec4(), "Conditions, all needed: speed > 0.1, grounded, !grounded, jump (a trigger), end (the clip played through).");
    std::optional<usize> removeTransition;
    for (usize i = 0; i < a.transitions.size(); ++i) {
        AnimatorController2D::Transition& t = a.transitions[i];
        ImGui::PushID(static_cast<int>(1000 + i));
        const auto stateCombo = [&](const char* id, std::string& value, bool any) {
            ImGui::SetNextItemWidth(100.0f);
            if (ImGui::BeginCombo(id, value.c_str())) {
                if (any && ImGui::Selectable("Any", value == "Any") && value != "Any") {
                    value = "Any";
                    saveAnimator(ctx, "Change Transition");
                }
                for (const auto& s : a.states)
                    if (ImGui::Selectable(s.name.c_str(), value == s.name) && value != s.name) {
                        value = s.name;
                        saveAnimator(ctx, "Change Transition");
                    }
                ImGui::EndCombo();
            }
        };
        stateCombo("##from", t.from, true);
        ImGui::SameLine(0.0f, 6.0f);
        ImGui::TextColored(c.textMuted.vec4(), "to");
        ImGui::SameLine(0.0f, 6.0f);
        stateCombo("##to", t.to, false);
        ImGui::SameLine(0.0f, 6.0f);
        std::string text = scene::conditionsText(t.conditions);
        const bool done = textField("##when", text, std::max(120.0f, ImGui::GetContentRegionAvail().x - m.inputHeight - 6.0f),
                                    "always");
        std::string error;
        const auto parsed = scene::parseConditions(text, error);
        if (done && parsed) {
            t.conditions = *parsed;
            saveAnimator(ctx, "Change Transition");
        }
        ImGui::SameLine(0.0f, 6.0f);
        if (ui::iconButton("##remove", icons::kTrash, m.inputHeight, "Remove this transition")) removeTransition = i;
        if (!parsed) ImGui::TextColored(c.statusError.vec4(), "%s", error.c_str());
        ImGui::PopID();
    }
    if (removeTransition) {
        a.transitions.erase(a.transitions.begin() + static_cast<std::ptrdiff_t>(*removeTransition));
        saveAnimator(ctx, "Remove Transition");
    }
    if (ui::dashedButton("##addTransition", icons::kPlus, "Add Transition", m.inputHeight) && !a.states.empty()) {
        a.transitions.push_back({"Any", a.states.front().name, {}});
        saveAnimator(ctx, "Add Transition");
    }
    for (const std::string& problem : scene::checkAnimator(a)) ImGui::TextColored(c.statusError.vec4(), "%s", problem.c_str());

    // The selected state's clip.
    if (const AnimatorController2D::State* s = a.state(m_selectedState); s && !s->clip.empty()) {
        std::string texture;
        if (ctx.scene && ctx.scene->exists(ctx.selected))
            if (const scene::SpriteRenderer* sr = ctx.scene->get<scene::SpriteRenderer>(ctx.selected)) texture = sr->texture;
        ImGui::Dummy({0.0f, 6.0f});
        ImGui::Separator();
        drawClip(ctx, s->clip, texture);
    }
}

void AnimatorPanel::drawClip(EditorContext& ctx, const std::string& path, const std::string& fallbackTexture) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    if (path != m_clipPath || revisionOf(ctx, path) != m_clipRevision) {
        const std::optional<std::string> text = readAsset(ctx, path);
        m_clipPath = path;
        m_clipRevision = revisionOf(ctx, path);
        m_clipErrors.clear();
        m_clip = text ? scene::parseClip(*text, m_clipErrors) : AnimationClip2D{};
        if (!text) m_clipErrors.push_back("This clip can't be read.");
    }
    AnimationClip2D& clip = m_clip;
    sectionHeading(std::format("Clip  {}", path).c_str());
    for (const std::string& e : m_clipErrors) ImGui::TextColored(c.statusError.vec4(), "%s", e.c_str());
    ImGui::PushID("clipView");
    // The preview: the frame it shows now, looping in the panel.
    const std::string texturePath = clip.texture.empty() ? fallbackTexture : clip.texture;
    const render::CachedTexture* tex = ctx.textures && !texturePath.empty() ? ctx.textures->get(texturePath) : nullptr;
    const float box = 96.0f;
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(at, {at.x + box, at.y + box}, c.bgInput.u32(), m.radiusInput);
    if (tex && clip.columns > 0 && clip.rows > 0) {
        const i32 f = scene::clipFrameAt(clip, static_cast<float>(ImGui::GetTime()));
        const float u = 1.0f / static_cast<float>(clip.columns), v = 1.0f / static_cast<float>(clip.rows);
        const float u0 = static_cast<float>(f % clip.columns) * u, v0 = static_cast<float>(f / clip.columns) * v;
        dl->AddImage(ui::texture(tex->preview), {at.x + 4.0f, at.y + 4.0f}, {at.x + box - 4.0f, at.y + box - 4.0f}, {u0, v0},
                     {u0 + u, v0 + v});
    } else {
        ui::drawText(dl, fonts().regular, m.fontCaption, {at.x + 8.0f, at.y + box * 0.5f - 6.0f}, c.textFaint.u32(), "no sheet");
    }
    ImGui::SetCursorScreenPos({at.x + box + 10.0f, at.y});
    ImGui::BeginGroup();
    const auto label = [&](const char* text) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(c.textSecondary.vec4(), "%s", text);
        ImGui::SameLine(80.0f + box + 10.0f);
    };
    label("Sheet");
    if (assetCombo(ctx, "##texture", clip.texture, assets::AssetType::Texture, 200.0f)) saveClip(ctx, "Change Clip Sheet");
    label("Grid");
    int grid[2] = {clip.columns, clip.rows};
    ImGui::SetNextItemWidth(120.0f);
    if (ImGui::InputInt2("##grid", grid)) {
        clip.columns = std::max(1, grid[0]);
        clip.rows = std::max(1, grid[1]);
    }
    if (ImGui::IsItemDeactivatedAfterEdit()) saveClip(ctx, "Change Clip Grid");
    label("Frames");
    std::string frames = scene::framesText(clip.frames);
    const bool framesDone = textField("##frames", frames, 160.0f, "0-3 6");
    std::string framesError;
    const auto parsedFrames = scene::parseFrames(frames, framesError);
    if (framesDone && parsedFrames) {
        clip.frames = *parsedFrames;
        saveClip(ctx, "Change Clip Frames");
    }
    if (!parsedFrames) ImGui::TextColored(c.statusError.vec4(), "%s", framesError.c_str());
    label("FPS");
    ImGui::SetNextItemWidth(80.0f);
    ui::dragFloat("##fps", &clip.fps, 0.1f, 0.0f, 120.0f, "%.1f");
    if (ImGui::IsItemDeactivatedAfterEdit()) saveClip(ctx, "Change Clip Speed");
    ImGui::SameLine(0.0f, 12.0f);
    if (ui::checkbox("##loop", clip.loop)) saveClip(ctx, "Change Clip Loop");
    ImGui::SameLine(0.0f, 4.0f);
    ImGui::TextColored(c.textSecondary.vec4(), "Loop");
    label("Events");
    std::string events;
    for (const auto& e : clip.events) events += (events.empty() ? "" : ", ") + std::format("{} {}", e.frame, e.name);
    if (textField("##events", events, 200.0f, "2 step, 5 land")) {
        // "frame name" pairs, through the clip format's own reader.
        std::string text;
        for (std::string_view rest = events; !rest.empty();) {
            const usize comma = rest.find(',');
            text += "event = " + std::string(rest.substr(0, comma)) + "\n";
            rest = comma == std::string_view::npos ? std::string_view() : rest.substr(comma + 1);
        }
        std::vector<std::string> errors;
        const AnimationClip2D parsed = scene::parseClip(text, errors);
        if (errors.empty()) {
            clip.events = parsed.events;
            saveClip(ctx, "Change Clip Events");
        } else {
            m_clipErrors = {"Events are a frame and a name, separated by commas: 2 step, 5 land"};
        }
    }
    ImGui::EndGroup();
    ImGui::SetCursorScreenPos({at.x, std::max(ImGui::GetCursorScreenPos().y, at.y + box + 6.0f)});
    ImGui::Dummy({0.0f, 0.0f});
    ImGui::PopID();
}

} // namespace ayana::editor
