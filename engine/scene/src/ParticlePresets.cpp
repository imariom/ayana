#include "ayana/scene/ParticlePresets.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace ayana::scene {

using Shape = ParticleEmitter2D::ParticleShape;

std::span<const ParticlePreset> particlePresets() {
    static constexpr std::array kAll{ParticlePreset::Fire,  ParticlePreset::Smoke, ParticlePreset::Sparks,
                                     ParticlePreset::Rain,  ParticlePreset::Magic, ParticlePreset::Dust,
                                     ParticlePreset::Explosion};
    return kAll;
}

const char* particlePresetName(ParticlePreset preset) {
    switch (preset) {
    case ParticlePreset::Fire: return "Fire";
    case ParticlePreset::Smoke: return "Smoke";
    case ParticlePreset::Sparks: return "Sparks";
    case ParticlePreset::Rain: return "Rain";
    case ParticlePreset::Magic: return "Magic";
    case ParticlePreset::Dust: return "Dust";
    case ParticlePreset::Explosion: return "Explosion";
    }
    return "Effect";
}

void applyParticlePreset(ParticleEmitter2D& e, ParticlePreset preset) {
    // Start from the defaults, keeping what isn't about the look or motion.
    ParticleEmitter2D p;
    p.enabled = e.enabled;
    p.texture = e.texture;
    p.columns = e.columns;
    p.rows = e.rows;
    p.frames = e.frames;
    p.seed = e.seed;
    p.order = e.order;
    switch (preset) {
    case ParticlePreset::Fire: // fades in yellow, glows orange, leaves dark red; rises and narrows
        p.rate = 40.0f;
        p.maxParticles = 64;
        p.shape = Shape::Box;
        p.spawnArea = {0.35f, 0.05f};
        p.lifetime = {0.6f, 1.1f};
        p.speed = {0.8f, 1.5f};
        p.direction = 90.0f;
        p.spread = 18.0f;
        p.gravity = {0.0f, 0.6f};
        p.drag = 0.8f;
        p.spin = {-90.0f, 90.0f};
        p.useMiddle = true;
        p.middleAt = 0.2f;
        p.startColor = {1.0f, 0.95f, 0.55f, 0.0f};
        p.middleColor = {1.0f, 0.6f, 0.18f, 1.0f};
        p.endColor = {0.7f, 0.12f, 0.05f, 0.0f};
        p.startSize = 0.12f;
        p.middleSize = 0.22f;
        p.endSize = 0.05f;
        p.blend = render::SpriteBlend::Additive;
        p.brightness = 1.6f;
        p.emissive = 1.0f;
        p.prewarm = true;
        break;
    case ParticlePreset::Smoke: // slow grey puffs that grow and fade
        p.rate = 8.0f;
        p.maxParticles = 48;
        p.shape = Shape::Circle;
        p.spawnRadius = 0.15f;
        p.lifetime = {2.5f, 4.0f};
        p.speed = {0.3f, 0.6f};
        p.direction = 90.0f;
        p.spread = 25.0f;
        p.gravity = {0.15f, 0.1f};
        p.drag = 0.3f;
        p.startAngle = {0.0f, 360.0f};
        p.spin = {-20.0f, 20.0f};
        p.useMiddle = true;
        p.middleAt = 0.25f;
        p.startColor = {0.55f, 0.55f, 0.58f, 0.0f};
        p.middleColor = {0.5f, 0.5f, 0.53f, 0.45f};
        p.endColor = {0.4f, 0.4f, 0.43f, 0.0f};
        p.startSize = 0.2f;
        p.middleSize = 0.45f;
        p.endSize = 0.8f;
        p.blend = render::SpriteBlend::Alpha;
        p.emissive = 0.0f; // lit by the scene, like the things around it
        p.prewarm = true;
        break;
    case ParticlePreset::Sparks: // quick bright streaks thrown up, falling back
        p.rate = 25.0f;
        p.maxParticles = 64;
        p.shape = Shape::Box;
        p.spawnArea = {0.1f, 0.1f};
        p.lifetime = {0.4f, 0.9f};
        p.speed = {2.5f, 5.0f};
        p.direction = 90.0f;
        p.spread = 70.0f;
        p.gravity = {0.0f, -9.0f};
        p.alignToDirection = true;
        p.startColor = {1.0f, 0.9f, 0.5f, 1.0f};
        p.endColor = {1.0f, 0.35f, 0.08f, 0.0f};
        p.startSize = 0.05f;
        p.endSize = 0.02f;
        p.blend = render::SpriteBlend::Additive;
        p.brightness = 2.0f;
        p.emissive = 1.0f;
        break;
    case ParticlePreset::Rain: // thin streaks over a wide area, falling slightly slanted
        p.rate = 120.0f;
        p.maxParticles = 256;
        p.space = ParticleEmitter2D::ParticleSpace::World;
        p.shape = Shape::Box;
        p.spawnArea = {16.0f, 0.2f};
        p.lifetime = {0.9f, 1.2f};
        p.speed = {9.0f, 11.0f};
        p.direction = 260.0f;
        p.spread = 2.0f;
        p.alignToDirection = true;
        p.startColor = {0.7f, 0.8f, 1.0f, 0.55f};
        p.endColor = {0.7f, 0.8f, 1.0f, 0.35f};
        p.startSize = 0.03f;
        p.endSize = 0.03f;
        p.blend = render::SpriteBlend::Alpha;
        p.emissive = 0.3f;
        p.prewarm = true;
        break;
    case ParticlePreset::Magic: // a ring of glowing motes that drift, twinkle in and out
        p.rate = 18.0f;
        p.maxParticles = 64;
        p.shape = Shape::Ring;
        p.spawnRadius = 0.5f;
        p.outward = false;
        p.lifetime = {1.0f, 2.0f};
        p.speed = {0.1f, 0.4f};
        p.direction = 90.0f;
        p.spread = 360.0f;
        p.spin = {-180.0f, 180.0f};
        p.useMiddle = true;
        p.middleAt = 0.5f;
        p.startColor = {0.55f, 0.6f, 1.0f, 0.0f};
        p.middleColor = {0.8f, 0.55f, 1.0f, 1.0f};
        p.endColor = {0.4f, 0.9f, 1.0f, 0.0f};
        p.startSize = 0.04f;
        p.middleSize = 0.1f;
        p.endSize = 0.02f;
        p.blend = render::SpriteBlend::Additive;
        p.brightness = 1.8f;
        p.emissive = 1.0f;
        p.prewarm = true;
        break;
    case ParticlePreset::Dust: // faint motes floating in the air
        p.rate = 4.0f;
        p.maxParticles = 32;
        p.space = ParticleEmitter2D::ParticleSpace::World;
        p.shape = Shape::Box;
        p.spawnArea = {6.0f, 3.0f};
        p.lifetime = {4.0f, 7.0f};
        p.speed = {0.05f, 0.2f};
        p.direction = 0.0f;
        p.spread = 360.0f;
        p.useMiddle = true;
        p.middleAt = 0.5f;
        p.startColor = {1.0f, 0.95f, 0.8f, 0.0f};
        p.middleColor = {1.0f, 0.95f, 0.8f, 0.5f};
        p.endColor = {1.0f, 0.95f, 0.8f, 0.0f};
        p.startSize = 0.03f;
        p.middleSize = 0.04f;
        p.endSize = 0.03f;
        p.blend = render::SpriteBlend::Additive;
        p.emissive = 0.6f;
        p.prewarm = true;
        break;
    case ParticlePreset::Explosion: // one burst outward from a ring, hot to smoky; a one-shot
        p.rate = 0.0f;
        p.burst = 60;
        p.maxParticles = 64;
        p.loop = false;
        p.duration = 0.0f;
        p.shape = Shape::Circle;
        p.spawnRadius = 0.2f;
        p.outward = true;
        p.lifetime = {0.4f, 0.9f};
        p.speed = {2.0f, 5.0f};
        p.spread = 20.0f;
        p.drag = 3.0f;
        p.gravity = {0.0f, 1.0f};
        p.startAngle = {0.0f, 360.0f};
        p.spin = {-120.0f, 120.0f};
        p.useMiddle = true;
        p.middleAt = 0.15f;
        p.startColor = {1.0f, 1.0f, 0.75f, 1.0f};
        p.middleColor = {1.0f, 0.55f, 0.15f, 1.0f};
        p.endColor = {0.25f, 0.2f, 0.2f, 0.0f};
        p.startSize = 0.15f;
        p.middleSize = 0.35f;
        p.endSize = 0.5f;
        p.blend = render::SpriteBlend::Additive;
        p.brightness = 1.6f;
        p.emissive = 1.0f;
        break;
    }
    p.state = {}; // starts afresh with its new look
    e = std::move(p);
}

