#pragma once

// Animated 3D models (TODO 3.6, D-261): the skeletons and clips inside glTF files, played by the Animator 3D component.

#include "ayana/assets/AssetDatabase.h"
#include "ayana/assets/Model.h"
#include "ayana/math/Math.h"
#include "ayana/scene/Animation2D.h"
#include "ayana/scene/Scene.h"

#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace ayana::scene {

// What animations need of a model: no vertices.
struct Rig {
    std::vector<assets::ModelNode> nodes; // parents before their children, as they stand at rest
    std::vector<assets::ModelJoint> joints;
    std::vector<assets::ModelClip> clips;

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
};
Pose restPose(const Rig& rig);
// The clip at a time, over `pose`: nodes that it says nothing about stay as they are.
void sampleClip(const assets::ModelClip& clip, float seconds, Pose& pose);
// Seconds into a clip after `seconds` of playing it: round and round, or up to its end.
float clipTime(const assets::ModelClip& clip, float seconds, bool loop);
// `to` takes the place of `pose` by `part`, from 0 to 1. `weights`: how much each node takes part; empty: all of them fully.
void blendPose(Pose& pose, const Pose& to, float part, std::span<const float> weights = {});

// Where the nodes are in the model's own space.
std::vector<math::mat4> nodePlaces(const Rig& rig, const Pose& pose);
// What the vertices are moved by, for each joint, and a box around all of them.
struct Skinning {
    std::vector<math::mat4> joints;
    math::vec3 boxMin{}, boxMax{};
};
Skinning skinning(const Rig& rig, std::span<const math::mat4> places);

// Runs the Animator 3D components. Reads models itself, not through the renderer, so that headless games move the same.
class AnimatorSystem3D {
public:
    void setAssets(const assets::AssetDatabase* assets) { m_assets = assets; }
    using Event = AnimatorSystem2D::Event;
    std::vector<Event> update(Scene& scene, float dt); // the clips' events, in order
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
    const AnimatorController2D* start(Animator3D& a); // its parameters and states, when it has an animator
    void pose(Scene& scene, EntityId e, Animator3D& a, const Rig& rig, float dt, std::vector<Event>& events);
    std::unordered_map<std::string, std::unique_ptr<AnimatorController2D>> m_animators; // null: can't be read
    const assets::AssetDatabase* m_assets = nullptr;
    std::unordered_map<std::string, std::unique_ptr<Rig>> m_rigs; // null: can't be used
};

} // namespace ayana::scene
