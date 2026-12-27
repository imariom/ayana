#pragma once

// Sprite animation (M3-G step 18, D-190): clips (frames on a sprite sheet, as .anim assets) and animators (a state
// machine of clips with parameters, as .animator assets) that drive an object's Sprite Renderer. Both are small text
// files the Animator panel edits; scripts set the parameters and hear the clips' events.

#include "ayana/core/Types.h"
#include "ayana/math/Math.h"
#include "ayana/scene/Scene.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace ayana::render {
class TextureCache;
}
namespace ayana::assets {
struct SpineFile;
}

namespace ayana::scene {

// A bone's place on the one it hangs from (D-378).
struct BonePlace2D {
    math::vec2 at{};
    float turn = 0.0f; // radians, counter-clockwise
    math::vec2 size{1.0f, 1.0f};
    float slant = 0.0f; // how much of its up goes along
};

// Animation of a Sprite Skin as a program made it (D-378; scene/SpineImport.h): each bone's place, many times a second, and
// what its slots show. In the program's own units.
struct SkinClip2D {
    float rate = 60.0f; // of `places` and `colors`, a second
    i32 frames = 0;
    std::vector<std::string> bones;
    std::vector<BonePlace2D> places; // of each bone in a frame, frame after frame
    struct Shape {
        float at = 0.0f;
        std::string name;
    };
    std::vector<std::pair<std::string, std::vector<Shape>>> shapes; // by slot
    std::vector<std::pair<std::string, std::vector<math::vec4>>> colors;
    struct Order {
        float at = 0.0f;
        std::vector<i32> slots; // from the back
    };
    std::vector<Order> orders;
    struct Bend { // a part's points, moved: four for each, as SpriteSkin::holds
        std::string slot, outfit, shape;
        std::vector<float> times;
        std::vector<std::vector<math::vec2>> moves;
    };
    std::vector<Bend> bends;
};

// A clip:
//   texture = Textures/hero.png     (optional: the Sprite Renderer's own when empty)
//   grid = 8 4                      (columns, rows)
//   frames = 0-3 6                  (cells of the sheet, row by row from the top left; ranges or single cells)
//   fps = 12
//   loop = true
//   event = 2 step                  (a named event when the clip reaches its frame 2, counted from 0)
// A clip's path can also be an Aseprite file's tag, "Art/hero.aseprite#run" (D-282): its frames, times and direction.
// A clip can pose a Sprite Skin's bones too (TODO 4.24, D-299), with tracks of keys, each a time in seconds and a value:
//   turn = Arm : 0 0, 0.5 30, 1 0          (degrees, counter-clockwise, from how the bone rests)
//   move = Body : 0 0 0, 0.5 0 0.05        (how far, in its parent's units)
//   stretch = Body : 0 1 1, 0.5 1.05 0.95  (times its size, across and along)
//   seconds = 1                            (how long it lasts; without: until its last key)
// A clip with tracks and without grid or frames lines leaves the picture as it is.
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
    struct BoneTrack {
        enum class Kind : u8 { Turn, Move, Stretch } kind = Kind::Turn;
        std::string bone;
        struct Key {
            float at = 0.0f;   // seconds
            math::vec2 value{}; // Turn: degrees in x
            bool operator==(const Key&) const = default;
        };
        std::vector<Key> keys; // in rising order
        bool operator==(const BoneTrack&) const = default;
    };
    std::vector<BoneTrack> bones;
    float seconds = 0.0f;  // a pose clip's length; 0: its last key's time
    bool pictures = true;  // whether it shows frames (false: only bone tracks)
    std::shared_ptr<const SkinClip2D> skin; // from Spine, in place of bone tracks
    bool operator==(const AnimationClip2D&) const = default;

    // How long one play takes, seconds.
    float length() const;
    // How many frames it's counted in, for its events: its pictures, or its seconds at its fps.
    i64 steps() const;
};

