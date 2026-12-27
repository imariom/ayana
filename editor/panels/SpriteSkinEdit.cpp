#include "SpriteSkinEdit.h"

#include "../app/EditorCommands.h"
#include "../app/Icons.h"
#include "../app/Theme.h"
#include "../app/Widgets.h"
#include "InspectorFields.h"

#include <ayana/assets/AssetDatabase.h>
#include <ayana/assets/Image.h>
#include <ayana/render/TextureCache.h>
#include <ayana/scene/Scene.h>
#include <ayana/scene/SpriteSkin.h>
#include <ayana/scene/Sprites.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <format>

namespace ayana::editor {

using math::vec2;
using inspector::propertyLabel;
using inspector::readonlyRow;

namespace {

constexpr float kHandle = 7.0f; // points: how near the mouse must be to a bone's end or start

// What a drag in the Bones tool does.
enum class Drag : u8 { None, Pending, Tip, Start };
struct BoneDrag {
    Drag kind = Drag::None;
    i32 bone = -1;
    vec2 from{};           // the sprite's units, where it began
    scene::EntityId entity;
};
BoneDrag g_drag;

// A text field that edits `value` and says when the edit is done (focus left or Enter).
bool textField(const char* id, std::string& value, const char* hint) {
    char buf[256];
    std::snprintf(buf, sizeof(buf), "%s", value.c_str());
    if (ImGui::InputTextWithHint(id, hint, buf, sizeof(buf))) value = buf;
    return ImGui::IsItemDeactivatedAfterEdit();
}

std::string uniqueBoneName(const scene::SpriteSkin& skin) {
    for (usize n = skin.bones.size() + 1;; ++n) {
        std::string name = std::format("Bone {}", n);
        if (std::ranges::none_of(skin.bones, [&](const scene::SpriteBone& b) { return b.name == name; })) return name;
    }
}

// Bones moved: weights that weren't painted follow them.
void bonesChanged(EditorContext& ctx, scene::SpriteSkin& skin, const char* what) {
    if (!skin.painted && !skin.points.empty()) scene::autoWeights(skin);
    ctx.commands->markEdit(what);
}

} // namespace

std::optional<scene::SkinPlace> skinPlace(const EditorContext& ctx, scene::EntityId id) {
    if (!ctx.scene || !ctx.textures || !ctx.scene->exists(id)) return std::nullopt;
    const scene::SpriteRenderer* sr = ctx.scene->get<scene::SpriteRenderer>(id);
    const render::CachedTexture* tex = sr && !sr->texture.empty() ? ctx.textures->get(sr->texture) : nullptr;
    if (!tex || tex->failed) return std::nullopt;
    return scene::skinPlace(*ctx.scene, id, ctx.textures);
}

std::string makeSkinMesh(EditorContext& ctx, scene::EntityId id) {
    scene::SpriteSkin* skin = ctx.scene->get<scene::SpriteSkin>(id);
    const scene::SpriteRenderer* sr = ctx.scene->get<scene::SpriteRenderer>(id);
    if (!skin) return "It has no Sprite Skin.";
    if (!sr || sr->texture.empty()) return "It needs a Sprite Renderer with a picture.";
    const render::CachedTexture* tex = ctx.textures ? ctx.textures->get(sr->texture) : nullptr;
    if (!tex || tex->failed || !ctx.assets) return std::format("{} can't be read.", sr->texture);
    const std::optional<assets::ImageData> image = assets::loadImage(ctx.assets->absolutePath(sr->texture));
    if (!image || image->width == 0 || image->height == 0) return std::format("{} can't be read as a picture.", sr->texture);
    // The frame showing now, cut out of the file.
    const render::FrameView v = render::frameView(*tex, sr->columns, sr->rows, sr->currentFrame(render::frameCount(*tex, sr->columns, sr->rows)));
    const auto W = static_cast<float>(image->width), H = static_cast<float>(image->height);
    const i32 x0 = std::clamp(static_cast<i32>(std::lround(v.uv.x * W)), 0, static_cast<i32>(image->width));
    const i32 y0 = std::clamp(static_cast<i32>(std::lround(v.uv.y * H)), 0, static_cast<i32>(image->height));
    const i32 x1 = std::clamp(static_cast<i32>(std::lround(v.uv.z * W)), x0, static_cast<i32>(image->width));
    const i32 y1 = std::clamp(static_cast<i32>(std::lround(v.uv.w * H)), y0, static_cast<i32>(image->height));
    const i32 w = x1 - x0, h = y1 - y0;
    if (w <= 0 || h <= 0) return "Its frame is empty.";
    std::vector<u8> alpha(static_cast<usize>(w * h));
    for (i32 y = 0; y < h; ++y)
        for (i32 x = 0; x < w; ++x) alpha[static_cast<usize>(y * w + x)] = image->rgba[(static_cast<usize>(y0 + y) * image->width + static_cast<usize>(x0 + x)) * 4 + 3];
    const float ppu = sr->pixelsPerUnit > 0.0f ? sr->pixelsPerUnit : 1.0f;
    const scene::SpriteMeshShape shape = scene::spriteMeshFromAlpha(alpha, w, h, {v.size.x / ppu, v.size.y / ppu}, skin->detail, skin->outlineAlpha);
    if (shape.points.empty()) return "Its picture has no pixels more opaque than Outline Alpha.";
    skin->points = shape.points;
    skin->triangles = shape.triangles;
    skin->painted = false;
    scene::autoWeights(*skin);
    ctx.commands->markEdit("Make Sprite Mesh");
    return {};
}

bool handleSkinTool(EditorContext& ctx, ImVec2 min, ImVec2 max) {
    // The Animator panel's preview poses the selected skin while it shows a bone clip; after that, they rest.
    if (ctx.scene && !ctx.playing && ctx.skinPreviewFrame < ImGui::GetFrameCount() - 1)
        ctx.scene->world().view<scene::SpriteSkin>().each([&](scene::EntityId e, scene::SpriteSkin& s) {
            s.pose.clear();
            // Bones that reach follow their targets here too (D-378), but not under a tool, which edits them at rest.
            if (!s.enabled || s.reaches.empty() || (e == ctx.selected && ctx.skinTool != EditorContext::SkinTool::None)) return;
            scene::poseSpriteSkin(s, nullptr, 0.0f, nullptr, 0.0f, 1.0f, scene::skinAims(*ctx.scene, e, s, ctx.textures));
        });
    if (!ctx.scene || ctx.playing || !ctx.camera2D || !ctx.scene->exists(ctx.selected)) return false;
    scene::SpriteSkin* skin = ctx.scene->get<scene::SpriteSkin>(ctx.selected);
    const std::optional<scene::SkinPlace> place = skin ? skinPlace(ctx, ctx.selected) : std::nullopt;
    if (!skin || !place) {
        ctx.skinTool = EditorContext::SkinTool::None;
        return false;
    }
    if (ctx.skinBone >= static_cast<i32>(skin->bones.size())) ctx.skinBone = -1;
    const ThemeColors& c = colors();
    const render::Camera2D& cam = *ctx.camera2D;
    const vec2 view{max.x - min.x, max.y - min.y};
    const auto toScreen = [&](vec2 local) {
        const vec2 s = cam.worldToScreen(place->toWorld(local), view, ctx.framebufferScale);
        return ImVec2{min.x + s.x, min.y + s.y};
    };
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const vec2 at = place->toLocal(cam.screenToWorld({mouse.x - min.x, mouse.y - min.y}, view, ctx.framebufferScale));
    const auto screenDistance = [&](ImVec2 a, ImVec2 b) { return std::hypot(a.x - b.x, a.y - b.y); };
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(min, max, true);
    const bool tool = ctx.skinTool != EditorContext::SkinTool::None;

    // The mesh, with a tool on: its lines, and in Weights how much each point follows the selected bone.
    if (tool && scene::skinReady(*skin)) {
        std::vector<vec2> now;
        scene::skinnedPoints(*skin, now);
        const ImU32 line = c.gizmoMesh.u32();
        for (usize t = 0; t + 2 < skin->triangles.size(); t += 3) {
            const ImVec2 a = toScreen(now[static_cast<usize>(skin->triangles[t])]), b = toScreen(now[static_cast<usize>(skin->triangles[t + 1])]),
                         d = toScreen(now[static_cast<usize>(skin->triangles[t + 2])]);
            dl->AddTriangle(a, b, d, line, 1.0f);
        }
        if (ctx.skinTool == EditorContext::SkinTool::Weights && ctx.skinBone >= 0)
            for (usize i = 0; i < now.size(); ++i) {
                const float w = scene::pointWeight(*skin, i, ctx.skinBone);
                dl->AddCircleFilled(toScreen(now[i]), 2.0f + 2.5f * w, c.gizmoWeight.withAlpha(0.15f + 0.85f * w).u32(), 10);
            }
    }
    // The bones: a long diamond each, from its start to its end, and a ring where it starts.
    i32 hoverTip = -1, hoverStart = -1, hoverBody = -1;
    for (usize b = 0; b < skin->bones.size(); ++b) {
        vec2 s, e;
        scene::bonePlace(*skin, b, s, e);
        const ImVec2 p = toScreen(s), q = toScreen(e);
        const float len = std::max(1.0f, screenDistance(p, q));
        const ImVec2 dir{(q.x - p.x) / len, (q.y - p.y) / len}, across{-dir.y, dir.x};
        const float wide = std::min(7.0f, len * 0.12f);
        const ImVec2 k{p.x + dir.x * len * 0.18f, p.y + dir.y * len * 0.18f};
        const ImVec2 diamond[4] = {p, {k.x + across.x * wide, k.y + across.y * wide}, q, {k.x - across.x * wide, k.y - across.y * wide}};
        const bool selected = static_cast<i32>(b) == ctx.skinBone;
        const Color ink = selected ? c.gizmoWeight : c.gizmoBone;
        dl->AddConvexPolyFilled(diamond, 4, ink.withAlpha(selected ? 0.45f : 0.25f).u32());
        dl->AddPolyline(diamond, 4, ink.u32(), 1.5f, ImDrawFlags_Closed);
        dl->AddCircle(p, 4.0f, ink.u32(), 12, 1.5f);
        if (screenDistance(mouse, q) < kHandle) hoverTip = static_cast<i32>(b);
        else if (screenDistance(mouse, p) < kHandle && hoverStart < 0) hoverStart = static_cast<i32>(b);
        const ImVec2 pq{q.x - p.x, q.y - p.y};
        const float t = std::clamp(((mouse.x - p.x) * pq.x + (mouse.y - p.y) * pq.y) / (len * len), 0.0f, 1.0f);
        if (screenDistance(mouse, {p.x + pq.x * t, p.y + pq.y * t}) < 5.0f && hoverBody < 0) hoverBody = static_cast<i32>(b);
    }
    if (!tool || !ctx.viewportHovered) {
        dl->PopClipRect();
        return g_drag.kind != Drag::None && ImGui::IsMouseDown(ImGuiMouseButton_Left);
    }

    bool hot = false;
    if (ctx.skinTool == EditorContext::SkinTool::Bones) {
        if (hoverTip >= 0 || hoverStart >= 0) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            g_drag = {hoverTip >= 0 ? Drag::Tip : hoverStart >= 0 ? Drag::Start : hoverBody >= 0 ? Drag::Start : Drag::Pending,
                      hoverTip >= 0 ? hoverTip : hoverStart >= 0 ? hoverStart : hoverBody, at, ctx.selected};
            if (g_drag.bone >= 0) ctx.skinBone = g_drag.bone;
        }
        if (g_drag.kind != Drag::None && g_drag.entity == ctx.selected && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            hot = true;
            if (g_drag.kind == Drag::Pending && math::length(at - g_drag.from) * place->scale.x > 0.0f &&
                screenDistance(mouse, toScreen(g_drag.from)) > 4.0f) {
                // A new bone, from where the drag began: hanging from the selected bone, and from its end when it began there.
                scene::SpriteBone b;
                b.name = uniqueBoneName(*skin);
                b.start = g_drag.from;
                if (ctx.skinBone >= 0) {
                    b.parent = ctx.skinBone;
                    const vec2 end = scene::boneEnd(skin->bones[static_cast<usize>(ctx.skinBone)]);
                    if (screenDistance(toScreen(end), toScreen(g_drag.from)) < 12.0f) b.start = end;
                }
                skin->bones.push_back(b);
                g_drag.kind = Drag::Tip;
                g_drag.bone = ctx.skinBone = static_cast<i32>(skin->bones.size()) - 1;
            }
            if (g_drag.kind == Drag::Tip && g_drag.bone >= 0 && g_drag.bone < static_cast<i32>(skin->bones.size())) {
                scene::SpriteBone& b = skin->bones[static_cast<usize>(g_drag.bone)];
                const vec2 oldEnd = scene::boneEnd(b), to = at - b.start;
                if (math::length(to) > 1e-3f) {
                    b.angle = std::atan2(to.y, to.x) * 180.0f / math::kPi;
                    b.length = math::length(to);
                    // Bones that start at its end go with it.
                    const vec2 newEnd = scene::boneEnd(b);
                    for (scene::SpriteBone& child : skin->bones)
                        if (child.parent == g_drag.bone && math::length(child.start - oldEnd) < 1e-3f) child.start = newEnd;
                    bonesChanged(ctx, *skin, "Edit Bones");
                }
            } else if (g_drag.kind == Drag::Start && g_drag.bone >= 0 && g_drag.bone < static_cast<i32>(skin->bones.size())) {
                const vec2 by = at - g_drag.from;
                if (math::length(by) > 0.0f) {
                    // It moves, and the bones that hang from it with it.
                    std::vector<bool> moving(skin->bones.size(), false);
                    for (usize i = 0; i < skin->bones.size(); ++i) {
                        const i32 p = skin->bones[i].parent;
                        moving[i] = static_cast<i32>(i) == g_drag.bone || (p >= 0 && static_cast<usize>(p) < i && moving[static_cast<usize>(p)]);
                        if (moving[i]) skin->bones[i].start += by;
                    }
                    g_drag.from = at;
                    bonesChanged(ctx, *skin, "Move Bones");
                }
            }
        }
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            if (g_drag.kind == Drag::Pending) ctx.skinBone = -1; // a click on nothing: no bone selected
            g_drag = {};
        }
        if (ctx.skinBone >= 0)
            ctx.deleteInTool = [&ctx] {
                scene::SpriteSkin* s = ctx.scene->exists(ctx.selected) ? ctx.scene->get<scene::SpriteSkin>(ctx.selected) : nullptr;
                if (!s || ctx.skinBone < 0) return false;
                scene::removeBone(*s, ctx.skinBone);
                ctx.skinBone = -1;
                bonesChanged(ctx, *s, "Delete Bone");
                return true;
            };
    } else if (ctx.skinTool == EditorContext::SkinTool::Weights) {
        // The brush's circle, as the sprite is scaled.
        const float radius = std::max(1.0f, screenDistance(toScreen(at), toScreen(at + vec2{ctx.skinBrush, 0.0f})));
        const bool erase = ImGui::GetIO().KeyAlt;
        dl->AddCircle(mouse, radius, (erase ? c.statusError : c.gizmoWeight).u32(), 48, 1.5f);
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && hoverBody >= 0) {
            ctx.skinBone = hoverBody; // a click on a bone picks it
            g_drag = {Drag::Start, -1, at, ctx.selected}; // and doesn't paint until the button is let go
        }
        if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            hot = true;
            if (g_drag.kind == Drag::None && ctx.skinBone >= 0) {
                const float amount = std::clamp(ctx.skinStrength, 0.0f, 1.0f) * ImGui::GetIO().DeltaTime * 4.0f;
                if (scene::paintWeight(*skin, at, ctx.skinBrush, ctx.skinBone, erase ? -amount : amount)) {
                    skin->painted = true;
                    ctx.commands->markEdit("Paint Weights");
                }
            }
        } else {
            g_drag = {};
        }
    }
    dl->PopClipRect();
    return hot;
}

