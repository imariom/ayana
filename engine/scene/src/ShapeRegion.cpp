#include "ayana/scene/Shape2D.h"

// A shape with others cut out of it (TODO 9.13, D-461): its edges, and the triangles between them.

#include <algorithm>
#include <bit>
#include <cfloat>
#include <cmath>
#include <functional>
#include <unordered_map>

namespace ayana::scene {

using namespace math;

namespace {

using Ring = std::vector<vec2>;

double cross(vec2 a, vec2 b, vec2 c) { return (double{b.x} - a.x) * (double{c.y} - a.y) - (double{b.y} - a.y) * (double{c.x} - a.x); }

double areaOf(const Ring& p) {
    double area = 0.0;
    for (usize i = 1; i + 1 < p.size(); ++i) area += cross(p[0], p[i], p[i + 1]);
    return area * 0.5;
}

struct Box {
    vec2 low{FLT_MAX, FLT_MAX}, high{-FLT_MAX, -FLT_MAX};
    void add(vec2 p) { low = {std::min(low.x, p.x), std::min(low.y, p.y)}, high = {std::max(high.x, p.x), std::max(high.y, p.y)}; }
    bool holds(vec2 p) const { return p.x >= low.x && p.x <= high.x && p.y >= low.y && p.y <= high.y; }
    bool meets(const Box& b, float by) const { return low.x <= b.high.x + by && b.low.x <= high.x + by && low.y <= b.high.y + by && b.low.y <= high.y + by; }
};
Box boxOf(const Ring& r) {
    Box b;
    for (const vec2 p : r) b.add(p);
    return b;
}

bool inside(const Ring& p, vec2 at) {
    bool in = false;
    for (usize i = 0, j = p.size() - 1; i < p.size(); j = i++)
        if ((p[i].y > at.y) != (p[j].y > at.y) && at.x < (double{p[j].x} - p[i].x) * (double{at.y} - p[i].y) / (double{p[j].y} - p[i].y) + p[i].x) in = !in;
    return in;
}

// How near a point is to a line from a to b.
float away(vec2 p, vec2 a, vec2 b) {
    const vec2 way = b - a;
    const float l = dot(way, way), t = l > 0.0f ? std::clamp(dot(p - a, way) / l, 0.0f, 1.0f) : 0.0f;
    return length(a + way * t - p);
}
bool strictlyCross(vec2 a, vec2 b, vec2 c, vec2 d) {
    const double c1 = cross(a, b, c), c2 = cross(a, b, d), d1 = cross(c, d, a), d2 = cross(c, d, b);
    return c1 * c2 < 0.0 && d1 * d2 < 0.0;
}

// Whether two rings cross, or come nearer than `by`.
bool touch(const Ring& a, const Ring& b, float by) {
    const Box whole = boxOf(b);
    for (usize i = 0; i < a.size(); ++i) {
        const vec2 p = a[i], q = a[(i + 1) % a.size()];
        Box one;
        one.add(p), one.add(q);
        if (!one.meets(whole, by)) continue;
        for (usize k = 0; k < b.size(); ++k) {
            const vec2 r = b[k], s = b[(k + 1) % b.size()];
            Box two;
            two.add(r), two.add(s);
            if (!one.meets(two, by)) continue;
            if (strictlyCross(p, q, r, s) || away(p, r, s) <= by || away(q, r, s) <= by || away(r, p, q) <= by || away(s, p, q) <= by) return true;
        }
    }
    return false;
}

u64 keyOf(vec2 p) { return (u64{std::bit_cast<u32>(p.x + 0.0f)} << 32) | std::bit_cast<u32>(p.y + 0.0f); }

// The edges of what's in the first ring and in none of the others, which may cross each other in any way: every line is cut where it meets
// another ring, the parts on the edge are kept, and put together end to end.
std::vector<Ring> clipped(const std::vector<Ring>& rings) {
    struct Cut {
        double t;
        vec2 at;
    };
    std::vector<Box> boxes;
    for (const Ring& r : rings) boxes.push_back(boxOf(r));
    std::vector<std::vector<std::vector<Cut>>> cuts(rings.size());
    for (usize r = 0; r < rings.size(); ++r) cuts[r].resize(rings[r].size());
    for (usize a = 0; a < rings.size(); ++a)
        for (usize b = a + 1; b < rings.size(); ++b) {
            const Box& whole = boxes[b];
            if (!boxes[a].meets(whole, 0.0f)) continue;
            for (usize i = 0; i < rings[a].size(); ++i) {
                const vec2 p = rings[a][i], q = rings[a][(i + 1) % rings[a].size()];
                Box one;
                one.add(p), one.add(q);
                if (!one.meets(whole, 0.0f)) continue;
                for (usize k = 0; k < rings[b].size(); ++k) {
                    const vec2 c = rings[b][k], d = rings[b][(k + 1) % rings[b].size()];
                    const double c1 = cross(p, q, c), c2 = cross(p, q, d), d1 = cross(c, d, p), d2 = cross(c, d, q);
                    if ((c1 > 0.0) == (c2 > 0.0) || (d1 > 0.0) == (d2 > 0.0)) continue;
                    const double t = d1 / (d1 - d2), s = c1 / (c1 - c2);
                    const vec2 at{static_cast<float>(p.x + (double{q.x} - p.x) * t), static_cast<float>(p.y + (double{q.y} - p.y) * t)};
                    cuts[a][i].push_back({t, at});
                    cuts[b][k].push_back({s, at});
                }
            }
        }
    struct Piece {
        vec2 from, to;
        bool used = false;
    };
    std::vector<Piece> pieces;
    for (usize r = 0; r < rings.size(); ++r)
        for (usize i = 0; i < rings[r].size(); ++i) {
            std::vector<Cut>& c = cuts[r][i];
            std::ranges::sort(c, {}, &Cut::t);
            vec2 from = rings[r][i];
            c.push_back({1.0, rings[r][(i + 1) % rings[r].size()]});
            for (const Cut& cut : c) {
                const vec2 to = cut.at;
                if (to == from) continue;
                const vec2 mid = (from + to) * 0.5f;
                bool edge = r == 0 || inside(rings[0], mid);
                for (usize h = 1; h < rings.size() && edge; ++h) edge = h == r || !boxes[h].holds(mid) || !inside(rings[h], mid);
                if (edge) pieces.push_back(r == 0 ? Piece{from, to} : Piece{to, from}); // around a hole the other way
                from = to;
            }
        }
    std::unordered_multimap<u64, usize> starts;
    for (usize i = 0; i < pieces.size(); ++i) starts.emplace(keyOf(pieces[i].from), i);
    std::vector<Ring> out;
    for (Piece& first : pieces) {
        if (first.used) continue;
        Ring ring;
        for (Piece* p = &first; p;) {
            p->used = true;
            ring.push_back(p->from);
            if (p->to == first.from) break;
            Piece* next = nullptr;
            const auto [begin, end] = starts.equal_range(keyOf(p->to));
            for (auto it = begin; it != end && !next; ++it)
                if (!pieces[it->second].used) next = &pieces[it->second];
            p = next;
            if (!p) ring.clear(); // a loose end: too small to be seen
        }
        if (ring.size() >= 3) out.push_back(std::move(ring));
    }
    return out;
}

} // namespace

ShapeRegion cutOut(std::vector<vec2> edge, std::vector<std::vector<vec2>> holes) {
    ShapeRegion out;
    out.from.push_back(edge);
    for (const Ring& h : holes) out.from.push_back(h);
    const Box whole = boxOf(edge);
    const float size = std::max({whole.high.x - whole.low.x, whole.high.y - whole.low.y, 1e-6f}), near = size * 1e-4f, smallest = size * size * 1e-9f;
    std::erase_if(holes, [&](const Ring& h) { return h.size() < 3 || std::abs(areaOf(h)) <= double{smallest} || !boxOf(h).meets(whole, 0.0f); });
    if (edge.size() < 3) return out;
    if (areaOf(edge) < 0.0) std::ranges::reverse(edge);
    bool meets = false;
    for (Ring& h : holes)
        if (areaOf(h) < 0.0) std::ranges::reverse(h);
    for (usize i = 0; i < holes.size() && !meets; ++i) {
        meets = touch(edge, holes[i], near);
        for (usize k = 0; k < i && !meets; ++k) meets = touch(holes[k], holes[i], near);
    }
    std::vector<Ring> rings;
    if (!meets) { // each is a hole of its own, or doesn't matter
        rings.push_back(edge);
        for (usize i = 0; i < holes.size(); ++i) {
            bool counts = inside(edge, holes[i][0]);
            for (usize k = 0; k < holes.size() && counts; ++k) counts = k == i || !inside(holes[k], holes[i][0]);
            if (inside(holes[i], edge[0])) return out; // it's around all of it
            if (counts) rings.emplace_back(holes[i].rbegin(), holes[i].rend());
        }
    } else {
        // Sides that lie on each other are neither in nor out: each hole is a little larger than it says, and each by another amount.
        std::vector<Ring> all{edge};
        for (usize i = 0; i < holes.size(); ++i) {
            const Box b = boxOf(holes[i]);
            const vec2 mid = (b.low + b.high) * 0.5f, half = (b.high - b.low) * 0.5f;
            const float by = near * (1.1f + 0.13f * static_cast<float>(i % 16));
            const vec2 grown{1.0f + by / std::max(half.x, near), 1.0f + by * 1.07f / std::max(half.y, near)};
            for (vec2& p : holes[i]) p = mid + vec2{(p.x - mid.x) * grown.x, (p.y - mid.y) * grown.y};
            all.push_back(holes[i]);
        }
        rings = clipped(all);
        for (Ring& r : rings) { // what was cut close to a corner leaves tiny sides
            Ring kept;
            for (const vec2 p : r)
                if (kept.empty() || length(p - kept.back()) > near) kept.push_back(p);
            while (kept.size() > 1 && length(kept.front() - kept.back()) <= near) kept.pop_back();
            r = std::move(kept);
        }
        std::erase_if(rings, [&](const Ring& r) { return r.size() < 3 || std::abs(areaOf(r)) <= double{smallest}; });
    }

    // Each part, with the holes in it: a line in to each hole and back makes one outline of them, which is cut into triangles.
    std::vector<usize> outer, inner;
    std::vector<i32> first;
    for (usize r = 0; r < rings.size(); ++r) {
        (areaOf(rings[r]) > 0.0 ? outer : inner).push_back(r);
        first.push_back(static_cast<i32>(out.points.size()));
        out.points.insert(out.points.end(), rings[r].begin(), rings[r].end());
    }
    const auto at = [&](i32 i) { return out.points[static_cast<usize>(i)]; };
    std::vector<std::vector<usize>> mine(outer.size());
    for (const usize h : inner) {
        usize best = outer.size();
        for (usize o = 0; o < outer.size(); ++o)
            if (inside(rings[outer[o]], rings[h][0]) && (best == outer.size() || areaOf(rings[outer[o]]) < areaOf(rings[outer[best]]))) best = o;
        if (best < outer.size()) mine[best].push_back(h);
    }
    for (usize o = 0; o < outer.size(); ++o) {
        std::vector<i32> loop;
        for (usize i = 0; i < rings[outer[o]].size(); ++i) loop.push_back(first[outer[o]] + static_cast<i32>(i));
        struct Hole {
            usize ring, right; // its corner furthest to the right
        };
        std::vector<Hole> left;
        for (const usize h : mine[o]) left.push_back({h, static_cast<usize>(std::ranges::max_element(rings[h], {}, &vec2::x) - rings[h].begin())});
        std::ranges::sort(left, std::greater{}, [&](const Hole& h) { return rings[h.ring][h.right].x; }); // so from each one the outline can be seen
        for (usize n = 0; n < left.size(); ++n) {
            const Ring& hole = rings[left[n].ring];
            const vec2 from = hole[left[n].right];
            std::vector<usize> order(loop.size());
            for (usize i = 0; i < order.size(); ++i) order[i] = i;
            std::ranges::sort(order, {}, [&](usize i) { return length(at(loop[i]) - from); });
            const auto clear = [&](usize i) {
                const vec2 to = at(loop[i]), before = at(loop[(i + loop.size() - 1) % loop.size()]), after = at(loop[(i + 1) % loop.size()]);
                const bool leads = cross(before, to, after) > 0.0 ? cross(to, after, from) > 0.0 && cross(before, to, from) > 0.0 : cross(to, after, from) > 0.0 || cross(before, to, from) > 0.0;
                if (!leads) return false; // not into the shape
                const auto blocks = [&](vec2 a, vec2 b) {
                    if (strictlyCross(from, to, a, b)) return true;
                    for (const vec2 p : {a, b}) // a corner right on the way
                        if (p != from && p != to && away(p, from, to) < near * 0.01f) return true;
                    return false;
                };
                for (usize k = 0; k < loop.size(); ++k)
                    if (blocks(at(loop[k]), at(loop[(k + 1) % loop.size()]))) return false;
                for (usize h = n; h < left.size(); ++h)
                    for (usize k = 0; k < rings[left[h].ring].size(); ++k)
                        if (blocks(rings[left[h].ring][k], rings[left[h].ring][(k + 1) % rings[left[h].ring].size()])) return false;
                return true;
            };
            const auto found = std::ranges::find_if(order, clear);
            if (found == order.end()) continue; // (only when the outline crosses itself)
            std::vector<i32> in;
            for (usize k = 0; k <= hole.size(); ++k) in.push_back(first[left[n].ring] + static_cast<i32>((left[n].right + k) % hole.size()));
            in.push_back(loop[*found]);
            loop.insert(loop.begin() + static_cast<std::ptrdiff_t>(*found + 1), in.begin(), in.end());
        }
        Ring corners;
        for (const i32 i : loop) corners.push_back(at(i));
        for (const i32 i : triangulate(corners)) out.triangles.push_back(loop[static_cast<usize>(i)]);
        out.outlines.push_back(std::move(loop));
    }
    out.rings = std::move(rings);
    return out;
}

bool inRegion(const ShapeRegion& region, vec2 p) {
    bool in = false;
    for (const Ring& r : region.rings) in = in != inside(r, p);
    return in;
}

std::shared_ptr<const ShapeRegion> shapeRegion(const Scene& scene, EntityId id, float tolerance, bool collision) {
    const Shape2D* s = scene.get<Shape2D>(id);
    if (!s || !s->filled || s->hole || !shapeCloses(*s)) return nullptr;
    std::vector<Ring> holes;
    for (const EntityId child : scene.children(id)) {
        const Shape2D* h = scene.get<Shape2D>(child);
        if (!h || !h->hole || !h->enabled || !shapeCloses(*h) || !scene.isActiveInHierarchy(child)) continue;
        const Transform& t = scene.transform(child);
        const mat4 in = trs(t.position, t.rotation, t.scale);
        const float scale = std::max(length(in.cols[0].xyz()), length(in.cols[1].xyz()));
        if (!(scale > 0.0f) || !std::isfinite(scale)) continue;
        Ring edge = shapeEdge(*h, tolerance / scale);
        for (vec2& p : edge) {
            const vec3 at = transformPoint(in, {p.x, p.y, 0.0f});
            p = {at.x, at.y};
        }
        if (edge.size() >= 3 && std::ranges::all_of(edge, [](vec2 p) { return std::abs(p.x) < 1e6f && std::abs(p.y) < 1e6f; })) holes.push_back(std::move(edge));
    }
    std::shared_ptr<const ShapeRegion>& kept = s->regions[collision ? 1 : 0];
    if (holes.empty()) {
        kept = nullptr;
        return nullptr;
    }
    Ring edge = shapeEdge(*s, tolerance);
    if (edge.size() < 3) return nullptr;
    if (kept && kept->from.size() == holes.size() + 1 && kept->from[0] == edge && std::equal(holes.begin(), holes.end(), kept->from.begin() + 1)) return kept;
    kept = std::make_shared<const ShapeRegion>(cutOut(std::move(edge), std::move(holes)));
    return kept;
}

} // namespace ayana::scene
