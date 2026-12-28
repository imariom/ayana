#include "ayana/scene/Navigation.h"

#include "ayana/core/Profile.h"

#include <DetourCommon.h>
#include <DetourCrowd.h>
#include <DetourNavMesh.h>
#include <DetourNavMeshBuilder.h>
#include <DetourNavMeshQuery.h>
#include <Recast.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>

namespace ayana::scene {

using math::vec3;

namespace {

constexpr char kMagic[8] = {'A', 'Y', 'N', 'A', 'V', '0', '0', '1'}; // the number: raised when the format changes
constexpr int kTile = 64;                                             // cells along a tile's side

template <auto Free>
struct Freed {
    template <typename T>
    void operator()(T* p) const { Free(p); }
};
template <typename T, auto Free>
using Owned = std::unique_ptr<T, Freed<Free>>;

const float* f(const vec3& v) { return &v.x; }
vec3 v3(const float* p) { return {p[0], p[1], p[2]}; }

// One square tile of the mesh, or nothing when there's nowhere to walk in it.
struct TileData {
    unsigned char* data = nullptr;
    int size = 0;
};
TileData makeTile(rcContext& ctx, rcConfig cfg, int tx, int ty, const float* origin, const std::vector<float>& corners, const std::vector<int>& triangles, const NavigationMesh& s) {
    const float side = static_cast<float>(cfg.tileSize) * cfg.cs, rim = static_cast<float>(cfg.borderSize) * cfg.cs;
    cfg.bmin[0] = origin[0] + static_cast<float>(tx) * side - rim;
    cfg.bmin[2] = origin[2] + static_cast<float>(ty) * side - rim;
    cfg.bmax[0] = origin[0] + static_cast<float>(tx + 1) * side + rim;
    cfg.bmax[2] = origin[2] + static_cast<float>(ty + 1) * side + rim;
    const int count = static_cast<int>(triangles.size() / 3), points = static_cast<int>(corners.size() / 3);
    const Owned<rcHeightfield, rcFreeHeightField> solid(rcAllocHeightfield());
    if (!solid || !rcCreateHeightfield(&ctx, *solid, cfg.width, cfg.height, cfg.bmin, cfg.bmax, cfg.cs, cfg.ch)) return {};
    std::vector<unsigned char> areas(static_cast<usize>(count), 0);
    rcMarkWalkableTriangles(&ctx, cfg.walkableSlopeAngle, corners.data(), points, triangles.data(), count, areas.data());
    if (!rcRasterizeTriangles(&ctx, corners.data(), points, triangles.data(), areas.data(), count, *solid, cfg.walkableClimb)) return {};
    rcFilterLowHangingWalkableObstacles(&ctx, cfg.walkableClimb, *solid);
    // A cell of a slope isn't a ledge, although its sides are further apart than a low step.
    const int slope = static_cast<int>(std::ceil(2.0f * cfg.cs * std::tan(math::radians(cfg.walkableSlopeAngle)) / cfg.ch)) + 1;
    rcFilterLedgeSpans(&ctx, cfg.walkableHeight, std::max(cfg.walkableClimb, std::min(slope, 1000)), *solid);
    rcFilterWalkableLowHeightSpans(&ctx, cfg.walkableHeight, *solid);
    const Owned<rcCompactHeightfield, rcFreeCompactHeightfield> open(rcAllocCompactHeightfield());
    if (!open || !rcBuildCompactHeightfield(&ctx, cfg.walkableHeight, cfg.walkableClimb, *solid, *open) || open->spanCount == 0) return {};
    if (!rcErodeWalkableArea(&ctx, cfg.walkableRadius, *open) || !rcBuildDistanceField(&ctx, *open) ||
        !rcBuildRegions(&ctx, *open, cfg.borderSize, cfg.minRegionArea, cfg.mergeRegionArea)) return {};
    const Owned<rcContourSet, rcFreeContourSet> contours(rcAllocContourSet());
    if (!contours || !rcBuildContours(&ctx, *open, cfg.maxSimplificationError, cfg.maxEdgeLen, *contours) || contours->nconts == 0) return {};
    const Owned<rcPolyMesh, rcFreePolyMesh> mesh(rcAllocPolyMesh());
    if (!mesh || !rcBuildPolyMesh(&ctx, *contours, cfg.maxVertsPerPoly, *mesh) || mesh->npolys == 0) return {};
    const Owned<rcPolyMeshDetail, rcFreePolyMeshDetail> detail(rcAllocPolyMeshDetail());
    if (!detail || !rcBuildPolyMeshDetail(&ctx, *mesh, *open, cfg.detailSampleDist, cfg.detailSampleMaxError, *detail)) return {};
    for (int i = 0; i < mesh->npolys; ++i) mesh->flags[i] = 1;

    dtNavMeshCreateParams p{};
    p.verts = mesh->verts;
    p.vertCount = mesh->nverts;
    p.polys = mesh->polys;
    p.polyAreas = mesh->areas;
    p.polyFlags = mesh->flags;
    p.polyCount = mesh->npolys;
    p.nvp = mesh->nvp;
    p.detailMeshes = detail->meshes;
    p.detailVerts = detail->verts;
    p.detailVertsCount = detail->nverts;
    p.detailTris = detail->tris;
    p.detailTriCount = detail->ntris;
    p.walkableHeight = s.agentHeight;
    p.walkableRadius = s.agentRadius;
    p.walkableClimb = s.stepHeight;
    p.tileX = tx;
    p.tileY = ty;
    rcVcopy(p.bmin, mesh->bmin);
    rcVcopy(p.bmax, mesh->bmax);
    p.cs = cfg.cs;
    p.ch = cfg.ch;
    p.buildBvTree = true;
    TileData out;
    if (mesh->nverts >= 0xffff || !dtCreateNavMeshData(&p, &out.data, &out.size)) return {};
    return out;
}

template <typename T>
void put(std::vector<u8>& out, const T& value) {
    const auto* p = reinterpret_cast<const u8*>(&value);
    out.insert(out.end(), p, p + sizeof(T));
}
template <typename T>
bool take(std::span<const u8>& in, T& value) {
    if (in.size() < sizeof(T)) return false;
    std::memcpy(&value, in.data(), sizeof(T));
    in = in.subspan(sizeof(T));
    return true;
}

} // namespace

std::vector<u8> buildNavMesh(std::span<const vec3> triangles, const NavigationMesh& s, vec3 middle, std::string* error) {
    AYANA_PROFILE_SCOPE("Build a navigation mesh");
    const auto no = [&](const char* why) {
        if (error) *error = why;
        return std::vector<u8>{};
    };
    vec3 low{1e30f, 1e30f, 1e30f}, high{-1e30f, -1e30f, -1e30f};
    for (const vec3 v : triangles) {
        low = math::min(low, v);
        high = math::max(high, v);
    }
    if (triangles.size() < 3) return no("there are no 3D colliders that stand still");
    if (s.area.x > 0.0f && s.area.y > 0.0f && s.area.z > 0.0f) {
        low = math::max(low, middle - s.area * 0.5f);
        high = math::min(high, middle + s.area * 0.5f);
        if (low.x >= high.x || low.z >= high.z || low.y > high.y) return no("its area has no 3D colliders in it");
    }
    rcConfig cfg{};
    cfg.cs = std::clamp(s.cellSize, 0.02f, 10.0f);
    cfg.ch = cfg.cs * 0.25f; // fine: what's measured in these gets rounded
    cfg.walkableSlopeAngle = std::clamp(s.maxSlope, 0.0f, 89.0f);
    cfg.walkableHeight = std::max(3, static_cast<int>(std::ceil(s.agentHeight / cfg.ch)));
    cfg.walkableClimb = std::max(0, static_cast<int>(std::floor(s.stepHeight / cfg.ch + 1e-3f)));
    cfg.walkableRadius = std::max(0, static_cast<int>(std::ceil(s.agentRadius / cfg.cs - 1e-3f)));
    cfg.maxEdgeLen = static_cast<int>(12.0f / cfg.cs);
    cfg.maxSimplificationError = 0.7f;
    cfg.minRegionArea = 8 * 8;
    cfg.mergeRegionArea = 20 * 20;
    cfg.maxVertsPerPoly = 6;
    cfg.tileSize = kTile;
    cfg.borderSize = cfg.walkableRadius + 3;
    cfg.width = cfg.height = cfg.tileSize + cfg.borderSize * 2;
    cfg.detailSampleDist = cfg.cs * 6.0f;
    cfg.detailSampleMaxError = cfg.ch * 2.0f;
    cfg.bmin[1] = low.y - 0.5f;
    cfg.bmax[1] = high.y + s.agentHeight + 0.5f;
    const float side = static_cast<float>(kTile) * cfg.cs, origin[3] = {low.x, low.y, low.z};
    const double across = std::ceil(static_cast<double>(high.x - low.x) / side), along = std::ceil(static_cast<double>(high.z - low.z) / side);
    if (across * along > 16384.0) return no("the level is too large for cells of this size: make them larger, or set an area");
    const int tw = std::max(1, static_cast<int>(across)), th = std::max(1, static_cast<int>(along));

    // Which triangles each tile, with its rim, has to look at.
    const float rim = static_cast<float>(cfg.borderSize) * cfg.cs;
    std::vector<std::vector<u32>> in(static_cast<usize>(tw) * static_cast<usize>(th));
    for (u32 t = 0; t + 2 < triangles.size(); t += 3) {
        const vec3 a = triangles[t], b = triangles[t + 1], c = triangles[t + 2], lo = math::min(a, math::min(b, c)), hi = math::max(a, math::max(b, c));
        const auto cell = [&](float v, float from, int most) { return std::clamp(static_cast<int>(std::floor((v - from) / side)), -1, most); };
        for (int y = std::max(0, cell(lo.z - rim, low.z, th)); y <= std::min(th - 1, cell(hi.z + rim, low.z, th)); ++y)
            for (int x = std::max(0, cell(lo.x - rim, low.x, tw)); x <= std::min(tw - 1, cell(hi.x + rim, low.x, tw)); ++x)
                in[static_cast<usize>(y) * static_cast<usize>(tw) + static_cast<usize>(x)].push_back(t);
    }
    dtNavMeshParams params{};
    rcVcopy(params.orig, origin);
    params.tileWidth = params.tileHeight = side;
    const int tileBits = std::min(14, std::bit_width(static_cast<unsigned>(tw * th)));
    params.maxTiles = 1 << tileBits;
    params.maxPolys = 1 << (22 - tileBits);

    std::vector<u8> out(std::begin(kMagic), std::end(kMagic));
    put(out, params);
    const usize countAt = out.size();
    u32 count = 0;
    put(out, count);
    rcContext ctx(false);
    for (int y = 0; y < th; ++y)
        for (int x = 0; x < tw; ++x) {
            std::vector<float> corners;
            std::vector<int> order;
            for (const u32 t : in[static_cast<usize>(y) * static_cast<usize>(tw) + static_cast<usize>(x)])
                for (u32 k = 0; k < 3; ++k) {
                    order.push_back(static_cast<int>(corners.size() / 3));
                    corners.insert(corners.end(), {triangles[t + k].x, triangles[t + k].y, triangles[t + k].z});
                }
            if (order.empty()) continue;
            const TileData tile = makeTile(ctx, cfg, x, y, origin, corners, order, s);
            if (!tile.data) continue;
            put(out, static_cast<u32>(tile.size));
            out.insert(out.end(), tile.data, tile.data + tile.size);
            dtFree(tile.data);
            ++count;
        }
    if (count == 0) return no("there's nowhere that a walker of this size could stand");
    std::memcpy(out.data() + countAt, &count, sizeof(count));
    return out;
}

namespace {

class Map final : public NavMap {
public:
    bool open(std::span<const u8> file, std::string& error) {
        if (file.size() < sizeof(kMagic) || std::memcmp(file.data(), kMagic, sizeof(kMagic)) != 0) return error = "it isn't a navigation mesh, or one of another version: build it again", false;
        file = file.subspan(sizeof(kMagic));
        dtNavMeshParams params{};
        u32 count = 0;
        m_mesh.reset(dtAllocNavMesh());
        if (!take(file, params) || !take(file, count) || !m_mesh || dtStatusFailed(m_mesh->init(&params))) return error = "it's damaged: build it again", false;
        for (u32 i = 0; i < count; ++i) {
            u32 size = 0;
            if (!take(file, size) || size > file.size() || size < sizeof(dtMeshHeader)) return error = "it's damaged: build it again", false;
            auto* data = static_cast<unsigned char*>(dtAlloc(size, DT_ALLOC_PERM));
            std::memcpy(data, file.data(), size);
            if (dtStatusFailed(m_mesh->addTile(data, static_cast<int>(size), DT_TILE_FREE_DATA, 0, nullptr))) {
                dtFree(data);
                return error = "it's damaged: build it again", false;
            }
            const auto* head = reinterpret_cast<const dtMeshHeader*>(data);
            m_radius = head->walkableRadius;
            m_reach[1] = std::max(m_reach[1], head->walkableHeight);
            file = file.subspan(size);
        }
        m_reach[0] = m_reach[2] = std::max(1.0f, m_radius * 3.0f);
        m_query.reset(dtAllocNavMeshQuery());
        return m_query && dtStatusSucceed(m_query->init(m_mesh.get(), 4096));
    }

