#include "GlobalIllumination.h"

#include "ayana/core/Log.h"
#include "ayana/render/MaterialCache.h"

#include <ayana/shaders/global_illumination.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <utility>
#include <vector>

namespace ayana::render {

using namespace math;
using rhi::ResourceState;

namespace {
// Mirrors Gi, Shape and Lamp in shaders/global_illumination.slang.
struct alignas(16) GiUniforms {
    vec4 low, spacing;
    u32 counts[4];
    u32 work[4]; // the first probe, how many, shapes, lamps
    vec4 turn[3];
    vec4 sunDir, sunColor, skyColor, groundColor, keep;
    u32 firsts[4]; // where this frame's shapes, lamps, cells and lists of shapes start in their rings
    vec4 cellLow;
    u32 cellCounts[4]; // along each side, and how many shapes reach outside the grid
};
static_assert(sizeof(GiUniforms) == 240);

struct alignas(16) Shape {
    vec4 toLocal[3];
    vec4 color, glow;
};
static_assert(sizeof(Shape) == 80);

struct alignas(16) Lamp {
    vec4 position, color;
};

constexpr u32 kRays = 64;
constexpr u32 kCellsAcross = 16; // along the box's longest side
constexpr u32 kOutside = 64;     // shapes that reach outside the grid, the nearest: every ray meets them
constexpr float kKeep = 0.92f; // of what a probe had, each time it's brought up to date: changes show within a second

// A mesh as a box or a ball, in its own space before `model`: its middle and half its size.
struct Form {
    vec3 middle{}, half{0.5f, 0.5f, 0.5f};
    bool ball = false;
};

bool formOf(const DrawItem& d, Form& f) {
    if (d.sprite || d.thin) return false; // a picture standing in the light, a cloth: too thin to stop it as a block
    if (d.gpuMesh) {
        f = {(d.gpuMesh->boundsMin + d.gpuMesh->boundsMax) * 0.5f, (d.gpuMesh->boundsMax - d.gpuMesh->boundsMin) * 0.5f, false};
        if (d.firstJoint >= 0) f = {(d.boxMin + d.boxMax) * 0.5f, (d.boxMax - d.boxMin) * 0.5f, false};
        return true;
    }
    switch (d.mesh) {
    case MeshId::Cube: f = {{}, {0.5f, 0.5f, 0.5f}, false}; return true;
    case MeshId::Sphere: f = {{}, {0.5f, 0.5f, 0.5f}, true}; return true;
    case MeshId::Rock: f = {{}, {0.95f, 0.95f, 0.95f}, true}; return true; // the rock's lumps, on average
    case MeshId::Quad: f = {{}, {0.5f, 0.5f, 0.01f}, false}; return true;
    case MeshId::Plane: f = {{}, {0.5f, 0.01f, 0.5f}, false}; return true;
    case MeshId::Cylinder: f = {{}, {0.44f, 0.5f, 0.44f}, false}; return true; // a box of the same volume
    case MeshId::Capsule: f = {{}, {0.5f, 1.0f, 0.5f}, true}; return true;
    case MeshId::Cone: f = {{0, -0.2f, 0}, {0.32f, 0.3f, 0.32f}, false}; return true;
    default: return false;
    }
}
} // namespace

GlobalIllumination::GlobalIllumination(Context& ctx) : m_ctx(ctx) {
    using rhi::DescriptorType;
    using rhi::ShaderStage;
    const auto c = ShaderStage::Compute;
    const rhi::DescriptorBinding bindings[] = {{0, DescriptorType::UniformBufferDynamic, c}, {1, DescriptorType::StorageBuffer, c},
                                               {2, DescriptorType::StorageBuffer, c},        {3, DescriptorType::StorageBuffer, c},
                                               {4, DescriptorType::StorageBuffer, c},        {5, DescriptorType::StorageBuffer, c},
                                               {6, DescriptorType::StorageBuffer, c},        {7, DescriptorType::StorageBuffer, c},
                                               {8, DescriptorType::StorageBuffer, c},        {9, DescriptorType::StorageBuffer, c}};
    m_layout = ctx.device.createDescriptorSetLayout({bindings});
    const auto shader = [&](const char* entry) {
        return ctx.shader(shaders::global_illumination::metalCode(), shaders::global_illumination::spirvCode(), ShaderStage::Compute, entry, entry);
    };
    m_trace = ctx.computePipeline({.shader = shader("csTrace"), .setLayouts = {&m_layout, 1}, .groupX = 64, .debugName = "GiTrace"});
    m_update = ctx.computePipeline({.shader = shader("csUpdate"), .setLayouts = {&m_layout, 1}, .groupX = 64, .debugName = "GiUpdate"});
    m_shapes = {.what = "light-bouncing shapes", .stride = sizeof(Shape), .perFrame = 256, .maxPerFrame = kMaxShapes};
    ctx.createRing(m_shapes, m_shapes.perFrame);
    m_lamps = {.what = "light-bouncing lamps", .stride = sizeof(Lamp), .perFrame = kMaxLamps, .maxPerFrame = kMaxLamps};
    ctx.createRing(m_lamps, m_lamps.perFrame);
    m_cells = {.what = "light-bouncing cells", .stride = sizeof(u32) * 2, .perFrame = 4096, .maxPerFrame = 32 * 32 * 32};
    ctx.createRing(m_cells, m_cells.perFrame);
    m_inCells = {.what = "light-bouncing shapes in cells", .stride = sizeof(u32), .perFrame = 1u << 14, .maxPerFrame = 1u << 21};
    ctx.createRing(m_inCells, m_inCells.perFrame);
    make(1); // something for the mesh shaders to read when there's none
}

GlobalIllumination::~GlobalIllumination() {
    rhi::Device& d = m_ctx.device;
    for (const rhi::BufferHandle b : {m_light, m_moments, m_rays})
        if (b) d.destroy(b);
    if (m_set) d.destroy(m_set);
    m_ctx.destroyRing(m_shapes);
    m_ctx.destroyRing(m_lamps);
    m_ctx.destroyRing(m_cells);
    m_ctx.destroyRing(m_inCells);
    d.destroy(m_layout);
}

void GlobalIllumination::make(u32 probes) {
    rhi::Device& d = m_ctx.device;
    for (rhi::BufferHandle* b : {&m_light, &m_moments, &m_rays})
        if (*b) d.destroy(*b); // once the frames that use them are done
    m_probes = probes;
    const std::vector<u8> zeros(std::max(lightBytes(), momentBytes()), 0);
    m_light = d.createBuffer({.size = lightBytes(), .usage = rhi::BufferUsage::Storage, .memory = rhi::MemoryType::GpuOnly, .initialData = zeros.data(),
                              .debugName = "GiLight"});
    m_moments = d.createBuffer({.size = momentBytes(), .usage = rhi::BufferUsage::Storage, .memory = rhi::MemoryType::GpuOnly, .initialData = zeros.data(),
                                .debugName = "GiMoments"});
    m_rays = d.createBuffer({.size = u64{std::min(probes, kProbesPerFrame)} * kRays * 16, .usage = rhi::BufferUsage::Storage, .memory = rhi::MemoryType::GpuOnly,
                             .debugName = "GiRays"});
    if (m_set) d.destroy(m_set);
    m_set = {};
    m_next = 0;
}

void GlobalIllumination::bindSet() {
    if (m_set && m_setShapes == m_shapes.buffer && m_setLamps == m_lamps.buffer && m_setCells == m_cells.buffer && m_setInCells == m_inCells.buffer) return;
    rhi::Device& d = m_ctx.device;
    if (m_set) d.destroy(m_set);
    m_set = d.createDescriptorSet(m_layout);
    m_setShapes = m_shapes.buffer;
    m_setLamps = m_lamps.buffer;
    m_setCells = m_cells.buffer;
    m_setInCells = m_inCells.buffer;
    const auto bytes = [](const StorageRing& r) { return u64{r.perFrame} * r.stride * rhi::kMaxFramesInFlight; };
    const rhi::DescriptorWrite writes[] = {m_ctx.uniformWrite(0, sizeof(GiUniforms)),
                                           {.binding = 1, .buffer = m_shapes.buffer, .range = bytes(m_shapes)},
                                           {.binding = 2, .buffer = m_lamps.buffer, .range = bytes(m_lamps)},
                                           {.binding = 3, .buffer = m_rays},
                                           {.binding = 4, .buffer = m_light},
                                           {.binding = 5, .buffer = m_moments},
                                           {.binding = 6, .buffer = m_light},
                                           {.binding = 7, .buffer = m_moments},
                                           {.binding = 8, .buffer = m_cells.buffer, .range = bytes(m_cells)},
                                           {.binding = 9, .buffer = m_inCells.buffer, .range = bytes(m_inCells)}};
    d.updateDescriptorSet(m_set, writes);
}

void GlobalIllumination::update(PassList& passes, const RenderWorld& world, std::span<const DrawItem> draws, FrameUniforms& fu) {
    const GlobalLight& g = world.globalLight;
    fu.giLow = vec4(0.0f);
    if (!g.enabled || g.intensity <= 0.0f) return;

    // The grid: probes `spacing` apart filling the box, at most kMaxProbes (wider apart if it would take more).
    float spacing = g.spacing;
    u32 n[3];
    for (;;) {
        for (int a = 0; a < 3; ++a) n[a] = std::max(2u, static_cast<u32>(std::floor(g.size[a] / spacing)) + 1);
        if (u64{n[0]} * n[1] * n[2] <= kMaxProbes) break;
        spacing *= 1.25f;
    }
    const u32 total = n[0] * n[1] * n[2];
    const vec3 step{g.size.x / static_cast<float>(n[0] - 1), g.size.y / static_cast<float>(n[1] - 1), g.size.z / static_cast<float>(n[2] - 1)};
    if (total != m_probes || g.center != m_gridFor || g.size != m_sizeFor || g.spacing != m_spacingFor) {
        make(total);
        m_gridFor = g.center;
        m_sizeFor = g.size;
        m_spacingFor = g.spacing;
    }
    m_low = vec4(g.center - g.size * 0.5f, g.intensity);
    m_spacing = vec4(step, 0.0f);
    m_counts[0] = n[0];
    m_counts[1] = n[1];
    m_counts[2] = n[2];
    m_counts[3] = total;
    fu.giLow = m_low;
    fu.giSpacing = m_spacing;
    std::memcpy(fu.giCounts, m_counts, sizeof(m_counts));
    if (const u64 now = m_ctx.device.frameNumber(); m_updated == now) return; // another view of this frame did it
    else m_updated = now;

    // The scene, simply: what's near the box first, as many as fit.
    struct Near {
        const DrawItem* item;
        Form form;
        float away;
    };
    std::vector<Near> near;
    near.reserve(draws.size());
    for (const DrawItem& d : draws) {
        Form f;
        if (!d.castsShadow || !formOf(d, f)) continue;
        if (d.gpuMaterial && (d.gpuMaterial->asset.blend == MaterialBlend::Transparent || d.gpuMaterial->asset.blend == MaterialBlend::Additive)) continue;
        const vec3 middle = transformPoint(d.model, f.middle);
        const vec3 off = middle - g.center;
        const vec3 outside = max(vec3(std::fabs(off.x), std::fabs(off.y), std::fabs(off.z)) - g.size * 0.5f, vec3(0.0f));
        near.push_back({&d, f, length(outside)});
    }
    std::ranges::sort(near, {}, &Near::away);
    u32 shapeCount = static_cast<u32>(std::min<usize>(near.size(), kMaxShapes));
    void* cpu = nullptr;
    const u32 firstShape = m_ctx.allocFrom(m_shapes, shapeCount, cpu);
    auto* shapes = static_cast<Shape*>(cpu);
    u32 written = 0;
    for (u32 i = 0; i < shapeCount; ++i) {
        const Near& s = near[i];
        // World to a space where it's from -1 to 1 (a box) or of radius 1 (a ball).
        const vec3 h = max(s.form.half, vec3(1e-3f));
        const mat4 toForm = scaling({1.0f / h.x, 1.0f / h.y, 1.0f / h.z}) * translation(-s.form.middle) * inverse(s.item->model);
        const mat4 rows = transpose(toForm);
        Shape out{};
        for (int r = 0; r < 3; ++r) out.toLocal[r] = rows.cols[r];
        vec3 color = s.item->material.baseColor, glow{};
        if (const GpuMaterial* m = s.item->gpuMaterial) {
            color = m->asset.baseColor * s.item->tint;
            glow = m->asset.emissive * m->asset.emissiveStrength;
        }
        out.color = vec4(color, s.form.ball ? 1.0f : 0.0f);
        out.glow = vec4(glow, 0.0f);
        shapes[written++] = out;
    }
    shapeCount = written;

    // Which shapes are in which cells of a grid over the box, so a ray meets only those along it. Those that reach
    // outside it are met by every ray, the nearest kOutside of them; others outside are left out.
    const float cell = std::max({g.size.x, g.size.y, g.size.z}) / static_cast<float>(kCellsAcross);
    u32 cn[3];
    for (int a = 0; a < 3; ++a) cn[a] = std::clamp(static_cast<u32>(std::ceil(g.size[a] / cell)), 1u, 32u);
    const vec3 cellLow = g.center - vec3(static_cast<float>(cn[0]), static_cast<float>(cn[1]), static_cast<float>(cn[2])) * (cell * 0.5f);
    const vec3 cellHigh = cellLow + vec3(static_cast<float>(cn[0]), static_cast<float>(cn[1]), static_cast<float>(cn[2])) * cell;
    std::vector<u32> outside;
    std::vector<std::array<u32, 6>> ranges(shapeCount); // each shape's cells, from and to (exclusive)
    std::vector<u32> perCell(usize{cn[0]} * cn[1] * cn[2], 0);
    for (u32 i = 0; i < shapeCount; ++i) {
        const Near& sh = near[i];
        vec3 lo(1e30f), hi(-1e30f);
        for (int k = 0; k < 8; ++k) {
            const vec3 corner = sh.form.middle + vec3((k & 1) ? sh.form.half.x : -sh.form.half.x, (k & 2) ? sh.form.half.y : -sh.form.half.y,
                                                      (k & 4) ? sh.form.half.z : -sh.form.half.z);
            const vec3 w = transformPoint(sh.item->model, corner);
            lo = min(lo, w);
            hi = max(hi, w);
        }
        const bool within = lo.x >= cellLow.x && lo.y >= cellLow.y && lo.z >= cellLow.z && hi.x <= cellHigh.x && hi.y <= cellHigh.y && hi.z <= cellHigh.z;
        if (!within) {
            if (outside.size() < kOutside) outside.push_back(i);
            ranges[i] = {0, 0, 0, 0, 0, 0};
            continue;
        }
        auto& r = ranges[i];
        for (int a = 0; a < 3; ++a) {
            r[static_cast<usize>(a)] = static_cast<u32>(std::clamp(std::floor((lo[a] - cellLow[a]) / cell), 0.0f, static_cast<float>(cn[a] - 1)));
            r[static_cast<usize>(a) + 3] = static_cast<u32>(std::clamp(std::floor((hi[a] - cellLow[a]) / cell), 0.0f, static_cast<float>(cn[a] - 1))) + 1;
        }
        for (u32 z = r[2]; z < r[5]; ++z)
            for (u32 y = r[1]; y < r[4]; ++y)
                for (u32 x = r[0]; x < r[3]; ++x) ++perCell[(z * cn[1] + y) * cn[0] + x];
    }
    u32 cellCount = static_cast<u32>(perCell.size());
    const u32 firstCell = m_ctx.allocFrom(m_cells, cellCount, cpu);
    auto* cellsOut = static_cast<u32*>(cpu);
    u32 listed = static_cast<u32>(outside.size());
    for (u32 c = 0; c < cellCount; ++c) {
        cellsOut[c * 2] = listed;
        cellsOut[c * 2 + 1] = perCell[c];
        listed += perCell[c];
    }
    u32 room = listed;
    const u32 firstListed = m_ctx.allocFrom(m_inCells, room, cpu);
    auto* list = static_cast<u32*>(cpu);
    if ((room < listed || cellCount < perCell.size()) && !std::exchange(m_warned, true)) // more than the rings hold: some cells are left short
        log::warn("Global illumination: too many shapes for its grid ({} places); some are left out", listed);
    std::ranges::copy(outside, list);
    std::vector<u32> filled(perCell.size(), 0);
    for (u32 i = 0; i < shapeCount; ++i) {
        const auto& r = ranges[i];
        for (u32 z = r[2]; z < r[5]; ++z)
            for (u32 y = r[1]; y < r[4]; ++y)
                for (u32 x = r[0]; x < r[3]; ++x) {
                    const u32 c = (z * cn[1] + y) * cn[0] + x;
                    const u32 at = cellsOut[c * 2] + filled[c]++;
                    if (c < cellCount && at < room) list[at] = i;
                }
    }
    for (u32 c = 0; c < cellCount; ++c) cellsOut[c * 2 + 1] = std::min(cellsOut[c * 2 + 1], room > cellsOut[c * 2] ? room - cellsOut[c * 2] : 0u);

    u32 lampCount = static_cast<u32>(std::min<usize>(world.lights.size(), kMaxLamps));
    const u32 firstLamp = m_ctx.allocFrom(m_lamps, lampCount, cpu);
    auto* lamps = static_cast<Lamp*>(cpu);
    for (u32 i = 0; i < lampCount; ++i) lamps[i] = {vec4(world.lights[i].position, world.lights[i].range), vec4(world.lights[i].color, 0.0f)};
    bindSet();

    const u32 count = std::min(total, kProbesPerFrame);
    GiUniforms u{};
    u.low = m_low;
    u.spacing = m_spacing;
    std::memcpy(u.counts, m_counts, sizeof(m_counts));
    u.work[0] = m_next;
    u.work[1] = count;
    u.work[2] = shapeCount;
    u.work[3] = lampCount;
    m_next = (m_next + count) % total;
    // A new turn of the rays each time, so the probes see between last time's.
    m_seed = m_seed * 1664525u + 1013904223u;
    const auto random = [&] {
        m_seed = m_seed * 1664525u + 1013904223u;
        return static_cast<float>(m_seed >> 8) / 16777216.0f;
    };
    const float z = random() * 2.0f - 1.0f, a = random() * 6.2831853f, r = std::sqrt(std::max(1.0f - z * z, 0.0f));
    const mat4 turn = rotation(quat::fromAxisAngle(vec3(std::cos(a) * r, z, std::sin(a) * r), random() * 6.2831853f));
    const mat4 turnRows = transpose(turn);
    for (int i = 0; i < 3; ++i) u.turn[i] = turnRows.cols[i];
    u.sunDir = vec4(normalize(world.sun.direction), world.sun.intensity);
    u.sunColor = vec4(world.sun.color, 0.0f);
    u.skyColor = vec4(world.skyAmbient, 0.0f);
    u.groundColor = vec4(world.groundAmbient, 0.0f);
    u.keep = vec4(kKeep, 0.0f, 0.0f, 0.0f);
    u.firsts[0] = firstShape;
    u.firsts[1] = firstLamp;
    u.firsts[2] = firstCell;
    u.firsts[3] = firstListed;
    u.cellLow = vec4(cellLow, cell);
    u.cellCounts[0] = cn[0];
    u.cellCounts[1] = cn[1];
    u.cellCounts[2] = cn[2];
    u.cellCounts[3] = static_cast<u32>(outside.size());
    const u32 offset = m_ctx.uniforms(u);
    passes.add({.name = "GlobalIllumination", .color = {}, .depth = {}, .compute = true, .record = [this, offset, count, set = m_set, rays = m_rays](rhi::CommandList& cmd) {
        const u32 offsets[] = {offset};
        cmd.setPipeline(m_trace);
        cmd.bindDescriptorSet(0, set, offsets);
        cmd.dispatch(count * kRays / 64);
        const rhi::BufferBarrier traced[] = {{rays, ResourceState::ShaderWrite, ResourceState::ShaderWrite}};
        cmd.barrier({}, traced);
        cmd.setPipeline(m_update);
        cmd.bindDescriptorSet(0, set, offsets);
        cmd.dispatch(count);
    }});
}

} // namespace ayana::render
