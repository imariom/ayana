#include "AnimatorPanel.h"

#include "../app/Fonts.h"
#include "../app/Icons.h"
#include "../app/Widgets.h"

#include <ayana/assets/AssetDatabase.h>
#include <ayana/core/Log.h>
#include <ayana/render/TextureCache.h>
#include <ayana/scene/SpriteSkin.h>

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
        const bool there = ctx.scene && ctx.scene->exists(ctx.selected);
        const scene::Animator2D* a = there ? ctx.scene->get<scene::Animator2D>(ctx.selected) : nullptr;
        const scene::Animator3D* b = there ? ctx.scene->get<scene::Animator3D>(ctx.selected) : nullptr;
        if (a && !a->animator.empty()) m_path = a->animator;
        else if (b && !b->animator.empty()) m_path = b->animator;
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
        m_clipRevision = ~0ull; // the clip view reads it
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
        ImGui::TextColored(c.textMuted.vec4(), m_path.empty() ? "Select an object with an Animator 2D or 3D, or an animator or clip in Assets."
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
    {
        ui::PathFont pathFont;
        ImGui::TextColored(c.textSecondary.vec4(), "%s", m_path.c_str());
    }
    for (const std::string& e : m_errors) ImGui::TextColored(c.statusError.vec4(), "%s", e.c_str());
    if (endsWith(m_path, ".animator")) drawAnimator(ctx);
    else drawClip(ctx, m_path, {});
}

