#include "ayana/scene/SpriteSkin.h"

#include "ayana/render/TextureCache.h"
#include "ayana/scene/Scene.h"
#include "ayana/scene/Sprites.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cfloat>
#include <cmath>
#include <tuple>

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

Place2D Place2D::inverse() const {
    float d = area();
    if (std::abs(d) < 1e-12f) d = d < 0.0f ? -1e-12f : 1e-12f;
    Place2D r{{y.y / d, -x.y / d}, {-y.x / d, x.x / d}, {}};
    r.at = r.way(at) * -1.0f;
    return r;
}

Place2D Place2D::of(const BonePlace2D& p) {
    const float c = std::cos(p.turn), s = std::sin(p.turn);
    return {vec2{c, s} * p.size.x, vec2{c * p.slant - s * p.size.y, s * p.slant + c * p.size.y}, p.at};
}

BonePlace2D Place2D::parts() const {
    BonePlace2D p;
    p.at = at;
    const float along = length(x);
    p.turn = along > 1e-9f ? std::atan2(x.y, x.x) : length(y) > 1e-9f ? std::atan2(-y.x, y.y) : 0.0f;
    const vec2 right{std::cos(p.turn), std::sin(p.turn)};
    p.size = {along, right.x * y.y - right.y * y.x};
    p.slant = dot(right, y);
    return p;
}

Place2D boneRest(const SpriteBone& b) { return Place2D::of({b.start, b.angle * kPi / 180.0f, b.size, b.slant}); }
Place2D boneHold(const SpriteBone& b) { return Place2D::of({b.start, b.angle * kPi / 180.0f, {1.0f, 1.0f}, 0.0f}); }
vec2 boneTip(const SpriteBone& b) { return {std::abs(b.size.x) > 1e-6f ? b.length / b.size.x : b.length, 0.0f}; }

// --- Inverse kinematics (D-378) ---

vec2 SkinPlace::toWorld(vec2 p) const {
    const vec2 l{p.x * scale.x * (flip ? -1.0f : 1.0f), p.y * scale.y};
    return center + vec2{l.x * cos - l.y * sin, l.x * sin + l.y * cos};
}

vec2 SkinPlace::toLocal(vec2 w) const {
    const vec2 d = w - center;
    const vec2 l{d.x * cos + d.y * sin, -d.x * sin + d.y * cos};
    return {scale.x != 0.0f ? l.x / scale.x * (flip ? -1.0f : 1.0f) : 0.0f, scale.y != 0.0f ? l.y / scale.y : 0.0f};
}

SkinPlace skinPlace(const Scene& scene, EntityId id, render::TextureCache* textures) {
    const mat4 w = scene.worldMatrix(id);
    const SpriteRenderer* sprite = scene.get<SpriteRenderer>(id);
    SkinPlace p;
    p.center = {w.cols[3].x, w.cols[3].y};
    p.scale = {length(w.cols[0].xyz()), length(w.cols[1].xyz())};
    float turn = std::atan2(w.cols[0].y, w.cols[0].x);
    if (sprite) {
        p.flip = sprite->flipX;
        const render::CachedTexture* tex = textures && !sprite->texture.empty() ? textures->get(sprite->texture) : nullptr;
        if (tex && !tex->failed) {
            const SpritePlacement at = placeSprite(*sprite, *tex, w);
            p.center = at.center;
            turn = at.rotation;
        }
    }
    p.cos = std::cos(turn);
    p.sin = std::sin(turn);
    return p;
}

void bonePlace(const SpriteSkin& skin, usize b, vec2& start, vec2& end) {
    start = skin.bones[b].start;
    end = boneEnd(skin.bones[b]);
    if (skin.pose.size() != skin.bones.size()) return;
    const vec2 tip = boneHold(skin.bones[b]).point(boneTip(skin.bones[b]));
    const vec3 s = transformPoint(skin.pose[b], {start.x, start.y, 0.0f}), e = transformPoint(skin.pose[b], {tip.x, tip.y, 0.0f});
    start = {s.x, s.y};
    end = {e.x, e.y};
}

