#include "ayana/physics/Polygon.h"

#include <algorithm>
#include <cmath>

namespace ayana::physics {

using math::vec2;

namespace {

using Piece = std::vector<usize>; // corners, as indices into the outline

// Twice the area of a, b, c: positive when they turn left.
double turn(vec2 a, vec2 b, vec2 c) {
    return (double{b.x} - a.x) * (double{c.y} - a.y) - (double{b.y} - a.y) * (double{c.x} - a.x);
}

// Without repeated corners and corners on a straight line, which add nothing.
std::vector<vec2> cleaned(std::span<const vec2> outline) {
    std::vector<vec2> p(outline.begin(), outline.end());
    for (usize i = 0; p.size() >= 3 && i < p.size();) {
        const usize n = p.size();
        const vec2 a = p[(i + n - 1) % n], b = p[i], c = p[(i + 1) % n];
        const double longest = std::max(math::length(b - a), math::length(c - b));
        if (std::abs(turn(a, b, c)) <= 1e-5 * longest) { // less than 0.01 mm off the line
            p.erase(p.begin() + static_cast<std::ptrdiff_t>(i));
            i = i > 0 ? i - 1 : 0; // its neighbor may be on a line now
        } else {
            ++i;
        }
    }
    return p;
}

bool crosses(vec2 a, vec2 b, vec2 c, vec2 d) {
    const double c1 = turn(a, b, c), c2 = turn(a, b, d), d1 = turn(c, d, a), d2 = turn(c, d, b);
    return ((c1 > 0) != (c2 > 0)) && ((d1 > 0) != (d2 > 0)) && c1 != 0 && c2 != 0 && d1 != 0 && d2 != 0;
}

bool crossesItself(const std::vector<vec2>& p) {
    const usize n = p.size();
    for (usize i = 0; i < n; ++i)
        for (usize j = i + 2; j < n; ++j)
            if (!(i == 0 && j == n - 1) && crosses(p[i], p[i + 1], p[j], p[(j + 1) % n])) return true;
    return false;
}

bool convex(const std::vector<vec2>& p, const Piece& piece) {
    const usize n = piece.size();
    for (usize i = 0; i < n; ++i)
        if (turn(p[piece[i]], p[piece[(i + 1) % n]], p[piece[(i + 2) % n]]) < 0.0) return false;
    return true;
}

// Two pieces joined at an edge they share. Empty if they don't share one.
Piece joined(const Piece& a, const Piece& b) {
    for (usize i = 0; i < a.size(); ++i)
        for (usize j = 0; j < b.size(); ++j) {
            if (a[i] != b[(j + 1) % b.size()] || a[(i + 1) % a.size()] != b[j]) continue;
            Piece out;
            for (usize k = 0; k < a.size(); ++k) out.push_back(a[(i + 1 + k) % a.size()]); // round to the edge's start
            for (usize k = 2; k < b.size(); ++k) out.push_back(b[(j + k) % b.size()]);     // and b's other corners
            return out;
        }
    return {};
}

// Joins neighbors while the result stays convex: fewer pieces, and fewer seams to slide over.
std::vector<std::vector<vec2>> joinedPieces(const std::vector<vec2>& p, std::vector<Piece> pieces, usize maxCorners) {
    for (usize i = 0; i < pieces.size(); ++i)
        for (usize j = i + 1; j < pieces.size();) {
            if (pieces[i].size() + pieces[j].size() - 2 <= maxCorners)
                if (Piece both = joined(pieces[i], pieces[j]); !both.empty() && convex(p, both)) {
                    pieces[i] = std::move(both);
                    pieces.erase(pieces.begin() + static_cast<std::ptrdiff_t>(j));
                    j = i + 1; // it has new neighbors
                    continue;
                }
            ++j;
        }

    std::vector<std::vector<vec2>> out;
    for (const Piece& piece : pieces) {
        std::vector<vec2>& corners = out.emplace_back();
        for (const usize i : piece) corners.push_back(p[i]);
    }
    return out;
}

} // namespace

std::vector<std::vector<vec2>> convexPieces(std::span<const vec2> points, std::span<const i32> triangles, usize maxCorners) {
    if (!std::ranges::all_of(points, [](vec2 v) { return std::isfinite(v.x) && std::isfinite(v.y); })) return {};
    std::vector<Piece> pieces;
    for (usize i = 0; i + 2 < triangles.size(); i += 3) pieces.push_back({static_cast<usize>(triangles[i]), static_cast<usize>(triangles[i + 1]), static_cast<usize>(triangles[i + 2])});
    return joinedPieces({points.begin(), points.end()}, std::move(pieces), maxCorners);
}

std::vector<std::vector<vec2>> convexPieces(std::span<const vec2> outline, usize maxCorners) {
    if (!std::ranges::all_of(outline, [](vec2 v) { return std::isfinite(v.x) && std::isfinite(v.y); })) return {};
    std::vector<vec2> p = cleaned(outline);
    if (p.size() < 3 || crossesItself(p)) return {};
    double area = 0.0;
    for (usize i = 1; i + 1 < p.size(); ++i) area += turn(p[0], p[i], p[i + 1]);
    if (area < 0.0) std::ranges::reverse(p);

    // Cut off one corner at a time that has no other corner inside it.
    std::vector<Piece> pieces;
    Piece rest(p.size());
    for (usize i = 0; i < rest.size(); ++i) rest[i] = i;
    while (rest.size() > 3) {
        const usize n = rest.size();
        bool cut = false;
        for (usize i = 0; i < n && !cut; ++i) {
            const usize ia = rest[(i + n - 1) % n], ib = rest[i], ic = rest[(i + 1) % n];
            const vec2 a = p[ia], b = p[ib], c = p[ic];
            if (turn(a, b, c) < 0.0) continue;
            const bool empty = std::ranges::none_of(rest, [&](usize k) {
                return k != ia && k != ib && k != ic && turn(a, b, p[k]) >= 0.0 && turn(b, c, p[k]) >= 0.0 && turn(c, a, p[k]) >= 0.0;
            });
            if (!empty) continue;
            if (turn(a, b, c) > 0.0) pieces.push_back({ia, ib, ic});
            rest.erase(rest.begin() + static_cast<std::ptrdiff_t>(i));
            cut = true;
        }
        if (!cut) return {}; // it touches itself
    }
    if (turn(p[rest[0]], p[rest[1]], p[rest[2]]) > 0.0) pieces.push_back(rest);

    return joinedPieces(p, std::move(pieces), maxCorners);
}

} // namespace ayana::physics
