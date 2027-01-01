#pragma once

// Animated 3D models (TODO 3.6, D-261): the skeletons and clips inside glTF files, played by the Animator 3D component.

#include "ayana/assets/AssetDatabase.h"
#include "ayana/assets/Model.h"
#include "ayana/math/Math.h"
#include "ayana/scene/Animation2D.h"
#include "ayana/scene/Scene.h"

#include <array>
#include <future>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace ayana::scene {

class Physics3D;
class MotionDatabase;
struct MotionSettings;

// What animations need of a model: no vertices.
struct Rig {
    std::vector<assets::ModelNode> nodes; // parents before their children, as they stand at rest
    std::vector<assets::ModelJoint> joints;
    std::vector<assets::ModelClip> clips;
    std::vector<assets::ModelShape> shapes; // its morph targets (D-454)

    static Rig of(assets::ModelData&& model);
    const assets::ModelClip* clip(std::string_view name) const; // an empty name: the first
    i32 node(std::string_view name) const;                      // -1: none
    std::vector<float> from(std::string_view joint) const;       // 1 for a node and those under it, else 0
};

// Every node's place under its parent, in the order of Rig::nodes.
struct Pose {
    struct Place {
        math::vec3 position{};
        math::quat rotation{};
        math::vec3 scale{1, 1, 1};
        math::mat4 local() const { return math::trs(position, rotation, scale); }
    };
    std::vector<Place> places;
    std::vector<float> shapes; // how much of each of Rig::shapes there is
    std::vector<bool> said;    // whether a clip says so, for each of them
};
Pose restPose(const Rig& rig);
// The clip at a time, over `pose`: nodes that it says nothing about stay as they are.
void sampleClip(const assets::ModelClip& clip, float seconds, Pose& pose);
// Seconds into a clip after `seconds` of playing it: round and round, or up to its end.
float clipTime(const assets::ModelClip& clip, float seconds, bool loop);
// `to` takes the place of `pose` by `part`, from 0 to 1. `weights`: how much each node takes part; empty: all of them fully.
// Morph targets have no node: with weights, those that a clip of `to` changes take part.
void blendPose(Pose& pose, const Pose& to, float part, std::span<const float> weights = {});

// Where the nodes are in the model's own space.
std::vector<math::mat4> nodePlaces(const Rig& rig, const Pose& pose);

// --- Inverse kinematics (TODO 3.8, D-263): what a pose must become for a joint to be somewhere. In the model's space. ---

// Bends a limb so that its end, a hand or a foot, is at `target`, or as near as it reaches: turns the joint above it, and the one above that. The end
// keeps its own direction. It bends the way it did, or towards `pole`. False when the joint has no two above it.
bool reachFor(const Rig& rig, Pose& pose, i32 end, math::vec3 target, float weight = 1.0f, std::optional<math::vec3> pole = std::nullopt);
// Turns a joint so that what's ahead of it (+Z as the model stands at rest, as glTF has it) points at `target`, by at most `limit` radians.
void lookToward(const Rig& rig, Pose& pose, i32 joint, math::vec3 target, float weight = 1.0f, float limit = math::kPi);
// Turns a node in the model's space, on top of the turn it has.
void turnNode(const Rig& rig, Pose& pose, i32 node, math::quat by);
// The shortest turn from one direction to another.
math::quat turnBetween(math::vec3 from, math::vec3 to);
// What the vertices are moved by, for each joint, and a box around all of them.
struct Skinning {
    std::vector<math::mat4> joints;
    math::vec3 boxMin{}, boxMax{};
};
Skinning skinning(const Rig& rig, std::span<const math::mat4> places);

