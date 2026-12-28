#include "VirtualGeometry.h"

#include "ayana/core/Log.h"
#include "ayana/render/VirtualMesh.h"

#include <ayana/shaders/mesh_pbr.h>
#include <ayana/shaders/mesh_rich.h>
#include <ayana/shaders/mesh_pbr_rays.h>
#include <ayana/shaders/mesh_rich_rays.h>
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
constexpr u64 kAtOnce = 256u << 10;       // bytes read right away, for something to draw in the first frame
constexpr u64 kPerRead = 4u << 20;        // and by a worker thread, a frame at most
constexpr u32 kCalm = 300;                // frames without a finer level until its memory is let go of
constexpr u64 kUnused = 600;              // and without the mesh at all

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
    for (auto& [source, m] : m_meshes) release(*m);
    for (auto& [key, b] : m_batches) release(b);
    for (const rhi::BufferHandle b : m_copied) d.destroy(b);
    destroyMesh(d, m_rock);
    m_ctx.destroyRing(m_objects);
    m_ctx.destroyRing(m_work);
    d.destroy(m_corners);
    d.destroy(m_selectLayout);
    d.destroy(m_drawLayout);
}

void VirtualGeometry::release(Mesh& m) {
    for (const rhi::BufferHandle b : {m.vertices, m.indices, m.clusters})
        if (b) m_ctx.device.destroy(b);
}

void VirtualGeometry::release(Batch& b) {
    for (const rhi::BufferHandle h : {b.visible, b.draw, b.drawn})
        if (h) m_ctx.device.destroy(h);
    if (b.selectSet) m_ctx.device.destroy(b.selectSet);
    if (b.drawSet) m_ctx.device.destroy(b.drawSet);
}

std::shared_future<std::shared_ptr<const VirtualGeometry::Rock>> VirtualGeometry::rockFuture() {
    static const std::shared_future<std::shared_ptr<const Rock>> future = std::async(std::launch::async, [] {
        const auto start = std::chrono::steady_clock::now();
        auto rock = std::make_shared<Rock>();
        LargeMesh made = makeRock(8);
        VirtualMeshData data = buildVirtualMesh(made);
        rock->ordinary.indices = std::move(made.indices);
        assets::makeOrdinary(rock->ordinary, data);
        std::string ordinary = std::to_string(rock->ordinary.indices.size() / 3);
        for (const assets::ModelLevel& l : rock->ordinary.levels) ordinary += ", " + std::to_string(l.indices.size() / 3);
        log::info("Virtual geometry: the rock's {} triangles in {} clusters, {} levels, made in {:.1f} s; as an ordinary mesh {} triangles",
                  data.sourceTriangles, data.clusters.size(), data.levels.size(),
                  std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count(), ordinary);
        rock->source = std::make_shared<const assets::VirtualSource>(assets::sourceOf(std::move(data)));
        return std::shared_ptr<const Rock>(std::move(rock));
    }).share();
    return future;
}

