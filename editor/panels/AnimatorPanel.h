#pragma once

#include "../app/Timeline.h"
#include "Panel.h"

#include <ayana/scene/Animation2D.h>

#include <functional>
#include <map>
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
    enum class View : u8 { Graph, Parameters, Settings, Clip }; // a wide panel has the first three at once
    // For scripted checks.
    void show(View view) { m_view = view; }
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
    // The graph (D-338, AnimatorGraph.cpp).
    View m_view = View::Graph;
    static constexpr const char* kStart = "\x01start"; // the Start box, among the states' names
    int m_run = 0;                 // the body's states, or a layer's
    std::string m_selectedState;
    int m_transition = -1;         // the selected one
    std::string m_drawn;           // the file that was shown last
    ImVec2 m_pan{}, m_startAt{}, m_anyAt{}, m_menuAt{};
    float m_zoom = 1.0f;
    bool m_wide = false;           // the panel is
    bool m_fit = true;             // show all of it
    std::string m_dragNode, m_connect; // the state being moved; the one an arrow is being drawn from
    struct Live { // from the selected object
        bool in3D = false;
        std::vector<std::string> clips, joints; // its model's
        std::vector<std::string> states;        // it's in, during Play: the body's and each layer's
        std::vector<std::pair<std::string, float>> params;
    } m_live;
    struct Shown {
        u64 revision = ~0ull;
        scene::AnimationClip2D clip;
    };
    std::map<std::string, Shown> m_shown; // clips whose first picture is on a state
    struct Within {
        u64 revision = ~0ull;
        std::vector<std::string> names;
    };
    std::map<std::string, Within> m_within; // the animations in files made in other programs
    bool clipCombo(EditorContext& ctx, const char* id, std::string& clip, float width);
    struct Graph {
        std::vector<scene::AnimatorController2D::State>& states;
        std::string& start;
        std::vector<scene::AnimatorController2D::Transition>& transitions;
    };
    Graph graphOf(int run);
    void select(const std::string& state);
    void removeSelected(EditorContext& ctx);
    std::string newStateName(const std::string& wanted) const;
    void addState(EditorContext& ctx, ImVec2 at, const std::string& clip);
    const render::CachedTexture* pictureOf(EditorContext& ctx, const std::string& path, math::vec4& uv, ImVec2& size);
    void drawGraph(EditorContext& ctx, ImVec2 size);
    void drawParameters(EditorContext& ctx);
    void drawSettings(EditorContext& ctx);
    bool drawCondition(EditorContext& ctx, scene::AnimatorController2D::Condition& condition);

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
    void drawSpine(EditorContext& ctx);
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
