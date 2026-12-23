#pragma once

#include "Panel.h"

#include <ayana/audio/AudioEngine.h>
#include <ayana/scene/Timeline.h>

#include <string>
#include <vector>

namespace ayana::editor {

// Cutscenes (TODO 5.14, D-365): the tracks of a .timeline, on which cameras, fields, animations, sounds and events are put, moved and set. It
// shows the timeline selected in Assets, or the selected object's. While its preview is on, the Scene and Game views show the
// moment under the playhead. Every change writes the file as one undo step.
class TimelinePanel final : public Panel {
public:
    TimelinePanel();
    void draw(EditorContext& ctx) override;
    SizeLimits sizeLimits() const override { return {{420.0f, 180.0f}, {FLT_MAX, FLT_MAX}}; }
    // For scripted checks.
    const scene::Timeline& timeline() const { return m_timeline; }
    float head() const { return m_head; }
    bool previewing() const { return m_preview; }

private:
    using Track = scene::Timeline::Track;
    using Item = scene::Timeline::Item;

    std::string m_path, m_lastAsset;
    scene::EntityId m_lastEntity;
    scene::EntityId m_owner = scene::kNoEntity; // the object that plays it
    u64 m_revision = ~0ull;
    scene::Timeline m_timeline;
    std::vector<std::string> m_errors;

    float m_head = 0.0f;       // seconds
    bool m_playing = false, m_preview = false;
    std::vector<audio::Voice> m_voices;
    std::vector<math::vec4> m_scene; // the tracks' fields as the scene had them last: changing one ends the preview
    float m_scale = 60.0f;     // points for a second
    bool m_fit = true;
    int m_track = -1, m_item = -1; // selected
    enum class Drag : u8 { None, Head, Item } m_drag = Drag::None;
    scene::Timeline m_before;  // when the drag began
    int m_dragItem = -1;       // which it was then
    float m_grab = 0.0f;       // how far from the item's time it was taken
    bool m_moved = false;
    bool m_two = false;        // the selected key's settings take two lines
    bool m_name = false;       // type the name of the event just added
    int m_focusedAt = -10;

    void follow(EditorContext& ctx);
    bool reload(EditorContext& ctx);
    void save(EditorContext& ctx, const char* what);
    void seek(float seconds);
    void stopSounds(EditorContext& ctx);
    void advance(EditorContext& ctx, float dt);
    void watchScene(EditorContext& ctx);
    scene::EntityId objectOf(EditorContext& ctx, const Track& track) const;
    std::string nameFor(EditorContext& ctx, scene::EntityId e) const; // that finds it again
    std::string problem(EditorContext& ctx, const Track& track) const;
    void addTrack(EditorContext& ctx, Track track);
    void addItem(EditorContext& ctx, int track, float at);
    void removeTrack(EditorContext& ctx, int track);
    bool removeItem(EditorContext& ctx);
    void select(int track, int item) { m_track = track, m_item = item; }
    void drawToolbar(EditorContext& ctx);
    void drawTrackMenu(EditorContext& ctx);
    void drawTracks(EditorContext& ctx, float height);
    void drawItem(EditorContext& ctx); // the selected one's settings
};

} // namespace ayana::editor
