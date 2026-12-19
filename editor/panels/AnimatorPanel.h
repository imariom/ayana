#pragma once

#include "../app/Timeline.h"
#include "Panel.h"

#include <ayana/scene/Animation2D.h>

#include <functional>
#include <string>

namespace ayana::editor {

// Sprite animation (M3-G step 18, D-190): edits an animator (parameters, states and their clips, transitions) and
// clips (sheet, frames, speed, events). It shows the animator or clip selected in Assets, else the selected object's
// Animator 2D; during Play it marks the state that object is in. Every edit writes the file as one undo step.
class AnimatorPanel final : public Panel {
public:
    AnimatorPanel();
    void draw(EditorContext& ctx) override;
    SizeLimits sizeLimits() const override { return {{360.0f, 160.0f}, {FLT_MAX, FLT_MAX}}; }
    // For scripted checks.
    const scene::AnimationClip2D& clip() const { return m_clip; }
    i32 frame() const { return static_cast<i32>(m_head); }
    bool playing() const { return m_playing; }

private:
    std::string m_path;            // the animator or clip being edited
    std::string m_lastAsset;       // the Assets selection last followed
    scene::EntityId m_lastEntity;  // the object last followed
    u64 m_revision = ~0ull;        // of m_path when it was read
    scene::AnimatorController2D m_animator;
    std::vector<std::string> m_errors; // the file's own (bad lines)
    std::string m_selectedState;   // whose clip shows below the states
    std::string m_clipPath;        // the clip shown, and its copy
    u64 m_clipRevision = ~0ull;
    using AnimationClip2D = scene::AnimationClip2D;
    AnimationClip2D m_clip;
    std::vector<std::string> m_clipErrors;

    // Its timeline (D-224).
    Timeline m_timeline;
    bool m_playing = true;
    float m_head = 0.0f; // where playback is, in frames
    AnimationClip2D m_dragBase; // the clip as a drag began
    int m_dragItem = -1;
    float m_dragAt = 0.0f;
    bool m_nameEvent = false; // the event just added: type its name
    int m_focusedAt = -10;    // the last ImGui frame this panel had the keyboard

    void follow(EditorContext& ctx);
    bool reload(EditorContext& ctx);
    void drawAnimator(EditorContext& ctx);
    void drawClip(EditorContext& ctx, const std::string& path, const std::string& fallbackTexture);
    void drawPreview(EditorContext& ctx, const render::CachedTexture* sheet, ImVec2 at, float box);
    void drawBoneTracks(EditorContext& ctx, AnimationClip2D& clip, const std::function<void(const char*)>& label);
    void drawTimeline(EditorContext& ctx, const render::CachedTexture* sheet);
    void timelineAction(EditorContext& ctx, const Timeline::Action& action);
    void seek(float frame); // stops there
    bool deleteSelected(EditorContext& ctx);
    void saveAnimator(EditorContext& ctx, const char* what);
    void saveClip(EditorContext& ctx, const char* what);
};

} // namespace ayana::editor