namespace {
float cross2(vec2 a, vec2 b) { return a.x * b.y - a.y * b.x; }
float turnFrom(vec2 a, vec2 b) { return std::atan2(cross2(a, b), dot(a, b)); } // radians, counter-clockwise
} // namespace

void aimBones(const SpriteSkin& skin, std::span<Place2D> given, const SkinAim& aim) {
    const usize count = skin.bones.size();
    if (aim.bone < 0 || static_cast<usize>(aim.bone) >= count || given.size() != count || !(aim.weight > 0.0f)) return;
    // The bones that turn, the topmost first.
    std::vector<usize> chain;
    for (i32 n = aim.bone; n >= 0 && chain.size() < static_cast<usize>(aim.look ? 1 : std::max(aim.bones, 1)); n = parentOf(skin, static_cast<usize>(n)))
        chain.insert(chain.begin(), static_cast<usize>(n));
    const usize links = chain.size();
    std::vector<Place2D> places(given.begin(), given.end());
    // Where link `i` begins, and after the last one, where the chain ends.
    const auto joint = [&](usize i) { return i < links ? places[chain[i]].at : places[chain.back()].point(boneTip(skin.bones[chain.back()])); };
    vec2 target = aim.point;
    if (aim.toBone >= 0) {
        if (static_cast<usize>(aim.toBone) >= count) return;
        for (i32 n = aim.toBone; n >= 0; n = parentOf(skin, static_cast<usize>(n)))
            if (static_cast<usize>(n) == chain.front()) return; // it would move with what reaches for it
        target = places[static_cast<usize>(aim.toBone)].at;
    }
    if (!std::isfinite(target.x) || !std::isfinite(target.y)) return;
    // Turns a bone about where it starts, and all that hangs from it.
    const auto turnAll = [&](std::span<Place2D> all, usize bone, float by) {
        const float c = std::cos(by), s = std::sin(by);
        const vec2 about = all[bone].at;
        const auto turned = [&](vec2 v) { return vec2{v.x * c - v.y * s, v.x * s + v.y * c}; };
        std::vector<bool> with(count, false);
        for (usize i = bone; i < count; ++i) {
            const i32 parent = parentOf(skin, i);
            with[i] = i == bone || (parent >= 0 && with[static_cast<usize>(parent)]);
            if (with[i]) all[i] = {turned(all[i].x), turned(all[i].y), about + turned(all[i].at - about)};
        }
    };
    std::vector<float> turns(links, 0.0f);
    const auto turn = [&](usize link, float by) {
        turns[link] = by;
        turnAll(places, chain[link], by);
    };
    const vec2 root = joint(0);
    if (links == 1) {
        const vec2 has = joint(1) - root, wants = target - root;
        if (length(has) < 1e-6f || length(wants) < 1e-6f) return;
        turn(0, std::clamp(turnFrom(has, wants), -std::max(aim.limit, 0.0f), std::max(aim.limit, 0.0f)));
    } else {
        std::vector<vec2> at;
        std::vector<float> lengths;
        for (usize i = 0; i <= links; ++i) at.push_back(joint(i));
        float whole = 0.0f;
        for (usize i = 0; i < links; ++i) whole += lengths.emplace_back(length(at[i + 1] - at[i]));
        if (whole < 1e-6f) return;
        const vec2 to = target - root;
        const float far = length(to);
        const vec2 along = far > 1e-6f ? to / far : normalize(at[links] - root + vec2{1e-9f, 0.0f});
        if (links == 2) {
            const float upper = lengths[0], lower = lengths[1];
            if (upper < 1e-6f || lower < 1e-6f) return;
            const float away = std::clamp(far, std::abs(upper - lower), upper + lower);
            float side = cross2(at[2] - root, at[1] - root) < 0.0f ? -1.0f : 1.0f; // left of the line to its end
            if (aim.bend != SpriteBend::AsPosed) side = aim.bend == SpriteBend::Left ? 1.0f : -1.0f;
            if (aim.pole) side = cross2(along, *aim.pole - root) < 0.0f ? -1.0f : 1.0f;
            const float c = away > 1e-6f ? std::clamp((upper * upper + away * away - lower * lower) / (2.0f * upper * away), -1.0f, 1.0f) : 0.0f;
            at[1] = root + along * (upper * c) + vec2{-along.y, along.x} * (side * upper * std::sqrt(1.0f - c * c));
            at[2] = root + along * away;
        } else if (far >= whole) { // out of reach: straight at it
            for (usize i = 0; i < links; ++i) at[i + 1] = at[i] + along * lengths[i];
        } else {
            // From both ends in turn, each link keeping its length (FABRIK). One in a straight line at the target can't choose a side: it's bent a little first.
            float bent = 0.0f;
            for (usize i = 1; i <= links; ++i) bent = std::max(bent, std::abs(cross2(along, at[i] - root)));
            if (bent < 1e-3f * whole)
                for (usize i = 1; i < links; ++i) at[i] += vec2{-along.y, along.x} * (0.05f * whole);
            const auto pull = [](vec2 from, vec2 toward, float by) {
                const vec2 d = toward - from;
                const float l = length(d);
                return l > 1e-9f ? from + d * (by / l) : from + vec2{by, 0.0f};
            };
            for (int step = 0; step < 32 && (step == 0 || length(at[links] - target) > 1e-4f * whole); ++step) {
                at[links] = target;
                for (usize i = links; i-- > 0;) at[i] = pull(at[i + 1], at[i], lengths[i]);
                at[0] = root;
                for (usize i = 0; i < links; ++i) at[i + 1] = pull(at[i], at[i + 1], lengths[i]);
            }
        }
        for (usize i = 0; i < links; ++i) {
            const vec2 has = joint(i + 1) - joint(i), wants = at[i + 1] - at[i];
            if (length(has) > 1e-6f && length(wants) > 1e-6f) turn(i, turnFrom(has, wants));
        }
    }
    for (usize i = 0; i < links; ++i)
        if (turns[i] != 0.0f) turnAll(given, chain[i], turns[i] * std::min(aim.weight, 1.0f));
}

