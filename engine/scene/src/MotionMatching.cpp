#include "ayana/scene/MotionMatching.h"

#include <algorithm>
#include <cfloat>
#include <cmath>

namespace ayana::scene {

using namespace math;

namespace {
constexpr float kDt = 1.0f / MotionDatabase::kRate;

vec3 ahead(float heading) { return {std::sin(heading), 0.0f, std::cos(heading)}; }
float shortWay(float angle) { return std::remainder(angle, kTwoPi); }

// A point in the world, in the space of a frame on the ground.
vec3 toFrame(const MotionDatabase::Frame& f, vec3 p) {
    const float c = std::cos(-f.heading), s = std::sin(-f.heading);
    const float x = p.x - f.x, z = p.z - f.z;
    return {x * c + z * s, p.y, -x * s + z * c};
}
vec3 toWorld(const MotionDatabase::Frame& f, vec3 p) {
    const float c = std::cos(f.heading), s = std::sin(f.heading);
    return {f.x + p.x * c + p.z * s, p.y, f.z - p.x * s + p.z * c};
}

// How much each feature counts: the path most, then the feet.
constexpr std::array<float, MotionDatabase::kFeatures> kWeights = {
    0.75f, 0.75f, 0.75f, 0.75f, 0.75f, 0.75f, // feet's places
    1.0f,  1.0f,  1.0f,  1.0f,  1.0f,  1.0f,  // feet's speeds
    1.0f,  1.0f,  1.0f,                       // the hips' speed
    1.0f,  1.0f,  1.0f,  1.0f,  1.0f,  1.0f,  // the path's places
    1.5f,  1.5f,  1.5f,  1.5f,  1.5f,  1.5f}; // and its headings
} // namespace

MotionDatabase MotionDatabase::build(const Rig& rig, const MotionSettings& settings) {
    MotionDatabase db;
    db.m_rig = rig;
    db.m_settings = settings;
    const auto find = [&](const std::string& name) {
        for (usize i = 0; i < rig.clips.size(); ++i)
            if (rig.clips[i].name == name) return static_cast<i32>(i);
        return -1;
    };
    db.m_idle = find(settings.idle);
    db.m_walk = find(settings.walk);
    db.m_run = find(settings.run);
    for (const auto& [index, name] : {std::pair{db.m_idle, &settings.idle}, {db.m_walk, &settings.walk}, {db.m_run, &settings.run}})
        if (index < 0) {
            db.m_error = "the model has no clip called \"" + *name + "\"";
            return db;
        }
    for (const std::string* joint : {&settings.hips, &settings.leftFoot, &settings.rightFoot})
        if (rig.node(*joint) < 0) {
            db.m_error = "the model has no joint called \"" + *joint + "\"";
            return db;
        }
    if (!(settings.runSpeed > settings.walkSpeed && settings.walkSpeed > 0.0f)) {
        db.m_error = "Run Speed must be more than Walk Speed, which must be more than 0";
        return db;
    }

    // The library: a seeded program of what to do next, every second or few, followed with limited acceleration and turning.
    u32 seed = settings.seed * 2654435761u + 1u;
    const auto random = [&] {
        seed = seed * 1664525u + 1013904223u;
        return static_cast<float>(seed >> 8) / 16777216.0f;
    };
    const auto count = static_cast<u32>(std::max(settings.seconds, 4.0f) * kRate);
    db.m_frames.reserve(count);
    const float walkCycle = rig.clips[static_cast<usize>(db.m_walk)].seconds, runCycle = rig.clips[static_cast<usize>(db.m_run)].seconds;
    Frame f;
    float wantSpeed = 0.0f, wantTurn = 0.0f, left = 0.0f, turn = 0.0f;
    for (u32 i = 0; i < count; ++i) {
        if ((left -= kDt) <= 0.0f) { // something new to do
            left = 0.8f + random() * 2.7f;
            const float r = random();
            wantSpeed = r < 0.2f ? 0.0f : r < 0.55f ? settings.walkSpeed * (0.6f + random() * 0.5f) : settings.walkSpeed + random() * (settings.runSpeed - settings.walkSpeed) * 1.05f;
            const float most = wantSpeed < 0.3f ? 0.0f : wantSpeed <= settings.walkSpeed ? 2.6f : 1.6f; // radians a second
            wantTurn = random() < 0.4f ? 0.0f : (random() * 2.0f - 1.0f) * most;
        }
        const float accel = wantSpeed > f.speed ? 3.0f : 4.5f;
        f.speed += std::clamp(wantSpeed - f.speed, -accel * kDt, accel * kDt);
        const float most = f.speed < 0.3f ? 0.0f : f.speed <= settings.walkSpeed ? 2.6f : 1.6f;
        turn += std::clamp(std::clamp(wantTurn, -most, most) - turn, -6.0f * kDt, 6.0f * kDt);
        db.m_frames.push_back(f);
        // On to the next frame: the step cycle at the pace of the blend of walking and running, matched to the speed.
        const float running = std::clamp((f.speed - settings.walkSpeed) / (settings.runSpeed - settings.walkSpeed), 0.0f, 1.0f);
        const float cycle = walkCycle + (runCycle - walkCycle) * running;
        const float pace = f.speed <= settings.walkSpeed ? 1.0f : f.speed / (settings.walkSpeed + (settings.runSpeed - settings.walkSpeed) * running);
        f.phase = std::fmod(f.phase + kDt / cycle * pace, 1.0f);
        f.idle += kDt;
        f.heading = shortWay(f.heading + turn * kDt);
        const vec3 step = ahead(f.heading) * (f.speed * kDt);
        f.x += step.x;
        f.z += step.z;
    }
    db.computeFeatures(rig);
    return db;
}

MotionDatabase::Frame MotionDatabase::at(float at) const {
    at = std::clamp(at, 0.0f, static_cast<float>(frames() - 1));
    const auto i = static_cast<u32>(at);
    const u32 j = std::min(i + 1, frames() - 1);
    const float t = at - static_cast<float>(i);
    const Frame &a = m_frames[i], &b = m_frames[j];
    Frame f;
    f.speed = a.speed + (b.speed - a.speed) * t;
    float dp = b.phase - a.phase;
    if (dp < -0.5f) dp += 1.0f; // round the cycle's end
    f.phase = std::fmod(a.phase + dp * t, 1.0f);
    f.idle = a.idle + (b.idle - a.idle) * t;
    f.x = a.x + (b.x - a.x) * t;
    f.z = a.z + (b.z - a.z) * t;
    f.heading = a.heading + shortWay(b.heading - a.heading) * t;
    return f;
}

Pose MotionDatabase::pose(float at) const {
    const Frame f = this->at(at);
    const auto& idle = m_rig.clips[static_cast<usize>(m_idle)];
    const auto& walk = m_rig.clips[static_cast<usize>(m_walk)];
    const auto& run = m_rig.clips[static_cast<usize>(m_run)];
    Pose out = restPose(m_rig);
    sampleClip(idle, clipTime(idle, f.idle, true), out);
    const float walking = std::clamp(f.speed / m_settings.walkSpeed, 0.0f, 1.0f);
    const float running = std::clamp((f.speed - m_settings.walkSpeed) / (m_settings.runSpeed - m_settings.walkSpeed), 0.0f, 1.0f);
    if (walking > 0.0f) {
        Pose w = restPose(m_rig);
        sampleClip(walk, f.phase * walk.seconds, w);
        blendPose(out, w, walking);
    }
    if (running > 0.0f) {
        Pose r = restPose(m_rig);
        sampleClip(run, f.phase * run.seconds, r);
        blendPose(out, r, running);
    }
    return out;
}

void MotionDatabase::computeFeatures(const Rig& rig) {
    const i32 hips = rig.node(m_settings.hips), leftFoot = rig.node(m_settings.leftFoot), rightFoot = rig.node(m_settings.rightFoot);
    const u32 n = frames();
    // Where the feet and the hips are in the world, each frame.
    std::vector<std::array<vec3, 3>> at(n);
    for (u32 i = 0; i < n; ++i) {
        const std::vector<mat4> places = nodePlaces(rig, pose(static_cast<float>(i)));
        u32 k = 0;
        for (const i32 node : {leftFoot, rightFoot, hips}) at[i][k++] = toWorld(m_frames[i], places[static_cast<usize>(node)].cols[3].xyz());
    }
    m_features.assign(usize{n} * kFeatures, 0.0f);
    for (u32 i = 0; i < n; ++i) {
        const Frame& f = m_frames[i];
        const u32 next = std::min(i + 1, n - 1);
        float* out = &m_features[usize{i} * kFeatures];
        for (u32 k = 0; k < 2; ++k) {
            const vec3 p = toFrame(f, at[i][k]), v = (toFrame(f, at[next][k]) - p) * kRate;
            out[k * 3 + 0] = p.x;
            out[k * 3 + 1] = p.y;
            out[k * 3 + 2] = p.z;
            out[6 + k * 3 + 0] = v.x;
            out[6 + k * 3 + 1] = v.y;
            out[6 + k * 3 + 2] = v.z;
        }
        const vec3 hip = (toFrame(f, at[next][2]) - toFrame(f, at[i][2])) * kRate;
        out[12] = hip.x;
        out[13] = hip.y;
        out[14] = hip.z;
        for (u32 s = 0; s < 3; ++s) {
            const Frame& later = m_frames[std::min(i + kAhead * (s + 1) / 3, n - 1)];
            const vec3 p = toFrame(f, {later.x, 0.0f, later.z});
            const float turned = shortWay(later.heading - f.heading);
            out[15 + s * 2] = p.x;
            out[15 + s * 2 + 1] = p.z;
            out[21 + s * 2] = std::sin(turned);
            out[21 + s * 2 + 1] = std::cos(turned);
        }
    }
    // Each feature on the same footing: less its mean, over its spread, times what it counts for.
    for (u32 d = 0; d < kFeatures; ++d) {
        double sum = 0.0, square = 0.0;
        for (u32 i = 0; i < n; ++i) {
            const double v = m_features[usize{i} * kFeatures + d];
            sum += v;
            square += v * v;
        }
        const double mean = sum / n, spread = std::sqrt(std::max(square / n - mean * mean, 1e-8));
        m_mean[d] = static_cast<float>(mean);
        m_scale[d] = static_cast<float>(kWeights[d] / spread);
        for (u32 i = 0; i < n; ++i) {
            float& v = m_features[usize{i} * kFeatures + d];
            v = (v - m_mean[d]) * m_scale[d];
        }
    }
    // Bounds of each group of frames, so a search skips those that can't beat what it has.
    const u32 groups = (n + kGroup - 1) / kGroup;
    m_low.assign(usize{groups} * kFeatures, FLT_MAX);
    m_high.assign(usize{groups} * kFeatures, -FLT_MAX);
    for (u32 i = 0; i < n; ++i) {
        if (!searchable(i)) continue;
        const u32 g = i / kGroup;
        for (u32 d = 0; d < kFeatures; ++d) {
            const float v = m_features[usize{i} * kFeatures + d];
            m_low[usize{g} * kFeatures + d] = std::min(m_low[usize{g} * kFeatures + d], v);
            m_high[usize{g} * kFeatures + d] = std::max(m_high[usize{g} * kFeatures + d], v);
        }
    }
    const u32 large = (groups + kLarge - 1) / kLarge;
    m_bigLow.assign(usize{large} * kFeatures, FLT_MAX);
    m_bigHigh.assign(usize{large} * kFeatures, -FLT_MAX);
    for (u32 g = 0; g < groups; ++g)
        for (u32 d = 0; d < kFeatures; ++d) {
            const usize big = usize{g / kLarge} * kFeatures + d;
            m_bigLow[big] = std::min(m_bigLow[big], m_low[usize{g} * kFeatures + d]);
            m_bigHigh[big] = std::max(m_bigHigh[big], m_high[usize{g} * kFeatures + d]);
        }
}

std::array<float, MotionDatabase::kFeatures> MotionDatabase::query(u32 frame, const std::array<float, 12>& path) const {
    std::array<float, kFeatures> q{};
    const float* own = features(std::min(frame, frames() - 1));
    for (u32 d = 0; d < 15; ++d) q[d] = own[d];
    for (u32 d = 0; d < 12; ++d) q[15 + d] = (path[d] - m_mean[15 + d]) * m_scale[15 + d];
    return q;
}

float MotionDatabase::cost(u32 frame, const std::array<float, kFeatures>& q) const {
    const float* f = features(frame);
    float c = 0.0f;
    for (u32 d = 0; d < kFeatures; ++d) {
        const float e = f[d] - q[d];
        c += e * e;
    }
    return c;
}

u32 MotionDatabase::search(const std::array<float, kFeatures>& q, float& best, u32* tested, u32 hint) const {
    best = FLT_MAX;
    u32 found = 0, compared = 0;
    if (hint < frames() && searchable(hint)) { // what's showing: anything else must beat it
        best = cost(hint, q);
        found = hint;
        ++compared;
    }
    // How near the query a box of features can come.
    const auto bound = [&](const float* low, const float* high) {
        if (low[0] > high[0]) return FLT_MAX; // a group with nothing to search (its bounds never set)
        float b = 0.0f;
        for (u32 d = 0; d < kFeatures && b < best; ++d) {
            const float e = q[d] - std::clamp(q[d], low[d], high[d]);
            b += e * e;
        }
        return b;
    };
    const u32 groups = (frames() + kGroup - 1) / kGroup, large = (groups + kLarge - 1) / kLarge;
    for (u32 l = 0; l < large; ++l) {
        if (bound(&m_bigLow[usize{l} * kFeatures], &m_bigHigh[usize{l} * kFeatures]) >= best) continue;
        for (u32 g = l * kLarge; g < std::min((l + 1) * kLarge, groups); ++g) {
            if (bound(&m_low[usize{g} * kFeatures], &m_high[usize{g} * kFeatures]) >= best) continue;
            const u32 end = std::min((g + 1) * kGroup, frames());
            for (u32 i = g * kGroup; i < end; ++i) {
                if (!searchable(i)) continue;
                const float* f = features(i);
                float c = 0.0f;
                for (u32 d = 0; d < kFeatures && c < best; ++d) {
                    const float e = f[d] - q[d];
                    c += e * e;
                }
                ++compared;
                if (c < best) {
                    best = c;
                    found = i;
                }
            }
        }
    }
    if (tested) *tested = compared;
    return found;
}

u32 MotionDatabase::searchSlowly(const std::array<float, kFeatures>& q, float& best) const {
    best = FLT_MAX;
    u32 found = 0;
    for (u32 i = 0; i < frames(); ++i)
        if (searchable(i))
            if (const float c = cost(i, q); c < best) {
                best = c;
                found = i;
            }
    return found;
}

} // namespace ayana::scene
