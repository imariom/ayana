#include "ayana/scene/Shape2D.h"

#include <algorithm>
#include <cfloat>
#include <cmath>

namespace ayana::scene {

using namespace math;
using render::SpriteShape;

namespace {

constexpr usize kMostPoints = 2048;

double cross(vec2 a, vec2 b, vec2 c) { return (double{b.x} - a.x) * (double{c.y} - a.y) - (double{b.y} - a.y) * (double{c.x} - a.x); }
// A number that can be worked with: squares and products of larger ones aren't finite.
bool finite(vec2 v) { return std::abs(v.x) < 1e6f && std::abs(v.y) < 1e6f; }
vec2 unit(vec2 v, vec2 otherwise) {
    const float l = length(v);
    return l > 1e-9f ? v * (1.0f / l) : otherwise;
}

double areaOf(std::span<const vec2> p) {
    double area = 0.0;
    for (usize i = 1; i + 1 < p.size(); ++i) area += cross(p[0], p[i], p[i + 1]);
    return area;
}

// How many lines an arc of `radius` needs to be at most `tolerance` off, for `turn` radians.
i32 arcSteps(float radius, float turn, float tolerance) {
    const float part = std::clamp(1.0f - tolerance / std::max(radius, 1e-6f), -1.0f, 1.0f);
    const float each = 2.0f * std::acos(part);
    return static_cast<i32>(std::clamp(std::ceil(turn / std::max(each, 1e-4f)), 1.0f, 512.0f));
}

// A polygon with its outer corners rounded, as a shape moved in and grown again has them.
std::vector<vec2> rounded(const std::vector<vec2>& p, float radius, float tolerance) {
    if (radius <= 0.0f) return p;
    std::vector<vec2> out;
    for (usize i = 0; i < p.size(); ++i) {
        const vec2 a = p[(i + p.size() - 1) % p.size()], b = p[i], c = p[(i + 1) % p.size()];
        const vec2 in = unit(b - a, {1, 0}), away = unit(c - b, {1, 0});
        const float turn = std::atan2(in.x * away.y - in.y * away.x, dot(in, away));
        if (turn <= 1e-4f) { // straight on, or an inner corner
            out.push_back(b);
            continue;
        }
        const float back = radius * std::tan(turn * 0.5f);
        const vec2 start = b - in * back, normal{in.y, -in.x}; // out of the shape, which goes counter-clockwise
        const vec2 center = start - normal * radius;
        const i32 n = arcSteps(radius, turn, tolerance);
        for (i32 k = 0; k <= n; ++k) {
            const float t = turn * static_cast<float>(k) / static_cast<float>(n), cs = std::cos(t), sn = std::sin(t);
            out.push_back(center + vec2{normal.x * cs - normal.y * sn, normal.x * sn + normal.y * cs} * radius);
        }
    }
    return out;
}

std::vector<vec2> withoutRepeats(std::vector<vec2> p, bool closed) {
    std::vector<vec2> out;
    for (const vec2 v : p)
        if (out.empty() || length(v - out.back()) > 1e-6f) out.push_back(v);
    while (closed && out.size() > 1 && length(out.front() - out.back()) <= 1e-6f) out.pop_back();
    return out;
}

bool insideOf(std::span<const vec2> p, vec2 at) {
    bool in = false;
    for (usize i = 0, j = p.size() - 1; i < p.size(); j = i++)
        if ((p[i].y > at.y) != (p[j].y > at.y) && at.x < (p[j].x - p[i].x) * (at.y - p[i].y) / (p[j].y - p[i].y) + p[i].x) in = !in;
    return in;
}

using Corner = SpriteShape::Corner;

// A strip along points, from `inner` to `outer` to its right (outside a shape that goes counter-clockwise). Its corners meet at half
// the turn, so that nothing is covered twice. `tile`: units along it for each time its picture repeats, 0: none. `ends`: how far it
// goes past an open one's ends, for round ones.
// `halves`: for a line, half its width at each point, which comes on top of `inner` and `outer` and goes along in `uv`.
void strip(std::vector<Corner>& out, std::span<const vec2> p, bool closed, float inner, float outer, float tile, float ends, std::span<const float> halves = {}) {
    const usize n = p.size();
    if (n < 2) return;
    const usize pieces = closed ? n : n - 1;
    const auto way = [&](usize i) { return unit(p[(i + 1) % n] - p[i % n], {1.0f, 0.0f}); };
    struct Side {
        vec2 in, out;
        float along, half;
    };
    std::vector<Side> sides;
    float along = 0.0f;
    for (usize i = 0; i <= pieces; ++i) {
        const usize at = i % n;
        const bool first = !closed && i == 0, last = !closed && i == pieces;
        const vec2 before = first ? way(0) : way((at + n - 1) % n), after = last ? before : way(at);
        const vec2 half = unit(before + after, {before.y, -before.x});
        const vec2 normal{half.y, -half.x};
        // As far as it takes for both sides to stay this wide, but no spike at a sharp corner.
        const float longer = 1.0f / std::max(0.25f, half.x * before.x + half.y * before.y);
        const float wide = halves.empty() ? 0.0f : halves[at];
        sides.push_back({p[at] + normal * ((inner - wide) * longer), p[at] + normal * ((outer + wide) * longer), along, wide});
        along += length(p[(at + 1) % n] - p[at]);
    }
    const float t = tile > 0.0f && halves.empty() ? 1.0f / tile : 0.0f;
    const auto quad = [&](const Side& a, const Side& b, float pastA, float pastB) {
        const auto uv = [&](const Side& s, float v) { return halves.empty() ? vec2{s.along * t, v} : vec2{s.half, tile}; };
        const Corner a0{a.in, {inner - a.half, pastA}, uv(a, 1.0f)}, a1{a.out, {outer + a.half, pastA}, uv(a, 0.0f)};
        const Corner b0{b.in, {inner - b.half, pastB}, uv(b, 1.0f)}, b1{b.out, {outer + b.half, pastB}, uv(b, 0.0f)};
        out.insert(out.end(), {a0, a1, b1, a0, b1, b0});
    };
    for (usize i = 0; i < pieces; ++i) quad(sides[i], sides[i + 1], 0.0f, 0.0f);
    if (closed || ends <= 0.0f) return;
    const float first = ends + sides.front().half, last = ends + sides.back().half;
    const vec2 back = way(0) * -first, on = way(n - 2) * last;
    quad({sides.front().in + back, sides.front().out + back, 0.0f, sides.front().half}, sides.front(), first, 0.0f);
    quad(sides.back(), {sides.back().in + on, sides.back().out + on, along, sides.back().half}, 0.0f, last);
}

bool faces(vec2 normal, const PathEdge& e) {
    float a = degrees(std::atan2(normal.y, normal.x));
    while (a < e.from) a += 360.0f;
    while (a - 360.0f >= e.from) a -= 360.0f;
    return a <= e.to;
}

} // namespace

void pathHandles(std::span<const PathPoint> points, bool closed, usize i, vec2& in, vec2& out) {
    in = out = {};
    const usize n = points.size();
    if (i >= n || points[i].joint == PathJoint::Corner) return;
    const PathPoint& p = points[i];
    if (p.joint == PathJoint::Free) {
        in = p.handleIn;
        out = p.handleOut;
        return;
    }
    closed = closed && n >= 3;
    const vec2 before = closed || i > 0 ? points[(i + n - 1) % n].at : p.at, after = closed || i + 1 < n ? points[(i + 1) % n].at : p.at;
    // Along the line between its neighbors, a third of the way to the one it's for: even curves with points far and near.
    const vec2 way = unit(after - before, {});
    in = way * (length(before - p.at) / -3.0f);
    out = way * (length(after - p.at) / 3.0f);
}

int addPathPoint(std::vector<PathPoint>& points, bool closed, vec2 p) {
    const usize n = points.size();
    if (n < 2) return -1;
    closed = closed && n >= 3;
    usize piece = 0;
    float best = FLT_MAX, t = 0.5f;
    vec2 a, b, c, d;
    const auto load = [&](usize i) {
        const usize j = (i + 1) % n;
        vec2 in, out, unused;
        pathHandles(points, closed, i, unused, out);
        pathHandles(points, closed, j, in, unused);
        a = points[i].at, d = points[j].at, b = a + out, c = d + in;
        return out != vec2{} || in != vec2{};
    };
    for (usize i = 0; i < (closed ? n : n - 1); ++i) {
        const bool bent = load(i);
        for (i32 k = 1; k < 200; ++k) {
            const float x = static_cast<float>(k) / 200.0f, y = 1.0f - x;
            const vec2 at = bent ? a * (y * y * y) + b * (3.0f * y * y * x) + c * (3.0f * y * x * x) + d * (x * x * x) : a + (d - a) * x;
            if (const float off = length(at - p); off < best) best = off, piece = i, t = x;
        }
    }
    const usize j = (piece + 1) % n;
    PathPoint made;
    const float eased = load(piece) ? t * t * (3.0f - 2.0f * t) : t; // as wide as the outline is there
    made.width = points[piece].width + (points[j].width - points[piece].width) * eased;
    if (!load(piece)) {
        made.at = a + (d - a) * t;
    } else { // cut in two where it is: both parts together are the same curve
        const vec2 ab = a + (b - a) * t, bc = b + (c - b) * t, cd = c + (d - c) * t, abc = ab + (bc - ab) * t, bcd = bc + (cd - bc) * t;
        made.at = abc + (bcd - abc) * t;
        made.joint = PathJoint::Free;
        made.handleIn = abc - made.at;
        made.handleOut = bcd - made.at;
        for (const usize side : {piece, j}) { // which keeps its form only with handles of its own
            PathPoint& end = points[side];
            if (end.joint != PathJoint::Smooth) continue;
            vec2 in, out;
            pathHandles(points, closed, side, in, out);
            end.handleIn = in, end.handleOut = out;
        }
        for (const usize side : {piece, j})
            if (points[side].joint == PathJoint::Smooth) points[side].joint = PathJoint::Free;
        if (points[piece].joint == PathJoint::Free) points[piece].handleOut = ab - a;
        if (points[j].joint == PathJoint::Free) points[j].handleIn = cd - d;
    }
    points.insert(points.begin() + static_cast<std::ptrdiff_t>(piece + 1), made);
    return static_cast<int>(piece + 1);
}

Collider2D colliderAsMade(const Scene& scene, EntityId id, const Collider2D& collider) {
    Collider2D c = collider;
    if (c.shape != ColliderShape2D::Outline) return c;
    c.points.clear();
    const Shape2D* s = scene.get<Shape2D>(id);
    const mat4 w = scene.worldMatrix(id);
    const float scale = std::max(length(w.cols[0].xyz()), length(w.cols[1].xyz()));
    if (!s || !(scale > 0.0f)) return c;
    if (const auto region = shapeRegion(scene, id, 0.01f / scale, true)) { // with holes (D-461)
        c.shape = ColliderShape2D::Polygon;
        c.region = region;
        return c;
    }
    const float other = std::min(length(w.cols[0].xyz()), length(w.cols[1].xyz()));
    if (s->kind == ShapeKind::Ellipse && s->filled && s->size.x != 0.0f && std::abs(s->size.x) == std::abs(s->size.y) && scale - other < scale * 1e-3f) {
        c.shape = ColliderShape2D::Circle; // round, so that it rolls
        c.radius = std::abs(s->size.x) * 0.5f;
        return c;
    }
    const bool closes = shapeCloses(*s);
    const float apart = 0.03f / scale; // physics takes no corners closer than a centimeter
    std::vector<float> widths;
    const std::vector<vec2> edge = shapeEdge(*s, 0.01f / scale, &widths);
    for (usize i = 0; i < edge.size(); ++i)
        if (c.points.empty() || length(edge[i] - c.points.back()) >= apart) c.points.push_back(edge[i]), c.radii.push_back(i < widths.size() ? widths[i] : 1.0f);
    while (closes && c.points.size() > 3 && length(c.points.front() - c.points.back()) < apart) c.points.pop_back(), c.radii.pop_back();
    if (closes && s->filled) {
        c.shape = ColliderShape2D::Polygon;
        c.radii.clear();
        return c;
    }
    if (closes && !c.points.empty()) c.points.push_back(c.points.front()), c.radii.push_back(c.radii.front());
    c.radius = std::max(0.02f / scale, s->outline * 0.5f);
    if (widths.empty()) c.radii.clear();
    for (float& r : c.radii) r = std::max(0.02f / scale, s->outline * 0.5f * r);
    return c;
}

std::vector<vec2> pathLine(std::span<const PathPoint> points, bool closed, float tolerance, std::vector<float>* widths) {
    const usize n = points.size();
    std::vector<vec2> out;
    std::vector<float> wide;
    const bool varies = widths && std::ranges::any_of(points, [](const PathPoint& p) { return p.width != 1.0f; });
    const auto width = [&](usize i) { return std::isfinite(points[i].width) ? std::clamp(points[i].width, 0.0f, 100.0f) : 1.0f; };
    if (widths) widths->clear();
    if (n == 0 || !std::ranges::all_of(points, [](const PathPoint& p) { return finite(p.at) && finite(p.handleIn) && finite(p.handleOut); })) return out;
    if (n == 1) return {points[0].at};
    closed = closed && n >= 3;
    const usize pieces = closed ? n : n - 1;
    const auto handle = [&](usize i, bool leaving) {
        vec2 in, away;
        pathHandles(points, closed, i, in, away);
        return leaving ? away : in;
    };
    const usize most = std::max<usize>(4, kMostPoints / pieces); // lines for each piece
    for (usize i = 0; i < pieces; ++i) {
        const usize j = (i + 1) % n;
        const vec2 a = points[i].at, d = points[j].at, h1 = handle(i, true), h2 = handle(j, false);
        out.push_back(a);
        wide.push_back(width(i));
        if (h1 == vec2{} && h2 == vec2{}) continue;
        const vec2 b = a + h1, c = d + h2;
        // A curve is off its lines by at most an eighth of its bend times the square of a line's part of it.
        const float bend = 6.0f * std::max(length(a - b * 2.0f + c), length(b - c * 2.0f + d));
        const usize steps = std::clamp<usize>(static_cast<usize>(std::ceil(std::sqrt(bend / (8.0f * std::max(tolerance, 1e-7f))))), 1, most);
        for (usize k = 1; k < steps; ++k) {
            const float t = static_cast<float>(k) / static_cast<float>(steps), s = 1.0f - t;
            out.push_back(a * (s * s * s) + b * (3.0f * s * s * t) + c * (3.0f * s * t * t) + d * (t * t * t));
            wide.push_back(width(i) + (width(j) - width(i)) * (t * t * (3.0f - 2.0f * t))); // without a bend at the points, as the curve
        }
    }
    if (!closed) out.push_back(points[n - 1].at), wide.push_back(width(n - 1));
    if (!varies) return withoutRepeats(std::move(out), closed);
    std::vector<vec2> kept;
    for (usize i = 0; i < out.size(); ++i)
        if (kept.empty() || length(out[i] - kept.back()) > 1e-6f) kept.push_back(out[i]), widths->push_back(wide[i]);
    while (closed && kept.size() > 1 && length(kept.front() - kept.back()) <= 1e-6f) kept.pop_back(), widths->pop_back();
    return kept;
}

bool shapeCloses(const Shape2D& s) { return s.kind != ShapeKind::Path || (s.closed && s.points.size() >= 3); }

std::vector<vec2> shapeEdge(const Shape2D& s, float tolerance, std::vector<float>* widths) {
    if (widths) widths->clear();
    if (s.kind == ShapeKind::Path) {
        const bool closes = shapeCloses(s);
        std::vector<vec2> p = pathLine(s.points, closes, tolerance, widths);
        if (p.size() < (closes ? 3u : 2u)) return {};
        if (closes && areaOf(p) < 0.0) {
            std::ranges::reverse(p);
            if (widths) std::ranges::reverse(*widths);
        }
        return p;
    }
    const vec2 half{std::abs(s.size.x) * 0.5f, std::abs(s.size.y) * 0.5f};
    if (!finite(half) || half.x <= 0.0f || half.y <= 0.0f) return {};
    const float rounding = std::isfinite(s.rounding) ? s.rounding : 0.0f, inner = std::isfinite(s.inner) ? s.inner : 0.5f;
    std::vector<vec2> p;
    if (s.kind == ShapeKind::Rectangle) {
        p = {{-half.x, -half.y}, {half.x, -half.y}, half, {-half.x, half.y}};
        return withoutRepeats(rounded(p, std::clamp(rounding, 0.0f, std::min(half.x, half.y)), tolerance), true);
    }
    if (s.kind == ShapeKind::Ellipse) {
        const i32 n = std::max(8, arcSteps(std::max(half.x, half.y), 2.0f * kPi, tolerance));
        for (i32 i = 0; i < n; ++i) {
            const float a = 2.0f * kPi * static_cast<float>(i) / static_cast<float>(n);
            p.push_back({std::cos(a) * half.x, std::sin(a) * half.y});
        }
        return p;
    }
    // A star, in a circle of radius 1 and then stretched. Between two tips it comes in to `inner` of where a straight side would be.
    const i32 tips = std::clamp(s.tips, 3, 64);
    const float each = kPi / static_cast<float>(tips), in = std::clamp(inner, 0.05f, 1.0f) * std::cos(each);
    for (i32 i = 0; i < tips; ++i) {
        const float a = kPi * 0.5f + 2.0f * each * static_cast<float>(i);
        p.push_back({std::cos(a), std::sin(a)});
        if (inner < 1.0f) p.push_back({std::cos(a + each) * in, std::sin(a + each) * in});
    }
    const float smaller = std::min(half.x, half.y);
    const vec2 tip{1.0f, 0.0f}, dent{std::cos(each) * in, std::sin(each) * in};
    const float side = std::abs(static_cast<float>(cross({}, tip, dent))) / length(dent - tip); // from the middle to each side
    p = rounded(p, std::clamp(rounding / smaller, 0.0f, side * 0.95f), tolerance / std::max(half.x, half.y));
    for (vec2& v : p) v = {v.x * half.x, v.y * half.y};
    return withoutRepeats(std::move(p), true);
}

std::vector<i32> triangulate(std::span<const vec2> p) {
    const usize n = p.size();
    std::vector<i32> out;
    if (n < 3) return out;
    std::vector<i32> next(n), prev(n);
    const bool flip = areaOf(p) < 0.0;
    for (usize i = 0; i < n; ++i) {
        const auto after = static_cast<i32>((i + 1) % n), before = static_cast<i32>((i + n - 1) % n);
        next[i] = flip ? before : after;
        prev[i] = flip ? after : before;
    }
    const auto at = [&](i32 i) { return p[static_cast<usize>(i)]; };
    const auto to = [&](std::vector<i32>& list, i32 i) -> i32& { return list[static_cast<usize>(i)]; };
    // Only corners that turn in can be inside an ear.
    std::vector<i32> in;
    std::vector<bool> isIn(n);
    for (i32 i = 0; i < static_cast<i32>(n); ++i)
        if (cross(at(to(prev, i)), at(i), at(to(next, i))) <= 0.0) in.push_back(i), isIn[static_cast<usize>(i)] = true;
    usize left = n, tried = 0;
    i32 i = 0;
    while (left > 3) {
        const i32 a = to(prev, i), c = to(next, i);
        const vec2 pa = at(a), pb = at(i), pc = at(c);
        const double area = cross(pa, pb, pc);
        bool ear = area > 0.0;
        if (ear) {
            const vec2 lo{std::min({pa.x, pb.x, pc.x}), std::min({pa.y, pb.y, pc.y})}, hi{std::max({pa.x, pb.x, pc.x}), std::max({pa.y, pb.y, pc.y})};
            for (const i32 k : in) {
                if (!isIn[static_cast<usize>(k)] || k == a || k == i || k == c) continue;
                const vec2 v = at(k);
                if (v.x < lo.x || v.x > hi.x || v.y < lo.y || v.y > hi.y || v == pa || v == pb || v == pc) continue;
                if (cross(pa, pb, v) >= 0.0 && cross(pb, pc, v) >= 0.0 && cross(pc, pa, v) >= 0.0) {
                    ear = false;
                    break;
                }
            }
        }
        if (!ear && area != 0.0 && ++tried <= left) {
            i = c;
            continue;
        }
        if (area > 0.0) out.insert(out.end(), {a, i, c}); // (when nothing is an ear, it crosses itself: cut where it stands)
        to(next, a) = c;
        to(prev, c) = a;
        isIn[static_cast<usize>(i)] = false;
        for (const i32 k : {a, c})
            if (isIn[static_cast<usize>(k)] && cross(at(to(prev, k)), at(k), at(to(next, k))) > 0.0) isIn[static_cast<usize>(k)] = false;
        --left;
        tried = 0;
        i = to(next, c); // the one after next: fans of thin triangles come from always cutting the same corner
    }
    if (cross(at(to(prev, i)), at(i), at(to(next, i))) > 0.0) out.insert(out.end(), {to(prev, i), i, to(next, i)});
    return out;
}

std::optional<vec4> shapeBounds(const Shape2D& s) {
    vec4 b{FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX};
    if (s.kind != ShapeKind::Path) {
        const vec2 half{std::abs(s.size.x) * 0.5f, std::abs(s.size.y) * 0.5f};
        if (!finite(half) || half.x <= 0.0f || half.y <= 0.0f) return std::nullopt;
        b = {-half.x, -half.y, half.x, half.y};
    } else {
        for (const vec2 p : shapeEdge(s, 0.05f)) b = {std::min(b.x, p.x), std::min(b.y, p.y), std::max(b.z, p.x), std::max(b.w, p.y)};
        if (b.x > b.z) return std::nullopt;
    }
    float widest = 1.0f;
    if (s.kind == ShapeKind::Path)
        for (const PathPoint& p : s.points) widest = std::max(widest, std::isfinite(p.width) ? std::min(p.width, 100.0f) : 1.0f);
    float more = std::max(0.0f, s.outline) * 0.5f * widest + std::max(0.0f, s.glow);
    if (s.kind == ShapeKind::Path)
        for (const PathEdge& e : s.edges) more = std::max(more, std::abs(e.offset) + std::abs(e.height) * 0.5f);
    return vec4{b.x - more, b.y - more, b.z + more, b.w + more};
}

bool shapeHit(const Shape2D& s, vec2 p, float reach) {
    const std::vector<vec2> edge = shapeEdge(s, 0.001f);
    if (edge.size() < 2) return false;
    const bool closes = shapeCloses(s);
    if (closes && s.filled && insideOf(edge, p)) return true;
    const PathPlace nearest = pathPlace(edge, closes, pathNearest(edge, closes, p));
    return length(nearest.at - p) <= std::max(reach, s.outline * 0.5f);
}

float pathLength(std::span<const vec2> line, bool closed) {
    float all = 0.0f;
    for (usize i = 0; i + 1 < line.size(); ++i) all += length(line[i + 1] - line[i]);
    if (closed && line.size() > 2) all += length(line.front() - line.back());
    return all;
}

PathPlace pathPlace(std::span<const vec2> line, bool closed, float distance) {
    if (line.empty()) return {};
    if (line.size() == 1) return {line[0]};
    closed = closed && line.size() > 2;
    const float whole = pathLength(line, closed);
    if (!std::isfinite(distance) || whole <= 0.0f) distance = 0.0f;
    if (closed && whole > 0.0f) distance -= std::floor(distance / whole) * whole;
    const usize pieces = closed ? line.size() : line.size() - 1;
    distance = std::max(0.0f, distance);
    for (usize i = 0; i < pieces; ++i) {
        const vec2 a = line[i], b = line[(i + 1) % line.size()];
        const float l = length(b - a);
        if (distance <= l || i + 1 == pieces) return {a + (b - a) * (l > 0.0f ? std::min(1.0f, distance / l) : 0.0f), unit(b - a, {1.0f, 0.0f})};
        distance -= l;
    }
    return {line.back()};
}

float pathNearest(std::span<const vec2> line, bool closed, vec2 p) {
    float best = FLT_MAX, where = 0.0f, along = 0.0f;
    const usize pieces = line.size() < 2 ? 0 : closed && line.size() > 2 ? line.size() : line.size() - 1;
    for (usize i = 0; i < pieces; ++i) {
        const vec2 a = line[i], way = line[(i + 1) % line.size()] - a;
        const float l = length(way), t = l > 0.0f ? std::clamp(dot(p - a, way) / (l * l), 0.0f, 1.0f) : 0.0f;
        if (const float d = length(a + way * t - p); d < best) best = d, where = along + l * t;
        along += l;
    }
    return where;
}

float shapeTolerance(float tolerance) { return std::exp2(std::floor(std::log2(std::clamp(tolerance, 1e-6f, 1e3f)))); }

std::shared_ptr<const ShapeMesh> shapeMesh(const Shape2D& s, float tolerance, std::span<const float> aspects, std::shared_ptr<const ShapeRegion> region) {
    tolerance = shapeTolerance(tolerance);
    if (const ShapeMesh* m = s.mesh.get();
        m && m->tolerance == tolerance && m->closed == s.closed && m->filled == s.filled && m->outlineWidth == s.outline && m->glow == s.glow &&
        m->textureSize == s.textureSize && m->region == region && m->points == s.points && m->edges == s.edges && std::ranges::equal(m->aspects, aspects))
        return s.mesh;
    auto made = std::make_shared<ShapeMesh>();
    made->tolerance = tolerance;
    made->closed = s.closed;
    made->filled = s.filled;
    made->outlineWidth = s.outline;
    made->glow = s.glow;
    made->textureSize = s.textureSize;
    made->points = s.points;
    made->edges = s.edges;
    made->aspects.assign(aspects.begin(), aspects.end());
    made->region = region;
    s.mesh = made;
    std::vector<float> widths;
    std::vector<std::vector<vec2>> edgesOf; // one, or what its holes leave
    if (region) edgesOf = region->rings;
    else edgesOf.push_back(shapeEdge(s, tolerance, &widths));
    if (edgesOf.empty() || edgesOf[0].size() < 2) return made;
    made->box = {FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX};
    for (const vec2 p : region ? region->from[0] : edgesOf[0]) made->box = {std::min(made->box.x, p.x), std::min(made->box.y, p.y), std::max(made->box.z, p.x), std::max(made->box.w, p.y)};
    const bool closes = shapeCloses(s);
    const float soft = tolerance * 64.0f; // room past the edge for it to fade out over a pixel, in a view of 250 pixels too
    const auto add = [&](std::vector<Corner>&& corners, i32 of, bool outline) {
        if (!corners.empty()) made->parts.push_back({std::make_shared<const std::vector<Corner>>(std::move(corners)), of, outline});
    };
    const float width = std::max(0.0f, s.outline), glow = std::max(0.0f, s.glow);
    if (closes && s.filled) {
        std::vector<Corner> c;
        const vec2 tile{1.0f / std::max(0.001f, s.textureSize.x), 1.0f / std::max(0.001f, s.textureSize.y)};
        const auto put = [&](vec2 at, float out) { c.push_back({at, {out, 0.0f}, {at.x * tile.x, -at.y * tile.y}}); };
        if (region) {
            for (const i32 i : region->triangles) put(region->points[static_cast<usize>(i)], -1.0f);
        } else {
            for (const i32 i : triangulate(edgesOf[0])) put(edgesOf[0][static_cast<usize>(i)], -1.0f);
        }
        std::vector<Corner> rim;
        for (const std::vector<vec2>& edge : edgesOf) strip(rim, edge, true, 0.0f, width > 0.0f ? soft : std::max(soft, glow), 0.0f, 0.0f);
        for (const Corner& r : rim) put(r.at, r.across.x);
        add(std::move(c), -1, false);
    }
    for (usize i = 0; i < s.edges.size() && s.kind == ShapeKind::Path; ++i) {
        const PathEdge& e = s.edges[i];
        if (e.texture.empty() || !(e.height > 0.0f) || !std::isfinite(e.from) || !std::isfinite(e.to) || !std::isfinite(e.offset)) continue;
        const float aspect = i < aspects.size() && aspects[i] > 0.0f ? aspects[i] : 1.0f;
        // The path's left faces out on an open one that's drawn from left to right, the ground's way; a closed one goes counter-clockwise.
        std::vector<Corner> c;
        for (const std::vector<vec2>& edge : edgesOf) {
        const usize n = edge.size(), pieces = closes ? n : n - 1;
        const auto shown = [&](usize k) {
            const vec2 way = edge[(k + 1) % n] - edge[k % n];
            return faces(closes ? vec2{way.y, -way.x} : vec2{-way.y, way.x}, e);
        };
        const float side = closes ? 1.0f : -1.0f;
        const float a = side * (e.offset - e.height * 0.5f), b = side * (e.offset + e.height * 0.5f);
        usize start = 0;
        bool all = closes;
        for (usize k = 0; k < pieces && all; ++k) all = shown(k);
        if (all) {
            strip(c, edge, true, a, b, e.height * aspect, 0.0f);
        } else {
            while (closes && start < pieces && shown(start)) ++start; // from where it begins, not from the middle of a run
            for (usize k = 0; k < pieces;) {
                std::vector<vec2> run;
                while (k < pieces && shown(start + k)) {
                    if (run.empty()) run.push_back(edge[(start + k) % n]);
                    run.push_back(edge[(start + k + 1) % n]);
                    ++k;
                }
                if (run.empty()) ++k;
                else strip(c, run, false, a, b, e.height * aspect, 0.0f);
            }
        }
        }
        for (Corner& corner : c) corner.across = {-1.0f, 0.0f}; // all of it: its picture says where it ends
        add(std::move(c), static_cast<i32>(i), false);
    }
    if (width > 0.0f) {
        std::vector<Corner> c;
        const float reach = std::max(soft, glow);
        for (const std::vector<vec2>& edge : edgesOf) {
            std::vector<float> halves(edge.size(), width * 0.5f);
            for (usize i = 0; i < widths.size(); ++i) halves[i] *= widths[i];
            strip(c, edge, closes, -reach, reach, widths.empty() ? 0.0f : 1.0f, reach, halves); // its `uv`: half its width, and whether that changes
        }
        add(std::move(c), -1, true);
    }
    return made;
}

} // namespace ayana::scene
