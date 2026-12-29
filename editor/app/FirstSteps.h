#pragma once

// First Steps (D-397): a card over the Scene view for someone's first minutes in Ayana. Five things to do, each ticked
// off when it's done, in any order: nothing to read first, and nothing in the way.

#include <ayana/math/Math.h>
#include <ayana/scene/Scene.h>

#include <imgui.h>

namespace ayana::editor {

struct EditorContext;

class FirstSteps {
public:
    enum Step : int { Look, Select, Move, Play, Save, Count };
    static constexpr int kClosed = -1, kAll = (1 << Count) - 1; // EditorContext::firstSteps: a bit for each step that's done

    // Ticks off what was done since the last frame. Saving is ticked by saveScene().
    void update(EditorContext& ctx);
    static void done(EditorContext& ctx, Step step);
    // The card, in the bottom right corner of a view from `min` to `max`.
    static void draw(EditorContext& ctx, ImVec2 min, ImVec2 max, float above);

private:
    // How things were the frame before.
    math::vec3 m_eye{}, m_looks{}, m_pan{}, m_place{};
    scene::EntityId m_object = scene::kNoEntity;
};

} // namespace ayana::editor