int particlesNeeded(const ParticleEmitter2D& e) {
    const float longest = std::max({0.01f, e.lifetime.x, e.lifetime.y});
    float need = std::max(0.0f, e.rate) * longest;
    if (e.burst > 0) {
        // The first burst, and each repeat that can overlap the ones before it.
        const float bursts = e.burstInterval > 0.0f && e.loop ? std::ceil(longest / e.burstInterval) : 1.0f;
        need += static_cast<float>(e.burst) * std::max(1.0f, bursts);
    }
    if (!e.loop && e.rate > 0.0f) need = std::min(need, std::max(0.0f, e.rate) * std::max(0.0f, e.duration) + static_cast<float>(e.burst));
    return static_cast<int>(std::ceil(need - 1e-3f));
}

void applyParticlePreset(ParticleEmitter3D& e, ParticlePreset preset) {
    ParticleEmitter2D flat;
    applyParticlePreset(flat, preset);
    ParticleEmitter3D p;
    p.enabled = e.enabled;
    p.texture = e.texture;
    p.seed = e.seed;
    constexpr float kMore = 20.0f; // the GPU's particles: many more, as fine
    p.rate = flat.rate * kMore;
    p.burst = flat.burst * static_cast<i32>(kMore);
    p.burstInterval = flat.burstInterval;
    p.maxParticles = std::clamp(static_cast<i32>(static_cast<float>(flat.maxParticles) * kMore * 2.0f), 64, 1 << 20);
    p.loop = flat.loop;
    p.duration = flat.duration;
    switch (flat.shape) {
    case Shape::Box: p.shape = ParticleEmitter3D::Shape::Box; p.spawnSize = {flat.spawnArea.x, std::max(flat.spawnArea.y, 0.01f), flat.spawnArea.x}; break;
    case Shape::Circle:
    case Shape::Ring: p.shape = ParticleEmitter3D::Shape::Sphere; p.spawnSize = {flat.spawnRadius, flat.spawnRadius, flat.spawnRadius}; break;
    default: p.shape = ParticleEmitter3D::Shape::Point; break;
    }
    p.lifetime = flat.lifetime;
    p.speed = flat.speed;
    const float angle = flat.direction * 3.14159265f / 180.0f;
    p.direction = {std::cos(angle), std::sin(angle), 0.0f};
    p.spread = std::clamp(flat.spread * 0.5f, 0.0f, 180.0f); // the 2D arc's half on each side
    p.gravity = {flat.gravity.x, flat.gravity.y, 0.0f};
    p.drag = flat.drag;
    // 3D has a start and an end: a 2D one with a middle starts from its middle (fire fades in from it).
    p.startColor = flat.useMiddle ? flat.middleColor : flat.startColor;
    p.endColor = flat.endColor;
    p.startSize = (flat.useMiddle ? flat.middleSize : flat.startSize) * 0.6f; // drawn much denser
    p.endSize = flat.endSize * 0.6f;
    p.blend = flat.blend;
    p.lit = flat.emissive < 0.5f; // smoke and dust take the light; glows don't
    p.collide = preset == ParticlePreset::Sparks || preset == ParticlePreset::Rain;
    p.bounce = preset == ParticlePreset::Sparks ? 0.45f : 0.1f;
    e = p;
}

} // namespace ayana::scene