    std::vector<vec3> path(vec3 from, vec3 to) const override {
        dtPolyRef a = 0, b = 0;
        float start[3], end[3];
        if (!find(from, a, start) || !find(to, b, end)) return {};
        dtPolyRef way[1024];
        int count = 0;
        if (dtStatusFailed(m_query->findPath(a, b, start, end, &m_filter, way, &count, 1024)) || count == 0 || way[count - 1] != b) return {};
        float corners[512 * 3];
        int n = 0;
        if (dtStatusFailed(m_query->findStraightPath(start, end, way, count, corners, nullptr, nullptr, &n, 512))) return {};
        std::vector<vec3> out;
        for (int i = 1; i < n; ++i) out.push_back(v3(&corners[i * 3]));
        if (out.empty()) out.push_back(v3(end)); // it's there already
        return out;
    }

    std::optional<vec3> nearest(vec3 point) const override {
        dtPolyRef ref = 0;
        float at[3];
        return find(point, ref, at) ? std::optional(v3(at)) : std::nullopt;
    }

    std::vector<vec3> triangles() const override {
        std::vector<vec3> out;
        const dtNavMesh& mesh = *m_mesh;
        for (int i = 0; i < mesh.getMaxTiles(); ++i) {
            const dtMeshTile* tile = mesh.getTile(i);
            if (!tile || !tile->header) continue;
            for (int p = 0; p < tile->header->polyCount; ++p) {
                const dtPoly& poly = tile->polys[p];
                const dtPolyDetail& d = tile->detailMeshes[p];
                for (unsigned char t = 0; t < d.triCount; ++t) {
                    const unsigned char* corner = &tile->detailTris[(d.triBase + t) * 4];
                    for (int k = 0; k < 3; ++k)
                        out.push_back(v3(corner[k] < poly.vertCount ? &tile->verts[poly.verts[corner[k]] * 3] : &tile->detailVerts[(d.vertBase + corner[k] - poly.vertCount) * 3]));
                }
            }
        }
        return out;
    }

