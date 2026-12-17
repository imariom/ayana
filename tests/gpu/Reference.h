#pragma once

// What a 3D pixel should be: the shaders' lighting and tone curve worked out here, for tests to compare a picture with.
#include <ayana/math/Math.h>
#include <ayana/render/RenderWorld.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>

namespace ayana::reference {

using math::vec3;
using RGB = std::array<int, 3>;

inline float sat(float v) { return std::clamp(v, 0.0f, 1.0f); }
inline vec3 mix(vec3 a, vec3 b, float t) { return a + (b - a) * t; }
inline vec3 times(vec3 a, vec3 b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
inline vec3 fresnel(float cosTheta, vec3 f0) { return f0 + (vec3{1, 1, 1} - f0) * std::pow(sat(1.0f - cosTheta), 5.0f); }

// mesh_pbr.slang: GGX specular and Lambert diffuse from the sun, and light from the sky above and the ground below.
// `sun`: how much of its light isn't in shadow. `open`: what an occlusion map leaves of the latter.
inline vec3 shade(const render::RenderWorld& world, const render::Material& m, vec3 eye, vec3 p, vec3 n, float open = 1.0f, float sun = 1.0f) {
    const vec3 v = math::normalize(eye - p), l = math::normalize(world.sun.direction * -1.0f), h = math::normalize(v + l);
    const float rough = std::clamp(m.roughness, 0.04f, 1.0f);
    const float nl = sat(math::dot(n, l)), nv = std::max(math::dot(n, v), 1e-4f), nh = sat(math::dot(n, h)), hv = sat(math::dot(h, v));
    const vec3 f0 = mix({0.04f, 0.04f, 0.04f}, m.baseColor, m.metallic), f = fresnel(hv, f0);
    const float a2 = std::pow(rough, 4.0f), dd = nh * nh * (a2 - 1.0f) + 1.0f, dist = a2 / (math::kPi * dd * dd);
    const float k = (rough + 1.0f) * (rough + 1.0f) / 8.0f;
    const float geo = nv / (nv * (1.0f - k) + k) * (nl / (nl * (1.0f - k) + k));
    const vec3 spec = f * (dist * geo / std::max(4.0f * nv * nl, 1e-4f));
    const vec3 diffuse = times(vec3{1, 1, 1} - f, m.baseColor) * ((1.0f - m.metallic) / math::kPi);
    const vec3 direct = times(diffuse + spec, world.sun.color) * (world.sun.intensity * nl);
    vec3 local; // the point and spot lights, each of them, however far
    for (const render::LocalLight& light : world.lights) {
        const vec3 to = light.position - p;
        const float square = math::dot(to, to), part = square / (light.range * light.range), window = sat(1.0f - part * part);
        const vec3 l2 = math::normalize(to), h2 = math::normalize(v + l2);
        float strength = window * window / std::max(square, 1e-4f);
        if (light.cosOuter > -1.5f) {
            const float cone = sat((math::dot(l2 * -1.0f, light.direction) - light.cosOuter) / std::max(light.cosInner - light.cosOuter, 1e-4f));
            strength *= cone * cone;
        }
        const float nl2 = sat(math::dot(n, l2)), nh2 = sat(math::dot(n, h2)), d2 = nh2 * nh2 * (a2 - 1.0f) + 1.0f;
        const vec3 f2 = fresnel(sat(math::dot(h2, v)), f0);
        const float geo2 = nv / (nv * (1.0f - k) + k) * (nl2 / (nl2 * (1.0f - k) + k));
        const vec3 spec2 = f2 * (a2 / (math::kPi * d2 * d2) * geo2 / std::max(4.0f * nv * nl2, 1e-4f));
        local += times(times(vec3{1, 1, 1} - f2, m.baseColor) * ((1.0f - m.metallic) / math::kPi) + spec2, light.color) * (strength * nl2);
    }
    const vec3 around = mix(world.groundAmbient, world.skyAmbient, n.y * 0.5f + 0.5f), fa = fresnel(nv, f0);
    const vec3 r = n * (2.0f * math::dot(n, v)) - v;
    const vec3 ambient = times(times(around, m.baseColor), vec3{1, 1, 1} - fa) * (1.0f - m.metallic);
    const vec3 mirrored = times(mix(world.groundAmbient, world.skyAmbient, r.y * 0.5f + 0.5f), fa) * (1.0f - rough * 0.7f);
    return direct * sun + local + (ambient + mirrored) * open;
}

// A color seen through the fog of the world (common.slang), which is added up here in small steps along the way.
inline vec3 throughFog(const render::RenderWorld& world, vec3 eye, vec3 p, vec3 color) {
    const render::Environment& e = world.environment;
    if (e.fogDensity <= 0.0f) return color;
    const float away = math::length(p - eye);
    const vec3 dir = math::normalize(p - eye);
    constexpr int kSteps = 400;
    float thickness = 0.0f;
    for (int i = 0; i < kSteps; ++i) {
        const float at = (static_cast<float>(i) + 0.5f) / kSteps * away;
        if (at > e.fogStart) thickness += e.fogDensity * std::exp(-e.fogFalloff * (eye.y + dir.y * at - e.fogFloor)) * away / kSteps;
    }
    const float toSun = sat(math::dot(dir, math::normalize(world.sun.direction) * -1.0f));
    const vec3 fog = e.fogColor + world.sun.color * (world.sun.intensity * 0.3f * e.sunGlow * (std::pow(toSun, 6.0f) * 0.6f + std::pow(toSun, 40.0f)));
    return mix(color, fog, 1.0f - std::exp(-thickness));
}

// tonemap.slang: the ACES curve, then sRGB.
inline RGB toScreen(vec3 c) {
    const auto one = [](float x) {
        const float y = sat((x * (2.51f * x + 0.03f)) / (x * (2.43f * x + 0.59f) + 0.14f));
        const float s = y <= 0.0031308f ? y * 12.92f : 1.055f * std::pow(y, 1.0f / 2.4f) - 0.055f;
        return static_cast<int>(std::lround(s * 255.0f));
    };
    return {one(c.x), one(c.y), one(c.z)};
}

inline int apart(const RGB& a, const RGB& b) { return std::max({std::abs(a[0] - b[0]), std::abs(a[1] - b[1]), std::abs(a[2] - b[2])}); }

} // namespace ayana::reference
