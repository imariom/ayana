#pragma once

#include "Panel.h"

#include <ayana/scene/Animation2D.h>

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
    scene::AnimationClip2D m_clip;
    std::vector<std::string> m_clipErrors;

    void follow(EditorContext& ctx);
    bool reload(EditorContext& ctx);
    void drawAnimator(EditorContext& ctx);
    void drawClip(EditorContext& ctx, const std::string& path, const std::string& fallbackTexture);
    void saveAnimator(EditorContext& ctx, const char* what);
    void saveClip(EditorContext& ctx, const char* what);
};

} // namespace ayana::editor
