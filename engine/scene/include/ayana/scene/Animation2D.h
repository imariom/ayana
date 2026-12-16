#pragma once

// Sprite animation (M3-G step 18, D-190): clips (frames on a sprite sheet, as .anim assets) and animators (a state
// machine of clips with parameters, as .animator assets) that drive an object's Sprite Renderer. Both are small text
// files the Animator panel edits; scripts set the parameters and hear the clips' events.

#include "ayana/core/Types.h"
#include "ayana/scene/Scene.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace ayana::scene {

// A clip:
//   texture = Textures/hero.png     (optional: the Sprite Renderer's own when empty)
//   grid = 8 4                      (columns, rows)
//   frames = 0-3 6                  (cells of the sheet, row by row from the top left; ranges or single cells)
//   fps = 12
//   loop = true
//   event = 2 step                  (a named event when the clip reaches its frame 2, counted from 0)
struct AnimationClip2D {
    std::string texture;
    i32 columns = 1, rows = 1;
    std::vector<i32> frames{0};
    float fps = 12.0f;
    bool loop = true;
    struct Event {
        i32 frame = 0;
        std::string name;
        bool operator==(const Event&) const = default;
    };
    std::vector<Event> events;
    bool operator==(const AnimationClip2D&) const = default;

    // How long one play takes, seconds.
    float length() const { return fps > 0.0f ? static_cast<float>(frames.size()) / fps : 0.0f; }
};

// An animator:
//   param = speed float 0           (float, int, bool or trigger, with its starting value)
//   state = Idle 1 Animations/idle.anim   (a name, a speed, and its clip: the rest of the line)
//   start = Idle
//   transition = Idle -> Run : speed > 0.1
//   transition = Any -> Jump : jump        (a trigger: used up when the transition is taken)
//   transition = Jump -> Idle : grounded, end   (all conditions; "end": once the clip has played through)
struct AnimatorController2D {
    struct Param {
        enum class Type : u8 { Float, Int, Bool, Trigger } type = Type::Float;
        std::string name;
        float value = 0.0f; // bool and trigger: 0 or 1
        bool operator==(const Param&) const = default;
    };
    struct State {
        std::string name;
        std::string clip;
        float speed = 1.0f;
        bool operator==(const State&) const = default;
    };
    struct Condition {
        enum class Op : u8 { Greater, Less, GreaterEqual, LessEqual, Equal, NotEqual, IsTrue, IsFalse, End } op = Op::IsTrue;
        std::string param;
        float value = 0.0f;
        bool operator==(const Condition&) const = default;
    };
    struct Transition {
        std::string from; // "Any": from every state but `to`
        std::string to;
        std::vector<Condition> conditions;
        bool operator==(const Transition&) const = default;
    };
    std::vector<Param> params;
    std::vector<State> states;
    std::vector<Transition> transitions;
    std::string start;
    bool operator==(const AnimatorController2D&) const = default;

    const Param* param(std::string_view name) const;
    const State* state(std::string_view name) const;
};

// Reading and writing the files. A bad line is an error naming it (the rest is still read); writing gives the text
// back in a fixed order.
AnimationClip2D parseClip(std::string_view text, std::vector<std::string>& errors);
std::string writeClip(const AnimationClip2D& clip);
AnimatorController2D parseAnimator(std::string_view text, std::vector<std::string>& errors);
std::string writeAnimator(const AnimatorController2D& animator);
// What's wrong with an animator (unknown states, params and clips aside), one line each.
std::vector<std::string> checkAnimator(const AnimatorController2D& animator);
// One transition's conditions as text ("speed > 0.1, grounded, end") and back.
std::string conditionsText(const std::vector<AnimatorController2D::Condition>& conditions);
std::optional<std::vector<AnimatorController2D::Condition>> parseConditions(std::string_view text, std::string& error);
// "0-3 6" and back.
std::string framesText(const std::vector<i32>& frames);
std::optional<std::vector<i32>> parseFrames(std::string_view text, std::string& error);

// Runs the Animator 2D components of a scene: loads their animators and clips (cached by path), takes transitions,
// advances the clips and sets each object's Sprite Renderer to the frame. Events reached are returned in order.
class AnimatorSystem2D {
public:
    using TextLoader = std::function<std::optional<std::string>(const std::string& path)>;
    explicit AnimatorSystem2D(TextLoader loader = {}) : m_loader(std::move(loader)) {}
    void setLoader(TextLoader loader) { m_loader = std::move(loader); }

    struct Event {
        EntityId entity;
        std::string name;
    };
    std::vector<Event> update(Scene& scene, float dt);
    // Forgets a file read before (it changed on disk); empty: every file.
    void invalidate(std::string_view path = {});

    // What scripts do to an object's animator (its Animator 2D must exist). False with `error` set if they can't.
    bool setParam(Scene& scene, EntityId e, std::string_view name, float value, AnimatorController2D::Param::Type want,
                  std::string& error);
    std::optional<float> param(Scene& scene, EntityId e, std::string_view name, std::string& error);
    std::string state(const Scene& scene, EntityId e) const;
    bool play(Scene& scene, EntityId e, std::string_view state, std::string& error);
    float stateTime(const Scene& scene, EntityId e) const; // seconds in the current state

    // Cached files (the editor's preview uses these too).
    const AnimatorController2D* animator(const std::string& path);
    const AnimationClip2D* clip(const std::string& path);

private:
    TextLoader m_loader;
    std::unordered_map<std::string, std::unique_ptr<AnimatorController2D>> m_animators;
    std::unordered_map<std::string, std::unique_ptr<AnimationClip2D>> m_clips;
    std::unordered_map<std::string, bool> m_warned; // files that couldn't be read or had errors, logged once
};

// The frame of `clip` at `seconds` into it (loops or stays on the last), as a cell of the sheet.
i32 clipFrameAt(const AnimationClip2D& clip, float seconds);

// Editing a clip as blocks (D-224): a cell shown for one or more frames in a row. Events stay with the picture they're on.
struct ClipBlock {
    i32 cell = 0, start = 0, length = 1; // start and length in frames
    bool operator==(const ClipBlock&) const = default;
};
std::vector<ClipBlock> clipBlocks(const AnimationClip2D& clip);
void moveClipBlock(AnimationClip2D& clip, usize block, usize to); // `to`: how many of the others come before it
void resizeClipBlock(AnimationClip2D& clip, usize block, i32 length);
void removeClipBlock(AnimationClip2D& clip, usize block); // and its events; a clip keeps its last one
void insertClipCell(AnimationClip2D& clip, i32 at, i32 cell); // one frame of it, before frame `at`

} // namespace ayana::scene
