#pragma once

// Where one can walk in a 3D level, and finding the way (TODO 3.9, D-264). engine/navigation has it: it makes and reads the
// meshes with Recast and Detour, which a build can leave out, and walks objects along them.

#include "ayana/assets/AssetDatabase.h"
#include "ayana/math/Math.h"
#include "ayana/scene/Components.h"
#include "ayana/scene/Scene.h"

#include <memory>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace ayana::scene {

class Physics3D;

// A navigation mesh as it's kept in a .navmesh file, for walkers of one size. `triangles`: the level, three corners each, counter-clockwise from
// above. `middle`: of the settings' area. Empty with `error` set when there's nowhere to walk.
std::vector<u8> buildNavMesh(std::span<const math::vec3> triangles, const NavigationMesh& settings, math::vec3 middle, std::string* error = nullptr);
// The level as its 3D colliders have it: of everything that doesn't move and isn't a trigger.
std::vector<math::vec3> levelTriangles(const Scene& scene, const assets::AssetDatabase* assets);

// One that's in use, with those who walk on it.
class NavMap {
public:
    virtual ~NavMap() = default;
    // The corners of the shortest way, without the start. Empty: there's none, or an end isn't near the mesh.
    virtual std::vector<math::vec3> path(math::vec3 from, math::vec3 to) const = 0;
    virtual std::optional<math::vec3> nearest(math::vec3 point) const = 0; // the place on the mesh, within a few steps
    virtual std::vector<math::vec3> triangles() const = 0;
    struct Edge {
        math::vec3 a, b;
        bool wall = false; // else it only divides the mesh
    };
    virtual std::vector<Edge> edges() const = 0; // to show it

    // Walkers keep out of each other's way. -1: there are too many, or it isn't on the mesh.
    virtual i32 addWalker(math::vec3 at, const NavigationAgent& agent, float speed) = 0;
    virtual void removeWalker(i32 walker) = 0;
    virtual void setWalker(i32 walker, const NavigationAgent& agent, float speed) = 0;
    virtual bool send(i32 walker, math::vec3 to) = 0; // false when there's no way
    virtual void halt(i32 walker) = 0;
    virtual void place(i32 walker, math::vec3 at) = 0; // where it really is, as physics has it
    virtual void step(float dt) = 0;
    virtual math::vec3 position(i32 walker) const = 0;
    virtual math::vec3 velocity(i32 walker) const = 0; // what it should be, to get on and not bump into others
};
std::unique_ptr<NavMap> openNavMesh(std::span<const u8> file, std::string* error = nullptr);

// Walks objects on the scene's Navigation Mesh components.
class NavigationSystem {
public:
    void setAssets(const assets::AssetDatabase* assets) { m_assets = assets; }
    void setPhysics(Physics3D* physics) { m_physics = physics; } // moving bodies are sent by their velocity; null: by their place
    void reset();

    bool isMap(const Scene& scene, EntityId e) const { return scene.exists(e) && scene.has<NavigationMesh>(e); }
    // False, with nothing in `error`, when there's no way.
    bool walk(Scene& scene, EntityId e, EntityId map, math::vec3 to, float speed, std::string& error);
    std::vector<math::vec3> path(const Scene& scene, EntityId map, math::vec3 from, math::vec3 to, std::string& error);
    bool walking(EntityId e) const;
    void stop(Scene& scene, EntityId e);
    void update(Scene& scene, float dt); // each frame, before physics

private:
    struct Walker {
        EntityId entity, map;
        i32 id = -1;
        math::vec3 to{};
        float speed = 0.0f;
        float lift = 0.0f; // how far its middle is above the mesh
        bool going = false;
        float slow = 0.0f; // for how long it has hardly moved
    };
    NavMap* mapOf(const Scene& scene, EntityId e, std::string& error);
    void move(Scene& scene, const Walker& w, math::vec3 velocity, float step) const;
    const assets::AssetDatabase* m_assets = nullptr;
    Physics3D* m_physics = nullptr;
    std::unordered_map<EntityId, std::unique_ptr<NavMap>> m_maps; // null: can't be used, which was said
    std::vector<Walker> m_walkers; // also those that have arrived: the others walk around them
    std::unordered_map<EntityId, usize> m_places; // where each is among them
    Walker* walkerOf(EntityId e);
    void leave(EntityId e);
};

} // namespace ayana::scene
