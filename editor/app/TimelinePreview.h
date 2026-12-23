#pragma once

#include <ayana/scene/Animation2D.h>
#include <ayana/scene/Animation3D.h>
#include <ayana/scene/Components.h>
#include <ayana/scene/Timeline.h>

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace ayana::editor {

struct EditorContext;

// Shows a timeline at its playhead in the Scene and Game views (TODO 5.14, D-365), without touching what's being edited: the
// scene is as the timeline has it only while its pictures are made, from `begin` to `end`.
class TimelinePreview {
public:
    void begin(EditorContext& ctx, scene::Scene& scene);
    void end(scene::Scene& scene);
    void invalidate(const std::string& path); // a file changed
    // What an object has to play: its model's animations, or its 2D animator's states.
    std::vector<std::string> clips(EditorContext& ctx, scene::EntityId e);

private:
    void prepare(EditorContext& ctx);

    struct Kept { // what an object was like
        scene::EntityId entity;
        bool active = true;
        scene::Transform transform;
        std::optional<scene::Animator3D> animator3D;
        std::optional<scene::Animator2D> animator2D;
        std::optional<scene::SpriteRenderer> sprite;
        std::optional<scene::SpriteSkin> skin;
    };
    struct KeptField {
        scene::EntityId entity;
        scene::TimelineField field;
        alignas(16) std::array<std::byte, 16> value; // a switch, a number or up to four of them
    };
    bool m_on = false;
    std::vector<Kept> m_objects;
    std::vector<KeptField> m_fields;
    const assets::AssetDatabase* m_assets = nullptr;
    scene::TimelineSystem m_timelines;
    scene::AnimatorSystem3D m_animators3D;
    scene::AnimatorSystem2D m_animators2D;
    std::string m_shown;
};

} // namespace ayana::editor