void drawSkinExtras(EditorContext& ctx, scene::EntityId id, scene::SpriteSkin& skin) {
    if (ctx.playing) return;
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    if (!skin.slots.empty()) { // made in Spine (D-378): its bones and meshes are changed there
        if (const std::vector<std::string> all = scene::outfitsOf(skin); !all.empty()) {
            propertyLabel("Wears", "Pick those it wears: a whole outfit, or several that make one");
            ImGui::SetNextItemWidth(-1.0f);
            const inspector::ComboStyle style;
            if (ui::beginCombo("##skin-outfit", skin.outfit.empty() ? "Nothing more" : skin.outfit.c_str(), ImGuiComboFlags_HeightLarge)) {
                if (ui::comboItem("Nothing more", skin.outfit.empty()) && !skin.outfit.empty()) {
                    skin.outfit.clear();
                    ctx.commands->markEdit("Change Outfit");
                }
                for (const std::string& name : all) {
                    const bool on = scene::wears(skin, name);
                    if (!ui::comboItem(name.c_str(), on)) continue;
                    std::string now;
                    for (const std::string& other : all) // in their order, without this one or with it
                        if (other == name ? !on : scene::wears(skin, other)) now += (now.empty() ? "" : ", ") + other;
                    skin.outfit = now;
                    ctx.commands->markEdit("Change Outfit");
                    break;
                }
                ui::endCombo();
            }
            ui::debugRect("skin.outfit");
        }
        readonlyRow("Spine's", icons::kUser, std::format("{} parts · {} bones", skin.parts.size(), skin.bones.size()).c_str());
        return;
    }
    static std::string s_error;
    static scene::EntityId s_errorFor;
    propertyLabel("Mesh", "Made from the outline of the Sprite Renderer's picture, as it shows now");
    // Two buttons a row, sharing the value column.
    const auto half = [] { return std::max(40.0f, (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f); };
    const float w = half();
    if (ui::secondaryButton("##skin-make", icons::kHexagon, skin.points.empty() ? "Make Mesh" : "Make Again", {w, m.inputHeight})) {
        s_error = makeSkinMesh(ctx, id);
        s_errorFor = id;
    }
    ImGui::SameLine();
    if (ui::secondaryButton("##skin-auto", icons::kSparkles, "Auto Weights", {w, m.inputHeight}, skin.points.empty() || skin.bones.empty())) {
        scene::autoWeights(skin);
        skin.painted = false;
        ctx.commands->markEdit("Auto Weights");
    }
    ui::debugRect("skin.mesh");
    if (!s_error.empty() && s_errorFor == id) ImGui::TextColored(c.statusError.vec4(), "%s", s_error.c_str());
    const bool is2D = ctx.is2D();
    propertyLabel("Tool", is2D ? "Bones: drag on the picture to add one, drag an end to turn it, a start to move it; Delete removes the selected one. "
                                 "Weights: drag over points to paint the selected bone's weight; Alt takes it away"
                               : "The tools work in the 2D view");
    using Tool = EditorContext::SkinTool;
    const bool bones = ctx.skinTool == Tool::Bones && ctx.selected == id, weights = ctx.skinTool == Tool::Weights && ctx.selected == id;
    if (ui::secondaryButton("##skin-bones", icons::kGitBranch, bones ? "Stop" : "Bones", {w, m.inputHeight}, !is2D))
        ctx.skinTool = bones ? Tool::None : Tool::Bones;
    ImGui::SameLine();
    if (ui::secondaryButton("##skin-weights", icons::kPaintbrush, weights ? "Stop" : "Weights", {w, m.inputHeight}, !is2D || skin.points.empty() || skin.bones.empty()))
        ctx.skinTool = weights ? Tool::None : Tool::Weights;
    ui::debugRect("skin.tools");
    if (weights) {
        propertyLabel("Brush Size", "In the sprite's units");
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::SliderFloat("##skin-brush", &ctx.skinBrush, 0.02f, 4.0f, "%.2f");
        propertyLabel("Strength");
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::SliderFloat("##skin-strength", &ctx.skinStrength, 0.05f, 1.0f, "%.2f");
    }
    // The bones: pick one, rename it, or take it out (and those that hang from it).
    propertyLabel("Bones");
    if (skin.bones.empty()) ImGui::TextColored(c.textMuted.vec4(), "None yet: Bones, then drag on the picture");
    i32 remove = -1;
    for (usize b = 0; b < skin.bones.size(); ++b) {
        ImGui::PushID(static_cast<int>(b));
        if (b > 0) propertyLabel("");
        i32 depth = 0;
        for (i32 p = skin.bones[b].parent; p >= 0 && p < static_cast<i32>(b) && depth < 8; p = skin.bones[static_cast<usize>(p)].parent) ++depth;
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 10.0f * static_cast<float>(depth)); // under the bone it hangs from
        const bool picked = ctx.skinBone == static_cast<i32>(b) && ctx.selected == id;
        if (ui::iconButton("##pick", icons::kPointer, m.inputHeight, "Select this bone", picked)) ctx.skinBone = picked ? -1 : static_cast<i32>(b);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(-m.inputHeight - 8.0f);
        std::string name = skin.bones[b].name;
        if (textField("##name", name, "Bone") && !name.empty() && name != skin.bones[b].name) {
            skin.bones[b].name = name;
            ctx.commands->markEdit("Rename Bone");
        }
        ImGui::SameLine();
        if (ui::iconButton("##remove", icons::kTrash, m.inputHeight, "Remove it, and the bones that hang from it")) remove = static_cast<i32>(b);
        ImGui::PopID();
    }
    if (remove >= 0) {
        scene::removeBone(skin, remove);
        if (ctx.skinBone >= static_cast<i32>(skin.bones.size())) ctx.skinBone = -1;
        bonesChanged(ctx, skin, "Remove Bone");
    }
    readonlyRow("Made", icons::kHexagon,
                std::format("{} points · {} triangles · {} bones{}", skin.points.size(), skin.triangles.size() / 3, skin.bones.size(),
                            skin.painted ? " · painted" : "")
                    .c_str());
}

} // namespace ayana::editor
