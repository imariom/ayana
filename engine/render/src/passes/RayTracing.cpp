#include "RayTracing.h"

#include "ayana/core/Log.h"
#include "ayana/core/Profile.h"
#include "ayana/render/MaterialCache.h"
#include "ayana/render/PassList.h"
#include "ayana/render/Styles.h"

#include <ayana/shaders/decal_picture.h>
#include <ayana/shaders/ray_triangles.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>

namespace ayana::render {

using namespace math;
using rhi::BufferUsage;
using rhi::DescriptorType;
using rhi::ResourceState;

namespace {
// Mirrors RayObject in shaders/mesh_pbr.slang.
struct alignas(16) RayObject {
    vec4 toWorld[3], color, emissive, uv;
    u32 more[4];
};
static_assert(sizeof(RayObject) == 112);
struct alignas(16) ReadUniforms { // ray_triangles.slang
    u32 triangles, firstIndex, shortIndices, firstTriangle, posed, firstJoint, colored, pad = 0;
};
struct alignas(16) PictureUniforms { // decal_picture.slang
    vec4 size;
};
constexpr rhi::Format kPictureFormat = rhi::Format::RGBA8UnormSrgb;
constexpr u8 kSeen = 1, kCasting = 2; // rays.slangh

u64 idOf(rhi::BufferHandle b) { return u64{b.index} << 32 | b.generation; }
} // namespace

RayTracing::RayTracing(Context& ctx) : m_ctx(ctx) {
    m_objects = {.what = "traced objects", .stride = sizeof(RayObject), .perFrame = 256, .maxPerFrame = 1u << 16};
    if (!available()) return;
    rhi::Device& d = ctx.device;
    std::vector<rhi::DescriptorBinding> bindings{{0, DescriptorType::UniformBufferDynamic, rhi::ShaderStage::Compute}};
    for (u32 i = 1; i < 8; ++i) bindings.push_back({i, DescriptorType::StorageBuffer, rhi::ShaderStage::Compute});
    m_layout = d.createDescriptorSetLayout({bindings});
    m_read = ctx.computePipeline({.shader = ctx.shader(shaders::ray_triangles::metalCode(), shaders::ray_triangles::spirvCode(), rhi::ShaderStage::Compute, "csTriangles", "ray_triangles"),
                                  .setLayouts = {&m_layout, 1}, .groupX = 64, .debugName = "RayTriangles"});
    const auto shader = [&](rhi::ShaderStage stage, const char* entry) { return ctx.shader(shaders::decal_picture::metalCode(), shaders::decal_picture::spirvCode(), stage, entry, "decal_picture"); };
    const rhi::DescriptorSetLayoutHandle layouts[] = {ctx.uniformLayout, ctx.textureLayout};
    m_picture = ctx.pipeline({.vertexShader = shader(rhi::ShaderStage::Vertex, "vsMain"), .fragmentShader = shader(rhi::ShaderStage::Fragment, "fsMain"), .setLayouts = layouts,
                              .cullMode = rhi::CullMode::None, .colorFormats = {&kPictureFormat, 1}, .debugName = "RayPicture"});
    m_pictureParams = ctx.uniformSet(sizeof(PictureUniforms));
    ctx.createRing(m_objects, m_objects.perFrame);
}

RayTracing::~RayTracing() {
    if (!available()) return;
    rhi::Device& d = m_ctx.device;
    for (const auto& [key, t] : m_meshes) {
        d.destroy(t.structure);
        if (t.corners) d.destroy(t.corners);
    }
    for (const View& v : m_views) d.destroy(v.scene);
    for (const rhi::BufferHandle b : {m_triangles, m_outgrown})
        if (b) d.destroy(b);
    if (m_pictures) d.destroy(m_pictures);
    d.destroy(m_pictureParams);
    d.destroy(m_layout);
    m_ctx.destroyRing(m_objects);
}

bool RayTracing::allocate(u32 triangles, u32& first) {
    for (auto it = m_free.begin(); it != m_free.end(); ++it) {
        if (it->second < triangles) continue;
        first = it->first;
        it->first += triangles;
        it->second -= triangles;
        if (it->second == 0) m_free.erase(it);
        return true;
    }
    if (m_end + triangles > kMost) return false;
    first = m_end;
    m_end += triangles;
    if (m_end <= m_room) return true;
    const u32 room = std::max(std::bit_ceil(m_end), 1u << 14);
    if (m_outgrown) m_ctx.device.destroy(m_triangles); // it grew twice at once: nothing was read into this one yet
    else {
        m_outgrown = m_triangles;
        m_outgrownRoom = m_room;
    }
    m_triangles = m_ctx.device.createBuffer({.size = u64{room} * kRecord, .usage = BufferUsage::Storage | BufferUsage::CopySrc | BufferUsage::CopyDst, .debugName = "RayTriangles"});
    m_room = room;
    return true;
}

void RayTracing::letGo(const Traced& t) {
    m_ctx.device.destroy(t.structure);
    if (t.corners) m_ctx.device.destroy(t.corners);
    auto at = std::ranges::lower_bound(m_free, std::pair{t.first, t.triangles});
    at = m_free.insert(at, {t.first, t.triangles});
    if (at + 1 != m_free.end() && at->first + at->second == (at + 1)->first) { // one with its neighbors
        at->second += (at + 1)->second;
        m_free.erase(at + 1);
    }
    if (at != m_free.begin() && (at - 1)->first + (at - 1)->second == at->first) {
        (at - 1)->second += at->second;
        m_free.erase(at);
    }
}

i32 RayTracing::layerOf(rhi::TextureHandle picture) {
    if (!picture) return -1;
    const u64 now = m_ctx.device.frameNumber();
    Layer* free = nullptr;
    for (Layer& l : m_layers) {
        if (l.used && l.picture == picture) {
            l.used = now;
            return static_cast<i32>(&l - m_layers.data());
        }
        if (l.used + 4 < now && (!free || l.used < free->used)) free = &l; // not in a frame that's still being drawn
    }
    if (m_layers.size() < kPictures && m_layers.size() < m_pictureRoom) free = &m_layers.emplace_back(); // rather than one that may be back soon
    else if (!free) {
        if (m_layers.size() >= kPictures) return -1;
        free = &m_layers.emplace_back();
    }
    *free = {.picture = picture, .used = now};
    return static_cast<i32>(free - m_layers.data());
}

void RayTracing::prepare(PassList& passes, std::span<const Item> items, vec3 eye, rhi::BufferHandle joints, u64 jointBytes, u32 firstJoint) {
    AYANA_PROFILE_SCOPE_IN(Render, "Ray tracing's scene");
    rhi::Device& d = m_ctx.device;
    const u64 now = d.frameNumber();
    if (m_viewsFrame != now) {
        m_viewsFrame = now;
        m_view = 0;
        for (auto it = m_meshes.begin(); it != m_meshes.end();) { // those gone for a while
            if (it->second.used + 60 >= now) {
                ++it;
                continue;
            }
            letGo(it->second);
            it = m_meshes.erase(it);
        }
    }

    const auto posedBy = [](const Item& i) { return i.draw->firstJoint >= 0 && i.mesh->skinBuffer; };
    const auto changes = [&](const Item& i) { return i.mesh->moving || posedBy(i); };
    std::vector<const Item*> all;
    std::vector<std::pair<float, const Item*>> posed;
    for (const Item& i : items) {
        if (i.mesh->vertexCount == 0 || i.mesh->indexCount < 3) continue;
        if (i.draw->gpuMaterial && (i.draw->gpuMaterial->asset.blend == MaterialBlend::Transparent || i.draw->gpuMaterial->asset.blend == MaterialBlend::Additive)) continue; // rays go through
        if (changes(i)) {
            const bool own = i.draw->firstJoint >= 0;
            const vec3 middle = own ? (i.draw->boxMin + i.draw->boxMax) * 0.5f : (i.mesh->boundsMin + i.mesh->boundsMax) * 0.5f;
            posed.push_back({length(transformPoint(i.draw->model, middle) - eye), &i});
        } else all.push_back(&i);
    }
    std::ranges::sort(posed, {}, &std::pair<float, const Item*>::first);
    u32 budget = kPosed;
    for (const auto& [away, i] : posed) {
        const u32 triangles = i->mesh->indexCount / 3;
        if (triangles > budget) continue;
        budget -= triangles;
        all.push_back(i);
    }

    std::vector<Work> work;
    std::vector<rhi::AccelerationHandle> builds;
    std::vector<rhi::AccelerationInstance> instances;
    void* cpu = nullptr;
    auto room = static_cast<u32>(all.size());
    const u32 firstObject = room ? m_ctx.allocFrom(m_objects, room, cpu) : 0;
    auto* out = static_cast<RayObject*>(cpu);
    bool full = room < all.size();
    instances.reserve(room);
    for (const Item* i : std::span(all).first(room)) {
        const GpuMesh& mesh = *i->mesh;
        const DrawItem& item = *i->draw;
        const bool own = posedBy(*i);
        MeshLevel part = mesh.level(0);
        for (u32 n = 1; part.indexCount / 3 > kSimpler && n <= mesh.levels.size(); ++n) part = mesh.level(n);
        const Key key{idOf(mesh.vertexBuffer), !own ? 0 : item.id ? item.id : u64{1} << 63 | static_cast<u32>(item.firstJoint)};
        auto [it, isNew] = m_meshes.try_emplace(key);
        Traced& t = it->second;
        const u32 triangles = part.indexCount / 3;
        if (isNew) {
            if (!allocate(triangles, t.first)) {
                m_meshes.erase(it);
                full = true;
                continue;
            }
            t.triangles = triangles;
            rhi::AccelerationDesc desc{.vertices = mesh.vertexBuffer, .vertexStride = sizeof(Vertex), .vertexCount = mesh.vertexCount, .indices = mesh.indexBuffer, .indexType = mesh.indexType,
                                       .indexOffset = u64{part.firstIndex} * (mesh.indexType == rhi::IndexType::U16 ? 2 : 4), .indexCount = triangles * 3, .rebuilt = changes(*i), .debugName = "RayMesh"};
            if (own) {
                t.corners = d.createBuffer({.size = u64{triangles} * 36, .usage = BufferUsage::Storage | BufferUsage::Rays, .debugName = "RayCorners"});
                desc = {.vertices = t.corners, .vertexStride = 12, .vertexCount = triangles * 3, .rebuilt = true, .debugName = "RayPosed"};
            }
            t.structure = d.createAcceleration(desc);
        }
        if (isNew || (changes(*i) && std::ranges::find(builds, t.structure) == builds.end())) {
            work.push_back({&mesh, &t, part.firstIndex, own ? static_cast<i32>(firstJoint) + item.firstJoint : -1});
            builds.push_back(t.structure);
        }
        t.used = now;

        const mat4& m = item.model;
        const mat4 n = transpose(inverse(m));
        const float scale = std::cbrt(std::abs(dot(cross(m.cols[0].xyz(), m.cols[1].xyz()), m.cols[2].xyz())));
        RayObject o{};
        for (int r = 0; r < 3; ++r) o.toWorld[r] = {n.cols[0][r], n.cols[1][r], n.cols[2][r], 0.0f};
        o.toWorld[0].w = scale;
        o.toWorld[1].w = item.material.metallic;
        o.toWorld[2].w = item.material.roughness;
        o.color = vec4(item.material.baseColor, 1.0f);
        o.uv = {item.uvRect.z - item.uvRect.x, item.uvRect.w - item.uvRect.y, item.uvRect.x, item.uvRect.y};
        i32 layers[3] = {-1, -1, -1};
        bool holes = false;
        if (const GpuMaterial* look = item.gpuMaterial; look && !look->bare) {
            const MaterialAsset& a = look->asset;
            o.color = vec4(a.baseColor * item.tint, 1.0f);
            o.emissive = vec4(a.emissive * a.emissiveStrength, a.cutoff);
            o.uv.x *= a.tiling.x;
            o.uv.y *= a.tiling.y;
            holes = a.blend == MaterialBlend::Cutout;
            if (look->shaderFor(ShaderUse::Mesh)) { // a project's: nobody but it knows its color, so about that of its first picture
                holes = false;
                layers[0] = layerOf(look->textures[0] ? look->textures[0] : look->baseColor);
                if (a.shader == terrainStyle().path) o.color = vec4(look->values[0].xyz() * item.tint, 1.0f), o.toWorld[1].w = 0.0f, o.toWorld[2].w = 0.9f; // a landscape's first layer
                o.uv = {};
            } else {
                o.toWorld[1].w = a.metallic;
                o.toWorld[2].w = a.roughness;
                layers[0] = layerOf(look->baseColor);
                if (length(a.emissive) * a.emissiveStrength > 0.0f) layers[1] = layerOf(look->emissive);
                layers[2] = layerOf(look->metallicRoughness);
            }
        }
        o.more[0] = t.first;
        for (int k = 0; k < 3; ++k) o.more[k + 1] = static_cast<u32>(layers[k]);
        const auto place = static_cast<u32>(instances.size());
        std::memcpy(out + place, &o, sizeof o);
        rhi::AccelerationInstance& in = instances.emplace_back();
        in.triangles = t.structure;
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 4; ++c) in.transform[r * 4 + c] = m.cols[c][r];
        in.id = firstObject + place;
        in.opaque = !holes;
        in.mask = static_cast<u8>(kSeen | (item.castsShadow ? kCasting : 0));
    }
    if (full && !std::exchange(m_warned, true)) log::warn("Ray tracing: the scene is too large, so some objects aren't in reflections");

