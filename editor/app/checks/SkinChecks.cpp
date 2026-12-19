// --debug-skin (TODO 4.24, D-299), on the Reef sample: Make Mesh follows the fish's outline, one undo step that undoes and
// redoes exactly; a bone added with the Bones tool's code gets weights while none are painted; painting weights is a step
// of its own; removing a bone takes those that hang from it and keeps the weights with their bones, and undoes. It ends
// with the Weights tool on, for a screenshot.

#include "../EditorApp.h"
#include "../../panels/AnimatorPanel.h"
#include "../../panels/SpriteSkinEdit.h"

#include <ayana/scene/SpriteSkin.h>

#include <imgui_internal.h>

#include <format>

namespace ayana::editor {

namespace {
scene::EntityId named(const scene::Scene& s, std::string_view name) {
    for (const scene::EntityId e : s.all())
        if (s.name(e) == name) return e;
    return scene::kNoEntity;
}
} // namespace

void EditorApp::debugSkin(u64 frame) {
    static scene::EntityId fish = scene::kNoEntity;
    static usize gridPoints = 0, madePoints = 0;
    static std::vector<float> weightsBefore;
    if (frame < 5) return;
    scene::SpriteSkin* skin = fish != scene::kNoEntity ? m_scene.get<scene::SpriteSkin>(fish) : nullptr;
    switch (frame) {
    case 5: {
        fish = named(m_scene, "Fish 0");
        skin = fish != scene::kNoEntity ? m_scene.get<scene::SpriteSkin>(fish) : nullptr;
        if (!check(skin != nullptr && skin->bones.size() == 4, "skin: the Reef's first fish has a Sprite Skin with four bones")) return endCheck();
        m_ctx.selected = fish;
        gridPoints = skin->points.size();
        check(scene::skinReady(*skin), std::format("skin: its mesh is ready ({} points, {} triangles)", gridPoints, skin->triangles.size() / 3));
        const std::string error = makeSkinMesh(m_ctx, fish);
        check(error.empty(), std::format("skin: Make Mesh works{}{}", error.empty() ? "" : ": ", error));
        break;
    }
    case 7:
        madePoints = skin->points.size();
        check(madePoints > 20 && madePoints != gridPoints && scene::skinReady(*skin),
              std::format("skin: Make Mesh follows the outline ({} points, {} triangles, the grid had {})", madePoints, skin->triangles.size() / 3, gridPoints));
        check(m_commands.undoCount() == 1, std::format("skin: one undo step ({})", m_commands.undoCount()));
        m_commands.undo();
        break;
    case 8:
        check(skin->points.size() == gridPoints, "skin: undo brings the grid back");
        m_commands.redo();
        break;
    case 9: { // the Bones tool's new bone: from the head's end, hanging from it
        check(skin->points.size() == madePoints, "skin: redo makes it again");
        scene::SpriteBone b;
        b.name = "Snout";
        b.parent = 1;
        b.start = scene::boneEnd(skin->bones[1]);
        b.angle = 0.0f;
        b.length = 0.2f;
        skin->bones.push_back(b);
        scene::autoWeights(*skin); // as the tool does while the weights aren't painted
        m_commands.markEdit("Edit Bones");
        break;
    }
    case 11: {
        float most = 0.0f;
        for (usize i = 0; i < skin->points.size(); ++i) most = std::max(most, scene::pointWeight(*skin, i, 4));
        check(skin->bones.size() == 5 && most > 0.5f, std::format("skin: the new bone has points that follow it (up to {:.2f})", most));
        weightsBefore = skin->weights;
        // The Weights brush, over the middle of the body, for the head.
        check(scene::paintWeight(*skin, {0.0f, 0.0f}, 0.5f, 1, 1.0f), "skin: painting changes weights");
        skin->painted = true;
        m_commands.markEdit("Paint Weights");
        break;
    }
    case 13:
        check(scene::pointWeight(*skin, 0, 1) >= 0.0f && skin->painted && m_commands.undoCount() == 3,
              std::format("skin: painting is a step of its own ({} steps)", m_commands.undoCount()));
        m_commands.undo();
        break;
    case 14:
        check(skin->weights == weightsBefore && !skin->painted, "skin: and painting undoes");
        // Removing the body takes every bone with it; removing the tail takes its fin.
        scene::removeBone(*skin, 2);
        m_commands.markEdit("Remove Bone");
        break;
    case 16: {
        check(skin->bones.size() == 3 && skin->bones[2].name == "Snout" && skin->bones[2].parent == 1,
              std::format("skin: removing the tail takes its fin, and the rest are renumbered ({} bones)", skin->bones.size()));
        bool kept = true;
        for (const u8 b : skin->influences) kept = kept && b < skin->bones.size();
        check(kept, "skin: the weights name only bones there are");
        m_commands.undo();
        break;
    }
    case 17:
        check(skin->bones.size() == 5 && skin->bones[3].name == "Fin", "skin: and that undoes");
        m_ctx.skinTool = EditorContext::SkinTool::Weights; // for a look at the tool
        m_ctx.skinBone = 1;
        // The swim clip in the Animator panel: its bone tracks, and the fish posed by its preview.
        showPanel("Animator"); // it follows the fish's animator first
        break;
    case 18: // then the clip picked in Assets; and the Inspector scrolled down to the Sprite Skin
        m_ctx.selectedAsset = "Animations/swim.anim";
        for (ImGuiWindow* w : ImGui::GetCurrentContext()->Windows)
            if (std::string_view(w->Name).find("Inspector") != std::string_view::npos) w->Scroll.y = w->ScrollMax.y;
        break;
    case 20: {
        const AnimatorPanel* panel = nullptr;
        for (const auto& p : m_panels)
            if (std::string_view(p->id()) == "Animator") panel = static_cast<const AnimatorPanel*>(p.get());
        check(panel && panel->clip().bones.size() == 4 && !panel->clip().pictures,
              std::format("skin: the Animator panel reads the swim clip's bone tracks ({})", panel ? panel->clip().bones.size() : 0));
        check(skin->pose.size() == skin->bones.size(), "skin: and its preview poses the selected fish");
        endCheck();
        break;
    }
        break;
    default: break;
    }
}

} // namespace ayana::editor