// A decal on a character's skin (D-460): which one's, the joint it hangs on when a Joint Follower says so, and where it is under either.
struct OnSkin {
    EntityId character = kNoEntity; // none: there's no animated model above it, nor under what's above it
    const std::string* joint = nullptr;
    math::mat4 from;
};
OnSkin onSkin(const Scene& scene, EntityId decal);
// Its place on the skin as the model was made, without its size, with the joints as they are now (Skinning::joints). On `joint`, or the one whose
// vertices are nearest to it.
math::mat4 placeOnSkin(const Scene& scene, EntityId decal, const OnSkin& on, std::span<const assets::ModelNode> nodes, std::span<const assets::ModelJoint> joints,
                       std::span<const math::mat4> pose);

// A clip at evenly spread moments, for pictures of it (D-465): 24 a second, and 24 at most.
render::ClipMoments momentsOf(const Rig& rig, const assets::ModelClip& clip, bool loop);

// Runs the Animator 3D components. Reads models itself, not through the renderer, so that headless games move the same.
class AnimatorSystem3D {
public:
    void setAssets(const assets::AssetDatabase* assets) { m_assets = assets; }
    void setPhysics(const Physics3D* physics) { m_physics = physics; } // what feet stand on. Null: they stay as they are
    using Event = AnimatorSystem2D::Event;
    std::vector<Event> update(Scene& scene, float dt); // the clips' events, in order
    // One object as it is, or as a timeline has it, without time passing: what an editor shows (D-365). Then what hangs on joints.
    void show(Scene& scene, EntityId e);
    void followJoints(Scene& scene);
    // Decals that are new on a character, or were moved on it, stay on its skin from here on (D-460). `hanging`: those on joints too, which must be there.
    void stickDecals(Scene& scene, bool hanging);
    void invalidate(std::string_view path = {}); // a model or an animator file changed; empty: all
    // Null when there's none, or it has nothing to animate, which is said once.
    const Rig* rig(const std::string& model);

    // Fades to another clip of the object's model. False with `error` set if there's none by that name.
    bool play(Scene& scene, EntityId e, std::string_view clip, std::optional<float> fade, std::string& error);

    // What scripts do to its animator (D-262), as for an Animator 2D.
    bool setParam(Scene& scene, EntityId e, std::string_view name, float value, AnimatorController2D::Param::Type want, std::string& error);
    std::optional<float> param(Scene& scene, EntityId e, std::string_view name, std::string& error);
    bool playState(Scene& scene, EntityId e, std::string_view state, std::optional<float> fade, std::string& error);
    const AnimatorController2D* animator(const std::string& path);

private:
    struct Motion { // how far the root joint has gone in a step, in the model's space
        math::vec3 along{};
        float turn = 0.0f; // to the left, radians
    };
    const Rig* ready(Scene& scene, EntityId e);
    const AnimatorController2D* start(Animator3D& a); // its parameters and states, when it has an animator
    // Motion matching (D-291) in place of its clips, once its library is made (on a worker thread). False until then.
    bool match(Scene& scene, EntityId e, Animator3D& a, MotionMatcher& m, const Rig& rig, float dt);
    std::unordered_map<std::string, std::shared_future<std::shared_ptr<const MotionDatabase>>> m_motion; // by model and settings
    // Moves the object, or its Character Controller 3D, by what its root joint did, in the model's space.
    void move(Scene& scene, EntityId e, const Motion& gone, float dt) const;
    void pose(Scene& scene, EntityId e, Animator3D& a, const Rig& rig, float dt, std::vector<Event>& events);
    std::unordered_map<std::string, std::unique_ptr<AnimatorController2D>> m_animators; // null: can't be read
    void placeFeet(const Scene& scene, EntityId e, FootPlacement& f, const Rig& rig, Pose& pose, float dt) const;
    const assets::AssetDatabase* m_assets = nullptr;
    const Physics3D* m_physics = nullptr;
    std::unordered_map<std::string, std::unique_ptr<Rig>> m_rigs; // null: can't be used
    std::unordered_map<const Rig*, std::vector<std::array<std::shared_ptr<const render::ClipMoments>, 2>>> m_moments; // for each clip, played once and round and round
};

} // namespace ayana::scene