    if (m_view == m_views.size()) m_views.emplace_back();
    View& v = m_views[m_view++];
    if (const auto count = std::max(static_cast<u32>(instances.size()), 1u); count > v.room) {
        if (v.scene) d.destroy(v.scene);
        v.room = std::max(std::bit_ceil(count), 256u);
        v.scene = d.createAcceleration({.maxInstances = v.room, .debugName = "RayScene"});
    }
    m_scene = v.scene;
    u32 dummy = 0;
    if (!m_triangles) { // an empty scene still has to have something to read
        allocate(1, dummy);
        m_end = 0;
    }
    if (const u32 most = std::bit_ceil(std::max<u32>(static_cast<u32>(m_layers.size()), 8u)); most > m_pictureRoom) { // twice as many, and all of them again
        if (m_pictures) d.destroy(m_pictures);
        m_pictures = d.createTexture({.type = rhi::TextureType::Array2D, .width = kPictureSize, .height = kPictureSize, .layers = most, .mipLevels = rhi::maxMipLevels(kPictureSize, kPictureSize),
                                      .format = kPictureFormat, .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::Sampled, .debugName = "RayPictures"});
        m_pictureRoom = most;
        m_freshPictures = true;
        for (Layer& l : m_layers) l.filled = false;
    }
    m_ctx.stats.tracedObjects = static_cast<u32>(instances.size());
    m_ctx.stats.tracedTriangles = 0;
    for (const auto& [key, t] : m_meshes) m_ctx.stats.tracedTriangles += t.triangles;