std::vector<SkinAim> skinAims(const Scene& scene, EntityId id, const SpriteSkin& skin, render::TextureCache* textures) {
    std::vector<SkinAim> out;
    if (skin.reaches.empty() && skin.aims.empty()) return out;
    const SkinPlace place = skinPlace(scene, id, textures);
    const auto named = [&](std::string_view name) {
        const auto it = name.empty() ? skin.bones.end() : std::ranges::find(skin.bones, name, &SpriteBone::name);
        return it == skin.bones.end() ? -1 : static_cast<i32>(it - skin.bones.begin());
    };
    for (const SpriteReach& r : skin.reaches) {
        SkinAim a{.bone = named(r.bone), .bones = r.bones, .bend = r.bend, .weight = std::min(r.weight, 1.0f)};
        if (scene.exists(r.target)) {
            const vec3 p = scene.worldMatrix(r.target).cols[3].xyz();
            a.point = place.toLocal({p.x, p.y});
        } else if ((a.toBone = named(r.toBone)) < 0) {
            continue;
        }
        if (a.bone >= 0) out.push_back(a);
    }
    for (const SpriteSkin::Aim& r : skin.aims) {
        SkinAim a{.bone = named(r.bone), .point = place.toLocal(r.point), .weight = std::min(r.weight, 1.0f), .look = r.look, .limit = r.limit};
        if (r.pole) a.pole = place.toLocal(*r.pole);
        if (a.bone >= 0) out.push_back(a);
    }
    return out;
}

// --- The pose ---

