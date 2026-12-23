#include "VirtualGeometry.h"

#include "ayana/core/Log.h"

#include <ayana/shaders/mesh_pbr.h>
#include <ayana/shaders/virtual_geometry.h>

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstring>
#include <string>

namespace ayana::render {

using namespace math;
using rhi::ResourceState;

namespace {
// Mirrors Select and Work in shaders/virtual_geometry.slang.
struct alignas(16) SelectUniforms {
    vec4 planes[6];
    vec4 eye, detail;
    u32 counts[4]; // threads, work items, room, the first work item
    u32 more[4];   // the slot for the statistics
};
static_assert(sizeof(SelectUniforms) == 160);

struct alignas(16) Work {
    vec4 model[4];
    u32 object = 0, firstCluster = 0, clusterCount = 0, start = 0, leaf = 0;
    float scale = 1.0f;
    u32 pad[2]{};
};
static_assert(sizeof(Work) == 96);

constexpr u32 kCorners = 128 * 3; // of the largest cluster
constexpr u32 kWide = 32768;      // groups across a dispatch, as in the shader
constexpr u64 kLoadPerFrame = 1u << 20; // indices: 4 MB

float scaleOf(const mat4& m) { return std::max({length(m.cols[0].xyz()), length(m.cols[1].xyz()), length(m.cols[2].xyz())}); }
} // namespace

VirtualGeometry::VirtualGeometry(Context& ctx) : m_ctx(ctx) {
    using rhi::DescriptorType;
    using rhi::ShaderStage;
    rhi::Device& d = ctx.device;
    const rhi::DescriptorBinding select[] = {{0, DescriptorType::UniformBufferDynamic, ShaderStage::Compute}, {1, DescriptorType::StorageBuffer, ShaderStage::Compute},
                                             {2, DescriptorType::StorageBuffer, ShaderStage::Compute},        {3, DescriptorType::StorageBuffer, ShaderStage::Compute},
                                             {4, DescriptorType::StorageBuffer, ShaderStage::Compute},        {5, DescriptorType::StorageBuffer, ShaderStage::Compute}};
    m_selectLayout = d.createDescriptorSetLayout({select});
    // Binding 0 is mesh_pbr.slang's joints, which Metal's numbering counts: something stands in for them.
    const rhi::DescriptorBinding drawn[] = {{0, DescriptorType::StorageBuffer, ShaderStage::Vertex}, {1, DescriptorType::StorageBuffer, ShaderStage::Vertex}, {2, DescriptorType::StorageBuffer, ShaderStage::Vertex},
                                            {3, DescriptorType::StorageBuffer, ShaderStage::Vertex}, {4, DescriptorType::StorageBuffer, ShaderStage::Vertex},
                                            {5, DescriptorType::StorageBuffer, ShaderStage::Fragment}};
    m_drawLayout = d.createDescriptorSetLayout({drawn});
    const auto shader = [&](const char* entry) {
        return ctx.shader(shaders::virtual_geometry::metalCode(), shaders::virtual_geometry::spirvCode(), ShaderStage::Compute, entry, entry);
    };
    m_reset = ctx.computePipeline({.shader = shader("csReset"), .setLayouts = {&m_selectLayout, 1}, .groupX = 1, .debugName = "VirtualReset"});
    m_select = ctx.computePipeline({.shader = shader("csSelect"), .setLayouts = {&m_selectLayout, 1}, .groupX = 64, .debugName = "VirtualSelect"});
    m_finish = ctx.computePipeline({.shader = shader("csFinish"), .setLayouts = {&m_selectLayout, 1}, .groupX = 1, .debugName = "VirtualFinish"});
    std::vector<u16> corners(kCorners);
    for (u32 i = 0; i < kCorners; ++i) corners[i] = static_cast<u16>(i);
    m_corners = d.createBuffer({.size = kCorners * sizeof(u16), .usage = rhi::BufferUsage::Index, .memory = rhi::MemoryType::GpuOnly, .initialData = corners.data(),
                                .debugName = "VirtualCorners"});
    m_objects = {.what = "virtual mesh instances", .stride = sizeof(ObjectInstance), .perFrame = 256, .maxPerFrame = 1u << 16,
                 .uniformRange = sizeof(FrameUniforms)};
    ctx.createRing(m_objects, m_objects.perFrame);
    m_work = {.what = "virtual mesh work", .stride = sizeof(Work), .perFrame = 256, .maxPerFrame = 1u << 16};
    ctx.createRing(m_work, m_work.perFrame);
}

VirtualGeometry::~VirtualGeometry() {
    rhi::Device& d = m_ctx.device;
    if (m_rock) {
        Mesh& m = *m_rock;
        if (m.built) destroyMesh(d, m.regular);
        for (const rhi::BufferHandle b : {m.vertices, m.indices, m.clusters, m.visible, m.draw, m.drawn})
            if (b) d.destroy(b);
        if (m.selectSet) d.destroy(m.selectSet);
        if (m.drawSet) d.destroy(m.drawSet);
    }
    m_ctx.destroyRing(m_objects);
    m_ctx.destroyRing(m_work);
    d.destroy(m_corners);
    d.destroy(m_selectLayout);
    d.destroy(m_drawLayout);
}

VirtualGeometry::Mesh* VirtualGeometry::ready(MeshId id) {
    if (id != MeshId::Rock) return nullptr;
    if (!m_rock) {
        m_rock = std::make_unique<Mesh>();
        m_rock->future = rockFuture();
    }
    Mesh& m = *m_rock;
    if (m.built) return &m;
    if (m.future.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return nullptr;
    m.built = m.future.get();
    const Built& b = *m.built;
    rhi::Device& d = m_ctx.device;
    m.regular = uploadMesh(d, b.source.vertices, b.regular, "Rock", {}, {}, {}, b.levels);
    m.vertices = d.createBuffer({.size = b.data.vertices.size() * sizeof(float), .usage = rhi::BufferUsage::Storage, .memory = rhi::MemoryType::GpuOnly,
                                 .initialData = b.data.vertices.data(), .debugName = "VirtualVertices"});
    m.clusters = d.createBuffer({.size = b.data.clusters.size() * sizeof(VirtualMeshData::Cluster), .usage = rhi::BufferUsage::Storage,
                                 .memory = rhi::MemoryType::GpuOnly, .initialData = b.data.clusters.data(), .debugName = "VirtualClusters"});
    m.indices = d.createBuffer({.size = b.data.indices.size() * sizeof(u32), .usage = rhi::BufferUsage::Storage, .memory = rhi::MemoryType::Upload,
                                .debugName = "VirtualIndices"});
    const u32 none[8] = {kCorners, 0, 0, 0, 0, 0, 0, 0};
    m.draw = d.createBuffer({.size = sizeof(none), .usage = rhi::BufferUsage::Storage | rhi::BufferUsage::Indirect, .memory = rhi::MemoryType::GpuOnly,
                             .initialData = none, .debugName = "VirtualDraw"});
    const std::vector<u32> zeros(rhi::kMaxFramesInFlight * 2, 0);
    m.drawn = d.createBuffer({.size = zeros.size() * sizeof(u32), .usage = rhi::BufferUsage::Storage, .memory = rhi::MemoryType::Readback,
                              .initialData = zeros.data(), .debugName = "VirtualDrawn"});
    const vec3 middle = (b.data.boxMin + b.data.boxMax) * 0.5f;
    m.reach.assign(b.data.levels.size(), 0.0f);
    for (const VirtualMeshData::Level& l : b.data.levels)
        for (u32 c = l.firstCluster; c < l.firstCluster + l.clusterCount; ++c) {
            const vec4 g = b.data.clusters[c].group;
            float& r = m.reach[static_cast<usize>(&l - b.data.levels.data())];
            r = std::max(r, length(g.xyz() - middle) + g.w);
        }
    m.leaf = static_cast<u32>(b.data.levels.size() - 1);
    m.loadedFrom = b.data.indices.size();
    load(m, 1u << 18); // the coarsest levels, at once
    return &m;
}

std::shared_future<std::shared_ptr<const VirtualGeometry::Built>> VirtualGeometry::rockFuture() {
    static const std::shared_future<std::shared_ptr<const Built>> future = std::async(std::launch::async, [] {
        const auto start = std::chrono::steady_clock::now();
        auto b = std::make_shared<Built>();
        b->source = makeRock(8);
        b->data = buildVirtualMesh(b->source);
        // The ordinary mesh's simpler versions: cuts at errors that double, each kept if it has well under the last's triangles.
        float least = 1e30f, most = 0.0f;
        for (const VirtualMeshData::Cluster& c : b->data.clusters) {
            if (c.errors.y > 0.0f) least = std::min(least, c.errors.y);
            if (c.errors.x < 1e29f) most = std::max(most, c.errors.x);
        }
        const usize source = b->source.indices.size();
        usize last = source;
        for (float e = least; e <= most * 2.0f && b->levels.size() < 8; e *= 2.0f) {
            std::vector<u32> cut = cutAt(b->data, e);
            if (cut.empty() || cut.size() * 5 > last * 2 || cut.size() * 16 > source) continue;
            last = cut.size();
            if (b->regular.empty()) b->regular = std::move(cut);
            else b->levels.push_back({std::move(cut), e});
        }
        if (b->regular.empty()) b->regular = b->source.indices;
        std::string ordinary = std::to_string(b->regular.size() / 3);
        for (const assets::ModelLevel& l : b->levels) ordinary += ", " + std::to_string(l.indices.size() / 3);
        log::info("Virtual geometry: the rock's {} triangles in {} clusters, {} levels, made in {:.1f} s; as an ordinary mesh {} triangles",
                  b->data.sourceTriangles, b->data.clusters.size(), b->data.levels.size(),
                  std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count(), ordinary);
        return std::shared_ptr<const Built>(std::move(b));
    }).share();
    return future;
}

const GpuMesh* VirtualGeometry::regular(MeshId id) {
    const Mesh* m = ready(id);
    return m ? &m->regular : nullptr;
}

bool VirtualGeometry::building() const { return m_rock && !m_rock->built; }

void VirtualGeometry::load(Mesh& m, u64 count) {
    if (m.loadedFrom == 0) return;
    const VirtualMeshData& data = m.built->data;
    auto* gpu = static_cast<u32*>(m_ctx.device.mappedPointer(m.indices));
    if (!gpu) return;
    const u64 from = m.loadedFrom > count ? m.loadedFrom - count : 0;
    // Where no frame on the way reads: the levels before the finest that's there.
    std::memcpy(gpu + from, data.indices.data() + from, (m.loadedFrom - from) * sizeof(u32));
    m.loadedFrom = from;
    while (m.leaf > 0 && data.levels[m.leaf - 1].firstIndex >= m.loadedFrom) --m.leaf;
}

void VirtualGeometry::forget() { m_prepared.clear(); }

void VirtualGeometry::select(PassList& passes, MeshId id, std::span<const Instance> instances, const View& view) {
    Mesh* found = ready(id);
    if (!found || instances.empty()) return;
    Mesh& m = *found;
    rhi::Device& d = m_ctx.device;
    const VirtualMeshData& data = m.built->data;
    const auto last = static_cast<u32>(data.levels.size() - 1);
    const auto clusterCount = static_cast<u32>(data.clusters.size());

    // What the GPU said, kMaxFramesInFlight frames ago, of this frame's slot.
    if (const auto* said = static_cast<const u32*>(d.mappedPointer(m.drawn))) m_drawn = {said[d.frameIndex() * 2], said[d.frameIndex() * 2 + 1]};

    // Each instance's levels: none finer than its nearest point needs (nor than is there), and from there to the coarsest.
    std::vector<Work> works;
    std::vector<const ObjectInstance*> objects;
    works.reserve(instances.size());
    const vec3 center = (data.boxMin + data.boxMax) * 0.5f;
    m.want = m.leaf;
    u64 total = 0;
    for (const Instance& in : instances) {
        if (!view.frustum.sees(in.model, data.boxMin, data.boxMax)) continue;
        const float scale = scaleOf(in.model);
        if (!(scale > 0.0f)) continue;
        // Its nearest error sphere of each level can be no nearer than this (as the GPU measures them).
        const float away = view.flat ? 0.0f : length(transformPoint(in.model, center) - view.eye);
        u32 finest = last;
        for (u32 l = 0; l < last; ++l) {
            const float near = view.flat ? 1.0f : std::max(away - m.reach[l] * scale, 1e-4f);
            if (data.levels[l].clusterCount > 0 && data.levels[l].largestError * scale / near * view.pixelsPerError > view.allowed) {
                finest = l;
                break;
            }
        }
        m.want = std::min(m.want, finest);
        const u32 lo = std::max(finest, m.leaf);
        Work w;
        for (int c = 0; c < 4; ++c) w.model[c] = in.model.cols[c];
        w.firstCluster = data.levels[lo].firstCluster;
        w.clusterCount = clusterCount - w.firstCluster;
        w.start = static_cast<u32>(total);
        w.leaf = m.leaf;
        w.scale = scale;
        if (total + w.clusterCount > 0xffffffffull) break;
        total += w.clusterCount;
        works.push_back(w);
        objects.push_back(&in.object);
    }
    if (m.want < m.leaf) load(m, kLoadPerFrame); // nearer than it's been: the next finer level's indices, a part a frame
    if (works.empty()) return;

    auto count = static_cast<u32>(works.size());
    void* cpu = nullptr;
    const u32 firstObject = m_ctx.allocFrom(m_objects, count, cpu);
    auto* written = static_cast<ObjectInstance*>(cpu);
    for (u32 i = 0; i < count; ++i) written[i] = *objects[i];
    works.resize(count);
    total = count ? u64{works.back().start} + works.back().clusterCount : 0;
    for (u32 i = 0; i < count; ++i) works[i].object = firstObject + i;
    u32 workCount = count;
    const u32 firstWork = m_ctx.allocFrom(m_work, workCount, cpu);
    std::memcpy(cpu, works.data(), usize{workCount} * sizeof(Work));
    if (workCount < count) total = u64{works[workCount - 1].start} + works[workCount - 1].clusterCount;

    // Room for them all, should every one be seen.
    const u32 wanted = static_cast<u32>(std::min<u64>(total, 1u << 22));
    bool remade = false;
    if (wanted > m.room) {
        m.room = std::bit_ceil(std::max(wanted, 1u << 14));
        if (m.visible) d.destroy(m.visible); // once the frames that use it are done
        m.visible = d.createBuffer({.size = u64{m.room} * sizeof(u32) * 2, .usage = rhi::BufferUsage::Storage, .memory = rhi::MemoryType::GpuOnly,
                                    .debugName = "VirtualVisible"});
        log::info("Renderer: room for {} virtual mesh clusters a view", m.room);
        remade = true;
    }
    if (remade || !m.drawSet || m.drawSetFor != m_objects.buffer) {
        m.drawSetFor = m_objects.buffer;
        if (m.drawSet) d.destroy(m.drawSet);
        m.drawSet = d.createDescriptorSet(m_drawLayout);
        const rhi::DescriptorWrite writes[] = {{.binding = 0, .buffer = m.vertices}, {.binding = 1, .buffer = m.vertices}, {.binding = 2, .buffer = m.indices}, {.binding = 3, .buffer = m.clusters},
                                               {.binding = 4, .buffer = m.visible},
                                               {.binding = 5, .buffer = m_objects.buffer, .range = u64{m_objects.perFrame} * m_objects.stride * rhi::kMaxFramesInFlight}};
        d.updateDescriptorSet(m.drawSet, writes);
    }
    if (remade || !m.selectSet || m.selectSetFor != m_work.buffer) {
        if (m.selectSet) d.destroy(m.selectSet);
        m.selectSet = d.createDescriptorSet(m_selectLayout);
        m.selectSetFor = m_work.buffer;
        const rhi::DescriptorWrite writes[] = {m_ctx.uniformWrite(0, sizeof(SelectUniforms)),
                                               {.binding = 1, .buffer = m_work.buffer, .range = u64{m_work.perFrame} * m_work.stride * rhi::kMaxFramesInFlight},
                                               {.binding = 2, .buffer = m.clusters},
                                               {.binding = 3, .buffer = m.visible},
                                               {.binding = 4, .buffer = m.draw},
                                               {.binding = 5, .buffer = m.drawn}};
        d.updateDescriptorSet(m.selectSet, writes);
    }

    SelectUniforms u{};
    const auto planes = view.frustum.normalizedPlanes();
    for (usize i = 0; i < 6; ++i) u.planes[i] = planes[i];
    u.eye = vec4(view.eye, view.flat ? 1.0f : 0.0f);
    u.detail = {view.pixelsPerError, view.allowed, 0.0f, 0.0f};
    u.counts[0] = static_cast<u32>(total);
    u.counts[1] = workCount;
    u.counts[2] = m.room;
    u.counts[3] = firstWork;
    u.more[0] = d.frameIndex();
    const u32 offset = m_ctx.uniforms(u);
    const u32 groups = static_cast<u32>((total + 63) / 64);
    passes.add({.name = "VirtualSelect", .color = {}, .depth = {}, .compute = true,
                .record = [this, set = m.selectSet, draw = m.draw, visible = m.visible, offset, groups](rhi::CommandList& cmd) {
        const u32 offsets[] = {offset};
        cmd.setPipeline(m_reset);
        cmd.bindDescriptorSet(0, set, offsets);
        cmd.dispatch(1);
        const rhi::BufferBarrier reset[] = {{draw, ResourceState::ShaderWrite, ResourceState::ShaderWrite}};
        cmd.barrier({}, reset);
        cmd.setPipeline(m_select);
        cmd.bindDescriptorSet(0, set, offsets);
        cmd.dispatch(std::min(groups, kWide), (groups + kWide - 1) / kWide);
        const rhi::BufferBarrier selected[] = {{draw, ResourceState::ShaderWrite, ResourceState::ShaderWrite}, {visible, ResourceState::ShaderWrite, ResourceState::ShaderWrite}};
        cmd.barrier({}, selected);
        cmd.setPipeline(m_finish);
        cmd.bindDescriptorSet(0, set, offsets);
        cmd.dispatch(1);
    }});
    m_prepared.push_back({m.draw, m.drawSet, m_objects.set});
}

rhi::PipelineHandle VirtualGeometry::pipeline(bool samples, bool wire) {
    rhi::PipelineHandle& p = m_draw[(samples ? 1 : 0) + (wire ? 2 : 0)];
    if (p) return p;
    const auto shader = [&](rhi::ShaderStage stage, const char* entry) {
        return m_ctx.shader(shaders::mesh_pbr::metalCode(), shaders::mesh_pbr::spirvCode(), stage, entry, entry);
    };
    const rhi::DescriptorSetLayoutHandle layouts[] = {m_ctx.ringLayout, m_mapsLayout, m_viewLayout, m_drawLayout};
    return p = m_ctx.pipeline({.vertexShader = shader(rhi::ShaderStage::Vertex, "vsVirtual"),
                               .fragmentShader = shader(rhi::ShaderStage::Fragment, "fsVirtual"),
                               .setLayouts = layouts,
                               .cullMode = rhi::CullMode::Back,
                               .wireframe = wire,
                               .depth = {true, true, rhi::CompareOp::Greater},
                               .colorFormats = kHdrFormats,
                               .depthFormat = kDepthFormat,
                               .sampleCount = samples ? 4u : 1u,
                               .debugName = "VirtualMesh"});
}

void VirtualGeometry::draw(rhi::CommandList& cmd, u32 frame, rhi::DescriptorSetHandle viewSet, bool samples, bool wire) {
    for (const Prepared& p : m_prepared) {
        const u32 offsets[] = {frame};
        cmd.setPipeline(pipeline(samples, wire));
        cmd.bindDescriptorSet(0, p.objects, offsets);
        cmd.bindDescriptorSet(2, viewSet);
        cmd.bindDescriptorSet(3, p.set);
        cmd.setIndexBuffer(m_corners, rhi::IndexType::U16);
        cmd.drawIndexedIndirect(p.draw, 0);
        ++m_ctx.stats.drawCalls;
    }
}

} // namespace ayana::render