void AnimatorPanel::drawAnimator(EditorContext& ctx) {
    using Type = AnimatorController2D::Param::Type;
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    AnimatorController2D& a = m_animator;
    // The states the selected object is in, during Play: the body's, and each layer's.
    std::vector<std::string> playing;
    // For an Animator 3D (D-262): an object with one that uses this animator says which clips there are.
    const render::CachedModel* model = nullptr;
    bool in3D = !a.layers.empty() || !a.events.empty() || std::ranges::any_of(a.states, [](const auto& s) { return !s.blend.empty() || !s.loop || (!s.clip.empty() && !endsWith(s.clip, ".anim")); });
    if (ctx.scene && ctx.scene->exists(ctx.selected)) {
        if (const scene::Animator2D* an = ctx.scene->get<scene::Animator2D>(ctx.selected); ctx.playing && an && an->loaded == m_path) playing.push_back(an->state);
        const scene::Animator3D* an = ctx.scene->get<scene::Animator3D>(ctx.selected);
        const scene::MeshRenderer* mesh = ctx.scene->get<scene::MeshRenderer>(ctx.selected);
        if (an && an->animator == m_path) {
            in3D = true;
            if (mesh && ctx.models) model = ctx.models->animated(mesh->model);
            if (ctx.playing && an->loaded == m_path)
                for (const scene::Animator3D::Run& run : an->runs) playing.push_back(run.state);
        }
    }
    const auto modelCombo = [&](const char* id, std::string& value, const std::vector<std::string>& names, const char* none, float width) {
        ImGui::SetNextItemWidth(width);
        bool changed = false;
        if (names.empty()) return textField(id, value, width, none); // no model to ask
        if (ImGui::BeginCombo(id, value.empty() ? none : value.c_str())) {
            if (ImGui::Selectable(none, value.empty()) && !value.empty()) {
                value.clear();
                changed = true;
            }
            for (const std::string& n : names)
                if (ImGui::Selectable(n.c_str(), n == value) && n != value) {
                    value = n;
                    changed = true;
                }
            ImGui::EndCombo();
        }
        return changed;
    };
    static const std::vector<std::string> kNoNames;
    const std::vector<std::string>& clips = model ? model->clips : kNoNames;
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

    // The states and transitions of the body (run 0), or of a layer.
    const auto graph = [&](std::vector<AnimatorController2D::State>& states, std::string& start, std::vector<AnimatorController2D::Transition>& transitions, int run) {
        const auto readOnlyText = [&](const char* text, float width) {
            const ImVec2 at = ImGui::GetCursorScreenPos();
            ImGui::Dummy({width, m.inputHeight});
            ui::drawText(ImGui::GetWindowDrawList(), fonts().regular, m.fontUi, {at.x + 8.0f, at.y + (m.inputHeight - m.fontUi) * 0.5f - 1.0f}, c.textMuted.u32(), text);
        };
        ImGui::PushID(run);
        std::optional<usize> removeState;
        for (usize i = 0; i < states.size(); ++i) {
            AnimatorController2D::State& s = states[i];
            ImGui::PushID(static_cast<int>(100 + i));
            bool starts = start == s.name;
            if (ui::checkbox("##start", starts) && starts) {
                start = s.name;
                saveAnimator(ctx, "Set Start State");
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("The state it starts in");
            ImGui::SameLine(0.0f, 6.0f);
            const std::string before = s.name;
            if (textField("##name", s.name, 110.0f, "state")) {
                // Renaming keeps the start and the transitions pointing at it.
                if (start == before) start = s.name;
                for (auto& t : transitions) {
                    if (t.from == before) t.from = s.name;
                    if (t.to == before) t.to = s.name;
                }
                if (m_selectedState == before) m_selectedState = s.name;
                saveAnimator(ctx, "Rename State");
            }
            ImGui::SameLine(0.0f, 6.0f);
            const float clipWidth = std::max(120.0f, ImGui::GetContentRegionAvail().x - 60.0f - 2.0f * m.inputHeight - 30.0f);
            if (!in3D ? assetCombo(ctx, "##clip", s.clip, assets::AssetType::Animation, clipWidth)
                      : s.blend.empty() ? modelCombo("##clip", s.clip, clips, "(no clip: what's under it)", clipWidth) : (readOnlyText("a blend", clipWidth), false))
                saveAnimator(ctx, "Change State Clip");
            ImGui::SameLine(0.0f, 6.0f);
            ImGui::SetNextItemWidth(60.0f);
            ui::dragFloat("##speed", &s.speed, 0.01f, 0.0f, 10.0f, "x%.2f");
            if (ImGui::IsItemDeactivatedAfterEdit()) saveAnimator(ctx, "Change State Speed");
            ImGui::SameLine(0.0f, 6.0f);
            if (in3D) {
                if (ui::iconButton("##loop", icons::kRefreshCw, m.inputHeight, s.loop ? "Starts again at its end" : "Plays once, and stays at its end", s.loop)) {
                    s.loop = !s.loop;
                    saveAnimator(ctx, "Change State Loop");
                }
            } else if (ui::iconButton("##show", icons::kPlay, m.inputHeight, "Show this state's clip below", m_selectedState == s.name)) {
                m_selectedState = s.name;
            }
            ImGui::SameLine(0.0f, 6.0f);
            if (ui::iconButton("##remove", icons::kTrash, m.inputHeight, "Remove this state")) removeState = i;
            if (static_cast<usize>(run) < playing.size() && playing[static_cast<usize>(run)] == s.name) {
                ImGui::SameLine(0.0f, 6.0f);
                ImGui::TextColored(c.statusOk.vec4(), "playing");
            }
            if (in3D) { // mixed by a parameter: which one, and the clips along it
                ImGui::Dummy({m.inputHeight, 0.0f});
                ImGui::SameLine(0.0f, 6.0f);
                ImGui::SetNextItemWidth(110.0f);
                if (ImGui::BeginCombo("##blend", s.blend.empty() ? "No blend" : s.blend.c_str())) {
                    if (ImGui::Selectable("No blend", s.blend.empty()) && !s.blend.empty()) {
                        s.blend.clear();
                        s.points.clear();
                        saveAnimator(ctx, "Change Blend");
                    }
                    for (const auto& p : a.params)
                        if (p.type == Type::Float && ImGui::Selectable(p.name.c_str(), s.blend == p.name) && s.blend != p.name) {
                            s.blend = p.name;
                            if (s.points.empty()) s.points.push_back({0.0f, s.clip.empty() && !clips.empty() ? clips.front() : s.clip});
                            s.clip.clear();
                            saveAnimator(ctx, "Change Blend");
                        }
                    ImGui::EndCombo();
                }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("Mixes clips by a float parameter: idle, walk and run by the speed");
                std::optional<usize> removePoint;
                for (usize k = 0; k < s.points.size() && !s.blend.empty(); ++k) {
                    ImGui::PushID(static_cast<int>(k));
                    ImGui::Dummy({m.inputHeight + 24.0f, 0.0f});
                    ImGui::SameLine(0.0f, 6.0f);
                    ImGui::SetNextItemWidth(70.0f);
                    ui::dragFloat("##at", &s.points[k].at, 0.05f, -1e6f, 1e6f, "%.2f");
                    if (ImGui::IsItemDeactivatedAfterEdit()) {
                        std::ranges::stable_sort(s.points, {}, &AnimatorController2D::State::Point::at);
                        saveAnimator(ctx, "Change Blend");
                    }
                    ImGui::SameLine(0.0f, 6.0f);
                    if (modelCombo("##clip", s.points[k].clip, clips, "clip", std::max(120.0f, ImGui::GetContentRegionAvail().x - m.inputHeight - 12.0f))) saveAnimator(ctx, "Change Blend");
                    ImGui::SameLine(0.0f, 6.0f);
                    if (ui::iconButton("##remove", icons::kTrash, m.inputHeight, "Remove this clip") && s.points.size() > 1) removePoint = k;
                    ImGui::PopID();
                }
                if (removePoint) {
                    s.points.erase(s.points.begin() + static_cast<std::ptrdiff_t>(*removePoint));
                    saveAnimator(ctx, "Change Blend");
                }
                if (!s.blend.empty()) {
                    ImGui::Dummy({m.inputHeight + 24.0f, 0.0f});
                    ImGui::SameLine(0.0f, 6.0f);
                    if (ui::iconButton("##addPoint", icons::kPlus, m.inputHeight, "Add a clip to the blend")) {
                        s.points.push_back({s.points.back().at + 1.0f, s.points.back().clip});
                        saveAnimator(ctx, "Change Blend");
                    }
                }
            }
            ImGui::PopID();
        }
        if (removeState) {
            states.erase(states.begin() + static_cast<std::ptrdiff_t>(*removeState));
            saveAnimator(ctx, "Remove State");
        }
        if (ui::dashedButton("##addState", icons::kPlus, "Add State", m.inputHeight)) {
            std::string name = "State";
            const auto taken = [&](const std::string& n) {
                const auto in = [&](const auto& list) { return std::ranges::any_of(list, [&](const auto& s) { return s.name == n; }); };
                return in(a.states) || std::ranges::any_of(a.layers, [&](const auto& l) { return in(l.states); });
            };
            for (int n = 2; taken(name); ++n) name = std::format("State{}", n);
            states.push_back({name, "", 1.0f});
            if (start.empty()) start = name;
            saveAnimator(ctx, "Add State");
        }

        if (run == 0) sectionHeading("Transitions");
        else ImGui::Dummy({0.0f, 4.0f});
        if (run == 0) ImGui::TextColored(c.textMuted.vec4(), "Conditions, all needed: speed > 0.1, grounded, !grounded, jump (a trigger), end (the clip played through).");
        std::optional<usize> removeTransition;
        for (usize i = 0; i < transitions.size(); ++i) {
            AnimatorController2D::Transition& t = transitions[i];
            ImGui::PushID(static_cast<int>(1000 + i));
            const auto stateCombo = [&](const char* id, std::string& value, bool any) {
                ImGui::SetNextItemWidth(100.0f);
                if (ImGui::BeginCombo(id, value.c_str())) {
                    if (any && ImGui::Selectable("Any", value == "Any") && value != "Any") {
                        value = "Any";
                        saveAnimator(ctx, "Change Transition");
                    }
                    for (const auto& s : states)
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
            if (in3D) {
                ImGui::SetNextItemWidth(64.0f);
                ui::dragFloat("##fade", &t.fade, 0.01f, -0.01f, 10.0f, t.fade < 0.0f ? "default" : "%.2f s");
                if (ImGui::IsItemDeactivatedAfterEdit()) {
                    if (t.fade < 0.0f) t.fade = -1.0f;
                    saveAnimator(ctx, "Change Transition");
                }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("Seconds it takes. Below 0: the component's Fade");
                ImGui::SameLine(0.0f, 6.0f);
            }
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
            transitions.erase(transitions.begin() + static_cast<std::ptrdiff_t>(*removeTransition));
            saveAnimator(ctx, "Remove Transition");
        }
        if (ui::dashedButton("##addTransition", icons::kPlus, "Add Transition", m.inputHeight) && !states.empty()) {
            transitions.push_back({"Any", states.front().name, {}});
            saveAnimator(ctx, "Add Transition");
        }
        ImGui::PopID();
    };
    sectionHeading("States");
    graph(a.states, a.start, a.transitions, 0);

    if (in3D) {
        sectionHeading("Layers");
        ImGui::TextColored(c.textMuted.vec4(), "Play over the states above, on one joint and those under it. How much they count: a number, or a parameter.");
        std::optional<usize> removeLayer;
        std::vector<std::string> joints;
        if (model)
            for (const assets::ModelNode& n : model->nodes) joints.push_back(n.name);
        for (usize i = 0; i < a.layers.size(); ++i) {
            AnimatorController2D::Layer& l = a.layers[i];
            ImGui::PushID(static_cast<int>(5000 + i));
            if (textField("##name", l.name, 110.0f, "layer")) saveAnimator(ctx, "Rename Layer");
            ImGui::SameLine(0.0f, 6.0f);
            if (modelCombo("##joint", l.joint, joints, "joint", std::max(120.0f, ImGui::GetContentRegionAvail().x - 90.0f - m.inputHeight - 18.0f))) saveAnimator(ctx, "Change Layer");
            ImGui::SameLine(0.0f, 6.0f);
            if (textField("##weight", l.weight, 90.0f, "1")) saveAnimator(ctx, "Change Layer");
            ImGui::SameLine(0.0f, 6.0f);
            if (ui::iconButton("##remove", icons::kTrash, m.inputHeight, "Remove this layer")) removeLayer = i;
            graph(l.states, l.start, l.transitions, static_cast<int>(i) + 1);
            ImGui::PopID();
        }
        if (removeLayer) {
            a.layers.erase(a.layers.begin() + static_cast<std::ptrdiff_t>(*removeLayer));
            saveAnimator(ctx, "Remove Layer");
        }
        const bool add_layer = ui::dashedButton("##addLayer", icons::kPlus, "Add Layer", m.inputHeight);
        ui::debugRect("animator.add-layer");
        if (add_layer) {
            const std::string number = a.layers.empty() ? "" : std::to_string(a.layers.size() + 1);
            a.layers.push_back({.name = "Layer" + number, .joint = joints.empty() ? "Spine" : joints.front(), .states = {{"Free" + number, "", 1.0f}}, .start = "Free" + number});
            saveAnimator(ctx, "Add Layer");
        }

        sectionHeading("Events");
        std::optional<usize> removeEvent;
        for (usize i = 0; i < a.events.size(); ++i) {
            AnimatorController2D::ClipEvent& e = a.events[i];
            ImGui::PushID(static_cast<int>(9000 + i));
            ImGui::SetNextItemWidth(70.0f);
            ui::dragFloat("##at", &e.seconds, 0.01f, 0.0f, 1e4f, "%.2f s");
            if (ImGui::IsItemDeactivatedAfterEdit()) saveAnimator(ctx, "Change Event");
            ImGui::SameLine(0.0f, 6.0f);
            if (textField("##name", e.name, 110.0f, "event")) saveAnimator(ctx, "Change Event");
            ImGui::SameLine(0.0f, 6.0f);
            if (modelCombo("##clip", e.clip, clips, "clip", std::max(120.0f, ImGui::GetContentRegionAvail().x - m.inputHeight - 12.0f))) saveAnimator(ctx, "Change Event");
            ImGui::SameLine(0.0f, 6.0f);
            if (ui::iconButton("##remove", icons::kTrash, m.inputHeight, "Remove this event")) removeEvent = i;
            ImGui::PopID();
        }
        if (removeEvent) {
            a.events.erase(a.events.begin() + static_cast<std::ptrdiff_t>(*removeEvent));
            saveAnimator(ctx, "Remove Event");
        }
        const bool add_event = ui::dashedButton("##addEvent", icons::kPlus, "Add Event", m.inputHeight);
        ui::debugRect("animator.add-event");
        if (add_event) {
            a.events.push_back({0.0f, "event", clips.empty() ? "Clip" : clips.front()});
            saveAnimator(ctx, "Add Event");
        }
    }
    for (const std::string& problem : scene::checkAnimator(a)) ImGui::TextColored(c.statusError.vec4(), "%s", problem.c_str());

    // The selected state's clip.
    if (const AnimatorController2D::State* s = a.state(m_selectedState); s && !in3D && !s->clip.empty()) {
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
        if (path != m_clipPath) { // another clip plays from its start
            m_timeline.select(Timeline::Part::None, -1);
            m_head = 0.0f;
            m_playing = true;
        }
        m_clipPath = path;
        m_clipRevision = revisionOf(ctx, path);
        m_clipErrors.clear();
        m_clip = text ? scene::parseClip(*text, m_clipErrors) : AnimationClip2D{};
        if (!text) m_clipErrors.push_back("This clip can't be read.");
    }
    AnimationClip2D& clip = m_clip;
    if (path != m_path) sectionHeading(std::format("Clip  {}", path).c_str()); // a clip on its own is named above
    for (const std::string& e : m_clipErrors) ImGui::TextColored(c.statusError.vec4(), "%s", e.c_str());
    ImGui::PushID("clipView");
    // The preview: the frame the timeline's playhead is on.
    const float length = static_cast<float>(clip.steps()); // frames, or a bone clip's seconds at its fps (D-299)
    if (m_playing) {
        m_head += ImGui::GetIO().DeltaTime * clip.fps;
        if (m_head >= length) {
            if (clip.loop && length > 0.0f) m_head = std::fmod(m_head, length);
            else seek(length - 1.0f);
        }
    }
    m_head = std::clamp(m_head, 0.0f, std::max(0.0f, length - 0.001f)); // the clip may be shorter now
    const std::string texturePath = clip.texture.empty() ? fallbackTexture : clip.texture;
    const render::CachedTexture* tex = ctx.textures && !texturePath.empty() ? ctx.textures->get(texturePath) : nullptr;
    const float box = Timeline::height() + m.inputHeight + ImGui::GetStyle().ItemSpacing.y;
    const ImVec2 at = ImGui::GetCursorScreenPos();
    drawPreview(ctx, tex, at, box);
    ImGui::SetCursorScreenPos({at.x + box + 10.0f, at.y});
    ImGui::BeginGroup();
    drawTimeline(ctx, tex);
    ImGui::EndGroup();
    ImGui::SetCursorScreenPos({at.x, at.y + box + 6.0f});
    const auto label = [&](const char* text) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(c.textSecondary.vec4(), "%s", text);
        ImGui::SameLine(80.0f);
    };
    label("Sheet");
    if (assetCombo(ctx, "##texture", clip.texture, assets::AssetType::Texture, 200.0f)) saveClip(ctx, "Change Clip Sheet");
    label("Grid");
    int grid[2] = {clip.columns, clip.rows};
    ImGui::SetNextItemWidth(120.0f);
    if (ImGui::InputInt2("##grid", grid)) {
        clip.columns = std::max(1, grid[0]);
        clip.rows = std::max(1, grid[1]);
        clip.pictures = true;
    }
    if (ImGui::IsItemDeactivatedAfterEdit()) saveClip(ctx, "Change Clip Grid");
    label("Frames");
    std::string frames = scene::framesText(clip.frames);
    const bool framesDone = textField("##frames", frames, 160.0f, "0-3 6");
    std::string framesError;
    const auto parsedFrames = scene::parseFrames(frames, framesError);
    if (framesDone && parsedFrames) {
        clip.frames = *parsedFrames;
        clip.pictures = true;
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
    drawBoneTracks(ctx, clip, label);
    ImGui::PopID();
}

// A clip's bone tracks (D-299): what each does, to which bone, and its keys as text; the selected object's Sprite Skin
// shows the pose at the playhead in the Scene view.
void AnimatorPanel::drawBoneTracks(EditorContext& ctx, AnimationClip2D& clip, const std::function<void(const char*)>& label) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    using Track = AnimationClip2D::BoneTrack;
    scene::SpriteSkin* skin = ctx.scene && ctx.scene->exists(ctx.selected) && !ctx.playing ? ctx.scene->get<scene::SpriteSkin>(ctx.selected) : nullptr;
    if (skin && !clip.bones.empty() && !skin->bones.empty()) {
        scene::poseSpriteSkin(*skin, &clip, clip.fps > 0.0f ? m_head / clip.fps : 0.0f);
        ctx.skinPreviewFrame = ImGui::GetFrameCount();
    }
    if (!clip.pictures) {
        label("Seconds");
        ImGui::SetNextItemWidth(80.0f);
        ui::dragFloat("##seconds", &clip.seconds, 0.01f, 0.0f, 600.0f, clip.seconds > 0.0f ? "%.2f" : "last key");
        if (ImGui::IsItemDeactivatedAfterEdit()) saveClip(ctx, "Change Clip Length");
    }
    label("Bones");
    static constexpr const char* kKinds[] = {"turn", "move", "stretch"};
    static constexpr const char* kHints[] = {"0 0, 0.5 30, 1 0", "0 0 0, 0.5 0 0.1", "0 1 1, 0.5 1.1 0.9"};
    i32 remove = -1;
    for (usize k = 0; k < clip.bones.size(); ++k) {
        Track& t = clip.bones[k];
        ImGui::PushID(static_cast<int>(k));
        if (k > 0) label("");
        int kind = static_cast<int>(t.kind);
        ImGui::SetNextItemWidth(78.0f);
        if (ImGui::Combo("##kind", &kind, kKinds, 3) && kind != static_cast<int>(t.kind)) {
            t.kind = static_cast<Track::Kind>(kind);
            // From rest: no turn, no move, its own size.
            t.keys = {{0.0f, t.kind == Track::Kind::Stretch ? math::vec2{1.0f, 1.0f} : math::vec2{}}};
            saveClip(ctx, "Change Bone Track");
        }
        ui::debugRect("track.kind");
        ImGui::SameLine(0.0f, 4.0f);
        if (textField("##bone", t.bone, 90.0f, "bone") && !t.bone.empty()) saveClip(ctx, "Change Bone Track");
        ui::debugRect("track.bone");
        ImGui::SameLine(0.0f, 4.0f);
        std::string keys = scene::trackText(t);
        std::string error;
        if (textField("##keys", keys, 200.0f, kHints[kind])) {
            if (auto parsed = scene::parseTrack(keys, t.kind, error)) {
                t.keys = std::move(*parsed);
                saveClip(ctx, "Change Bone Keys");
            } else {
                m_clipErrors = {error};
            }
        }
        ui::debugRect("track.keys");
        ImGui::SameLine(0.0f, 4.0f);
        if (ui::iconButton("##remove", icons::kTrash, m.inputHeight, "Remove this track")) remove = static_cast<i32>(k);
        ImGui::PopID();
    }
    if (remove >= 0) {
        clip.bones.erase(clip.bones.begin() + remove);
        saveClip(ctx, "Remove Bone Track");
    }
    if (!clip.bones.empty()) label("");
    // A new track turns the bone picked in the Scene view (or the first), from rest.
    if (ui::secondaryButton("##addTrack", icons::kPlus, "Track", {0.0f, m.inputHeight})) {
        Track t;
        t.bone = skin && ctx.skinBone >= 0 && ctx.skinBone < static_cast<i32>(skin->bones.size()) ? skin->bones[static_cast<usize>(ctx.skinBone)].name
                 : skin && !skin->bones.empty()                                                   ? skin->bones.front().name
                                                                                                   : "Bone";
        t.keys = {{0.0f, {}}};
        // A clip with no picture of its own yet is a clip of bones only.
        if (clip.bones.empty() && clip.texture.empty() && clip.frames == std::vector<i32>{0} && clip.columns == 1 && clip.rows == 1) clip.pictures = false;
        clip.bones.push_back(std::move(t));
        saveClip(ctx, "Add Bone Track");
    }
    ui::debugRect("track.add");
    if (!skin && clip.bones.empty()) {
        ImGui::SameLine(0.0f, 8.0f);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(c.textMuted.vec4(), "Tracks pose a Sprite Skin's bones");
    }
}

// The frame the playhead is on. Frames stand on their pivots at one scale, as they do in the game, so that a frame that's
// out of line shows. The onion skin puts the pictures before and after it behind it (D-225).
void AnimatorPanel::drawPreview(EditorContext& ctx, const render::CachedTexture* sheet, ImVec2 at, float box) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(at, {at.x + box, at.y + box}, c.bgInput.u32(), m.radiusInput);
    const std::vector<scene::ClipBlock> blocks = scene::clipBlocks(m_clip);
    if (!m_clip.pictures) { // bones only: the selected object shows them, in the Scene view
        ui::drawText(dl, fonts().regular, m.fontCaption, {at.x + 8.0f, at.y + box * 0.5f - 6.0f}, c.textFaint.u32(), "bones");
        return;
    }
    if (!sheet || m_clip.columns < 1 || m_clip.rows < 1 || blocks.empty()) {
        ui::drawText(dl, fonts().regular, m.fontCaption, {at.x + 8.0f, at.y + box * 0.5f - 6.0f}, c.textFaint.u32(), sheet ? "no frames" : "no sheet");
        return;
    }
    const auto view = [&](i32 cell) { return render::frameView(*sheet, m_clip.columns, m_clip.rows, cell); };
    ImVec2 lo{FLT_MAX, FLT_MAX}, hi{-FLT_MAX, -FLT_MAX}; // what all of the clip's frames take up around the pivot, in pixels
    for (const scene::ClipBlock& b : blocks) {
        const render::FrameView v = view(b.cell);
        lo = {std::min(lo.x, -v.pivot.x * v.size.x), std::min(lo.y, (v.pivot.y - 1.0f) * v.size.y)};
        hi = {std::max(hi.x, (1.0f - v.pivot.x) * v.size.x), std::max(hi.y, v.pivot.y * v.size.y)};
    }
    const float scale = (box - 8.0f) / std::max({hi.x - lo.x, hi.y - lo.y, 1.0f});
    const ImVec2 pivot{at.x + box * 0.5f - (lo.x + hi.x) * 0.5f * scale, at.y + box * 0.5f - (lo.y + hi.y) * 0.5f * scale};
    const auto picture = [&](i32 cell, ImU32 tint, const char* name) {
        const render::FrameView v = view(cell);
        const ImVec2 a{pivot.x - v.pivot.x * v.size.x * scale, pivot.y + (v.pivot.y - 1.0f) * v.size.y * scale};
        const ImVec2 b{a.x + v.size.x * scale, a.y + v.size.y * scale};
        dl->AddImage(ui::texture(sheet->preview), a, b, {v.uv.x, v.uv.y}, {v.uv.z, v.uv.w}, tint);
        ui::debugRect(name, a, b);
    };
    const i32 frame = static_cast<i32>(m_head);
    usize now = 0;
    while (now + 1 < blocks.size() && blocks[now + 1].start <= frame) ++now;
    if (ctx.onionSkin && !m_playing && blocks.size() > 1) {
        const usize last = blocks.size() - 1;
        if (now > 0 || m_clip.loop) picture(blocks[now > 0 ? now - 1 : last].cell, c.onionBefore.u32(), "onion.before");
        if (now < last || m_clip.loop) picture(blocks[now < last ? now + 1 : 0].cell, c.onionAfter.u32(), "onion.after");
    }
    picture(blocks[now].cell, IM_COL32_WHITE, "onion.now");
    const float size = 20.0f;
    ImGui::SetCursorScreenPos({at.x + box - size - 4.0f, at.y + box - size - 4.0f});
    if (ui::iconButton("##onion", icons::kLayers2, size, "Onion skin: the frames before (red) and after (green), while stopped", ctx.onionSkin)) {
        ctx.onionSkin = !ctx.onionSkin;
        if (ctx.onionSkin) m_playing = false; // there's nothing to see while it plays
    }
    ui::debugRect("timeline-onion");
}

void AnimatorPanel::seek(float frame) {
    m_playing = false;
    m_head = std::clamp(frame, 0.0f, std::max(0.0f, static_cast<float>(m_clip.steps()) - 0.001f));
}

bool AnimatorPanel::deleteSelected(EditorContext& ctx) {
    if (ImGui::GetFrameCount() - m_focusedAt > 2 || m_timeline.item < 0) return false; // the keyboard is somewhere else
    const usize i = static_cast<usize>(m_timeline.item);
    if (m_timeline.selected == Timeline::Part::Marker && i < m_clip.events.size()) {
        m_clip.events.erase(m_clip.events.begin() + m_timeline.item);
        saveClip(ctx, "Delete Clip Event");
    } else if (m_timeline.selected == Timeline::Part::Block) {
        scene::removeClipBlock(m_clip, i);
        saveClip(ctx, "Delete Clip Frame");
    }
    m_timeline.select(Timeline::Part::None, -1);
    return true;
}

// What the mouse does on the timeline. A drag changes the clip as it goes, from what it was at the start, and is saved as
// one undo step when it ends.
void AnimatorPanel::timelineAction(EditorContext& ctx, const Timeline::Action& action) {
    using Part = Timeline::Part;
    using Action = Timeline::Action;
    const i32 count = static_cast<i32>(m_clip.frames.size());
    switch (action.kind) {
    case Action::None: return;
    case Action::Press: {
        m_dragBase = m_clip;
        m_dragItem = action.item;
        m_dragAt = action.at;
        if (action.part == Part::Playhead) seek(std::floor(action.at));
        else if (action.part == Part::Marker) seek(static_cast<float>(m_clip.events[static_cast<usize>(action.item)].frame));
        else if (action.part == Part::Block) seek(std::floor(action.at));
        return;
    }
    case Action::AddMarker:
        m_clip.events.push_back({std::clamp(static_cast<i32>(std::floor(action.at)), 0, count - 1), "event"});
        saveClip(ctx, "Add Clip Event");
        m_timeline.select(Part::Marker, static_cast<int>(m_clip.events.size()) - 1);
        seek(static_cast<float>(m_clip.events.back().frame));
        m_nameEvent = true;
        return;
    case Action::Cancel: m_clip = m_dragBase; return;
    case Action::Drag:
    case Action::Done: break;
    }
    if (action.part == Part::Playhead) return seek(std::floor(action.at));
    AnimationClip2D clip = m_dragBase;
    const std::vector<scene::ClipBlock> blocks = scene::clipBlocks(clip);
    const usize item = static_cast<usize>(m_dragItem);
    const char* what = "";
    i32 at = 0; // the frame it's on now
    if (action.part == Part::Marker && item < clip.events.size()) {
        what = "Move Clip Event";
        at = clip.events[item].frame = std::clamp(static_cast<i32>(std::floor(action.at)), 0, static_cast<i32>(clip.frames.size()) - 1);
    } else if (action.part == Part::Edge && item < blocks.size()) {
        what = "Change Clip Timing";
        at = blocks[item].start;
        scene::resizeClipBlock(clip, item, static_cast<i32>(std::lround(action.at)) - at);
    } else if (action.part == Part::Block && item < blocks.size()) {
        what = "Move Clip Frame";
        // Past the others whose middle its start has passed, as they are without it.
        const float start = static_cast<float>(blocks[item].start) + action.at - m_dragAt;
        usize to = 0;
        for (usize i = 0; i < blocks.size(); ++i) {
            if (i == item) continue;
            const i32 without = blocks[i].start - (i > item ? blocks[item].length : 0);
            if (static_cast<float>(without) + static_cast<float>(blocks[i].length) * 0.5f >= start) break;
            at += blocks[i].length;
            ++to;
        }
        scene::moveClipBlock(clip, item, to);
    } else {
        return;
    }
    m_clip = std::move(clip);
    if (action.part == Part::Marker) {
        seek(static_cast<float>(at));
    } else { // its number changes as it moves, or joins another of the same picture
        seek(static_cast<float>(at));
        const std::vector<scene::ClipBlock> now = scene::clipBlocks(m_clip);
        for (usize i = 0; i < now.size(); ++i)
            if (at >= now[i].start && at < now[i].start + now[i].length) m_timeline.select(Part::Block, static_cast<int>(i));
    }
    if (action.kind == Action::Done && m_clip != m_dragBase) saveClip(ctx, what);
}

void AnimatorPanel::drawTimeline(EditorContext& ctx, const render::CachedTexture* sheet) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    using Part = Timeline::Part;
    if (ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows)) {
        m_focusedAt = ImGui::GetFrameCount();
        ctx.deleteInTool = [this, &ctx] { return deleteSelected(ctx); };
    }
    std::vector<scene::ClipBlock> blocks = scene::clipBlocks(m_clip);
    // Undo may have taken away what was picked.
    if (m_timeline.item >= static_cast<int>(m_timeline.selected == Part::Marker ? m_clip.events.size() : blocks.size()))
        m_timeline.select(Part::None, -1);
    if (!m_clip.pictures) blocks.clear(); // a clip of bones only (D-299): its time, its events
    const float h = m.inputHeight;
    const i32 count = static_cast<i32>(m_clip.steps());
    const float now = std::floor(m_head);
    if (ui::iconButton("##back", icons::kChevronLeft, h, "Previous frame")) seek(now > 0.0f ? now - 1.0f : static_cast<float>(count - 1));
    ui::debugRect("timeline-back");
    ImGui::SameLine(0.0f, 2.0f);
    if (ui::iconButton("##play", m_playing ? icons::kPause : icons::kPlay, h, m_playing ? "Pause" : "Play")) {
        m_playing = !m_playing;
        if (m_playing && !m_clip.loop && now >= static_cast<float>(count - 1)) m_head = 0.0f;
    }
    ui::debugRect("timeline-play");
    ImGui::SameLine(0.0f, 2.0f);
    if (ui::iconButton("##next", icons::kChevronRight, h, "Next frame")) seek(now + 1.0f < static_cast<float>(count) ? now + 1.0f : 0.0f);
    ui::debugRect("timeline-next");
    ImGui::SameLine(0.0f, 8.0f);
    ImGui::AlignTextToFramePadding();
    ImGui::PushFont(fonts().mono, m.fontMono);
    ImGui::TextColored(c.textMuted.vec4(), "%d / %d  %.2f s", static_cast<int>(now), count, m_clip.fps > 0.0f ? now / m_clip.fps : 0.0f);
    ImGui::PopFont();
    ImGui::SameLine(0.0f, 12.0f);
    const i32 cells = !sheet ? 0 : render::frameCount(*sheet, m_clip.columns, m_clip.rows);
    const bool event = m_timeline.selected == Part::Marker && m_timeline.item >= 0;
    if (!event) { // a picked event has its name here instead
        if (ui::secondaryButton("##addFrame", icons::kPlus, "Frame", {0.0f, h}, cells == 0 || !m_clip.pictures)) ImGui::OpenPopup("##cells");
        ui::debugRect("timeline-add-frame");
        ImGui::SameLine(0.0f, 6.0f);
    }
    if (ui::secondaryButton("##addEvent", icons::kPlus, "Event", {0.0f, h}))
        timelineAction(ctx, {Timeline::Action::AddMarker, Part::Marker, -1, now});
    ui::debugRect("timeline-add-event");
    if (event && m_timeline.item < static_cast<int>(m_clip.events.size())) {
        ImGui::SameLine(0.0f, 6.0f);
        std::string& name = m_clip.events[static_cast<usize>(m_timeline.item)].name;
        ImGui::PushID(m_timeline.item);
        if (m_nameEvent) ImGui::SetKeyboardFocusHere();
        m_nameEvent = false;
        if (textField("##eventName", name, std::clamp(ImGui::GetContentRegionAvail().x, 60.0f, 120.0f), "name")) {
            if (name.empty()) name = "event";
            saveClip(ctx, "Rename Clip Event");
        }
        ui::debugRect("timeline-event-name");
        ImGui::PopID();
    }
    // The sheet's cells: each click adds one after the picked frame, or at the end.
    if (ui::beginPopup("##cells")) {
        constexpr float kCell = 36.0f;
        const i32 perRow = sheet && sheet->frames.empty() ? std::clamp(m_clip.columns, 1, 12) : 8;
        ImGui::BeginChild("##sheet", {static_cast<float>(perRow) * (kCell + 4.0f) + 14.0f,
                                      std::min(6.0f, std::ceil(static_cast<float>(cells) / static_cast<float>(perRow))) * (kCell + 4.0f) + 4.0f});
        for (i32 i = 0; sheet && i < cells; ++i) {
            if (i % perRow) ImGui::SameLine(0.0f, 4.0f);
            const ImVec2 p = ImGui::GetCursorScreenPos();
            ImGui::PushID(i);
            const bool pressed = ImGui::InvisibleButton("##cell", {kCell, kCell});
            ImGui::PopID();
            ui::debugRect(std::format("cell.{}", i));
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->AddRectFilled(p, {p.x + kCell, p.y + kCell}, ImGui::IsItemHovered() ? c.bgHover.u32() : c.bgInput.u32(), m.radiusSmall);
            const math::vec4 uv = render::frameView(*sheet, m_clip.columns, m_clip.rows, i).uv;
            dl->AddImage(ui::texture(sheet->preview), {p.x + 2.0f, p.y + 2.0f}, {p.x + kCell - 2.0f, p.y + kCell - 2.0f}, {uv.x, uv.y}, {uv.z, uv.w});
            if (!pressed) continue;
            i32 to = count;
            if (m_timeline.selected == Part::Block && m_timeline.item >= 0) {
                const scene::ClipBlock& after = blocks[static_cast<usize>(m_timeline.item)];
                to = after.start + after.length;
            }
            scene::insertClipCell(m_clip, to, i);
            saveClip(ctx, "Add Clip Frame");
            seek(static_cast<float>(to));
            blocks = scene::clipBlocks(m_clip);
            for (usize b = 0; b < blocks.size(); ++b)
                if (to >= blocks[b].start && to < blocks[b].start + blocks[b].length) m_timeline.select(Part::Block, static_cast<int>(b));
        }
        ImGui::EndChild();
        ui::endPopup();
    }
    std::vector<Timeline::Block> shown;
    for (const scene::ClipBlock& b : blocks) shown.push_back({b.start, b.length});
    std::vector<Timeline::Marker> markers;
    for (const AnimationClip2D::Event& e : m_clip.events) markers.push_back({e.frame, e.name});
    const auto picture = [&](ImDrawList* dl, usize i, ImVec2 a, ImVec2 b) {
        if (!sheet) return ui::drawText(dl, fonts().mono, m.fontCaption, {a.x + 4.0f, a.y + 4.0f}, c.textMuted.u32(), std::to_string(blocks[i].cell));
        const render::FrameView v = render::frameView(*sheet, m_clip.columns, m_clip.rows, blocks[i].cell);
        const float side = std::min(b.y - a.y - 4.0f, b.x - a.x - 2.0f), scale = side / std::max({v.size.x, v.size.y, 1.0f});
        const ImVec2 size{v.size.x * scale, v.size.y * scale};
        const ImVec2 p{a.x + 1.0f + (side - size.x) * 0.5f, (a.y + b.y - size.y) * 0.5f};
        dl->AddImage(ui::texture(sheet->preview), p, {p.x + size.x, p.y + size.y}, {v.uv.x, v.uv.y}, {v.uv.z, v.uv.w});
    };
    timelineAction(ctx, m_timeline.draw("##timeline", {count, m_playing ? m_head : now, shown, markers, picture}));
}

} // namespace ayana::editor
