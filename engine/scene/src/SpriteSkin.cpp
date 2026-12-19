#include "ayana/scene/SpriteSkin.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cfloat>
#include <cmath>

namespace ayana::scene {

using namespace math;

namespace {

// How many pixels of a box are set: a summed-area table over a mask.
struct Counts {
    i32 w = 0, h = 0;
    std::vector<i32> sum; // (w + 1) x (h + 1)
    Counts(std::span<const u8> mask, i32 width, i32 height) : w(width), h(height), sum(static_cast<usize>((width + 1) * (height + 1)), 0) {
        for (i32 y = 0; y < h; ++y)
            for (i32 x = 0; x < w; ++x)
                at(x + 1, y + 1) = mask[static_cast<usize>(y * w + x)] + at(x, y + 1) + at(x + 1, y) - at(x, y);
    }
    i32& at(i32 x, i32 y) { return sum[static_cast<usize>(y * (w + 1) + x)]; }
    i32 get(i32 x, i32 y) const { return sum[static_cast<usize>(y * (w + 1) + x)]; }
    // Pixels set in [x0, x1) x [y0, y1), clipped to the picture.
    i32 box(i32 x0, i32 y0, i32 x1, i32 y1) const {
        x0 = std::clamp(x0, 0, w), x1 = std::clamp(x1, 0, w), y0 = std::clamp(y0, 0, h), y1 = std::clamp(y1, 0, h);
        if (x1 <= x0 || y1 <= y0) return 0;
        return get(x1, y1) - get(x0, y1) - get(x1, y0) + get(x0, y0);
    }
};

// The loops around the set pixels, through their corners (0 to width, 0 to height), each pixel inside on the same side.
std::vector<std::vector<vec2>> outlines(std::span<const u8> mask, i32 w, i32 h) {
    const auto set = [&](i32 x, i32 y) { return x >= 0 && y >= 0 && x < w && y < h && mask[static_cast<usize>(y * w + x)] != 0; };
    const auto corner = [&](i32 x, i32 y) { return y * (w + 1) + x; };
    struct Edge {
        i32 from, to;
        bool used = false;
    };
    std::vector<Edge> edges;
    std::vector<std::vector<i32>> leaving(static_cast<usize>((w + 1) * (h + 1)));
    const auto add = [&](i32 ax, i32 ay, i32 bx, i32 by) {
        leaving[static_cast<usize>(corner(ax, ay))].push_back(static_cast<i32>(edges.size()));
        edges.push_back({corner(ax, ay), corner(bx, by)});
    };
    for (i32 y = 0; y < h; ++y)
        for (i32 x = 0; x < w; ++x) {
            if (!set(x, y)) continue;
            if (!set(x, y - 1)) add(x, y, x + 1, y);
            if (!set(x + 1, y)) add(x + 1, y, x + 1, y + 1);
            if (!set(x, y + 1)) add(x + 1, y + 1, x, y + 1);
            if (!set(x - 1, y)) add(x, y + 1, x, y);
        }
    std::vector<std::vector<vec2>> loops;
    for (usize first = 0; first < edges.size(); ++first) {
        if (edges[first].used) continue;
        std::vector<vec2> loop;
        i32 e = static_cast<i32>(first);
        while (e >= 0 && !edges[static_cast<usize>(e)].used) {
            Edge& edge = edges[static_cast<usize>(e)];
            edge.used = true;
            loop.push_back({static_cast<float>(edge.from % (w + 1)), static_cast<float>(edge.from / (w + 1))});
            e = -1;
            for (const i32 next : leaving[static_cast<usize>(edge.to)])
                if (!edges[static_cast<usize>(next)].used) {
                    e = next;
                    break;
                }
        }
        if (loop.size() >= 4) loops.push_back(std::move(loop));
    }
    return loops;
}

// Points along a closed loop, `step` apart, at least three.
void resample(const std::vector<vec2>& loop, float step, std::vector<vec2>& out) {
    float total = 0.0f;
    for (usize i = 0; i < loop.size(); ++i) total += length(loop[(i + 1) % loop.size()] - loop[i]);
    const i32 n = std::max(3, static_cast<i32>(std::lround(total / step)));
    const float every = total / static_cast<float>(n);
    float walked = 0.0f, next = 0.0f;
    for (usize i = 0; i < loop.size(); ++i) {
        const vec2 a = loop[i], b = loop[(i + 1) % loop.size()];
        const float len = length(b - a);
        while (next <= walked + len && next < total - every * 0.5f) {
            out.push_back(a + (b - a) * (len > 0.0f ? (next - walked) / len : 0.0f));
            next += every;
        }
        walked += len;
    }
}

// Delaunay triangles of the points (Bowyer-Watson): counter-clockwise in a y-down frame read as y-up.
std::vector<i32> delaunay(const std::vector<vec2>& pts) {
    struct P {
        double x, y;
    };
    struct Tri {
        i32 a, b, c;
        double cx, cy, r2;
    };
    // A thousandth of a pixel's nudge, the same each time, so that no four points are on one circle and no three in a line
    // (the grid and the outline's straight runs are full of both).
    std::vector<P> p;
    p.reserve(pts.size() + 3);
    double lx = DBL_MAX, ly = DBL_MAX, hx = -DBL_MAX, hy = -DBL_MAX;
    for (usize i = 0; i < pts.size(); ++i) {
        const u64 k = (i + 1) * 0x9E3779B97F4A7C15ull;
        const double jx = static_cast<double>((k >> 20) % 1000) * 1e-6, jy = static_cast<double>((k >> 40) % 1000) * 1e-6;
        p.push_back({pts[i].x + jx, pts[i].y + jy});
        lx = std::min(lx, p.back().x), ly = std::min(ly, p.back().y), hx = std::max(hx, p.back().x), hy = std::max(hy, p.back().y);
    }
    const double span = std::max(hx - lx, hy - ly) + 1.0, mx = (lx + hx) * 0.5, my = (ly + hy) * 0.5;
    const i32 n = static_cast<i32>(pts.size());
    p.push_back({mx - 20.0 * span, my - span});
    p.push_back({mx, my + 20.0 * span});
    p.push_back({mx + 20.0 * span, my - span});
    const auto make = [&](i32 a, i32 b, i32 c) {
        const P A = p[static_cast<usize>(a)], B = p[static_cast<usize>(b)], C = p[static_cast<usize>(c)];
        const double d = 2.0 * (A.x * (B.y - C.y) + B.x * (C.y - A.y) + C.x * (A.y - B.y));
        Tri t{a, b, c, 0.0, 0.0, DBL_MAX};
        if (std::abs(d) < 1e-18) return t;
        const double a2 = A.x * A.x + A.y * A.y, b2 = B.x * B.x + B.y * B.y, c2 = C.x * C.x + C.y * C.y;
        t.cx = (a2 * (B.y - C.y) + b2 * (C.y - A.y) + c2 * (A.y - B.y)) / d;
        t.cy = (a2 * (C.x - B.x) + b2 * (A.x - C.x) + c2 * (B.x - A.x)) / d;
        t.r2 = (A.x - t.cx) * (A.x - t.cx) + (A.y - t.cy) * (A.y - t.cy);
        return t;
    };
    std::vector<Tri> tris{make(n, n + 1, n + 2)};
    std::vector<std::array<i32, 2>> hole;
    std::vector<Tri> kept;
    for (i32 i = 0; i < n; ++i) {
        const P q = p[static_cast<usize>(i)];
        hole.clear();
        kept.clear();
        for (const Tri& t : tris) {
            const double dx = q.x - t.cx, dy = q.y - t.cy;
            if (dx * dx + dy * dy < t.r2) {
                for (const std::array<i32, 2> e : {std::array<i32, 2>{t.a, t.b}, {t.b, t.c}, {t.c, t.a}}) {
                    // An edge shared by two of the removed triangles is inside the hole: it goes.
                    const auto twin = std::ranges::find_if(hole, [&](const std::array<i32, 2>& h) { return h[0] == e[1] && h[1] == e[0]; });
                    if (twin != hole.end()) hole.erase(twin);
                    else hole.push_back(e);
                }
            } else {
                kept.push_back(t);
            }
        }
        tris.swap(kept);
        for (const auto& e : hole) tris.push_back(make(e[0], e[1], i));
    }
    std::vector<i32> out;
    for (const Tri& t : tris)
        if (t.a < n && t.b < n && t.c < n) out.insert(out.end(), {t.a, t.b, t.c});
    return out;
}

float segmentDistance(vec2 p, vec2 a, vec2 b) {
    const vec2 ab = b - a;
    const float l2 = dot(ab, ab);
    const float t = l2 > 0.0f ? std::clamp(dot(p - a, ab) / l2, 0.0f, 1.0f) : 0.0f;
    return length(p - (a + ab * t));
}

// Where a bone lies at rest, as a transform of the sprite's plane.
mat4 restOf(const SpriteBone& b) {
    return trs({b.start.x, b.start.y, 0.0f}, quat::fromAxisAngle({0, 0, 1}, b.angle * kPi / 180.0f), {1, 1, 1});
}

i32 parentOf(const SpriteSkin& skin, usize i) {
    const i32 p = skin.bones[i].parent;
    return p >= 0 && static_cast<usize>(p) < i ? p : -1;
}

// Writes a point's four bones and weights from (bone, weight) pairs: the largest four, adding up to 1.
void setInfluences(SpriteSkin& skin, usize point, std::vector<std::pair<i32, float>> pairs) {
    std::ranges::sort(pairs, [](const auto& x, const auto& y) { return x.second != y.second ? x.second > y.second : x.first < y.first; });
    if (pairs.size() > 4) pairs.resize(4);
    float total = 0.0f;
    for (const auto& pr : pairs) total += std::max(0.0f, pr.second);
    for (usize k = 0; k < 4; ++k) {
        const bool there = k < pairs.size() && total > 0.0f;
        skin.influences[point * 4 + k] = there ? static_cast<u8>(pairs[k].first) : 0;
        skin.weights[point * 4 + k] = there ? std::max(0.0f, pairs[k].second) / total : (k == 0 ? 1.0f : 0.0f);
    }
}

i32 nearestBone(const SpriteSkin& skin, vec2 p, i32 besides = -1) {
    i32 best = -1;
    float bestDistance = FLT_MAX;
    for (usize b = 0; b < skin.bones.size(); ++b) {
        if (static_cast<i32>(b) == besides) continue;
        const float d = segmentDistance(p, skin.bones[b].start, boneEnd(skin.bones[b]));
        if (d < bestDistance) bestDistance = d, best = static_cast<i32>(b);
    }
    return best;
}

} // namespace

SpriteMeshShape spriteMeshFromAlpha(std::span<const u8> alpha, i32 w, i32 h, vec2 units, float detail, float cutoff) {
    SpriteMeshShape out;
    if (w <= 0 || h <= 0 || alpha.size() < static_cast<usize>(w * h)) return out;
    // Not so fine that it takes long: a few thousand points at most.
    detail = std::max({std::clamp(detail, 2.0f, 64.0f), std::sqrt(static_cast<float>(w) * static_cast<float>(h) / 3000.0f)});
    const float threshold = std::clamp(cutoff, 0.0f, 1.0f) * 255.0f;
    std::vector<u8> mask(static_cast<usize>(w * h));
    for (usize i = 0; i < mask.size(); ++i) mask[i] = static_cast<float>(alpha[i]) > threshold ? 1 : 0;
    // Grown a little, so that the outline's straight runs between its points still go around every pixel.
    const i32 grow = 1 + static_cast<i32>(detail * 0.25f);
    {
        const Counts c(mask, w, h);
        for (i32 y = 0; y < h; ++y)
            for (i32 x = 0; x < w; ++x) mask[static_cast<usize>(y * w + x)] = c.box(x - grow, y - grow, x + grow + 1, y + grow + 1) > 0 ? 1 : 0;
    }
    const Counts inside(mask, w, h);
    if (inside.box(0, 0, w, h) == 0) return out;
    std::vector<vec2> pts;
    for (const std::vector<vec2>& loop : outlines(mask, w, h)) resample(loop, detail, pts);
    // A grid inside, half a step from the outline at least.
    const i32 r = std::max(1, static_cast<i32>(detail * 0.5f));
    for (float y = detail * 0.5f; y < static_cast<float>(h); y += detail)
        for (float x = detail * 0.5f; x < static_cast<float>(w); x += detail) {
            const i32 px = static_cast<i32>(x), py = static_cast<i32>(y);
            if (px - r < 0 || py - r < 0 || px + r > w || py + r > h) continue;
            if (inside.box(px - r, py - r, px + r, py + r) == (2 * r) * (2 * r)) pts.push_back({x, y});
        }
    if (pts.size() < 3) return out;
    // The triangles over the picture, not across the gaps between its parts.
    const auto covered = [&](vec2 q) {
        const i32 x = static_cast<i32>(std::floor(q.x)), y = static_cast<i32>(std::floor(q.y));
        return inside.box(x - 1, y - 1, x + 2, y + 2) > 0;
    };
    std::vector<i32> used(pts.size(), -1);
    const std::vector<i32> tris = delaunay(pts);
    for (usize t = 0; t < tris.size(); t += 3) {
        const vec2 a = pts[static_cast<usize>(tris[t])], b = pts[static_cast<usize>(tris[t + 1])], c = pts[static_cast<usize>(tris[t + 2])];
        const float area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
        if (std::abs(area) < 1e-3f) continue;
        if (!covered((a + b + c) / 3.0f) || !covered((a + b) * 0.5f) || !covered((b + c) * 0.5f) || !covered((c + a) * 0.5f)) continue;
        // Counter-clockwise with +Y up: clockwise as the picture's rows go down.
        const std::array<i32, 3> order = area < 0.0f ? std::array<i32, 3>{tris[t], tris[t + 1], tris[t + 2]}
                                                    : std::array<i32, 3>{tris[t], tris[t + 2], tris[t + 1]};
        for (const i32 k : order) {
            i32& slot = used[static_cast<usize>(k)];
            if (slot < 0) {
                slot = static_cast<i32>(out.points.size());
                const vec2 q = pts[static_cast<usize>(k)];
                out.points.push_back({(q.x / static_cast<float>(w) - 0.5f) * units.x, (0.5f - q.y / static_cast<float>(h)) * units.y});
            }
            out.triangles.push_back(slot);
        }
    }
    return out;
}

vec2 boneEnd(const SpriteBone& b) {
    const float a = b.angle * kPi / 180.0f;
    return b.start + vec2{std::cos(a), std::sin(a)} * b.length;
}

void autoWeights(SpriteSkin& skin) {
    const usize n = skin.points.size();
    skin.influences.assign(n * 4, 0);
    skin.weights.assign(n * 4, 0.0f);
    float scale = 0.0f;
    for (const SpriteBone& b : skin.bones) scale += b.length;
    scale = skin.bones.empty() ? 1.0f : scale / static_cast<float>(skin.bones.size());
    const float soft = 0.05f * scale; // so that a point on a bone isn't infinitely its
    std::vector<std::pair<i32, float>> pairs;
    for (usize i = 0; i < n; ++i) {
        pairs.clear();
        for (usize b = 0; b < skin.bones.size(); ++b) {
            const float d = segmentDistance(skin.points[i], skin.bones[b].start, boneEnd(skin.bones[b])) + soft;
            pairs.emplace_back(static_cast<i32>(b), 1.0f / (d * d * d * d));
        }
        setInfluences(skin, i, std::move(pairs));
    }
}

float pointWeight(const SpriteSkin& skin, usize point, i32 bone) {
    float w = 0.0f;
    if (point * 4 + 3 >= skin.weights.size() || point * 4 + 3 >= skin.influences.size()) return 0.0f;
    for (usize k = 0; k < 4; ++k)
        if (skin.influences[point * 4 + k] == bone && skin.weights[point * 4 + k] > 0.0f) w += skin.weights[point * 4 + k];
    return w;
}

bool paintWeight(SpriteSkin& skin, vec2 at, float radius, i32 bone, float amount) {
    if (bone < 0 || static_cast<usize>(bone) >= skin.bones.size() || radius <= 0.0f) return false;
    const usize n = skin.points.size();
    if (skin.influences.size() != n * 4 || skin.weights.size() != n * 4) autoWeights(skin);
    bool changed = false;
    std::vector<std::pair<i32, float>> pairs;
    for (usize i = 0; i < n; ++i) {
        const float d = length(skin.points[i] - at);
        if (d > radius) continue;
        const float was = pointWeight(skin, i, bone);
        const float now = std::clamp(was + amount * (1.0f - d / radius), 0.0f, 1.0f);
        if (std::abs(now - was) < 1e-5f) continue;
        pairs.clear();
        float others = 0.0f;
        for (usize k = 0; k < 4; ++k) {
            const i32 b = skin.influences[i * 4 + k];
            const float w = skin.weights[i * 4 + k];
            if (b == bone || w <= 0.0f) continue;
            pairs.emplace_back(b, w);
            others += w;
        }
        if (others <= 0.0f && now < 1.0f) { // all of it was this bone's: the rest goes to the nearest other
            const i32 next = nearestBone(skin, skin.points[i], bone);
            if (next < 0) continue; // the only bone: it keeps it all
            pairs.emplace_back(next, 1.0f);
            others = 1.0f;
        }
        for (auto& pr : pairs) pr.second *= (1.0f - now) / others;
        pairs.emplace_back(bone, now);
        setInfluences(skin, i, std::move(pairs));
        changed = true;
    }
    return changed;
}

void removeBone(SpriteSkin& skin, i32 bone) {
    const usize count = skin.bones.size();
    if (bone < 0 || static_cast<usize>(bone) >= count) return;
    std::vector<bool> gone(count, false);
    gone[static_cast<usize>(bone)] = true;
    for (usize i = 0; i < count; ++i)
        if (const i32 p = parentOf(skin, i); p >= 0 && gone[static_cast<usize>(p)]) gone[i] = true;
    std::vector<i32> to(count, -1);
    std::vector<SpriteBone> kept;
    for (usize i = 0; i < count; ++i)
        if (!gone[i]) {
            to[i] = static_cast<i32>(kept.size());
            SpriteBone b = skin.bones[i];
            b.parent = parentOf(skin, i) >= 0 ? to[static_cast<usize>(parentOf(skin, i))] : -1;
            kept.push_back(std::move(b));
        }
    const usize n = skin.points.size();
    const bool weighted = skin.influences.size() == n * 4 && skin.weights.size() == n * 4;
    skin.bones = std::move(kept);
    if (!weighted) return;
    std::vector<std::pair<i32, float>> pairs;
    for (usize i = 0; i < n; ++i) {
        pairs.clear();
        for (usize k = 0; k < 4; ++k) {
            const u8 b = skin.influences[i * 4 + k];
            if (b < count && to[b] >= 0 && skin.weights[i * 4 + k] > 0.0f) pairs.emplace_back(to[b], skin.weights[i * 4 + k]);
        }
        if (pairs.empty())
            if (const i32 near = nearestBone(skin, skin.points[i]); near >= 0) pairs.emplace_back(near, 1.0f);
        setInfluences(skin, i, std::move(pairs));
    }
}

bool skinReady(const SpriteSkin& skin) {
    const usize n = skin.points.size();
    if (n < 3 || skin.triangles.size() < 3 || skin.triangles.size() % 3 != 0) return false;
    if (std::ranges::any_of(skin.triangles, [&](i32 t) { return t < 0 || static_cast<usize>(t) >= n; })) return false;
    return skin.bones.empty() || (skin.influences.size() == n * 4 && skin.weights.size() == n * 4);
}

u64 boneHash(const SpriteSkin& skin) {
    u64 h = 1469598103934665603ull;
    const auto mix = [&](u64 v) {
        h ^= v;
        h *= 1099511628211ull;
    };
    const auto rounded = [](float v) { return static_cast<u64>(static_cast<i64>(std::lround(static_cast<double>(v) * 1e4))); };
    mix(skin.bones.size());
    for (const SpriteBone& b : skin.bones) {
        for (const char ch : b.name) mix(static_cast<u8>(ch));
        mix(static_cast<u64>(static_cast<i64>(b.parent)));
        mix(rounded(b.start.x)), mix(rounded(b.start.y)), mix(rounded(b.angle)), mix(rounded(b.length));
    }
    return h;
}

const SpriteRig& spriteRig(SpriteSkin& skin) {
    const u64 hash = boneHash(skin);
    if (skin.rig && skin.rig->madeFor == hash) return *skin.rig;
    auto made = std::make_shared<SpriteRig>();
    made->madeFor = hash;
    for (usize i = 0; i < skin.bones.size(); ++i) {
        const SpriteBone& b = skin.bones[i];
        const i32 p = parentOf(skin, i);
        const mat4 rest = restOf(b);
        const mat4 local = p >= 0 ? inverse(restOf(skin.bones[static_cast<usize>(p)])) * rest : rest;
        const float turn = b.angle - (p >= 0 ? skin.bones[static_cast<usize>(p)].angle : 0.0f);
        assets::ModelNode node;
        node.name = b.name;
        node.parent = p;
        node.position = {local.cols[3].x, local.cols[3].y, 0.0f};
        node.rotation = quat::fromAxisAngle({0, 0, 1}, turn * kPi / 180.0f);
        made->rig.nodes.push_back(std::move(node));
        assets::ModelJoint joint;
        joint.node = static_cast<u32>(i);
        joint.toJoint = inverse(rest);
        joint.boxMin = {1, 1, 1}; // nothing to bound: the renderer bounds the points itself
        joint.boxMax = {-1, -1, -1};
        made->rig.joints.push_back(joint);
    }
    skin.rig = std::move(made);
    return *skin.rig;
}

assets::ModelClip boneClip(const AnimationClip2D& clip, const SpriteSkin& skin, const Rig& rig) {
    using Kind = AnimationClip2D::BoneTrack::Kind;
    using Path = assets::ModelClip::Path;
    assets::ModelClip out;
    out.seconds = clip.length();
    for (const AnimationClip2D::BoneTrack& t : clip.bones) {
        const i32 node = rig.node(t.bone);
        if (node < 0 || static_cast<usize>(node) >= skin.bones.size() || t.keys.empty()) continue;
        const assets::ModelNode& rest = rig.nodes[static_cast<usize>(node)];
        assets::ModelClip::Channel c;
        c.node = static_cast<u32>(node);
        c.path = t.kind == Kind::Turn ? Path::Rotation : t.kind == Kind::Move ? Path::Position : Path::Scale;
        for (const auto& k : t.keys) {
            c.times.push_back(k.at);
            if (t.kind == Kind::Turn) {
                const quat q = rest.rotation * quat::fromAxisAngle({0, 0, 1}, k.value.x * kPi / 180.0f);
                c.values.push_back({q.x, q.y, q.z, q.w});
            } else if (t.kind == Kind::Move) {
                c.values.push_back({rest.position.x + k.value.x, rest.position.y + k.value.y, 0.0f, 0.0f});
            } else {
                c.values.push_back({k.value.x, k.value.y, 1.0f, 0.0f});
            }
        }
        out.channels.push_back(std::move(c));
    }
    return out;
}

void poseSpriteSkin(SpriteSkin& skin, const AnimationClip2D* clip, float seconds, const AnimationClip2D* from, float fromSeconds, float part) {
    const Rig& rig = spriteRig(skin).rig;
    if (rig.nodes.empty()) {
        skin.pose.clear();
        return;
    }
    Pose pose = restPose(rig);
    const auto sample = [&](const AnimationClip2D& c, float t, Pose& into) {
        if (c.bones.empty()) return;
        const assets::ModelClip mc = boneClip(c, skin, rig);
        sampleClip(mc, clipTime(mc, t, c.loop), into);
    };
    if (from && part < 1.0f) sample(*from, fromSeconds, pose);
    if (clip) {
        Pose to = restPose(rig);
        sample(*clip, seconds, to);
        if (from && part < 1.0f) blendPose(pose, to, std::clamp(part, 0.0f, 1.0f));
        else pose = std::move(to);
    }
    for (const auto& [name, degrees] : skin.turns)
        if (const i32 node = rig.node(name); node >= 0 && degrees != 0.0f) {
            Pose::Place& place = pose.places[static_cast<usize>(node)];
            place.rotation = normalize(place.rotation * quat::fromAxisAngle({0, 0, 1}, degrees * kPi / 180.0f));
        }
    skin.pose = skinning(rig, nodePlaces(rig, pose)).joints;
}

void skinnedPoints(const SpriteSkin& skin, std::vector<vec2>& out, std::vector<float>* turns) {
    const usize n = skin.points.size();
    out.assign(skin.points.begin(), skin.points.end());
    if (turns) turns->assign(n, 0.0f);
    if (skin.pose.empty() || skin.pose.size() != skin.bones.size() || skin.influences.size() != n * 4 || skin.weights.size() != n * 4) return;
    for (usize i = 0; i < n; ++i) {
        const vec3 p{skin.points[i].x, skin.points[i].y, 0.0f};
        vec2 sum{}, across{};
        float total = 0.0f;
        for (usize k = 0; k < 4; ++k) {
            const float w = skin.weights[i * 4 + k];
            const u8 b = skin.influences[i * 4 + k];
            if (w <= 0.0f || b >= skin.pose.size()) continue;
            const mat4& m = skin.pose[b];
            const vec3 q = transformPoint(m, p);
            sum += vec2{q.x, q.y} * w;
            across += vec2{m.cols[0].x, m.cols[0].y} * w;
            total += w;
        }
        if (total <= 0.0f) continue;
        out[i] = sum / total;
        if (turns) (*turns)[i] = std::atan2(across.y, across.x);
    }
}

render::SpriteMesh spriteMeshDraw(const SpriteSkin& skin, vec2 place, vec2 scale, bool flip, float rotation, vec4 uvRect, vec2 frame) {
    render::SpriteMesh mesh;
    std::vector<vec2> now;
    std::vector<float> turned;
    skinnedPoints(skin, now, &turned);
    const float c = std::cos(rotation), s = std::sin(rotation), side = flip ? -1.0f : 1.0f;
    const vec2 inv{frame.x != 0.0f ? 1.0f / frame.x : 0.0f, frame.y != 0.0f ? 1.0f / frame.y : 0.0f};
    mesh.corners.reserve(skin.triangles.size());
    mesh.uvs.reserve(skin.triangles.size());
    mesh.turns.reserve(skin.triangles.size());
    mesh.flipped = flip;
    for (const i32 t : skin.triangles) {
        const usize i = static_cast<usize>(t);
        const vec2 local{now[i].x * scale.x * side, now[i].y * scale.y};
        mesh.corners.push_back(place + vec2{local.x * c - local.y * s, local.x * s + local.y * c});
        // Where it rests on the picture: its place in the texture, however it moves.
        const vec2 f{skin.points[i].x * inv.x + 0.5f, skin.points[i].y * inv.y + 0.5f};
        mesh.uvs.push_back({uvRect.x + (uvRect.z - uvRect.x) * f.x, uvRect.w + (uvRect.y - uvRect.w) * f.y});
        mesh.turns.push_back(rotation + turned[i] * side);
    }
    return mesh;
}

} // namespace ayana::scene
