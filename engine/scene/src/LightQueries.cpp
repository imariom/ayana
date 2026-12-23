#include "ayana/scene/LightQueries.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace ayana::scene {

using namespace math;

namespace {

float srgbToLinear(float c) { return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f); } // as Scene.cpp
float luminance(vec3 srgb) { return 0.2126f * srgbToLinear(srgb.x) + 0.7152f * srgbToLinear(srgb.y) + 0.0722f * srgbToLinear(srgb.z); }
float cross2(vec2 a, vec2 b) { return a.x * b.y - a.y * b.x; }
bool finite(vec2 v) { return std::isfinite(v.x) && std::isfinite(v.y); }

// Where a Light 2D is and how far it reaches: grown with the object, as it's drawn (D-140).
ShadowLight placeOf(const Scene& scene, EntityId id, const Light2D& l) {
    const mat4 w = scene.worldMatrix(id);
    return {id, {w.cols[3].x, w.cols[3].y}, l.radius * std::max(length(w.cols[0].xyz()), length(w.cols[1].xyz()))};
}

bool lights(const Scene& scene, EntityId id, const Light2D* l) {
    return l && l->enabled && l->radius > 0.0f && l->intensity > 0.0f && scene.isActiveInHierarchy(id);
}

// As light2d.slang: smooth, flat at the center and nothing at the radius.
float fallOff(float distance, float radius, float falloff) {
    const float d = distance / radius;
    return d < 1.0f ? std::pow(1.0f - d * d, std::max(falloff, 0.01f)) : 0.0f;
}

