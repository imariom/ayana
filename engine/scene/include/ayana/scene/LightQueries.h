#pragma once

#include "ayana/scene/Components.h"
#include "ayana/scene/Scene.h"
#include "ayana/scene/Shadows2D.h"

#include <array>
#include <functional>
#include <optional>
#include <span>
#include <utility>
#include <vector>

// Light and shadow as gameplay (TODO 5.1, D-351): how bright a point is and by which lights, and a caster's shadow as a
// shape that physics can make solid. Worked out on the CPU from the lights and the casters, not read from the picture.

namespace ayana::scene {

// A light that reaches a point, and how much: 1 is a white light of intensity 1 at its middle (2D), or as bright as
// that intensity one unit away (3D).
struct LightOn {
    EntityId light = kNoEntity;
    float brightness = 0.0f;
};

// Whether something stands between two points in 3D: physics' colliders, where a game has them.
using Blocked3D = std::function<bool(math::vec3 from, math::vec3 to)>;

// The lights of a scene at one moment. Make it once for many points: it gathers every caster.
class LightField {
public:
    explicit LightField(const Scene& scene);

    // Every light that reaches `point`, the brightest first (by id where they're alike). A Light 2D lights the plane, so
    // it doesn't look at z; its shadows are the picture's, with hard edges. Point, spot and directional lights are
    // stopped by `blocked`, when they have Shadows.
    std::vector<LightOn> at(math::vec3 point, const Blocked3D& blocked = {}) const;
    // All of them together.
    float brightness(math::vec3 point, const Blocked3D& blocked = {}) const;

private:
    struct Flat {
        EntityId id;
        math::vec2 center;
        float radius = 0.0f, falloff = 1.0f, brightness = 0.0f, shadow = 0.0f; // how much its shadows take
        std::optional<std::pair<math::mat4, Light2D>> cone; // of one: where it is, and its settings (D-356)
    };
    struct Deep {
        EntityId id;
        Light::Kind kind = Light::Kind::Directional;
        math::vec3 position{}, direction{}; // the way it shines
        float range = 0.0f, brightness = 0.0f, shadow = 0.0f, start = 0.0f;
        float coneFrom = 0.0f, coneScale = 0.0f; // Spot: as the shader has them
    };
    std::vector<Flat> m_flat;
    std::vector<Deep> m_deep;
    std::vector<ShadowOutline> m_casters;
};

// --- A shadow as a solid ---

// One half of a caster's shadow, along one of its two edges: a convex shape in the space of that edge, which starts at
// the caster's corner (the origin) and runs along +X, away from the light. Physics hangs a body there, so that it turns
// about the corner as the light moves, and carries what's on it.
struct ShadowHalf {
    math::vec2 origin{};
    float angle = 0.0f; // radians
    std::vector<math::vec2> points; // counter-clockwise, at most 8
};
// The shadow that `caster` throws in a light at `light`, up to `radius` from it and at most `length` past the caster (0:
// all the way). It starts at the widest line across the caster, as the drawn one starts inside it. [0] is the edge
// that's clockwise of the shadow, [1] the other. Nothing when the light is inside the caster or doesn't reach it.
std::optional<std::array<ShadowHalf, 2>> shadowHalves(const ShadowOutline& caster, math::vec2 light, float radius, float length = 0.0f);

// The light that a Solid Shadow 2D goes by: its own, or the one with Shadows that's brightest on the caster. kNoEntity
// when there's none that's lit. With where it is and how far it reaches.
struct ShadowLight {
    EntityId light = kNoEntity;
    math::vec2 center{};
    float radius = 0.0f;
};
ShadowLight shadowLightOf(const Scene& scene, const SolidShadow2D& solid, const ShadowOutline& caster);
// A Solid Shadow 2D's shadow now: for physics, and for the Scene view's outline.
std::optional<std::array<ShadowHalf, 2>> solidShadow(const Scene& scene, EntityId id);

} // namespace ayana::scene