    std::vector<Edge> edges() const override {
        std::vector<Edge> out;
        const dtNavMesh& mesh = *m_mesh;
        for (int i = 0; i < mesh.getMaxTiles(); ++i) {
            const dtMeshTile* tile = mesh.getTile(i);
            if (!tile || !tile->header) continue;
            for (int p = 0; p < tile->header->polyCount; ++p) {
                const dtPoly& poly = tile->polys[p];
                for (int k = 0; k < poly.vertCount; ++k) {
                    const unsigned short next = poly.neis[k];
                    bool wall = next == 0;
                    if (next & DT_EXT_LINK) { // a tile's side: a wall unless it leads on
                        wall = true;
                        for (unsigned l = poly.firstLink; l != DT_NULL_LINK; l = tile->links[l].next)
                            if (tile->links[l].edge == k) wall = false;
                    } else if (next != 0 && next - 1 < p) continue; // its neighbor has it
                    out.push_back({v3(&tile->verts[poly.verts[k] * 3]), v3(&tile->verts[poly.verts[(k + 1) % poly.vertCount] * 3]), wall});
                }
            }
        }
        return out;
    }

    i32 addWalker(vec3 at, const NavigationAgent& agent, float speed) override {
        if (m_walkers == (m_crowd ? m_crowd->getAgentCount() : 0) && !grow()) return -1;
        dtPolyRef ref = 0;
        float there[3];
        if (!find(at, ref, there)) return -1;
        const dtCrowdAgentParams p = paramsOf(agent, speed);
        const int id = m_crowd->addAgent(there, &p);
        if (id >= 0) ++m_walkers;
        if (id >= 0 && m_crowd->getAgent(id)->state == DT_CROWDAGENT_STATE_INVALID) {
            removeWalker(id);
            return -1;
        }
        return id;
    }
    void removeWalker(i32 id) override {
        m_crowd->removeAgent(id);
        --m_walkers;
    }
    void setWalker(i32 id, const NavigationAgent& agent, float speed) override {
        const dtCrowdAgentParams p = paramsOf(agent, speed);
        m_crowd->updateAgentParameters(id, &p);
    }
    bool send(i32 id, vec3 to) override {
        dtPolyRef ref = 0;
        float at[3];
        if (!find(to, ref, at)) return false;
        dtCrowdAgent* a = m_crowd->getEditableAgent(id);
        dtPolyRef way[1024];
        int count = 0;
        const dtPolyRef from = a->corridor.getFirstPoly();
        if (!from || dtStatusFailed(m_query->findPath(from, ref, a->npos, at, &m_filter, way, &count, 1024)) || count == 0 || way[count - 1] != ref) return false;
        if (!m_crowd->requestMoveTarget(id, ref, at)) return false;
        if (count <= kWay) { // it's found already: a crowd that's sent off all at once would wait for Detour to find them again, a few in each step
            a->corridor.setCorridor(at, way, count);
            a->boundary.reset();
            a->partial = false;
            a->targetState = DT_CROWDAGENT_TARGET_VALID;
            a->targetReplanTime = 0.0f;
        }
        return true;
    }
    void halt(i32 id) override { m_crowd->resetMoveTarget(id); }
    void place(i32 id, vec3 at) override {
        dtCrowdAgent* a = m_crowd->getEditableAgent(id);
        // Its way keeps up with small steps; after a jump (a teleport) it's looked for again.
        if (dtVdist2DSqr(a->npos, f(at)) > 0.25f) {
            dtPolyRef ref = 0;
            float there[3];
            if (!find(at, ref, there)) return;
            a->corridor.reset(ref, there);
            a->boundary.reset();
            a->partial = false;
            dtVcopy(a->npos, there);
            if (a->targetState != DT_CROWDAGENT_TARGET_NONE) {
                const dtPolyRef target = a->targetRef;
                float to[3];
                dtVcopy(to, a->targetPos);
                m_crowd->requestMoveTarget(id, target, to);
            }
            return;
        }
        float moved[3];
        dtVset(moved, at.x, a->npos[1], at.z);
        a->corridor.movePosition(moved, m_query.get(), &m_filter);
        dtVcopy(a->npos, a->corridor.getPos());
    }
    void step(float dt) override {
        if (!m_crowd) return;
        if (const bool many = m_walkers > kMany; many != m_many) { // each tries fewer ways round the others: in a crowd nobody sees which one was the best
            dtObstacleAvoidanceParams p = *m_crowd->getObstacleAvoidanceParams(3);
            p.adaptiveDivs = many ? 5 : 7;
            p.adaptiveDepth = many ? 2 : 5;
            m_crowd->setObstacleAvoidanceParams(3, &p);
            m_many = many;
        }
        m_crowd->update(dt, nullptr);
    }
    vec3 position(i32 id) const override { return v3(m_crowd->getAgent(id)->npos); }
    vec3 velocity(i32 id) const override { return v3(m_crowd->getAgent(id)->vel); }

private:
    bool find(vec3 point, dtPolyRef& ref, float* at) const {
        return dtStatusSucceed(m_query->findNearestPoly(f(point), m_reach, &m_filter, &ref, at)) && ref != 0;
    }
    // Detour's crowd has a fixed size, so a full one's walkers move to a larger one. They keep their numbers: it was full, and gives them out in order.
    bool grow() {
        const int count = m_crowd ? m_crowd->getAgentCount() : 0;
        Owned<dtCrowd, dtFreeCrowd> next(dtAllocCrowd());
        // Its grid's cells are three times the radius given: small enough that a dense crowd isn't all in one.
        if (!next || !next->init(count ? count * 4 : 64, std::max(m_radius, 0.3f) * 1.5f, m_mesh.get())) return false;
        for (int i = 0; i < count; ++i) {
            const dtCrowdAgent& old = *m_crowd->getAgent(i);
            const int id = next->addAgent(old.npos, &old.params);
            dtCrowdAgent* a = next->getEditableAgent(id);
            dtVcopy(a->vel, old.vel);
            dtVcopy(a->nvel, old.nvel);
            dtVcopy(a->dvel, old.dvel);
            if (old.targetState != DT_CROWDAGENT_TARGET_NONE && old.targetState != DT_CROWDAGENT_TARGET_FAILED) next->requestMoveTarget(id, old.targetRef, old.targetPos);
        }
        m_crowd = std::move(next);
        m_many = false; // it starts with the finer settings
        return true;
    }
    dtCrowdAgentParams paramsOf(const NavigationAgent& a, float speed) const {
        dtCrowdAgentParams p{};
        p.radius = std::max(a.radius, 0.01f);
        p.height = std::max(a.height, 0.1f);
        p.maxSpeed = speed;
        p.maxAcceleration = std::max(a.acceleration, 0.1f);
        p.collisionQueryRange = p.radius * 12.0f;
        p.pathOptimizationRange = p.radius * 30.0f;
        p.separationWeight = 1.0f;
        p.updateFlags = DT_CROWD_ANTICIPATE_TURNS | DT_CROWD_OPTIMIZE_VIS | DT_CROWD_OPTIMIZE_TOPO;
        if (a.avoid) p.updateFlags = static_cast<unsigned char>(p.updateFlags | DT_CROWD_OBSTACLE_AVOIDANCE | DT_CROWD_SEPARATION);
        p.obstacleAvoidanceType = 3;
        return p;
    }

    Owned<dtNavMesh, dtFreeNavMesh> m_mesh;
    Owned<dtNavMeshQuery, dtFreeNavMeshQuery> m_query;
    Owned<dtCrowd, dtFreeCrowd> m_crowd; // made when someone walks
    static constexpr int kWay = 256; // the longest way that dtCrowd keeps, in polygons
    static constexpr int kMany = 300; // walkers, from which on they steer more simply
    int m_walkers = 0;
    bool m_many = false;
    dtQueryFilter m_filter;
    float m_reach[3] = {1.0f, 2.0f, 1.0f}; // how far from the mesh a point may be
    float m_radius = 0.0f;
};

} // namespace

std::unique_ptr<NavMap> openNavMesh(std::span<const u8> file, std::string* error) {
    auto map = std::make_unique<Map>();
    std::string why;
    if (map->open(file, why)) return map;
    if (error) *error = why;
    return nullptr;
}

} // namespace ayana::scene