const GpuMesh* VirtualGeometry::rock() {
    if (m_rockSource) return &m_rock;
    if (!m_rockFuture.valid()) m_rockFuture = rockFuture();
    if (m_rockFuture.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return nullptr;
    m_rockSource = m_rockFuture.get();
    const assets::ModelMesh& o = m_rockSource->ordinary;
    std::vector<Vertex> vertices(o.vertices.size());
    std::memcpy(vertices.data(), o.vertices.data(), vertices.size() * sizeof(Vertex));
    m_rock = uploadMesh(m_ctx.device, vertices, o.indices, "Rock", {}, {}, {}, o.levels);
    m_rock.clusters = m_rockSource->source;
    return &m_rock;
}

VirtualGeometry::Mesh& VirtualGeometry::meshOf(const std::shared_ptr<const assets::VirtualSource>& source) {
    std::unique_ptr<Mesh>& found = m_meshes[source.get()];
    if (found) return *found;
    found = std::make_unique<Mesh>();
    Mesh& m = *found;
    m.source = source;
    m.clusters = m_ctx.device.createBuffer({.size = source->clusters.size() * sizeof(VirtualMeshData::Cluster), .usage = rhi::BufferUsage::Storage,
                                            .memory = rhi::MemoryType::GpuOnly, .initialData = source->clusters.data(), .debugName = "VirtualClusters"});
    const vec3 middle = (source->boxMin + source->boxMax) * 0.5f;
    for (const VirtualMeshData::Level& l : source->levels) {
        float& r = m.reach.emplace_back(0.0f);
        for (u32 c = l.firstCluster; c < l.firstCluster + l.clusterCount; ++c) {
            const vec4 g = source->clusters[c].group;
            r = std::max(r, length(g.xyz() - middle) + g.w);
        }
    }
    m.leaf = m.want = m.finest = static_cast<u32>(source->levels.size()); // none yet
    return m;
}

void VirtualGeometry::resize(PassList& passes, Mesh& m, u32 level) {
    // What a level needs ends where it ends: the simpler ones come before it.
    const VirtualMeshData::Level& l = m.source->levels[level];
    const u32 vertices = l.firstVertex + l.vertexCount, indices = l.firstIndex + l.indexCount;
    if (vertices == m.vertexRoom && indices == m.indexRoom) return;
    rhi::Device& d = m_ctx.device;
    const auto make = [&](u64 size, const char* name) {
        return d.createBuffer({.size = std::max<u64>(size, 32), .usage = rhi::BufferUsage::Storage | rhi::BufferUsage::CopySrc | rhi::BufferUsage::CopyDst,
                               .memory = rhi::MemoryType::GpuOnly, .debugName = name});
    };
    const rhi::BufferHandle newVertices = make(u64{vertices} * sizeof(assets::VirtualVertex), "VirtualVertices"), newIndices = make(u64{indices} * sizeof(u32), "VirtualIndices");
    if (m.vertices) {
        const u64 v = u64{std::min(vertices, m.vertexRoom)} * sizeof(assets::VirtualVertex), i = u64{std::min(indices, m.indexRoom)} * sizeof(u32);
        passes.add({.name = "VirtualResize", .color = {}, .depth = {}, .own = true, .record = [from = m.vertices, fromIndices = m.indices, newVertices, newIndices, v, i](rhi::CommandList& cmd) {
            cmd.copyBuffer(from, 0, newVertices, 0, v);
            cmd.copyBuffer(fromIndices, 0, newIndices, 0, i);
        }});
        m_copied.insert(m_copied.end(), {m.vertices, m.indices});
    }
    m.vertices = newVertices;
    m.indices = newIndices;
    m.vertexRoom = vertices;
    m.indexRoom = indices;
}

void VirtualGeometry::write(PassList& passes, Mesh& m, usize to, const Pieces& pieces) {
    const assets::VirtualSource& s = *m.source;
    // Room for the whole of the level the last one belongs to: each about doubles it.
    if (const u32 level = s.pieces[to - 1].level; s.levels[level].firstIndex + s.levels[level].indexCount > m.indexRoom) resize(passes, m, level);
    u64 all = 0;
    for (const std::vector<u8>& p : pieces) all += p.size();
    rhi::Device& d = m_ctx.device;
    const rhi::BufferHandle staging = d.createBuffer({.size = all, .usage = rhi::BufferUsage::CopySrc, .memory = rhi::MemoryType::Upload, .debugName = "VirtualStaging"});
    auto* cpu = static_cast<u8*>(d.mappedPointer(staging));
    struct Copy {
        rhi::BufferHandle into;
        u64 from, at, size;
    };
    std::vector<Copy> copies;
    u64 at = 0;
    for (usize i = 0; i < pieces.size(); ++i) {
        const assets::VirtualSource::Piece& p = s.pieces[m.there + i];
        std::memcpy(cpu + at, pieces[i].data(), pieces[i].size());
        copies.push_back({p.indices ? m.indices : m.vertices, at, u64{p.first} * (p.indices ? sizeof(u32) : sizeof(assets::VirtualVertex)), pieces[i].size()});
        at += pieces[i].size();
    }
    // Where no frame on the way reads: they draw the levels that were there.
    passes.add({.name = "VirtualLoad", .color = {}, .depth = {}, .own = true, .record = [staging, copies = std::move(copies)](rhi::CommandList& cmd) {
        for (const Copy& c : copies) cmd.copyBuffer(staging, c.from, c.into, c.at, c.size);
    }});
    m_copied.push_back(staging);
    m.there = to;
    // The levels whose last piece is there.
    while (m.leaf > 0) {
        const auto next = std::ranges::find_if(s.pieces.rbegin(), s.pieces.rend(), [&](const assets::VirtualSource::Piece& p) { return p.level == m.leaf - 1; });
        if (next != s.pieces.rend() && static_cast<usize>(s.pieces.rend() - next) > m.there) break;
        --m.leaf;
    }
}

namespace {
std::vector<std::vector<u8>> readPieces(const assets::VirtualSource& s, usize from, usize to) {
    std::vector<std::vector<u8>> out;
    for (usize i = from; i < to; ++i) {
        std::optional<std::vector<u8>> p = s.read(s.pieces[i]);
        if (!p) return {};
        out.push_back(std::move(*p));
    }
    return out;
}
} // namespace

void VirtualGeometry::readOn(Mesh& m) {
    if (m.reading.valid() || m.broken || m.there == m.source->pieces.size()) return;
    m.readingTo = m.there;
    for (u64 bytes = 0; m.readingTo < m.source->pieces.size(); ++m.readingTo) {
        bytes += m.source->pieces[m.readingTo].bytes;
        if (bytes > kPerRead && m.readingTo > m.there) break;
    }
    m.reading = std::async(std::launch::async, [source = m.source, from = m.there, to = m.readingTo] { return readPieces(*source, from, to); });
}

void VirtualGeometry::begin(PassList& passes) {
    m_prepared.clear();
    m_drawn = {};
    for (const rhi::BufferHandle b : m_copied) m_ctx.device.destroy(b); // the last view's passes are recorded
    m_copied.clear();
    const u64 now = m_ctx.device.frameNumber();
    std::erase_if(m_batches, [&](auto& entry) {
        if (entry.second.used + kUnused > now) return false;
        release(entry.second);
        return true;
    });
    for (auto it = m_meshes.begin(); it != m_meshes.end();) {
        Mesh& m = *it->second;
        // Not drawn for a while, or its model is gone: only this still has it.
        if (m.used + kUnused <= now || m.source.use_count() == 1 + (m.reading.valid() ? 1 : 0)) {
            std::erase_if(m_batches, [&](auto& entry) { // made with its buffers
                if (std::get<0>(entry.first) != it->first) return false;
                release(entry.second);
                return true;
            });
            release(m);
            it = m_meshes.erase(it);
            continue;
        }
        if (m.reading.valid() && m.reading.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            const Pieces pieces = m.reading.get();
            if (!pieces.empty()) {
                write(passes, m, m.readingTo, pieces);
            } else {
                m.broken = true;
                log::warn("Virtual geometry: {} is gone or damaged, so its model stays as simple as it is. Import it again to mend it", m.source->file.string());
            }
        }
        ++it;
    }
}

bool VirtualGeometry::loading() const {
    return std::ranges::any_of(m_meshes, [](const auto& entry) { return entry.second->reading.valid() || (entry.second->want < entry.second->leaf && !entry.second->broken); });
}

u64 VirtualGeometry::bytes() const {
    u64 all = 0;
    for (const auto& [source, m] : m_meshes) all += u64{m->vertexRoom} * sizeof(assets::VirtualVertex) + u64{m->indexRoom} * sizeof(u32) + source->clusters.size() * sizeof(VirtualMeshData::Cluster);
    return all;
}

void VirtualGeometry::select(PassList& passes, const GpuMesh& mesh, Look look, rhi::DescriptorSetHandle textures, std::span<const Instance> instances, const View& view) {
    if (!mesh.clusters || mesh.clusters->levels.empty() || instances.empty()) return;
    rhi::Device& d = m_ctx.device;
    const u64 now = d.frameNumber();
    Mesh& m = meshOf(mesh.clusters);
    const assets::VirtualSource& data = *m.source;
    const auto last = static_cast<u32>(data.levels.size() - 1);
    const auto clusterCount = static_cast<u32>(data.clusters.size());
    if (m.leaf > last && !m.broken) { // new: the simplest levels right away
        usize to = 0;
        for (u64 bytes = 0; to < data.pieces.size() && (data.pieces[to].level == last || bytes + data.pieces[to].bytes <= kAtOnce); ++to) bytes += data.pieces[to].bytes;
        const Pieces pieces = readPieces(data, 0, to);
        m.broken = pieces.empty();
        if (m.broken) log::warn("Virtual geometry: {} is gone or damaged, so its model isn't drawn. Import it again to mend it", data.file.string());
        else write(passes, m, to, pieces);
        m.want = m.finest = m.leaf;
    }
    if (m.leaf > last) return;
    if (m.used != now) { // once a frame, after every view of the last one
        m.used = now;
        m.finest = std::min(m.finest, m.want);
        if (m.want < m.leaf) readOn(m); // nearer than it's been: the next finer level, a part at a time
        if (m.finest <= m.leaf || m.reading.valid()) {
            m.calm = 0;
            m.finest = last;
        } else if (++m.calm >= kCalm) { // the finest haven't been needed for a while
            m.leaf = m.finest;
            m.calm = 0;
            m.finest = last;
            resize(passes, m, m.leaf);
            for (m.there = 0; m.there < data.pieces.size() && data.pieces[m.there].level >= m.leaf;) ++m.there;
        }
        m.want = last;
    }

    Batch& b = m_batches[{m.source.get(), look.value(), textures ? u64{textures.index} << 32 | textures.generation : 0}];
    b.used = now;
    if (!b.draw) {
        const u32 none[8] = {kCorners, 0, 0, 0, 0, 0, 0, 0};
        b.draw = d.createBuffer({.size = sizeof(none), .usage = rhi::BufferUsage::Storage | rhi::BufferUsage::Indirect, .memory = rhi::MemoryType::GpuOnly,
                                 .initialData = none, .debugName = "VirtualDraw"});
        const std::vector<u32> zeros(rhi::kMaxFramesInFlight * 2, 0);
        b.drawn = d.createBuffer({.size = zeros.size() * sizeof(u32), .usage = rhi::BufferUsage::Storage, .memory = rhi::MemoryType::Readback,
                                  .initialData = zeros.data(), .debugName = "VirtualDrawn"});
    }
    // What the GPU said, kMaxFramesInFlight frames ago, of this frame's slot.
    if (const auto* said = static_cast<const u32*>(d.mappedPointer(b.drawn))) {
        m_drawn.clusters += said[d.frameIndex() * 2];
        m_drawn.triangles += said[d.frameIndex() * 2 + 1];
    }

    // Each instance's levels: none finer than its nearest point needs (nor than is there), and from there to the coarsest.
    std::vector<Work> works;
    std::vector<const ObjectInstance*> objects;
    works.reserve(instances.size());
    const vec3 center = (data.boxMin + data.boxMax) * 0.5f;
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
    if (wanted > b.room) {
        b.room = std::bit_ceil(std::max(wanted, 1u << 10));
        if (b.visible) d.destroy(b.visible); // once the frames that use it are done
        b.visible = d.createBuffer({.size = u64{b.room} * sizeof(u32) * 2, .usage = rhi::BufferUsage::Storage, .memory = rhi::MemoryType::GpuOnly,
                                    .debugName = "VirtualVisible"});
        remade = true;
    }
    if (remade || !b.drawSet || b.objects != m_objects.buffer || b.vertices != m.vertices) {
        b.objects = m_objects.buffer;
        b.vertices = m.vertices; // made again together with the indices
        if (b.drawSet) d.destroy(b.drawSet);
        b.drawSet = d.createDescriptorSet(m_drawLayout);
        const rhi::DescriptorWrite writes[] = {{.binding = 0, .buffer = m.vertices}, {.binding = 1, .buffer = m.vertices}, {.binding = 2, .buffer = m.indices}, {.binding = 3, .buffer = m.clusters},
                                               {.binding = 4, .buffer = b.visible},
                                               {.binding = 5, .buffer = m_objects.buffer, .range = u64{m_objects.perFrame} * m_objects.stride * rhi::kMaxFramesInFlight}};
        d.updateDescriptorSet(b.drawSet, writes);
    }
    if (remade || !b.selectSet || b.work != m_work.buffer) {
        if (b.selectSet) d.destroy(b.selectSet);
        b.selectSet = d.createDescriptorSet(m_selectLayout);
        b.work = m_work.buffer;
        const rhi::DescriptorWrite writes[] = {m_ctx.uniformWrite(0, sizeof(SelectUniforms)),
                                               {.binding = 1, .buffer = m_work.buffer, .range = u64{m_work.perFrame} * m_work.stride * rhi::kMaxFramesInFlight},
                                               {.binding = 2, .buffer = m.clusters},
                                               {.binding = 3, .buffer = b.visible},
                                               {.binding = 4, .buffer = b.draw},
                                               {.binding = 5, .buffer = b.drawn}};
        d.updateDescriptorSet(b.selectSet, writes);
    }

    SelectUniforms u{};
    const auto planes = view.frustum.normalizedPlanes();
    for (usize i = 0; i < 6; ++i) u.planes[i] = planes[i];
    u.eye = vec4(view.eye, view.flat ? 1.0f : 0.0f);
    u.detail = {view.pixelsPerError, view.allowed, 0.0f, 0.0f};
    u.counts[0] = static_cast<u32>(total);
    u.counts[1] = workCount;
    u.counts[2] = b.room;
    u.counts[3] = firstWork;
    u.more[0] = d.frameIndex();
    const u32 offset = m_ctx.uniforms(u);
    const u32 groups = static_cast<u32>((total + 63) / 64);
    passes.add({.name = "VirtualSelect", .color = {}, .depth = {}, .compute = true,
                .record = [this, set = b.selectSet, draw = b.draw, visible = b.visible, offset, groups](rhi::CommandList& cmd) {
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
    m_prepared.push_back({look, b.draw, b.drawSet, m_objects.set, textures});
}

rhi::PipelineHandle VirtualGeometry::pipeline(Look look) {
    rhi::PipelineHandle& p = m_draw[look.value()];
    if (p) return p;
    const auto shader = [&](rhi::ShaderStage stage, const char* entry) {
        const bool rays = look.rays && stage == rhi::ShaderStage::Fragment;
        if (look.rich && rays) return m_ctx.shader(shaders::mesh_rich_rays::metalCode(), shaders::mesh_rich_rays::spirvCode(), stage, entry, entry);
        if (rays) return m_ctx.shader(shaders::mesh_pbr_rays::metalCode(), shaders::mesh_pbr_rays::spirvCode(), stage, entry, entry);
        if (look.rich) return m_ctx.shader(shaders::mesh_rich::metalCode(), shaders::mesh_rich::spirvCode(), stage, entry, entry);
        return m_ctx.shader(shaders::mesh_pbr::metalCode(), shaders::mesh_pbr::spirvCode(), stage, entry, entry);
    };
    const bool plain = !look.textured && !look.colored && !look.rich;
    const rhi::DescriptorSetLayoutHandle layouts[] = {m_ctx.ringLayout, m_mapsLayout, m_viewLayout, m_drawLayout};
    return p = m_ctx.pipeline({.vertexShader = shader(rhi::ShaderStage::Vertex, plain ? "vsVirtual" : "vsVirtualFull"),
                               .fragmentShader = shader(rhi::ShaderStage::Fragment, plain ? "fsVirtual" : look.normalMapped ? "fsVirtualMapped" : look.textured ? "fsVirtualTextured" : "fsVirtualColored"),
                               .setLayouts = layouts,
                               .cullMode = look.doubleSided ? rhi::CullMode::None : look.mirrored ? rhi::CullMode::Front : rhi::CullMode::Back,
                               .wireframe = look.wire,
                               .depth = {true, true, rhi::CompareOp::Greater},
                               .colorFormats = kHdrFormats,
                               .depthFormat = kDepthFormat,
                               .sampleCount = look.samples ? 4u : 1u,
                               .debugName = "VirtualMesh"});
}

void VirtualGeometry::draw(rhi::CommandList& cmd, u32 frame, rhi::DescriptorSetHandle viewSet) {
    for (const Prepared& p : m_prepared) {
        const u32 offsets[] = {frame};
        cmd.setPipeline(pipeline(p.look));
        cmd.bindDescriptorSet(0, p.objects, offsets);
        if (p.look.textured) cmd.bindDescriptorSet(1, p.textures);
        cmd.bindDescriptorSet(2, viewSet);
        cmd.bindDescriptorSet(3, p.set);
        cmd.setIndexBuffer(m_corners, rhi::IndexType::U16);
        cmd.drawIndexedIndirect(p.draw, 0);
        ++m_ctx.stats.drawCalls;
    }
}

} // namespace ayana::render
