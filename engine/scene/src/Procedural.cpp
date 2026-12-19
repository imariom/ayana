#include "ayana/scene/Procedural.h"

#include "ayana/scene/Animation3D.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>

namespace ayana::scene {

using namespace math;

namespace {
constexpr vec3 kUp{0, 1, 0};

// A number from 0 to 1 for each set of inputs, always the same.
u32 mix(u32 x) {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}
float random(u32 seed, u32 a, u32 b, u32 c, u32 k) {
    return static_cast<float>(mix(seed * 0x9e3779b9u ^ mix(a * 73856093u ^ mix(b * 19349663u ^ mix(c * 83492791u ^ k)))) & 0xffffff) / 16777216.0f;
}

struct Hasher {
    u64 h = 1469598103934665603ull;
    void bytes(const void* p, usize n) {
        const auto* b = static_cast<const u8*>(p);
        for (usize i = 0; i < n; ++i) h = (h ^ b[i]) * 1099511628211ull;
    }
    template <typename T> void add(const T& v) { bytes(&v, sizeof(v)); }
    // Floats by a ten-thousandth: a matrix worked out on another machine, or read back from a file, hashes the same.
    void add(float f) { add(static_cast<i64>(std::llround(static_cast<double>(f) * 10000.0))); }
    void add(vec2 v) { add(v.x), add(v.y); }
    void add(vec3 v) { add(v.x), add(v.y), add(v.z); }
    void add(const mat4& m) {
        for (const vec4& c : m.cols) add(c.x), add(c.y), add(c.z), add(c.w);
    }
    void add(const std::string& s) {
        add(s.size());
        bytes(s.data(), s.size());
    }
};

// A point of a Catmull-Rom curve through `p`, between p[i] and p[i + 1].
vec3 curve(const std::vector<vec3>& p, usize i, float t) {
    const vec3 a = p[i > 0 ? i - 1 : i], b = p[i], c = p[i + 1], d = p[i + 2 < p.size() ? i + 2 : i + 1];
    const float t2 = t * t, t3 = t2 * t;
    return (b * 2.0f + (c - a) * t + (a * 2.0f - b * 5.0f + c * 4.0f - d) * t2 + (b * 3.0f - a - c * 3.0f + d) * t3) * 0.5f;
}

quat yawOf(float radians) { return quat::fromAxisAngle(kUp, radians); }

// On the ground below `p`, or where it is when there's none.
vec3 onGround(const Ground& ground, vec3 p, vec3* normal = nullptr) {
    if (const auto hit = ground(p + kUp * 200.0f, p - kUp * 200.0f)) {
        if (normal) *normal = hit->normal;
        return hit->point;
    }
    if (normal) *normal = kUp;
    return p;
}

std::vector<Placement> planScatter(const Scene& scene, EntityId id, const Scatter& s, const Ground& ground) {
    std::vector<Placement> out;
    const mat4 world = scene.worldMatrix(id);
    float reach = 0.5f;
    for (const ScatterRule& r : s.rules) reach = std::max(reach, r.spacing);
    // What's been placed, by cells as large as the widest spacing: only the ones around need looking at.
    std::unordered_map<u64, std::vector<std::pair<vec3, float>>> near;
    const auto key = [&](vec3 p) {
        const auto x = static_cast<i64>(std::floor(p.x / reach)), z = static_cast<i64>(std::floor(p.z / reach));
        return (static_cast<u64>(x) << 32) ^ static_cast<u64>(z & 0xffffffff);
    };
    const auto crowded = [&](vec3 p, float spacing) {
        const auto x = static_cast<i64>(std::floor(p.x / reach)), z = static_cast<i64>(std::floor(p.z / reach));
        for (i64 dz = -1; dz <= 1; ++dz)
            for (i64 dx = -1; dx <= 1; ++dx) {
                const auto it = near.find((static_cast<u64>(x + dx) << 32) ^ static_cast<u64>((z + dz) & 0xffffffff));
                if (it == near.end()) continue;
                for (const auto& [q, theirs] : it->second) {
                    const float apart = std::max(spacing, theirs);
                    if ((p.x - q.x) * (p.x - q.x) + (p.z - q.z) * (p.z - q.z) < apart * apart) return true;
                }
            }
        return false;
    };
    for (usize ri = 0; ri < s.rules.size(); ++ri) {
        const ScatterRule& r = s.rules[ri];
        if (!(r.density > 0.0f) || s.size.x <= 0.0f || s.size.y <= 0.0f) continue;
        // A jittered grid: one try in each square of 1 / density.
        const float step = 1.0f / std::sqrt(r.density);
        const auto nx = static_cast<u32>(std::ceil(s.size.x / step)), nz = static_cast<u32>(std::ceil(s.size.y / step));
        if (u64{nx} * nz > 4'000'000) continue; // too many to try
        const auto rule = static_cast<u32>(ri);
        for (u32 iz = 0; iz < nz; ++iz)
            for (u32 ix = 0; ix < nx; ++ix) {
                const vec3 local{-s.size.x * 0.5f + (static_cast<float>(ix) + random(s.seed, rule, ix, iz, 1)) * step, 0.0f,
                                 -s.size.y * 0.5f + (static_cast<float>(iz) + random(s.seed, rule, ix, iz, 2)) * step};
                if (std::abs(local.x) > s.size.x * 0.5f || std::abs(local.z) > s.size.y * 0.5f) continue;
                if (s.paintedOnly) {
                    const i32 c = scatterCell(s, local);
                    if (c < 0 || static_cast<usize>(c) >= s.painted.size() || s.painted[static_cast<usize>(c)] == 0) continue;
                }
                const vec3 at = transformPoint(world, local);
                const auto hit = ground(at + kUp * 500.0f, at - kUp * 500.0f);
                if (!hit) continue;
                const vec3 n = hit->normal.y < 0.0f ? -hit->normal : hit->normal;
                const float slope = degrees(std::acos(std::clamp(n.y, -1.0f, 1.0f)));
                if (slope < r.minSlope || slope > r.maxSlope || hit->point.y < r.minHeight || hit->point.y > r.maxHeight) continue;
                if (crowded(hit->point, r.spacing)) continue;
                near[key(hit->point)].push_back({hit->point, r.spacing});
                const float k = r.scale.x + (r.scale.y - r.scale.x) * random(s.seed, rule, ix, iz, 3);
                Placement p;
                p.name = r.name;
                p.model = r.model;
                p.mesh = r.mesh;
                p.color = r.color;
                p.scale = r.size * k;
                p.rotation = yawOf(random(s.seed, rule, ix, iz, 4) * kTwoPi);
                if (r.alignToSlope) p.rotation = turnBetween(kUp, n) * p.rotation;
                p.position = hit->point - kUp * r.sink;
                if (r.model.empty()) p.position += rotate(p.rotation, kUp) * (p.scale.y * 0.5f); // a built-in mesh is about its middle
                out.push_back(std::move(p));
            }
    }
    return out;
}

std::vector<Placement> planRoad(const Scene& scene, EntityId id, const Road& r, const Ground& ground) {
    std::vector<Placement> out;
    if (r.points.size() < 2) return out;
    const mat4 world = scene.worldMatrix(id);
    std::vector<vec3> at;
    for (const vec3 p : r.points) at.push_back(transformPoint(world, p));
    // The curve, finely, then at even steps along it.
    std::vector<vec3> fine{at.front()};
    for (usize i = 0; i + 1 < at.size(); ++i)
        for (int k = 1; k <= 24; ++k) fine.push_back(curve(at, i, static_cast<float>(k) / 24.0f));
    const float step = std::max(r.step, 0.2f);
    std::vector<vec3> even{fine.front()};
    float carried = 0.0f;
    for (usize i = 1; i < fine.size(); ++i) {
        vec3 a = fine[i - 1];
        const vec3 b = fine[i];
        float left = length(b - a);
        while (carried + left >= step) {
            const float t = (step - carried) / std::max(left, 1e-6f);
            a = a + (b - a) * t;
            left -= step - carried;
            carried = 0.0f;
            even.push_back(a);
        }
        carried += left;
    }
    if (length(even.back() - fine.back()) > step * 0.25f) even.push_back(fine.back());
    for (vec3& p : even) p = onGround(ground, p);

    const auto piece = [&](const std::string& name, vec3 a, vec3 b, vec3 size, vec3 color, float lift) {
        const vec3 way = b - a;
        const float along = length(way);
        if (along < 1e-4f) return;
        const vec3 flat{way.x, 0.0f, way.z};
        const float yaw = std::atan2(way.x, way.z), pitch = std::atan2(-way.y, std::max(length(flat), 1e-6f));
        Placement p;
        p.name = name;
        p.mesh = render::MeshId::Cube;
        p.color = color;
        p.rotation = yawOf(yaw) * quat::fromAxisAngle({1, 0, 0}, pitch);
        p.scale = {size.x, size.y, along + size.z};
        p.position = (a + b) * 0.5f + kUp * lift;
        out.push_back(std::move(p));
    };
    for (usize i = 0; i + 1 < even.size(); ++i)
        piece("Road", even[i], even[i + 1], {r.width, r.thickness, 0.06f}, r.color, r.thickness * 0.5f); // overlapping a little: no gaps at bends
    if (!r.fences) return out;

    // Posts along both sides, every so far along the road, and rails between them.
    const float spacing = std::max(r.fenceSpacing, 0.5f), height = std::max(r.fenceHeight, 0.1f);
    for (const float side : {-1.0f, 1.0f}) {
        std::vector<vec3> posts;
        float walked = 0.0f, next = 0.0f;
        for (usize i = 0; i + 1 < even.size(); ++i) {
            const vec3 a = even[i], b = even[i + 1];
            const float len = length(b - a);
            vec3 flat{b.x - a.x, 0.0f, b.z - a.z};
            flat = length(flat) > 1e-6f ? normalize(flat) : vec3{0, 0, 1};
            const vec3 right = normalize(cross(kUp, flat)) * -1.0f;
            while (next <= walked + len) {
                const vec3 on = a + (b - a) * ((next - walked) / std::max(len, 1e-6f));
                posts.push_back(onGround(ground, on + right * (side * (r.width * 0.5f + r.fenceOffset))));
                next += spacing;
            }
            walked += len;
        }
        for (usize k = 0; k < posts.size(); ++k) {
            Placement p;
            p.name = "Fence Post";
            p.color = r.fenceColor;
            if (!r.post.empty()) {
                p.model = r.post;
                p.position = posts[k];
            } else {
                p.scale = {0.12f, height, 0.12f};
                p.position = posts[k] + kUp * (height * 0.5f);
            }
            out.push_back(std::move(p));
            if (k > 0) piece("Fence Rail", posts[k - 1], posts[k], {0.05f, 0.08f, 0.0f}, r.fenceColor, height * 0.7f);
        }
    }
    return out;
}

Guid derived(const Guid& from, u32 index) {
    const auto split = [](u64 x) {
        x += 0x9e3779b97f4a7c15ull;
        x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
        x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
        return x ^ (x >> 31);
    };
    return {from.hi ^ split(index + 1ull), from.lo ^ split((u64{index} << 20) + 7ull)};
}
} // namespace

i32 scatterCell(const Scatter& s, vec3 local) {
    const auto [nx, nz] = scatterCells(s);
    const float cell = std::max(s.cell, 0.25f);
    const auto x = static_cast<i32>(std::floor((local.x + s.size.x * 0.5f) / cell)), z = static_cast<i32>(std::floor((local.z + s.size.y * 0.5f) / cell));
    if (x < 0 || z < 0 || x >= nx || z >= nz) return -1;
    return z * nx + x;
}

std::pair<i32, i32> scatterCells(const Scatter& s) {
    const float cell = std::max(s.cell, 0.25f);
    return {std::clamp(static_cast<i32>(std::ceil(s.size.x / cell)), 1, 1024), std::clamp(static_cast<i32>(std::ceil(s.size.y / cell)), 1, 1024)};
}

std::vector<Placement> plan(const Scene& scene, EntityId id, const Ground& ground) {
    if (const Scatter* s = scene.get<Scatter>(id); s && s->enabled) return planScatter(scene, id, *s, ground);
    if (const Road* r = scene.get<Road>(id); r && r->enabled) return planRoad(scene, id, *r, ground);
    return {};
}

u64 rulesHash(const Scene& scene, EntityId id) {
    Hasher h;
    const mat4 world = scene.worldMatrix(id);
    h.add(world);
    if (const Scatter* s = scene.get<Scatter>(id)) {
        h.add(s->enabled);
        h.add(s->size);
        h.add(s->seed);
        h.add(s->paintedOnly);
        h.add(s->cell);
        h.add(s->painted.size());
        h.bytes(s->painted.data(), s->painted.size());
        for (const ScatterRule& r : s->rules) {
            h.add(r.name);
            h.add(r.model);
            h.add(r.mesh);
            h.add(r.color);
            for (const float f : {r.density, r.spacing, r.minSlope, r.maxSlope, r.minHeight, r.maxHeight, r.scale.x, r.scale.y, r.sink}) h.add(f);
            h.add(r.size);
            h.add(r.alignToSlope);
        }
    }
    if (const Road* r = scene.get<Road>(id)) {
        h.add(r->enabled);
        h.add(r->points.size());
        for (const vec3 p : r->points) h.add(p);
        for (const float f : {r->width, r->thickness, r->step, r->fenceSpacing, r->fenceOffset, r->fenceHeight}) h.add(f);
        h.add(r->color);
        h.add(r->fences);
        h.add(r->fenceColor);
        h.add(r->post);
    }
    return h.h == 0 ? 1 : h.h; // 0: never built
}

bool stale(const Scene& scene, EntityId id) {
    if (const Scatter* s = scene.get<Scatter>(id)) return s->built != rulesHash(scene, id);
    if (const Road* r = scene.get<Road>(id)) return r->built != rulesHash(scene, id);
    return false;
}

usize generate(Scene& scene, EntityId id, const Ground& ground) {
    const std::vector<Placement> placed = plan(scene, id, ground);
    const std::vector<EntityId> before = scene.children(id);
    for (const EntityId c : before)
        if (scene.exists(c) && scene.has<Generated>(c)) scene.destroy(c);
    const mat4 world = scene.worldMatrix(id), toLocal = inverse(world);
    const quat turned = scene.worldRotation(id);
    const vec3 grown{length(world.cols[0].xyz()), length(world.cols[1].xyz()), length(world.cols[2].xyz())};
    const Guid owner = scene.guid(id);
    for (usize i = 0; i < placed.size(); ++i) {
        const Placement& p = placed[i];
        const EntityId e = scene.create(p.name, id, derived(owner, static_cast<u32>(i)));
        Transform& t = scene.transform(e);
        t.position = transformPoint(toLocal, p.position);
        t.rotation = normalize(conjugate(turned) * p.rotation);
        t.scale = {p.scale.x / std::max(grown.x, 1e-6f), p.scale.y / std::max(grown.y, 1e-6f), p.scale.z / std::max(grown.z, 1e-6f)};
        MeshRenderer mr;
        if (!p.model.empty()) {
            mr.model = p.model;
            mr.material.baseColor = {1, 1, 1};
        } else {
            mr.mesh = p.mesh;
            mr.material.baseColor = p.color;
            mr.material.roughness = 0.9f;
        }
        scene.set(e, mr);
        scene.set(e, Generated{static_cast<u32>(i)});
    }
    const u64 now = rulesHash(scene, id);
    if (Scatter* s = scene.get<Scatter>(id)) s->built = now;
    if (Road* r = scene.get<Road>(id)) r->built = now;
    return placed.size();
}

bool anyStale(const Scene& scene) {
    if (scene.world().count<Scatter>() == 0 && scene.world().count<Road>() == 0) return false;
    return std::ranges::any_of(scene.all(), [&](EntityId e) { return (scene.has<Scatter>(e) || scene.has<Road>(e)) && stale(scene, e); });
}

usize generateStale(Scene& scene, const Ground& ground) {
    if (scene.world().count<Scatter>() == 0 && scene.world().count<Road>() == 0) return 0;
    std::vector<EntityId> due;
    for (const EntityId e : scene.all())
        if ((scene.has<Scatter>(e) || scene.has<Road>(e)) && stale(scene, e)) due.push_back(e);
    for (const EntityId e : due) generate(scene, e, ground);
    return due.size();
}

} // namespace ayana::scene
