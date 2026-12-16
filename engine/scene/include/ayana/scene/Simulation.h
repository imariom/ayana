#pragma once

#include "ayana/scene/Scene.h"

#include <functional>
#include <vector>

namespace ayana::scene {

// Two objects met or parted. Scripts of both hear of it (on_trigger_enter and the like).
struct PhysicsEvent {
    enum class Kind : u8 { TriggerEnter, TriggerExit, CollisionEnter, CollisionExit };
    EntityId a = kNoEntity, b = kNoEntity;
    Kind kind = Kind::CollisionEnter;
};

// Something that moves a scene's objects in fixed steps (TODO 0.10, D-240): 2D physics, and 3D physics when there is some.
// The script system knows physics only through this.
//
// A frame runs steps of 1/60 s, as many as are due; the rest of its time carries over to the next one. A system fills in
// the parts: what it does when a frame starts, before and in each step, and once they're done.
class SimulationSystem {
public:
    static constexpr float kFixedStep = 1.0f / 60.0f;

    virtual ~SimulationSystem() = default;

    // One frame: `fixedUpdate(step)` (scripts' fixed update) runs before each step. Does nothing unless it's running.
    void step(Scene& scene, float dt, const std::function<void(float)>& fixedUpdate = {});

    virtual bool running() const = 0;
    virtual void stop(Scene& scene) = 0;
    // Catches up with what changed in the scene since: objects switched on or off, components, poses.
    virtual void syncActive(Scene& scene) = 0;
    // One object was made or is about to go while running (spawn and destroy from scripts). Not those under it.
    virtual void addEntity(Scene& scene, EntityId id) = 0;
    virtual void removeEntity(Scene& scene, EntityId id) = 0;
    // An object's shape changed in a way that its components don't show (a tilemap's tiles).
    virtual void rebuild(Scene& scene, EntityId id) = 0;
    // An object was put somewhere else (scripts setting a position).
    virtual void syncTransform(const Scene& scene, EntityId id) = 0;
    // What happened in the last frame's steps, in order. Each is looked up when its turn comes, so one about an object that
    // an earlier one's script took out of the simulation isn't reported.
    virtual void eachEvent(const std::function<void(const PhysicsEvent&)>& f) const = 0;

protected:
    void resetClock() { m_rest = 0.0f; } // when it starts

private:
    friend class Simulation;
    virtual void beginFrame(Scene& scene, int steps) = 0; // forgets the last frame's events
    virtual void beginStep(Scene& scene) = 0;             // before the fixed update
    virtual void stepOnce(Scene& scene) = 0;              // kFixedStep seconds
    // `fraction`: how far time is into the next step, 0 to 1, for drawing objects between their last two poses.
    virtual void endFrame(Scene& scene, float fraction) = 0;

    float m_rest = 0.0f; // time that no step has used yet
};

// Several systems as one: they share its clock, and the fixed update runs once for each step. Empty, it still keeps time.
class Simulation final : public SimulationSystem {
public:
    void add(SimulationSystem& system) { m_systems.push_back(&system); } // it must outlive this
    const std::vector<SimulationSystem*>& systems() const { return m_systems; }

    bool running() const override;
    void stop(Scene& scene) override; // resets the clock too
    void syncActive(Scene& scene) override;
    void addEntity(Scene& scene, EntityId id) override;
    void removeEntity(Scene& scene, EntityId id) override;
    void rebuild(Scene& scene, EntityId id) override;
    void syncTransform(const Scene& scene, EntityId id) override;
    void eachEvent(const std::function<void(const PhysicsEvent&)>& f) const override;

private:
    void beginFrame(Scene& scene, int steps) override;
    void beginStep(Scene& scene) override;
    void stepOnce(Scene& scene) override;
    void endFrame(Scene& scene, float fraction) override;

    std::vector<SimulationSystem*> m_systems;
};

// The system of type T: `system` itself, or one in its list. Null if there is none.
template <typename T> T* systemOf(SimulationSystem* system) {
    if (T* found = dynamic_cast<T*>(system)) return found;
    if (const auto* all = dynamic_cast<const Simulation*>(system))
        for (SimulationSystem* one : all->systems())
            if (T* found = systemOf<T>(one)) return found;
    return nullptr;
}

} // namespace ayana::scene