// How much of a cone's light goes a way (D-356), as light2d.slang: 1 inside, 0 past its angle. A pattern doesn't count.
float inCone(const mat4& place, const Light2D& l, vec2 way) {
    if (l.angle >= 360.0f) return 1.0f;
    const float half = radians(std::max(l.angle, 1.0f)) * 0.5f;
    const float side = std::abs(std::remainder(std::atan2(way.y, way.x) - std::atan2(place.cols[0].y, place.cols[0].x), kTwoPi)) / half;
    const float t = clamp((1.0f - side) / std::max(clamp(l.edge, 0.0f, 1.0f), 0.001f), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

} // namespace

LightField::LightField(const Scene& scene) {
    bool shadows = false;
    for (const EntityId id : scene.all()) {
        if (const Light2D* l = scene.get<Light2D>(id); lights(scene, id, l)) {
            const ShadowLight at = placeOf(scene, id, *l);
            const float dark = l->shadows ? clamp(l->shadowStrength, 0.0f, 1.0f) : 0.0f;
            shadows |= dark > 0.0f;
            m_flat.push_back({id, at.center, at.radius, l->falloff, l->intensity * luminance(l->color), dark, l->angle < 360.0f ? std::optional(std::pair(scene.worldMatrix(id), *l)) : std::nullopt});
        }
        if (const Light* l = scene.get<Light>(id); l && l->enabled && l->intensity > 0.0f && scene.isActiveInHierarchy(id)) {
            const mat4 w = scene.worldMatrix(id);
            Deep d{.id = id, .kind = l->kind, .position = w.cols[3].xyz(), .direction = normalize(w.cols[2].xyz() * -1.0f), .range = l->range,
                   .brightness = l->intensity * luminance(l->color), .shadow = l->shadows ? clamp(l->shadowStrength, 0.0f, 1.0f) : 0.0f, .start = l->shadowStart};
            if (l->kind == Light::Kind::Spot) {
                const float outer = std::cos(radians(clamp(l->spotAngle, 1.0f, 179.0f) * 0.5f));
                const float inner = std::cos(radians(clamp(l->spotAngle, 1.0f, 179.0f) * 0.5f * (1.0f - clamp(l->spotSoftness, 0.0f, 1.0f))));
                d.coneFrom = outer;
                d.coneScale = 1.0f / std::max(inner - outer, 1e-4f);
            }
            m_deep.push_back(d);
        }
    }
    if (shadows) m_casters = gatherShadowCasters(scene);
}

std::vector<LightOn> LightField::at(vec3 point, const Blocked3D& blocked) const {
    std::vector<LightOn> out;
    const vec2 p{point.x, point.y};
    for (const Flat& l : m_flat) {
        const vec2 to = p - l.center;
        const float away = length(to);
        float b = l.brightness * fallOff(away, l.radius, l.falloff);
        if (l.cone && away > 1e-5f) b *= inCone(l.cone->first, l.cone->second, to);
        if (b <= 0.0f) continue;
        if (l.shadow > 0.0f && away > 1e-5f && away > shadowStart(l.center, to * (1.0f / away), m_casters)) b *= 1.0f - l.shadow;
        if (b > 0.0f) out.push_back({l.id, b});
    }
    for (const Deep& l : m_deep) {
        float b = l.brightness;
        vec3 from = point - l.direction * 1000.0f; // the sun: far enough for any level
        if (l.kind != Light::Kind::Directional) {
            const vec3 to = point - l.position;
            const float square = dot(to, to), part = square / std::max(l.range * l.range, 1e-8f);
            const float window = clamp(1.0f - part * part, 0.0f, 1.0f);
            b *= window * window / std::max(square, 1e-4f);
            if (l.kind == Light::Kind::Spot) {
                const float cone = clamp((dot(to * (1.0f / std::sqrt(std::max(square, 1e-8f))), l.direction) - l.coneFrom) * l.coneScale, 0.0f, 1.0f);
                b *= cone * cone;
            }
            from = l.position;
            if (const float away = std::sqrt(square); away > l.start && away > 1e-5f) from = from + to * (l.start / away);
            else if (b > 0.0f) {
                out.push_back({l.id, b}); // nearer than its shadows start
                continue;
            }
        }
        if (b <= 0.0f) continue;
        if (l.shadow > 0.0f && blocked && blocked(from, point)) b *= 1.0f - l.shadow;
        if (b > 0.0f) out.push_back({l.id, b});
    }
    std::sort(out.begin(), out.end(), [](const LightOn& a, const LightOn& b) {
        return a.brightness != b.brightness ? a.brightness > b.brightness : a.light.bits() < b.light.bits();
    });
    return out;
}

float LightField::brightness(vec3 point, const Blocked3D& blocked) const {
    float sum = 0.0f;
    for (const LightOn& l : at(point, blocked)) sum += l.brightness;
    return sum;
}

std::optional<std::array<ShadowHalf, 2>> shadowHalves(const ShadowOutline& caster, vec2 light, float radius, float length) {
    const usize n = caster.points.size();
    if (n < 3 || !(radius > 0.0f) || !finite(light)) return std::nullopt;
    // The corners that look furthest to each side from the light. A caster that doesn't hold the light covers less than
    // half a turn, measured from the way to its first corner around the outline.
    const vec2 first = caster.points[0] - light;
    if (dot(first, first) < 1e-10f) return std::nullopt;
    float turned = 0.0f, low = 0.0f, high = 0.0f;
    usize right = 0, left = 0;
    for (usize i = 1; i <= n; ++i) {
        const vec2 a = caster.points[i - 1] - light, b = caster.points[i % n] - light;
        if (dot(b, b) < 1e-10f) return std::nullopt; // on its outline
        turned += std::atan2(cross2(a, b), dot(a, b));
        if (i == n) break;
        // Of corners in one line with the light, the nearer: the edge starts there.
        const auto nearer = [&](usize than) { return dot(b, b) < dot(caster.points[than] - light, caster.points[than] - light); };
        if (turned < low - 1e-5f || (turned < low + 1e-5f && nearer(right))) low = std::min(low, turned), right = i;
        if (turned > high + 1e-5f || (turned > high - 1e-5f && nearer(left))) high = std::max(high, turned), left = i;
    }
    if (std::abs(turned) > kPi) return std::nullopt; // all the way round: the light is inside
    const float spread = high - low;
    if (spread < 1e-4f || spread > kPi - 0.01f) return std::nullopt;

    const vec2 r = caster.points[right] - light, l = caster.points[left] - light;
    const float nr = math::length(r), nl = math::length(l);
    float far = radius;
    if (length > 0.0f) {
        float past = 0.0f;
        for (const vec2 p : caster.points) past = std::max(past, math::length(p - light));
        far = std::min(far, past + length);
    }
    if (far < std::max(nr, nl) + 0.05f) return std::nullopt; // no room for a shadow within the light
    const float from = std::atan2(r.y, r.x);
    const auto ray = [&](float a) { return vec2{std::cos(from + a), std::sin(from + a)}; };
    // Where the line across the caster meets the middle of the shadow.
    const vec2 middle = ray(spread * 0.5f), across = l - r;
    const float t = cross2(r, across) / cross2(middle, across);
    const vec2 near = middle * t;
    // The far end is round, about the light: drawn with corners.
    constexpr int kArc = 4;
    std::array<ShadowHalf, 2> out;
    for (int side = 0; side < 2; ++side) {
        ShadowHalf& h = out[static_cast<usize>(side)];
        const vec2 start = side == 0 ? r : l;
        h.origin = light + start;
        h.angle = std::remainder(side == 0 ? from : from + spread, kTwoPi);
        const float cs = std::cos(h.angle), sn = std::sin(h.angle);
        const auto local = [&](vec2 p) {
            const vec2 d = p - start;
            return vec2{d.x * cs + d.y * sn, -d.x * sn + d.y * cs};
        };
        h.points.push_back({0.0f, 0.0f});
        for (int k = 0; k <= kArc; ++k) {
            const float a = spread * 0.5f * static_cast<float>(k) / static_cast<float>(kArc);
            h.points.push_back(local(ray(side == 0 ? a : spread - a) * far));
        }
        h.points.push_back(local(near));
        if (side == 1) std::reverse(h.points.begin() + 1, h.points.end()); // counter-clockwise too
    }
    return out;
}

ShadowLight shadowLightOf(const Scene& scene, const SolidShadow2D& solid, const ShadowOutline& caster) {
    if (solid.light != ecs::Entity{}) {
        const Light2D* l = scene.exists(solid.light) ? scene.get<Light2D>(solid.light) : nullptr;
        if (!lights(scene, solid.light, l)) return {};
        const ShadowLight at = placeOf(scene, solid.light, *l);
        // A cone that misses it altogether casts no shadow of it (D-356).
        const mat4 place = scene.worldMatrix(solid.light);
        const bool reached = l->angle >= 360.0f || inCone(place, *l, (caster.min + caster.max) * 0.5f - at.center) > 0.0f ||
                             std::ranges::any_of(caster.points, [&](vec2 p) { return inCone(place, *l, p - at.center) > 0.0f; });
        return reached ? at : ShadowLight{};
    }
    const vec2 middle = (caster.min + caster.max) * 0.5f;
    ShadowLight best;
    float most = 0.0f;
    for (const EntityId id : scene.all()) {
        const Light2D* l = scene.get<Light2D>(id);
        if (!lights(scene, id, l) || !l->shadows) continue;
        const ShadowLight at = placeOf(scene, id, *l);
        const float b = l->intensity * luminance(l->color) * fallOff(length(middle - at.center), at.radius, l->falloff) * inCone(scene.worldMatrix(id), *l, middle - at.center);
        if (b > most) most = b, best = at;
    }
    return best;
}

std::optional<std::array<ShadowHalf, 2>> solidShadow(const Scene& scene, EntityId id) {
    const SolidShadow2D* solid = scene.get<SolidShadow2D>(id);
    const ShadowCaster2D* caster = scene.get<ShadowCaster2D>(id);
    if (!solid || !solid->enabled || !caster || !caster->enabled || !scene.isActiveInHierarchy(id)) return std::nullopt;
    const ShadowOutline outline = shadowOutline(*caster, scene.get<Collider2D>(id), scene.worldMatrix(id));
    if (outline.points.size() < 3) return std::nullopt;
    const ShadowLight light = shadowLightOf(scene, *solid, outline);
    return light.light == kNoEntity ? std::nullopt : shadowHalves(outline, light.center, light.radius, solid->length);
}

} // namespace ayana::scene