namespace {
// The keys around a time, and how far it is from the first to the second.
template <typename Keys, typename At> std::tuple<usize, usize, float> between(const Keys& keys, float time, At at) {
    usize next = 0;
    while (next < keys.size() && at(keys[next]) <= time) ++next;
    const usize a = next > 0 ? next - 1 : 0, b = std::min(next, keys.size() - 1);
    const float gap = at(keys[b]) - at(keys[a]);
    return {a, b, gap > 0.0f ? std::clamp((time - at(keys[a])) / gap, 0.0f, 1.0f) : 0.0f};
}

float shortWay(float turn) { return turn - kTwoPi * std::round(turn / kTwoPi); }

BonePlace2D mixed(const BonePlace2D& a, const BonePlace2D& b, float part, bool shortest) {
    const float by = b.turn - a.turn;
    return {a.at + (b.at - a.at) * part, a.turn + (shortest ? shortWay(by) : by) * part, a.size + (b.size - a.size) * part, a.slant + (b.slant - a.slant) * part};
}

i32 boneNamed(const SpriteSkin& skin, std::string_view name) {
    const auto it = std::ranges::find(skin.bones, name, &SpriteBone::name);
    return it == skin.bones.end() ? -1 : static_cast<i32>(it - skin.bones.begin());
}

float timeIn(const AnimationClip2D& clip, float seconds) {
    const float whole = clip.length();
    if (whole <= 0.0f) return 0.0f;
    if (!clip.loop) return std::clamp(seconds, 0.0f, whole);
    const float t = std::fmod(seconds, whole);
    return t < 0.0f ? t + whole : t;
}

// Each bone on the one it hangs from, as a clip has it.
void sampleBones(const SpriteSkin& skin, const AnimationClip2D& clip, float seconds, std::vector<BonePlace2D>& places) {
    using Kind = AnimationClip2D::BoneTrack::Kind;
    const float time = timeIn(clip, seconds);
    if (const SkinClip2D* made = clip.skin.get(); made && made->frames > 0) {
        const usize n = made->bones.size();
        const float at = std::clamp(time * made->rate, 0.0f, static_cast<float>(made->frames - 1));
        const auto a = static_cast<usize>(at), b = std::min(a + 1, static_cast<usize>(made->frames - 1));
        for (usize i = 0; i < n; ++i) {
            const i32 bone = i < skin.bones.size() && skin.bones[i].name == made->bones[i] ? static_cast<i32>(i) : boneNamed(skin, made->bones[i]);
            if (bone < 0) continue;
            BonePlace2D p = mixed(made->places[a * n + i], made->places[b * n + i], at - static_cast<float>(a), false);
            p.at *= skin.unit;
            places[static_cast<usize>(bone)] = p;
        }
        return;
    }
    for (const AnimationClip2D::BoneTrack& t : clip.bones) {
        const i32 bone = boneNamed(skin, t.bone);
        if (bone < 0 || t.keys.empty()) continue;
        const auto [a, b, part] = between(t.keys, time, [](const auto& k) { return k.at; });
        const vec2 v = t.keys[a].value + (t.keys[b].value - t.keys[a].value) * part;
        BonePlace2D& p = places[static_cast<usize>(bone)];
        if (t.kind == Kind::Turn) p.turn += v.x * kPi / 180.0f;
        else if (t.kind == Kind::Move) p.at += v;
        else p.size = {p.size.x * v.x, p.size.y * v.y}, p.slant *= v.y;
    }
}

// The names between a text's commas, without the spaces around them.
template <typename F> void eachName(std::string_view text, F f) {
    while (!text.empty()) {
        const usize comma = text.find(',');
        std::string_view one = text.substr(0, comma);
        while (!one.empty() && one.front() == ' ') one.remove_prefix(1);
        while (!one.empty() && one.back() == ' ') one.remove_suffix(1);
        if (!one.empty()) f(one);
        text.remove_prefix(comma == std::string_view::npos ? text.size() : comma + 1);
    }
}

// The part a slot shows by a name: of an outfit it wears, else one that's in all of them.
const SpritePart* partFor(const SpriteSkin& skin, i32 slot, std::string_view shape) {
    const SpritePart* always = nullptr;
    if (shape.empty()) return nullptr;
    for (const SpritePart& p : skin.parts) {
        if (p.slot != slot || p.shape != shape) continue;
        if (p.outfit.empty()) always = &p;
        else if (wears(skin, p.outfit)) return &p;
    }
    return always;
}

// What the slots show, and how their parts' points are moved.
void sampleSlots(SpriteSkin& skin, const AnimationClip2D* clip, float seconds) {
    skin.showing.clear();
    skin.order.clear();
    skin.bent.clear();
    if (skin.slots.empty()) return;
    for (const SpriteSlot& s : skin.slots) skin.showing.push_back({s.shape, s.color});
    const SkinClip2D* made = clip ? clip->skin.get() : nullptr;
    if (!made) return;
    const float time = timeIn(*clip, seconds);
    const auto slotNamed = [&](std::string_view name) {
        const auto it = std::ranges::find(skin.slots, name, &SpriteSlot::name);
        return it == skin.slots.end() ? -1 : static_cast<i32>(it - skin.slots.begin());
    };
    for (const auto& [name, keys] : made->shapes)
        if (const i32 slot = slotNamed(name); slot >= 0)
            for (const SkinClip2D::Shape& k : keys)
                if (k.at <= time + 1e-5f) skin.showing[static_cast<usize>(slot)].shape = k.name;
    for (const auto& [name, colors] : made->colors)
        if (const i32 slot = slotNamed(name); slot >= 0 && !colors.empty()) {
            const float at = std::clamp(time * made->rate, 0.0f, static_cast<float>(colors.size() - 1));
            const auto a = static_cast<usize>(at), b = std::min(a + 1, colors.size() - 1);
            skin.showing[static_cast<usize>(slot)].color = colors[a] + (colors[b] - colors[a]) * (at - static_cast<float>(a));
        }
    for (const SkinClip2D::Order& o : made->orders)
        if (o.at <= time + 1e-5f && o.slots.size() == skin.slots.size()) skin.order = o.slots;
    for (const SkinClip2D::Bend& bend : made->bends) {
        const i32 slot = slotNamed(bend.slot);
        if (slot < 0 || bend.times.empty() || time < bend.times.front() || skin.showing[static_cast<usize>(slot)].shape != bend.shape) continue;
        for (const SpritePart& p : skin.parts) {
            if (p.slot != slot || p.shape != bend.shape || p.outfit != bend.outfit) continue;
            const auto [a, b, part] = between(bend.times, time, [](float t) { return t; });
            const usize from = static_cast<usize>(p.firstPoint) * 4, n = static_cast<usize>(p.points) * 4;
            if (bend.moves[a].size() != n || bend.moves[b].size() != n || from + n > skin.holds.size()) continue;
            if (skin.bent.empty()) skin.bent.assign(skin.holds.size(), {});
            for (usize i = 0; i < n; ++i) skin.bent[from + i] = (bend.moves[a][i] + (bend.moves[b][i] - bend.moves[a][i]) * part) * skin.unit;
        }
    }
}
} // namespace

