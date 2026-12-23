#pragma once

#include "ayana/scene/Physics3D.h"
#include "ayana/scene/PhysicsSystem2D.h"
#include "ayana/scene/Scene.h"

// Sound with space (TODO 5.15, D-366): the zones a listener is in, and what stands between it and a sound.
namespace ayana::scene {

struct Surroundings {
    float echo = 0.0f; // how loud, 0..1
    float echoSeconds = 1.5f;
    float brightness = 0.5f;
    float muffle = 0.0f; // of everything heard there
};

// How far into an Audio Zone a point is: 1 inside, 0 beyond its Fade.
float zoneWeight(const Scene& scene, EntityId zone, math::vec3 at);
// What the zones around a point make of the placed sounds heard there. Where several are, the ones with a higher Priority cover the others.
Surroundings surroundingsAt(const Scene& scene, math::vec3 at);

// Whether a collider stands between a sound and its listener. Their own colliders don't count (nor their parents' and children's), nor do
// triggers and characters.
bool wallBetween(const Scene& scene, const Physics3D* physics, EntityId sound, EntityId listener);
bool wallBetween2D(const Scene& scene, const PhysicsSystem2D* physics, EntityId sound, EntityId listener);

} // namespace ayana::scene
