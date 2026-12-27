// Levels made by rules (TODO 6.7, D-380).
#include "ayana/scene/LevelPlan.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <tuple>

namespace ayana::scene {
namespace {

u64 mixed(u64 v) { // splitmix64
    v = (v ^ (v >> 30)) * 0xBF58476D1CE4E5B9ull;
    v = (v ^ (v >> 27)) * 0x94D049BB133111EBull;
    return v ^ (v >> 31);
}

constexpr i64 kOne = 1 << 16; // fixed point, 16 bits after the point

// Gradient noise at a point, in fixed point. From about -kOne to kOne.
i64 noiseAt(i64 x, i64 y, u64 seed) {
    const i64 cx = x >> 16, cy = y >> 16, fx = x & (kOne - 1), fy = y & (kOne - 1);
    const auto corner = [&](i64 dx, i64 dy) {
        static constexpr i64 kWays[8][2] = {{kOne, 0}, {-kOne, 0}, {0, kOne}, {0, -kOne}, {46341, 46341}, {-46341, 46341}, {46341, -46341}, {-46341, -46341}};
        const u64 h = mixed(mixed(static_cast<u64>(cx + dx) + 0x9E3779B97F4A7C15ull * seed) ^ static_cast<u64>(cy + dy));
        const auto& way = kWays[h >> 61];
        return (way[0] * (fx - dx * kOne) + way[1] * (fy - dy * kOne)) >> 16;
    };
    const auto ease = [](i64 t) { // 6t^5 - 15t^4 + 10t^3
        const i64 t3 = (((t * t) >> 16) * t) >> 16;
        return (t3 * (((t * (6 * t - 15 * kOne)) >> 16) + 10 * kOne)) >> 16;
    };
    const auto between = [](i64 a, i64 b, i64 t) { return a + (((b - a) * t) >> 16); };
    const i64 u = ease(fx), v = ease(fy);
    return between(between(corner(0, 0), corner(1, 0), u), between(corner(0, 1), corner(1, 1), u), v) * 3 / 2; // it reaches about 0.7
}

struct Picture {
    i32 width = 0, height = 0;
    std::vector<char> marks; // row by row from the bottom
    char get(i32 x, i32 y) const { return marks[static_cast<usize>(y * width + x)]; }
    bool operator==(const Picture&) const = default;
};

Picture pictureOf(std::string_view text) {
    std::vector<std::string_view> rows;
    while (true) {
        const usize end = text.find_first_of("/\n");
        std::string_view row = text.substr(0, end);
        if (row.ends_with('\r')) row.remove_suffix(1);
        rows.push_back(row);
        if (end == std::string_view::npos) break;
        text.remove_prefix(end + 1);
    }
    while (rows.size() > 1 && rows.back().empty()) rows.pop_back(); // Lua's [[ ]] and C#'s """ often leave one
    Picture p;
    p.height = static_cast<i32>(rows.size());
    for (const std::string_view row : rows) p.width = std::max(p.width, static_cast<i32>(row.size()));
    for (usize y = rows.size(); y-- > 0;)
        for (i32 x = 0; x < p.width; ++x) p.marks.push_back(static_cast<usize>(x) < rows[y].size() ? rows[y][static_cast<usize>(x)] : '?');
    return p;
}

Picture turned(const Picture& p) { // a quarter to the left
    Picture t{p.height, p.width, std::vector<char>(p.marks.size())};
    for (i32 y = 0; y < p.height; ++y)
        for (i32 x = 0; x < p.width; ++x) t.marks[static_cast<usize>(x * t.width + (p.height - 1 - y))] = p.get(x, y);
    return t;
}
Picture mirrored(const Picture& p) {
    Picture m = p;
    for (i32 y = 0; y < p.height; ++y)
        for (i32 x = 0; x < p.width; ++x) m.marks[static_cast<usize>(y * p.width + x)] = p.get(p.width - 1 - x, y);
    return m;
}

constexpr std::array<PlanCell, 4> kSides{{{1, 0}, {0, 1}, {-1, 0}, {0, -1}}};

} // namespace

PlanRandom::PlanRandom(u64 seed) : m_state(mixed(seed + 0x9E3779B97F4A7C15ull)) {}
u64 PlanRandom::next() { return mixed(m_state += 0x9E3779B97F4A7C15ull); }
i32 PlanRandom::whole(i32 lowest, i32 highest) {
    if (lowest > highest) std::swap(lowest, highest);
    const u64 many = static_cast<u64>(static_cast<i64>(highest) - lowest) + 1; // at most 2^32
    return static_cast<i32>(lowest + static_cast<i64>(((next() >> 32) * many) >> 32));
}

float planNoise(double x, double y, i32 seed, float size, i32 detail) {
    const double scale = 65536.0 / std::clamp(std::isfinite(size) ? static_cast<double>(size) : 1.0, 0.01, 1e6);
    const auto fixed = [&](double v) { // the one place where fractions come in: a single product, rounded the same way everywhere
        const double f = std::isfinite(v) ? std::floor(v * scale) : 0.0;
        return static_cast<i64>(std::clamp(f, -1e15, 1e15));
    };
    const i64 px = fixed(x), py = fixed(y);
    i64 sum = 0, whole = 0;
    detail = std::clamp(detail, 1, 8);
    for (i32 i = 0; i < detail; ++i) {
        const i64 strength = i64{256} >> i;
        sum += strength * noiseAt(px * (i64{1} << i), py * (i64{1} << i), mixed(static_cast<u64>(static_cast<i64>(seed)) * 8 + static_cast<u64>(i)));
        whole += strength;
    }
    return static_cast<float>(std::clamp<i64>(sum / whole + kOne, 0, 2 * kOne)) / static_cast<float>(2 * kOne);
}

LevelPlan::LevelPlan(i32 width, i32 height, i32 seed, char fill)
    : m_width(std::max(width, 1)), m_height(std::max(height, 1)), m_random(static_cast<u64>(static_cast<i64>(seed))) {
    if (i64{m_width} * m_height > kMostCells) m_width = m_height = 1;
    m_cells.assign(static_cast<usize>(m_width) * static_cast<usize>(m_height), fill);
}

void LevelPlan::carve(i32 x, i32 y, i32 wide, char mark) { // `wide` cells each way from it, up and to the right, inside a border of 1
    for (i32 dy = 0; dy < wide; ++dy)
        for (i32 dx = 0; dx < wide; ++dx)
            if (const i32 cx = x + dx, cy = y + dy; cx > 0 && cy > 0 && cx < m_width - 1 && cy < m_height - 1 && solid(get(cx, cy))) set(cx, cy, mark);
}

i32 LevelPlan::makeRooms(i32 most, i32 smallest, i32 largest, i32 corridor, float loops) {
    smallest = std::clamp(smallest, 1, 1024);
    largest = std::clamp(largest, smallest, 1024);
    corridor = std::clamp(corridor, 1, 16);
    most = std::clamp(most, 0, 4096);
    const usize before = m_rooms.size();
    for (i32 tries = most * 30; tries > 0 && m_rooms.size() - before < static_cast<usize>(most); --tries) {
        PlanRoom r;
        r.width = m_random.whole(smallest, largest);
        r.height = m_random.whole(smallest, largest);
        if (r.width > m_width - 2 || r.height > m_height - 2) continue;
        r.x = m_random.whole(1, m_width - 1 - r.width);
        r.y = m_random.whole(1, m_height - 1 - r.height);
        const bool free = std::ranges::none_of(m_rooms, [&](const PlanRoom& o) { // a wall and a cell between two
            return r.x < o.x + o.width + 2 && o.x < r.x + r.width + 2 && r.y < o.y + o.height + 2 && o.y < r.y + r.height + 2;
        });
        if (free) m_rooms.push_back(r);
    }
    const usize n = m_rooms.size();
    for (usize i = before; i < n; ++i)
        for (i32 y = 0; y < m_rooms[i].height; ++y)
            for (i32 x = 0; x < m_rooms[i].width; ++x) set(m_rooms[i].x + x, m_rooms[i].y + y, kFloor);

    const auto middle = [&](usize i) { return PlanCell{m_rooms[i].x + (m_rooms[i].width - corridor) / 2, m_rooms[i].y + (m_rooms[i].height - corridor) / 2}; };
    const auto apart = [&](usize a, usize b) { return std::abs(middle(a).first - middle(b).first) + std::abs(middle(a).second - middle(b).second); };
    const auto dig = [&](usize a, usize b) { // along one way, then the other
        auto [x, y] = middle(a);
        const auto [tx, ty] = middle(b);
        const bool across = (m_random.next() >> 63) != 0;
        for (i32 leg = 0; leg < 2; ++leg) {
            const bool sideways = (leg == 0) == across;
            i32& at = sideways ? x : y;
            const i32 to = sideways ? tx : ty;
            while (at != to) {
                at += at < to ? 1 : -1;
                carve(x, y, corridor, kCorridor);
            }
        }
    };
    // Each room to the nearest one that's joined already (Prim's tree), then a few more.
    if (n < 2) return static_cast<i32>(n - before);
    std::vector<i32> near(n, std::numeric_limits<i32>::max());
    std::vector<usize> to(n, 0);
    std::vector<bool> joined(n, false);
    joined[0] = true;
    for (usize i = 1; i < n; ++i) near[i] = apart(0, i);
    std::vector<std::pair<usize, usize>> ways;
    for (usize k = 1; k < n; ++k) {
        usize best = n;
        for (usize i = 0; i < n; ++i)
            if (!joined[i] && (best == n || near[i] < near[best])) best = i;
        joined[best] = true;
        ways.push_back({to[best], best});
        for (usize i = 0; i < n; ++i)
            if (const i32 d = joined[i] ? 0 : apart(best, i); !joined[i] && d < near[i]) near[i] = d, to[i] = best;
    }
    for (const auto& [a, b] : ways) dig(a, b);
    for (usize i = 0; i < n; ++i) {
        if (!m_random.chance(loops)) continue;
        usize best = n; // the nearest it has no corridor to
        for (usize j = 0; j < n; ++j)
            if (j != i && (best == n || apart(i, j) < apart(i, best)) &&
                std::ranges::none_of(ways, [&](const auto& w) { return (w.first == i && w.second == j) || (w.first == j && w.second == i); }))
                best = j;
        if (best == n) continue;
        ways.push_back({i, best});
        dig(i, best);
    }
    return static_cast<i32>(n - before);
}

void LevelPlan::makeCaves(float open, i32 smooth) {
    for (i32 y = 0; y < m_height; ++y)
        for (i32 x = 0; x < m_width; ++x) {
            const bool edge = x == 0 || y == 0 || x == m_width - 1 || y == m_height - 1;
            m_cells[at(x, y)] = !m_random.chance(open) || edge ? kSolid : kFloor;
        }
    std::vector<char> next = m_cells;
    for (i32 round = std::clamp(smooth, 0, 50); round > 0; --round) {
        for (i32 y = 1; y < m_height - 1; ++y)
            for (i32 x = 1; x < m_width - 1; ++x) {
                i32 walls = 0;
                for (i32 dy = -1; dy <= 1; ++dy)
                    for (i32 dx = -1; dx <= 1; ++dx) walls += m_cells[at(x + dx, y + dy)] == kSolid;
                next[at(x, y)] = walls >= 5 ? kSolid : kFloor;
            }
        m_cells.swap(next);
    }
}

void LevelPlan::makeNoise(char mark, float above, float size, i32 detail, std::optional<char> over) {
    const i32 seed = m_random.whole(std::numeric_limits<i32>::min(), std::numeric_limits<i32>::max()); // another each time
    for (i32 y = 0; y < m_height; ++y)
        for (i32 x = 0; x < m_width; ++x)
            if ((!over || m_cells[at(x, y)] == *over) && planNoise(x, y, seed, size, detail) >= above) m_cells[at(x, y)] = mark;
}

std::vector<i32> LevelPlan::steps(const std::vector<PlanCell>& from) const {
    std::vector<i32> far(m_cells.size(), -1);
    std::vector<PlanCell> queue;
    for (const auto& [x, y] : from)
        if (inside(x, y) && !solid(get(x, y)) && far[at(x, y)] < 0) far[at(x, y)] = 0, queue.push_back({x, y});
    for (usize i = 0; i < queue.size(); ++i) {
        const auto [x, y] = queue[i];
        for (const auto& [dx, dy] : kSides)
            if (inside(x + dx, y + dy) && !solid(get(x + dx, y + dy)) && far[at(x + dx, y + dy)] < 0) {
                far[at(x + dx, y + dy)] = far[at(x, y)] + 1;
                queue.push_back({x + dx, y + dy});
            }
    }
    return far;
}

i32 LevelPlan::connect(char mark, i32 smallest) {
    // The parts, by a number for each cell.
    std::vector<i32> part(m_cells.size(), -1);
    std::vector<std::vector<PlanCell>> parts;
    for (i32 y = 0; y < m_height; ++y)
        for (i32 x = 0; x < m_width; ++x) {
            if (part[at(x, y)] >= 0 || solid(get(x, y))) continue;
            const i32 number = static_cast<i32>(parts.size());
            std::vector<PlanCell> cells{{x, y}};
            part[at(x, y)] = number;
            for (usize i = 0; i < cells.size(); ++i)
                for (const auto& [dx, dy] : kSides)
                    if (const i32 cx = cells[i].first + dx, cy = cells[i].second + dy; inside(cx, cy) && !solid(get(cx, cy)) && part[at(cx, cy)] < 0) {
                        part[at(cx, cy)] = number;
                        cells.push_back({cx, cy});
                    }
            if (static_cast<i32>(cells.size()) < smallest) { // too small to keep
                for (const auto& [cx, cy] : cells) set(cx, cy, kSolid);
                for (const auto& [cx, cy] : cells) part[at(cx, cy)] = -1;
                continue;
            }
            parts.push_back(std::move(cells));
        }
    if (parts.size() < 2) return 0;
    // All parts grow through the rock at once, a cell at a time. Where two meet there's a short way between them; of those, the shortest that
    // join everything are dug (Kruskal's tree).
    std::vector<i32> owner = part, far(m_cells.size(), 0), came(m_cells.size(), -1);
    std::vector<PlanCell> queue;
    for (const std::vector<PlanCell>& cells : parts) queue.insert(queue.end(), cells.begin(), cells.end());
    struct Way {
        i32 length;
        usize a, b; // the two cells that meet
    };
    std::vector<Way> ways;
    for (usize i = 0; i < queue.size(); ++i) {
        const auto [x, y] = queue[i];
        const usize here = at(x, y);
        for (const auto& [dx, dy] : kSides) {
            const i32 cx = x + dx, cy = y + dy;
            if (cx < 1 || cy < 1 || cx >= m_width - 1 || cy >= m_height - 1) continue; // the border stays
            const usize there = at(cx, cy);
            if (owner[there] < 0) {
                owner[there] = owner[here];
                far[there] = far[here] + 1;
                came[there] = static_cast<i32>(here);
                queue.push_back({cx, cy});
            } else if (owner[there] != owner[here]) {
                ways.push_back({far[here] + far[there], here, there});
            }
        }
    }
    std::ranges::sort(ways, [](const Way& u, const Way& v) { return std::tie(u.length, u.a, u.b) < std::tie(v.length, v.a, v.b); });
    std::vector<i32> group(parts.size());
    for (usize i = 0; i < group.size(); ++i) group[i] = static_cast<i32>(i);
    const auto groupOf = [&](i32 p) {
        while (group[static_cast<usize>(p)] != p) p = group[static_cast<usize>(p)] = group[static_cast<usize>(group[static_cast<usize>(p)])];
        return p;
    };
    i32 count = 0;
    for (const Way& way : ways) {
        const i32 a = groupOf(owner[way.a]), b = groupOf(owner[way.b]);
        if (a == b) continue;
        group[static_cast<usize>(a)] = b;
        ++count;
        for (const usize end : {way.a, way.b})
            for (i32 c = static_cast<i32>(end); c >= 0 && solid(m_cells[static_cast<usize>(c)]); c = came[static_cast<usize>(c)]) m_cells[static_cast<usize>(c)] = mark;
    }
    return count;
}

i32 LevelPlan::replace(std::string_view find, std::string_view put, float chance, i32 most, bool turn, std::string* error) {
    std::vector<std::pair<Picture, Picture>> ways{{pictureOf(find), pictureOf(put)}};
    const auto fail = [&](const char* why) {
        if (error) *error = why;
        return 0;
    };
    if (ways[0].first.width == 0) return fail("there's nothing to find");
    if (ways[0].first.width != ways[0].second.width || ways[0].first.height != ways[0].second.height) return fail("the two pictures have to be of the same size");
    if (turn)
        for (i32 i = 1; i < 8; ++i) {
            const auto& from = i == 4 ? ways[0] : ways.back();
            auto next = i == 4 ? std::pair{mirrored(from.first), mirrored(from.second)} : std::pair{turned(from.first), turned(from.second)};
            ways.push_back(std::move(next));
        }
    std::vector<std::pair<Picture, Picture>> different; // one that looks the same turned is there once
    for (auto& way : ways)
        if (std::ranges::find(different, way) == different.end()) different.push_back(std::move(way));

    struct Place {
        i32 x, y;
        u32 way;
    };
    std::vector<Place> places;
    for (i32 y = 0; y < m_height; ++y)
        for (i32 x = 0; x < m_width; ++x)
            for (u32 w = 0; w < different.size(); ++w) {
                const Picture& p = different[w].first;
                bool fits = x + p.width <= m_width && y + p.height <= m_height;
                for (i32 py = 0; py < p.height && fits; ++py)
                    for (i32 px = 0; px < p.width && fits; ++px) fits = p.get(px, py) == '?' || p.get(px, py) == m_cells[at(x + px, y + py)];
                if (fits) places.push_back({x, y, w});
            }
    for (usize i = places.size(); i > 1; --i) std::swap(places[i - 1], places[static_cast<usize>(m_random.whole(0, static_cast<i32>(i - 1)))]);
    std::vector<bool> changed(m_cells.size(), false);
    i32 count = 0;
    for (const Place& at0 : places) {
        if (most > 0 && count >= most) break;
        const auto& [from, to] = different[at0.way];
        bool untouched = true;
        for (i32 py = 0; py < from.height && untouched; ++py)
            for (i32 px = 0; px < from.width && untouched; ++px) untouched = (from.get(px, py) == '?' && to.get(px, py) == '?') || !changed[at(at0.x + px, at0.y + py)];
        if (!untouched || !m_random.chance(chance)) continue;
        for (i32 py = 0; py < to.height; ++py)
            for (i32 px = 0; px < to.width; ++px)
                if (const char mark = to.get(px, py); mark != '?') {
                    m_cells[at(at0.x + px, at0.y + py)] = mark;
                    changed[at(at0.x + px, at0.y + py)] = true;
                }
        ++count;
    }
    return count;
}

void LevelPlan::write(i32 x, i32 y, std::string_view picture) {
    const Picture p = pictureOf(picture);
    for (i32 py = 0; py < p.height; ++py)
        for (i32 px = 0; px < p.width; ++px)
            if (const char mark = p.get(px, py); mark != '?')
                if (const i64 cx = i64{x} + px, cy = i64{y} + py; cx >= 0 && cy >= 0 && cx < m_width && cy < m_height) set(static_cast<i32>(cx), static_cast<i32>(cy), mark);
}

std::string LevelPlan::text() const {
    std::string out;
    for (i32 y = m_height; y-- > 0;) {
        out.append(m_cells.data() + at(0, y), static_cast<usize>(m_width));
        if (y > 0) out += '\n';
    }
    return out;
}

i32 LevelPlan::count(char mark) const { return static_cast<i32>(std::ranges::count(m_cells, mark)); }

std::optional<PlanCell> LevelPlan::pick(char mark) {
    const i32 n = count(mark);
    if (n == 0) return std::nullopt;
    i32 left = m_random.whole(1, n);
    for (usize i = 0; i < m_cells.size(); ++i)
        if (m_cells[i] == mark && --left == 0) return PlanCell{static_cast<i32>(i) % m_width, static_cast<i32>(i) / m_width};
    return std::nullopt;
}

std::optional<PlanCell> LevelPlan::farthest(i32 x, i32 y, char mark) const {
    const std::vector<i32> far = steps({{x, y}});
    std::optional<PlanCell> best;
    i32 most = 0;
    for (usize i = 0; i < far.size(); ++i)
        if (m_cells[i] == mark && far[i] > most) most = far[i], best = PlanCell{static_cast<i32>(i) % m_width, static_cast<i32>(i) / m_width};
    return best;
}

} // namespace ayana::scene