void poseSpriteSkin(SpriteSkin& skin, const AnimationClip2D* clip, float seconds, const AnimationClip2D* from, float fromSeconds, float part,
                    std::span<const SkinAim> aims) {
    const usize n = skin.bones.size();
    sampleSlots(skin, clip, seconds);
    if (n == 0) {
        skin.pose.clear();
        return;
    }
    std::vector<BonePlace2D> rest;
    std::vector<Place2D> places;
    for (usize i = 0; i < n; ++i) {
        places.push_back(boneRest(skin.bones[i]));
        const i32 p = parentOf(skin, i);
        rest.push_back((p >= 0 ? places[static_cast<usize>(p)].inverse() * places[i] : places[i]).parts());
    }
    std::vector<BonePlace2D> now = rest;
    if (from && part < 1.0f) sampleBones(skin, *from, fromSeconds, now);
    if (clip) {
        std::vector<BonePlace2D> to = rest;
        sampleBones(skin, *clip, seconds, to);
        if (from && part < 1.0f)
            for (usize i = 0; i < n; ++i) now[i] = mixed(now[i], to[i], std::clamp(part, 0.0f, 1.0f), true);
        else now = std::move(to);
    }
    for (const auto& [name, degrees] : skin.turns)
        if (const i32 bone = boneNamed(skin, name); bone >= 0) now[static_cast<usize>(bone)].turn += degrees * kPi / 180.0f;
    for (usize i = 0; i < n; ++i) {
        const i32 p = parentOf(skin, i);
        places[i] = p >= 0 ? places[static_cast<usize>(p)] * Place2D::of(now[i]) : Place2D::of(now[i]);
    }
    for (const SkinAim& aim : aims) aimBones(skin, places, aim);
    skin.pose.clear();
    for (usize i = 0; i < n; ++i) {
        const Place2D m = places[i] * boneHold(skin.bones[i]).inverse();
        mat4 to = mat4::identity();
        to.cols[0] = {m.x.x, m.x.y, 0.0f, 0.0f};
        to.cols[1] = {m.y.x, m.y.y, 0.0f, 0.0f};
        to.cols[3] = {m.at.x, m.at.y, 0.0f, 1.0f};
        skin.pose.push_back(to);
    }
}