    passes.add({.name = "RayScene", .color = {}, .depth = {}, .own = true, .record = [this, joints, jointBytes, scene = m_scene, work = std::move(work), builds = std::move(builds), instances = std::move(instances)](rhi::CommandList& cmd) {
        if (m_outgrown) {
            cmd.copyBuffer(m_outgrown, 0, m_triangles, 0, u64{m_outgrownRoom} * kRecord);
            m_ctx.device.destroy(m_outgrown); // once the frame is drawn
            m_outgrown = {};
        }
        fillPictures(cmd);
        if (!work.empty()) read(cmd, work, joints, jointBytes);
        cmd.buildAccelerations(builds);
        cmd.buildInstances(scene, instances);
    }});
}

void RayTracing::read(rhi::CommandList& cmd, std::span<const Work> work, rhi::BufferHandle joints, u64 jointBytes) {
    rhi::Device& d = m_ctx.device;
    cmd.beginComputePass("RayTriangles");
    cmd.setPipeline(m_read);
    for (const Work& w : work) {
        const GpuMesh& m = *w.mesh;
        const auto or_ = [&](rhi::BufferHandle b) { return b ? b : m.vertexBuffer; }; // what isn't there isn't read
        const rhi::DescriptorSetHandle set = d.createDescriptorSet(m_layout);
        const bool posed = w.firstJoint >= 0 && joints;
        const rhi::DescriptorWrite writes[] = {m_ctx.uniformWrite(0, sizeof(ReadUniforms)),
                                               {.binding = 1, .buffer = m.vertexBuffer},
                                               {.binding = 2, .buffer = m.indexBuffer},
                                               {.binding = 3, .buffer = or_(m.skinBuffer)},
                                               {.binding = 4, .buffer = or_(m.colorBuffer)},
                                               {.binding = 5, .buffer = posed ? joints : m.vertexBuffer, .range = posed ? jointBytes : 0},
                                               {.binding = 6, .buffer = m_triangles},
                                               {.binding = 7, .buffer = w.into->corners ? w.into->corners : m_triangles}};
        d.updateDescriptorSet(set, writes);
        const u32 offsets[] = {m_ctx.uniforms(ReadUniforms{w.into->triangles, w.firstIndex, m.indexType == rhi::IndexType::U16 ? 1u : 0u, w.into->first, posed ? 1u : 0u,
                                                           posed ? static_cast<u32>(w.firstJoint) : 0u, m.colorBuffer ? 1u : 0u})};
        cmd.bindDescriptorSet(0, set, offsets);
        cmd.dispatch((w.into->triangles + 63) / 64);
        d.destroy(set); // once the frame is drawn
    }
    cmd.endComputePass();
}

