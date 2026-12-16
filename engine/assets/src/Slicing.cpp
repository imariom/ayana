#include "ayana/assets/Slicing.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
#include <utility>

namespace ayana::assets {

using math::vec2;

namespace {

bool visible(const ImageData& image, i32 x, i32 y) {
    return image.rgba[(static_cast<usize>(y) * image.width + static_cast<usize>(x)) * 4 + 3] != 0;
}

bool anyVisible(const ImageData& image, i32 x0, i32 y0, i32 width, i32 height) {
    for (i32 y = y0; y < y0 + height; ++y)
        for (i32 x = x0; x < x0 + width; ++x)
            if (visible(image, x, y)) return true;
    return false;
}

struct Box {
    i32 x0, y0, x1, y1; // the last pixels are inside
    bool overlaps(const Box& b) const { return x0 <= b.x1 && b.x0 <= x1 && y0 <= b.y1 && b.y0 <= y1; }
};

double turn(vec2 a, vec2 b, vec2 c) {
    return (double{b.x} - a.x) * (double{c.y} - a.y) - (double{b.y} - a.y) * (double{c.x} - a.x);
}

// Where the lines a-b and d-c meet beyond b and c: the corner that replaces b and c without cutting anything off.
bool meet(vec2 a, vec2 b, vec2 c, vec2 d, vec2& out) {
    const double ux = double{b.x} - a.x, uy = double{b.y} - a.y, vx = double{c.x} - d.x, vy = double{c.y} - d.y;
    const double cross = ux * vy - uy * vx;
    if (std::abs(cross) < 1e-9) return false;
    const double t = ((double{d.x} - a.x) * vy - (double{d.y} - a.y) * vx) / cross;
    if (t < 1.0) return false;
    out = {static_cast<float>(a.x + ux * t), static_cast<float>(a.y + uy * t)};
    return true;
}

} // namespace

std::vector<SpriteFrame> sliceGrid(const ImageData& image, const GridSlice& grid) {
    std::vector<SpriteFrame> out;
    const i32 width = static_cast<i32>(image.width), height = static_cast<i32>(image.height);
    const i32 w = std::max(1, grid.cellWidth), h = std::max(1, grid.cellHeight);
    const i32 margin = std::clamp(grid.margin, 0, std::max(width, height)), spacing = std::clamp(grid.spacing, 0, std::max(width, height));
    for (i32 y = margin; i64{y} + h <= height - margin; y += h + spacing)
        for (i32 x = margin; i64{x} + w <= width - margin; x += w + spacing)
            if (grid.keepEmpty || anyVisible(image, x, y, w, h))
                out.push_back({.x = x, .y = y, .width = w, .height = h, .pivot = grid.pivot, .name = {}, .shape = {}});
    return out;
}

std::vector<SpriteFrame> sliceGaps(const ImageData& image, i32 smallest, vec2 pivot) {
    const i32 width = static_cast<i32>(image.width), height = static_cast<i32>(image.height);
    // Each group of touching pixels (diagonals too).
    std::vector<Box> boxes;
    std::vector<bool> seen(image.rgba.size() / 4);
    std::vector<std::pair<i32, i32>> todo;
    const auto visit = [&](i32 x, i32 y) {
        if (x < 0 || y < 0 || x >= width || y >= height) return;
        const usize i = static_cast<usize>(y) * image.width + static_cast<usize>(x);
        if (seen[i] || !visible(image, x, y)) return;
        seen[i] = true;
        todo.emplace_back(x, y);
    };
    for (i32 y = 0; y < height; ++y)
        for (i32 x = 0; x < width; ++x) {
            visit(x, y);
            if (todo.empty()) continue;
            Box b{x, y, x, y};
            while (!todo.empty()) {
                const auto [px, py] = todo.back();
                todo.pop_back();
                b = {std::min(b.x0, px), std::min(b.y0, py), std::max(b.x1, px), std::max(b.y1, py)};
                for (i32 dy = -1; dy <= 1; ++dy)
                    for (i32 dx = -1; dx <= 1; ++dx) visit(px + dx, py + dy);
            }
            // Join what it overlaps; the larger box may overlap more.
            for (usize i = 0; i < boxes.size();) {
                if (!boxes[i].overlaps(b)) {
                    ++i;
                    continue;
                }
                b = {std::min(b.x0, boxes[i].x0), std::min(b.y0, boxes[i].y0), std::max(b.x1, boxes[i].x1), std::max(b.y1, boxes[i].y1)};
                boxes[i] = boxes.back();
                boxes.pop_back();
                i = 0;
            }
            boxes.push_back(b);
        }
    std::erase_if(boxes, [&](const Box& b) { return b.x1 - b.x0 + 1 < smallest && b.y1 - b.y0 + 1 < smallest; });

    // Reading order: a row is the topmost box left and those whose middle is level with it.
    std::ranges::sort(boxes, [](const Box& a, const Box& b) { return a.y0 != b.y0 ? a.y0 < b.y0 : a.x0 < b.x0; });
    std::vector<SpriteFrame> out;
    while (!boxes.empty()) {
        const Box first = boxes.front();
        const auto level = [&](const Box& b) { return (b.y0 + b.y1) / 2 <= first.y1; };
        std::vector<Box> row;
        std::ranges::copy_if(boxes, std::back_inserter(row), level);
        std::erase_if(boxes, level);
        std::ranges::sort(row, {}, &Box::x0);
        for (const Box& b : row)
            out.push_back({.x = b.x0, .y = b.y0, .width = b.x1 - b.x0 + 1, .height = b.y1 - b.y0 + 1, .pivot = pivot, .name = {}, .shape = {}});
    }
    return out;
}

std::vector<vec2> fitShape(const ImageData& image, const SpriteFrame& frame, usize maxCorners) {
    const i32 x1 = std::min(static_cast<i32>(image.width), frame.x + frame.width);
    const i32 y1 = std::min(static_cast<i32>(image.height), frame.y + frame.height);
    // Only the ends of each row of pixels can be on the outline.
    std::vector<vec2> points;
    for (i32 y = std::max(0, frame.y); y < y1; ++y) {
        i32 left = std::max(0, frame.x), right = x1 - 1;
        while (left <= right && !visible(image, left, y)) ++left;
        while (right >= left && !visible(image, right, y)) --right;
        if (left > right) continue;
        const float top = static_cast<float>(y - frame.y);
        for (const i32 x : {left, right + 1})
            for (const float v : {top, top + 1.0f}) points.push_back({static_cast<float>(x - frame.x), v});
    }
    if (points.empty()) return {};
    // The convex hull (Andrew's monotone chain).
    std::ranges::sort(points, [](vec2 a, vec2 b) { return a.x != b.x ? a.x < b.x : a.y < b.y; });
    std::vector<vec2> hull;
    for (int side = 0; side < 2; ++side) {
        const usize start = hull.size();
        for (const vec2 p : points) {
            while (hull.size() >= start + 2 && turn(hull[hull.size() - 2], hull.back(), p) <= 0.0) hull.pop_back();
            hull.push_back(p);
        }
        hull.pop_back(); // the other side starts with it
        std::ranges::reverse(points);
    }
    // Fewer corners: replace the edge whose neighbors meet closest to it, so the shape only grows. Not past the frame:
    // something standing on its bottom edge would float.
    const float width = static_cast<float>(frame.width), height = static_cast<float>(frame.height);
    while (hull.size() > std::max<usize>(maxCorners, 3)) {
        const usize n = hull.size();
        usize best = n;
        vec2 corner{};
        double least = std::numeric_limits<double>::max();
        for (usize i = 0; i < n; ++i) {
            vec2 p;
            const vec2 b = hull[i], c = hull[(i + 1) % n];
            if (!meet(hull[(i + n - 1) % n], b, c, hull[(i + 2) % n], p)) continue;
            if (p.x < 0.0f || p.y < 0.0f || p.x > width || p.y > height) continue;
            if (const double added = std::abs(turn(b, p, c)); added < least) {
                least = added;
                best = i;
                corner = p;
            }
        }
        if (best == n) break;
        hull[best] = corner;
        hull.erase(hull.begin() + static_cast<std::ptrdiff_t>((best + 1) % n));
    }
    return hull;
}

} // namespace ayana::assets