// --- What's drawn ---

namespace {
struct Points { // where a skin's points are now
    const SpriteSkin& skin;
    bool posed, holds, bent;
    explicit Points(const SpriteSkin& s)
        : skin(s), posed(!s.pose.empty() && s.pose.size() == s.bones.size() && s.influences.size() == s.points.size() * 4 && s.weights.size() == s.points.size() * 4),
          holds(s.holds.size() == s.points.size() * 4), bent(holds && s.bent.size() == s.holds.size()) {}
    vec2 at(usize i, float* turn = nullptr) const {
        if (turn) *turn = 0.0f;
        if (!posed) return skin.points[i];
        vec2 sum{}, across{};
        float total = 0.0f;
        for (usize k = i * 4; k < i * 4 + 4; ++k) {
            const float w = skin.weights[k];
            const u8 b = skin.influences[k];
            if (w <= 0.0f || b >= skin.pose.size()) continue;
            const mat4& m = skin.pose[b];
            const vec2 p = !holds ? skin.points[i] : bent ? skin.holds[k] + skin.bent[k] : skin.holds[k];
            const vec3 q = transformPoint(m, {p.x, p.y, 0.0f});
            sum += vec2{q.x, q.y} * w;
            across += vec2{m.cols[0].x, m.cols[0].y} * w;
            total += w;
        }
        if (total <= 0.0f) return skin.points[i];
        if (turn) *turn = std::atan2(across.y, across.x);
        return sum / total;
    }
};

float srgbToLinear(float c) { return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f); }

// The parts it shows, from the back: `f(part, slot's color, additive)`.
template <typename F> void eachPart(const SpriteSkin& skin, F f) {
    for (usize k = 0; k < skin.slots.size(); ++k) {
        const i32 slot = skin.order.size() == skin.slots.size() ? skin.order[k] : static_cast<i32>(k);
        if (slot < 0 || static_cast<usize>(slot) >= skin.slots.size()) continue;
        const SpriteSlot& s = skin.slots[static_cast<usize>(slot)];
        if (!s.outfits.empty()) {
            bool worn = false;
            eachName(s.outfits, [&](std::string_view name) { worn |= wears(skin, name); });
            if (!worn) continue;
        }
        const bool posed = skin.showing.size() == skin.slots.size();
        const vec4 color = posed ? skin.showing[static_cast<usize>(slot)].color : s.color;
        const SpritePart* part = partFor(skin, slot, posed ? skin.showing[static_cast<usize>(slot)].shape : s.shape);
        if (!part || part->firstTriangle < 0 || part->triangles <= 0 || static_cast<usize>(part->firstTriangle + part->triangles) > skin.triangles.size()) continue;
        f(*part, color, s.additive);
    }
}
} // namespace

bool wears(const SpriteSkin& skin, std::string_view outfit) {
    bool found = false;
    eachName(skin.outfit, [&](std::string_view name) { found |= name == outfit; });
    return found;
}

std::vector<std::string> outfitsOf(const SpriteSkin& skin) {
    std::vector<std::string> out;
    const auto add = [&](std::string_view name) {
        if (std::ranges::find(out, name) == out.end()) out.emplace_back(name);
    };
    for (const SpritePart& p : skin.parts)
        if (!p.outfit.empty()) add(p.outfit);
    for (const SpriteSlot& s : skin.slots) eachName(s.outfits, add);
    return out;
}

void skinnedPoints(const SpriteSkin& skin, std::vector<vec2>& out, std::vector<float>* turns) {
    const Points now(skin);
    out.resize(skin.points.size());
    if (turns) turns->resize(skin.points.size());
    for (usize i = 0; i < out.size(); ++i) out[i] = now.at(i, turns ? &(*turns)[i] : nullptr);
}

