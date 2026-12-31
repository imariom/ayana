#include "SnowTracks.h"

#include <algorithm>
#include <cmath>

namespace ayana::scene {

using math::mat4;
using math::vec2;
using math::vec3;

namespace {
constexpr float kPoint = 1.0f / static_cast<float>(SnowTracks::kPerUnit);
constexpr double kTimes = 256.0, kRound = 65535.0; // a filling has that many moments, and they start over after so many

usize placeOf(i64 x, i64 z) { return static_cast<usize>(z & (SnowTracks::kSide - 1)) * SnowTracks::kSide + static_cast<usize>(x & (SnowTracks::kSide - 1)); }
// The pixel worlds' chunks count from the bottom row.
usize chunkOf(i64 cx, i64 cz) { return (SnowTracks::kChunks - 1 - static_cast<usize>(cz & (SnowTracks::kChunks - 1))) * SnowTracks::kChunks + static_cast<usize>(cx & (SnowTracks::kChunks - 1)); }
float wrapped(float metres) { return metres - std::floor(metres / 64.0f + 0.5f) * 64.0f; } // heights are kept around every 64 units
} // namespace

u32 SnowTracks::now() const { return 1u + static_cast<u32>(std::fmod(m_filled * kTimes, kRound)); }

void SnowTracks::clean() {
    if (m_points.empty()) return;
    std::ranges::fill(m_points, 0u);
    for (u32& c : m_changed) ++c;
}

// Keeps the map around `middle`: what comes into it at one side takes the place of what leaves it at the other.
void SnowTracks::look(vec3 middle) {
    const auto first = [](float at) { return static_cast<i64>(std::floor(at * static_cast<float>(kPerUnit) / static_cast<float>(kChunk) + 0.5f)) - kChunks / 2; };
    const i64 x = first(middle.x), z = first(middle.z);
    if (x == m_chunkX && z == m_chunkZ) return;
    for (i64 cz = z; cz < z + kChunks; ++cz)
        for (i64 cx = x; cx < x + kChunks; ++cx) {
            if (cx >= m_chunkX && cx < m_chunkX + kChunks && cz >= m_chunkZ && cz < m_chunkZ + kChunks) continue;
            bool any = false;
            for (u32 row = 0; row < kChunk; ++row) {
                u32* points = &m_points[placeOf(cx * kChunk, cz * kChunk + row)];
                any |= std::any_of(points, points + kChunk, [](u32 p) { return p != 0; });
                std::fill(points, points + kChunk, 0u);
            }
            if (any) ++m_changed[chunkOf(cx, cz)];
        }
    m_chunkX = x;
    m_chunkZ = z;
}

void SnowTracks::press(i64 x, i64 z, float height) {
    const i64 cx = x >> 6, cz = z >> 6;
    static_assert(kChunk == 64);
    if (cx < m_chunkX || cx >= m_chunkX + kChunks || cz < m_chunkZ || cz >= m_chunkZ + kChunks) return;
    u32& point = m_points[placeOf(x, z)];
    const u32 t = now();
    if (point != 0) { // what was pressed lower stays, unless the snow has filled it further than that
        const float age = static_cast<float>((t + 65535u - (point >> 16)) % 65535u) / static_cast<float>(kTimes);
        const float higher = wrapped(static_cast<float>(point & 0xffffu) / 1024.0f - height);
        if (age < 1.0f && higher + age * m_depth <= 0.0f && higher > -4.0f) return;
    }
    point = (t << 16) | (static_cast<u32>(static_cast<i64>(std::lround(height * 1024.0f))) & 0xffffu);
    ++m_changed[chunkOf(cx, cz)];
}

void SnowTracks::footprint(vec3 at, vec2 way, float size) {
    const float length = 0.155f * size, wide = 0.068f * size, reach = length * 1.3f;
    const i64 x0 = std::llround((at.x - reach) / kPoint), x1 = std::llround((at.x + reach) / kPoint), z0 = std::llround((at.z - reach) / kPoint), z1 = std::llround((at.z + reach) / kPoint);
    for (i64 z = z0; z <= z1; ++z)
        for (i64 x = x0; x <= x1; ++x) {
            const vec2 from{(static_cast<float>(x) + 0.5f) * kPoint - at.x, (static_cast<float>(z) + 0.5f) * kPoint - at.z};
            const float along = dot(from, way), across = dot(from, vec2{-way.y, way.x});
            // A sole: two rounds, the front one wider, with a waist between them.
            const float waist = 1.0f - 0.28f * std::exp(-std::pow((along / length + 0.25f) / 0.22f, 2.0f)), heel = along < 0.0f ? 0.86f : 1.0f;
            const float out = std::sqrt(std::pow(along / length, 2.0f) + std::pow(across / (wide * waist * heel), 2.0f));
            if (out < 1.35f) press(x, z, at.y + m_depth * std::clamp((out - 0.85f) / 0.5f, 0.0f, 1.0f)); // its edge slopes
        }
}

void SnowTracks::update(const Scene& scene, float depth, float fills) {
    if (m_points.empty()) {
        m_points.assign(usize{kSide} * kSide, 0u);
        m_changed.assign(usize{kChunks} * kChunks, 0u);
    }
    m_depth = depth;
    m_filled += std::max(fills, 0.0f);
    if (m_filled - m_cleaned > 100.0) { // long before the times come round again, what's filled is forgotten
        m_cleaned = m_filled;
        const u32 t = now();
        for (u32& p : m_points)
            if (p != 0 && (t + 65535u - (p >> 16)) % 65535u >= static_cast<u32>(kTimes)) p = 0;
    }
    if (const EntityId camera = scene.mainCamera(); camera != kNoEntity) {
        const mat4 m = scene.worldMatrix(camera);
        const vec3 ahead = m.cols[2].xyz() * -1.0f; // most of what's seen is in front of it
        const float level = std::sqrt(ahead.x * ahead.x + ahead.z * ahead.z);
        look(m.cols[3].xyz() + (level > 1e-4f ? vec3{ahead.x, 0, ahead.z} * (12.0f / level * std::min(level * 2.0f, 1.0f)) : vec3{}));
    }
    ++m_frame;
    const_cast<Scene&>(scene).world().view<Collider3D>().each([&](EntityId id, const Collider3D& c) { // only read
        const auto* walker = scene.get<CharacterController3D>(id);
        if (!c.enabled || c.sensor || (!walker && !scene.has<RigidBody3D>(id)) || !scene.isActiveInHierarchy(id)) return;
        const bool ball = c.shape == ColliderShape3D::Sphere, capsule = c.shape == ColliderShape3D::Capsule;
        if (!ball && !capsule && c.shape != ColliderShape3D::Box && !walker) return;
        const mat4 m = scene.worldMatrix(id);
        const vec3 at = transformPoint(m, c.offset);
        const auto [it, fresh] = m_movers.try_emplace(id.bits(), Mover{.at = at});
        Mover& mover = it->second;
        mover.seen = m_frame;
        const vec3 before = mover.at, way = at - before;
        const float far = length(way);
        if (fresh || far < 1e-4f) return;
        mover.at = at;
        if (far > 3.0f) return; // it was put there
        const vec3 scale{length(m.cols[0].xyz()), length(m.cols[1].xyz()), length(m.cols[2].xyz())};
        const float radius = c.radius * (ball ? std::max({scale.x, scale.y, scale.z}) : std::max(scale.x, scale.z));
        const float half = ball ? radius : capsule ? std::max(0.5f * c.height * scale.y, radius) : 0.5f * c.size.y * scale.y;
        if (walker) {
            const float level = std::sqrt(way.x * way.x + way.z * way.z), size = std::clamp(half * 2.0f / 1.8f, 0.1f, 6.0f);
            if (!walker->onGround || level < 1e-4f) return;
            mover.walked += level;
            if (mover.walked < 0.62f * size) return;
            mover.walked = 0.0f;
            mover.left = !mover.left;
            const vec2 to{way.x / level, way.z / level}, side = vec2{-to.y, to.x} * (mover.left ? 0.1f * size : -0.1f * size);
            footprint({at.x + side.x, at.y - half, at.z + side.y}, to, size);
            return;
        }
        // A body: its underside at each point, along the way it went.
        const vec3 halves{0.5f * c.size.x * scale.x, half, 0.5f * c.size.z * scale.z};
        const vec3 axes[] = {m.cols[0].xyz() / std::max(scale.x, 1e-6f), m.cols[1].xyz() / std::max(scale.y, 1e-6f), m.cols[2].xyz() / std::max(scale.z, 1e-6f)};
        const float reach = ball || capsule ? radius : length(halves);
        const int steps = std::clamp(static_cast<int>(std::ceil(far / std::max(reach * 0.3f, kPoint))), 1, 48);
        for (int step = 1; step <= steps; ++step) {
            const vec3 p = before + way * (static_cast<float>(step) / static_cast<float>(steps));
            const i64 x0 = static_cast<i64>(std::floor((p.x - reach) / kPoint)), x1 = static_cast<i64>(std::ceil((p.x + reach) / kPoint));
            const i64 z0 = static_cast<i64>(std::floor((p.z - reach) / kPoint)), z1 = static_cast<i64>(std::ceil((p.z + reach) / kPoint));
            for (i64 z = z0; z <= z1; ++z)
                for (i64 x = x0; x <= x1; ++x) {
                    const vec3 from{(static_cast<float>(x) + 0.5f) * kPoint - p.x, 0, (static_cast<float>(z) + 0.5f) * kPoint - p.z};
                    if (ball || capsule) {
                        const float r2 = from.x * from.x + from.z * from.z;
                        if (r2 < radius * radius) press(x, z, p.y - (half - radius) - std::sqrt(radius * radius - r2));
                        continue;
                    }
                    // Where an upright line through the point enters the box from below.
                    float low = -1e9f, high = 1e9f;
                    const float all[] = {halves.x, halves.y, halves.z};
                    for (int a = 0; a < 3; ++a) {
                        const float start = dot(axes[a], from), rise = axes[a].y;
                        if (std::abs(rise) < 1e-5f) {
                            if (std::abs(start) > all[a]) high = -1e9f;
                            continue;
                        }
                        const float one = (-all[a] - start) / rise, two = (all[a] - start) / rise;
                        low = std::max(low, std::min(one, two));
                        high = std::min(high, std::max(one, two));
                    }
                    if (low <= high) press(x, z, p.y + low);
                }
        }
    });
    std::erase_if(m_movers, [&](const auto& m) { return m.second.seen != m_frame; });
}

void SnowTracks::draw(render::WeatherDraw& out) const {
    if (m_points.empty() || m_depth <= 0.0f) return;
    out.tracks.id = 1;
    out.tracks.width = out.tracks.height = kSide;
    out.tracks.pixels = m_points.data();
    out.tracks.chunkCounts = m_changed.data();
    const float chunk = static_cast<float>(kChunk) * kPoint;
    out.tracksMiddle = {(static_cast<float>(m_chunkX) + kChunks / 2) * chunk, (static_cast<float>(m_chunkZ) + kChunks / 2) * chunk};
    out.trackDepth = m_depth;
    out.trackTime = static_cast<float>(now());
}

float SnowTracks::pressedAt(vec3 at) const {
    if (m_points.empty()) return 0.0f;
    const i64 x = static_cast<i64>(std::floor(at.x / kPoint)), z = static_cast<i64>(std::floor(at.z / kPoint));
    const u32 point = m_points[placeOf(x, z)];
    if (point == 0) return 0.0f;
    const float above = wrapped(static_cast<float>(point & 0xffffu) / 1024.0f - at.y), age = static_cast<float>((now() + 65535u - (point >> 16)) % 65535u) / static_cast<float>(kTimes);
    return above < -0.5f ? 0.0f : std::clamp(1.0f - above / m_depth, 0.0f, 1.0f) * std::clamp(1.0f - age, 0.0f, 1.0f);
}

} // namespace ayana::scene