void RayTracing::fillPictures(rhi::CommandList& cmd) {
    if (std::ranges::all_of(m_layers, &Layer::filled) && !m_freshPictures) return;
    rhi::Device& d = m_ctx.device;
    const rhi::TextureBarrier start[] = {{m_pictures, std::exchange(m_freshPictures, false) ? ResourceState::Undefined : ResourceState::ShaderRead, ResourceState::RenderTarget}},
                              done[] = {{m_pictures, ResourceState::RenderTarget, ResourceState::ShaderRead}};
    cmd.barrier(start);
    for (Layer& l : m_layers) {
        if (l.filled) continue;
        l.filled = true;
        if (l.used + 4 < d.frameNumber() || !d.textureDesc(l.picture)) continue; // it may be gone
        const rhi::DescriptorSetHandle from = m_ctx.textureSet(l.picture, m_ctx.linearClamp);
        for (u32 mip = 0; mip < rhi::maxMipLevels(kPictureSize, kPictureSize); ++mip) {
            const u32 side = rhi::mipSize(kPictureSize, mip);
            const auto size = static_cast<float>(side);
            const rhi::ColorAttachment color{.texture = m_pictures, .load = rhi::LoadOp::DontCare, .mip = mip, .layer = static_cast<u32>(&l - m_layers.data())};
            cmd.beginRenderPass({.colors = {&color, 1}, .depth = {}, .debugName = "RayPicture"});
            cmd.setViewport({0, 0, size, size, 0, 1});
            cmd.setScissor({0, 0, side, side});
            cmd.setPipeline(m_picture);
            const u32 offsets[] = {m_ctx.uniforms(PictureUniforms{{size, 0, 0, 0}})};
            cmd.bindDescriptorSet(0, m_pictureParams, offsets);
            cmd.bindDescriptorSet(1, from);
            cmd.draw(3);
            cmd.endRenderPass();
        }
        d.destroy(from); // once the frame is drawn
    }
    cmd.barrier(done);
}

} // namespace ayana::render
