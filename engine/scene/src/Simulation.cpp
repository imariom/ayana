#include "ayana/scene/Simulation.h"

#include <algorithm>
#include <cmath>

namespace ayana::scene {

void SimulationSystem::step(Scene& scene, float dt, const std::function<void(float)>& fixedUpdate) {
    if (!running()) return;
    int steps = 0;
    if (std::isfinite(dt) && dt > 0.0f) {
        m_rest += std::min(dt, 0.25f); // long frames (debugger pauses) don't have to be caught up with
        for (; m_rest >= kFixedStep; m_rest -= kFixedStep) ++steps;
    }
    beginFrame(scene, steps);
    for (int i = 0; i < steps; ++i) {
        beginStep(scene);
        if (fixedUpdate) fixedUpdate(kFixedStep);
        stepOnce(scene);
    }
    endFrame(scene, std::clamp(m_rest / kFixedStep, 0.0f, 1.0f));
}

bool Simulation::running() const { return m_systems.empty() || std::ranges::any_of(m_systems, &SimulationSystem::running); }

void Simulation::stop(Scene& scene) {
    for (SimulationSystem* s : m_systems) s->stop(scene);
    resetClock();
}
void Simulation::syncActive(Scene& scene) {
    for (SimulationSystem* s : m_systems) s->syncActive(scene);
}
void Simulation::addEntity(Scene& scene, EntityId id) {
    for (SimulationSystem* s : m_systems) s->addEntity(scene, id);
}
void Simulation::removeEntity(Scene& scene, EntityId id) {
    for (SimulationSystem* s : m_systems) s->removeEntity(scene, id);
}
void Simulation::rebuild(Scene& scene, EntityId id) {
    for (SimulationSystem* s : m_systems) s->rebuild(scene, id);
}
void Simulation::syncTransform(const Scene& scene, EntityId id) {
    for (SimulationSystem* s : m_systems) s->syncTransform(scene, id);
}
void Simulation::eachEvent(const std::function<void(const PhysicsEvent&)>& f) const {
    for (const SimulationSystem* s : m_systems) s->eachEvent(f);
}
void Simulation::beginFrame(Scene& scene, int steps) {
    for (SimulationSystem* s : m_systems) s->beginFrame(scene, steps);
}
void Simulation::beginStep(Scene& scene) {
    for (SimulationSystem* s : m_systems) s->beginStep(scene);
}
void Simulation::stepOnce(Scene& scene) {
    for (SimulationSystem* s : m_systems) s->stepOnce(scene);
}
void Simulation::endFrame(Scene& scene, float fraction) {
    for (SimulationSystem* s : m_systems) s->endFrame(scene, fraction);
}

} // namespace ayana::scene