std::optional<vec4> skinBounds(const SpriteSkin& skin) {
    if (!skinReady(skin)) return std::nullopt;
    const Points now(skin);
    vec4 box{FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX};
    const auto add = [&](usize i) {
        const vec2 p = now.at(i);
        box = {std::min(box.x, p.x), std::min(box.y, p.y), std::max(box.z, p.x), std::max(box.w, p.y)};
    };
    if (skin.slots.empty())
        for (usize i = 0; i < skin.points.size(); ++i) add(i);
    else
        eachPart(skin, [&](const SpritePart& p, vec4, bool) {
            for (i32 i = std::max(p.firstPoint, 0); i < p.firstPoint + p.points && static_cast<usize>(i) < skin.points.size(); ++i) add(static_cast<usize>(i));
        });
    return box.x <= box.z ? std::optional(box) : std::nullopt;
}

SpritePlacement placeShown(const SpriteRenderer& sprite, const SpriteSkin* skin, const render::CachedTexture& texture, const mat4& world) {
    SpritePlacement p = placeSprite(sprite, texture, world);
    const std::optional<vec4> b = skin && skin->enabled && !skin->slots.empty() ? skinBounds(*skin) : std::nullopt;
    if (!b) return p;
    const vec2 scale{length(world.cols[0].xyz()), length(world.cols[1].xyz())};
    const vec2 mid{(b->x + b->z) * 0.5f * scale.x * (sprite.flipX ? -1.0f : 1.0f), (b->y + b->w) * 0.5f * scale.y};
    const float c = std::cos(p.rotation), s = std::sin(p.rotation);
    p.center += vec2{mid.x * c - mid.y * s, mid.x * s + mid.y * c};
    p.size = {(b->z - b->x) * scale.x, (b->w - b->y) * scale.y};
    return p;
}

std::vector<SkinMesh> skinMeshes(const SpriteSkin& skin, vec2 place, vec2 scale, bool flip, float rotation, vec4 uvRect, vec2 frame) {
    std::vector<SkinMesh> out;
    const Points now(skin);
    const float c = std::cos(rotation), s = std::sin(rotation), side = flip ? -1.0f : 1.0f;
    const vec2 inv{frame.x != 0.0f ? 1.0f / frame.x : 0.0f, frame.y != 0.0f ? 1.0f / frame.y : 0.0f};
    const bool own = skin.uvs.size() == skin.points.size();
    const auto add = [&](render::SpriteMesh& mesh, usize from, usize count) {
        for (usize t = from; t < from + count; ++t) {
            const usize i = static_cast<usize>(skin.triangles[t]);
            float turned = 0.0f;
            const vec2 p = now.at(i, &turned);
            const vec2 local{p.x * scale.x * side, p.y * scale.y};
            mesh.corners.push_back(place + vec2{local.x * c - local.y * s, local.x * s + local.y * c});
            // Where it rests on the picture, or was put on it: its place in the texture, however it moves. Down.
            const vec2 f = own ? skin.uvs[i] : vec2{skin.points[i].x * inv.x + 0.5f, 0.5f - skin.points[i].y * inv.y};
            mesh.uvs.push_back({uvRect.x + (uvRect.z - uvRect.x) * f.x, uvRect.y + (uvRect.w - uvRect.y) * f.y});
            mesh.turns.push_back(rotation + turned * side);
        }
    };
    if (skin.slots.empty()) {
        out.push_back({});
        out.back().mesh.flipped = flip;
        add(out.back().mesh, 0, skin.triangles.size());
        return out;
    }
    eachPart(skin, [&](const SpritePart& p, vec4 color, bool additive) {
        const vec4 k{color.x * p.color.x, color.y * p.color.y, color.z * p.color.z, color.w * p.color.w};
        if (k.w <= 0.0f) return;
        if (out.empty() || out.back().additive != additive) {
            out.push_back({.mesh = {}, .additive = additive});
            out.back().mesh.flipped = flip;
        }
        render::SpriteMesh& mesh = out.back().mesh;
        add(mesh, static_cast<usize>(p.firstTriangle), static_cast<usize>(p.triangles));
        mesh.colors.resize(mesh.corners.size(), {srgbToLinear(k.x), srgbToLinear(k.y), srgbToLinear(k.z), k.w});
    });
    return out;
}

} // namespace ayana::scene