// An animator:
//   param = speed float 0           (float, int, bool or trigger, with its starting value)
//   state = Idle 1 Animations/idle.anim   (a name, a speed, and its clip: the rest of the line)
//   start = Idle
//   transition = Idle -> Run : speed > 0.1
//   transition = Any -> Jump : jump        (a trigger: used up when the transition is taken)
//   transition = Jump -> Idle : grounded, end   (all conditions; "end": once the clip has played through)
//   once = Jump                     (its clip doesn't start again at its end, even one that says it loops)
// For an Animator 3D (TODO 3.7, D-262) a state's clip is the name of an animation in the model, and there's more:
//   state = Move 1                  (no clip: what's under it shows; in a layer, that's the body's own pose)
//   blend = Move speed : 0 Idle, 3.4 Walk, 5.8 Run   (a mix of the two clips on either side of the parameter)
//   transition = Idle -> Run in 0.2 : speed > 0.1    (seconds it takes; without: the component's Fade)
//   event = 0.35 step Walk          (seconds into a clip, the event's name, the clip)
//   layer = Arms aim Spine          (a name, how much it counts, a number or a parameter, and the joint it starts at)
// What comes after a layer line, its states, start and transitions, is that layer's.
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
        bool loop = true; // false: it stays at its end. In 2D the clip can say so too
        struct Point {
            float at = 0.0f;
            std::string clip;
            bool operator==(const Point&) const = default;
        };
        std::string blend;         // the parameter that mixes `points`, in rising order, in place of `clip`
        std::vector<Point> points;
        float x = 0.0f, y = 0.0f; // where it is in the editor's graph, once it's been put somewhere
        bool placed = false;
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
        float fade = -1.0f; // seconds, 3D; below 0: as the component says
        bool operator==(const Transition&) const = default;
    };
    struct ClipEvent {
        float seconds = 0.0f;
        std::string name, clip;
        bool operator==(const ClipEvent&) const = default;
    };
    // Plays over the rest, on the joints from one down. Its states are found by their names as the others are, so no two are alike.
    struct Layer {
        std::string name, joint;
        std::string weight = "1"; // a number, or a parameter's name
        std::vector<State> states;
        std::vector<Transition> transitions;
        std::string start;
        bool operator==(const Layer&) const = default;
    };
    std::vector<Param> params;
    std::vector<State> states;
    std::vector<Transition> transitions;
    std::string start;
    std::vector<ClipEvent> events;
    std::vector<Layer> layers;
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
// "0 Idle, 3.4 Walk" and back.
std::string blendText(const std::vector<AnimatorController2D::State::Point>& points);
std::optional<std::vector<AnimatorController2D::State::Point>> parseBlend(std::string_view text, std::string& error);
// Whether all of them hold. `ended`: the state's clip has played through.
using AnimatorParams = std::vector<std::pair<std::string, float>>;
bool conditionsHold(const AnimatorController2D& animator, const AnimatorParams& params, const std::vector<AnimatorController2D::Condition>& conditions, bool ended);
// Sets a parameter, when it has that kind. False with `error` if not.
bool setAnimatorParam(const AnimatorController2D& animator, AnimatorParams& params, std::string_view name, float value, AnimatorController2D::Param::Type want,
                      std::string& error);
std::string conditionsText(const std::vector<AnimatorController2D::Condition>& conditions);
std::optional<std::vector<AnimatorController2D::Condition>> parseConditions(std::string_view text, std::string& error);
// A bone track's keys as text ("0 0, 0.5 30, 1 0") and back.
std::string trackText(const AnimationClip2D::BoneTrack& track);
std::optional<std::vector<AnimationClip2D::BoneTrack::Key>> parseTrack(std::string_view text, AnimationClip2D::BoneTrack::Kind kind, std::string& error);
const char* trackKindName(AnimationClip2D::BoneTrack::Kind kind); // "turn", "move", "stretch"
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

    // Where pictures' pivots are, for bones that reach for a place in the world (D-378). Null: in their middles.
    void setTextures(render::TextureCache* textures) { m_textures = textures; }
    render::TextureCache* textures() const { return m_textures; }

    struct Event {
        EntityId entity;
        std::string name;
    };
    std::vector<Event> update(Scene& scene, float dt);
    // One object as it is, or as a timeline has it, without time passing: what an editor shows (D-365).
    void show(Scene& scene, EntityId id);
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
    const AnimationClip2D* clip(const AnimatorController2D::State& state); // as the state plays it: over and over, or once
    void step(Scene& scene, EntityId id, float dt, std::vector<Event>& events);
    void poseSkins(Scene& scene);
    void poseSkin(Scene& scene, EntityId id, SpriteSkin& skin);

    const assets::SpineFile* spine(const std::string& path);
    std::unordered_map<std::string, std::shared_ptr<const assets::SpineFile>> m_spines; // null: can't be read

    TextLoader m_loader;
    render::TextureCache* m_textures = nullptr;
    std::unordered_map<std::string, std::unique_ptr<AnimatorController2D>> m_animators;
    std::unordered_map<std::string, std::unique_ptr<AnimationClip2D>> m_clips;
    std::unordered_map<std::string, std::unique_ptr<AnimationClip2D>> m_once; // those that loop, for states that play them once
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
