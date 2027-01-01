#include "Decals.h"

#include <ayana/core/Log.h>
#include <ayana/shaders/decal_picture.h>

#include <algorithm>
#include <bit>

namespace ayana::render {

using namespace math;
using rhi::ResourceState;

namespace {
// Mirrors Decal in shaders/mesh_pbr.slang.
struct alignas(16) DecalInstance {
    mat4 toBox;
    vec4 color, surface, glow, more;
};
struct alignas(16) PictureUniforms { // decal_picture.slang
    vec4 size;
};
constexpr rhi::Format kColorFormat = rhi::Format::RGBA8UnormSrgb, kPlainFormat = rhi::Format::RGBA8Unorm;
} // namespace

Decals::Decals(Context& ctx) : m_ctx(ctx) {
    const auto shader = [&](rhi::ShaderStage stage, const char* entry) {
        return ctx.shader(shaders::decal_picture::codes(), stage, entry, "decal_picture");
    };
    const rhi::DescriptorSetLayoutHandle layouts[] = {ctx.uniformLayout, ctx.textureLayout};
    rhi::GraphicsPipelineDesc desc{.vertexShader = shader(rhi::ShaderStage::Vertex, "vsMain"), .fragmentShader = shader(rhi::ShaderStage::Fragment, "fsMain"), .setLayouts = layouts,
                                   .cullMode = rhi::CullMode::None, .colorFormats = {&kColorFormat, 1}, .debugName = "DecalPicture"};
    m_color = ctx.pipeline(desc);
    desc.colorFormats = {&kPlainFormat, 1};
    desc.debugName = "DecalNormals";
    m_plain = ctx.pipeline(desc);
    m_params = ctx.uniformSet(sizeof(PictureUniforms));
    const auto clampTo = rhi::AddressMode::ClampToEdge;
    m_sampler = ctx.device.createSampler({.addressU = clampTo, .addressV = clampTo, .addressW = clampTo});
    const u32 white = 0xFFFFFFFF;
    m_none = ctx.device.createTexture({.type = rhi::TextureType::Array2D, .format = kPlainFormat, .usage = rhi::TextureUsage::Sampled, .initialData = &white, .debugName = "NoDecals"});
    m_decals = {.what = "decals", .stride = sizeof(DecalInstance), .perFrame = 64, .maxPerFrame = 1u << 15};
    m_cells = {.what = "decal cells", .stride = sizeof(u32), .perFrame = LightGrid::kCells * 2, .maxPerFrame = 1u << 22};
    ctx.createRing(m_decals, m_decals.perFrame);
    ctx.createRing(m_cells, m_cells.perFrame);
}

Decals::~Decals() {
    rhi::Device& d = m_ctx.device;
    for (const rhi::TextureHandle t : {m_none, m_pictures, m_normals})
        if (t) d.destroy(t);
    d.destroy(m_params);
    d.destroy(m_sampler);
    m_ctx.destroyRing(m_decals);
    m_ctx.destroyRing(m_cells);
}

i32 Decals::layerFor(rhi::TextureHandle picture, rhi::TextureHandle normal) {
    const u64 now = m_ctx.device.frameNumber();
    Layer* free = nullptr;
    for (Layer& l : m_layers) {
        if (l.used && l.picture == picture && l.normal == normal) {
            l.used = now;
            return static_cast<i32>(&l - m_layers.data());
        }
        if (l.used + 4 < now && (!free || l.used < free->used)) free = &l; // not in a frame that's still being drawn
    }
    if (!free) {
        if (m_layers.size() >= kMaxPictures) return -1;
        free = &m_layers.emplace_back();
    }
    *free = {.picture = picture, .normal = normal, .used = now};
    return static_cast<i32>(free - m_layers.data());
}

void Decals::prepare(PassList& passes, FrameUniforms& fu, const RenderWorld& world, const Camera& camera, float aspect) {
    m_count = 0;
    std::fill(std::begin(fu.decals), std::end(fu.decals), 0u);
    if ((world.decals.empty() && world.ownDecals.empty()) || world.shading == Shading::Wireframe) return;
    m_seen.clear();
    const Frustum view(fu.viewProj);
    const vec3 half{0.5f, 0.5f, 0.5f};
    const auto shownAt = [&](const DecalDraw& d, vec3 at) { return d.fadeDistance > 0.0f ? clamp((d.fadeDistance - length(at - camera.position)) / (d.fadeDistance * 0.2f), 0.0f, 1.0f) : 1.0f; };
    const auto shown = [&](const DecalDraw& d) { return shownAt(d, d.box.cols[3].xyz()); };
    for (const DecalDraw& d : world.decals)
        if (d.opacity > 0.0f && shown(d) > 0.0f && view.sees(d.box, -half, half)) m_seen.push_back(&d);
    const std::span<const DecalDraw> own = std::span(world.ownDecals).first(std::min<usize>(world.ownDecals.size(), kMaxDecals)); // characters' (D-460): all of them, in their places
    if (m_seen.empty() && own.empty()) return;
    if (m_seen.size() > kMaxDecals) { // the nearest count
        if (!std::exchange(m_warned, true)) log::warn("Too many decals in view: {} of {} show", kMaxDecals, m_seen.size());
        std::ranges::nth_element(m_seen, m_seen.begin() + kMaxDecals, {}, [&](const DecalDraw* d) { return length(d->box.cols[3].xyz() - camera.position); });
        m_seen.resize(kMaxDecals);
        std::ranges::sort(m_seen); // as they came
    }
    std::ranges::stable_sort(m_seen, {}, &DecalDraw::order);

    m_spheres.clear();
    for (const DecalDraw* d : m_seen) {
        const mat4& b = d->box;
        const float across = dot(b.cols[0].xyz(), b.cols[0].xyz()) + dot(b.cols[1].xyz(), b.cols[1].xyz()) + dot(b.cols[2].xyz(), b.cols[2].xyz());
        m_spheres.push_back(vec4(b.cols[3].xyz(), std::sqrt(across) * 0.5f));
    }
    m_grid.buildAround(m_spheres, camera, aspect);
    const auto placed = static_cast<u32>(m_seen.size());
    auto count = placed + static_cast<u32>(own.size()), cells = static_cast<u32>(m_grid.cells.size());
    const u32 wanted = count, wantedCells = cells;
    void *data = nullptr, *cellData = nullptr;
    const u32 first = m_ctx.allocFrom(m_decals, count, data), firstCell = m_ctx.allocFrom(m_cells, cells, cellData);
    if (count < wanted || cells < wantedCells) return; // far too many views in a frame: this one goes without
    auto* out = static_cast<DecalInstance*>(data);
    const auto put = [&](const DecalDraw* d, float seen) {
        const bool pictured = d->picture.valid(), bumpy = d->normal.valid();
        const i32 layer = pictured || bumpy ? layerFor(d->picture, d->normal) : 0;
        *out++ = {inverse(d->box), vec4(d->color, layer < 0 ? 0.0f : d->opacity * seen), vec4(d->metallic, d->roughness, d->normalStrength, d->minCosine),
                  vec4(d->glow, static_cast<float>(std::max(layer, 0))), vec4(pictured ? 1.0f : 0.0f, bumpy ? 1.0f : 0.0f, d->cover, 0.0f)};
    };
    for (const DecalDraw* d : m_seen) put(d, shown(*d));
    for (const DecalDraw& d : own) put(&d, shownAt(d, d.at));
    std::memcpy(cellData, m_grid.cells.data(), m_grid.cells.size() * sizeof(u32));
    fu.decals[0] = first;
    fu.decals[1] = firstCell;
    fu.decals[2] = count;
    fu.decals[3] = placed;
    fu.decalSlices = vec4(m_grid.start, m_grid.scale, 0, 0);
    m_count = count;
    fill(passes);
}

void Decals::fill(PassList& passes) {
    rhi::Device& d = m_ctx.device;
    if (std::ranges::all_of(m_layers, &Layer::filled)) return;
    if (const u32 room = std::bit_ceil(std::max<u32>(static_cast<u32>(m_layers.size()), 4u)); room > m_room) { // twice as many, and all of them again
        const auto make = [&](rhi::TextureHandle& t, rhi::Format format, const char* name) {
            if (t) d.destroy(t);
            t = d.createTexture({.type = rhi::TextureType::Array2D, .width = kSize, .height = kSize, .layers = room, .mipLevels = rhi::maxMipLevels(kSize, kSize), .format = format,
                                 .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::Sampled, .debugName = name});
        };
        make(m_pictures, kColorFormat, "DecalPictures");
        make(m_normals, kPlainFormat, "DecalNormals");
        m_room = room;
        m_fresh = true;
        for (Layer& l : m_layers) l.filled = false;
    }
    struct Copy {
        rhi::DescriptorSetHandle from;
        u32 layer;
        bool normal;
    };
    std::vector<Copy> copies;
    for (Layer& l : m_layers) {
        if (l.filled) continue;
        l.filled = true;
        if (l.used + 4 < d.frameNumber()) continue; // its textures may be gone
        const auto layer = static_cast<u32>(&l - m_layers.data());
        if (l.picture) copies.push_back({m_ctx.textureSet(l.picture, m_sampler), layer, false});
        if (l.normal) copies.push_back({m_ctx.textureSet(l.normal, m_sampler), layer, true});
    }
    passes.add({.name = "DecalPictures", .color = {}, .depth = {}, .own = true, .record = [this, copies, fresh = std::exchange(m_fresh, false)](rhi::CommandList& cmd) {
        const ResourceState old = fresh ? ResourceState::Undefined : ResourceState::ShaderRead;
        const rhi::TextureBarrier start[] = {{m_pictures, old, ResourceState::RenderTarget}, {m_normals, old, ResourceState::RenderTarget}},
                                  done[] = {{m_pictures, ResourceState::RenderTarget, ResourceState::ShaderRead}, {m_normals, ResourceState::RenderTarget, ResourceState::ShaderRead}};
        cmd.barrier(start);
        for (const Copy& c : copies)
            for (u32 mip = 0; mip < rhi::maxMipLevels(kSize, kSize); ++mip) {
                const float size = static_cast<float>(rhi::mipSize(kSize, mip));
                const rhi::ColorAttachment color{.texture = c.normal ? m_normals : m_pictures, .load = rhi::LoadOp::DontCare, .mip = mip, .layer = c.layer};
                cmd.beginRenderPass({.colors = {&color, 1}, .depth = {}, .debugName = "DecalPicture"});
                cmd.setViewport({0, 0, size, size, 0, 1});
                cmd.setScissor({0, 0, rhi::mipSize(kSize, mip), rhi::mipSize(kSize, mip)});
                cmd.setPipeline(c.normal ? m_plain : m_color);
                const u32 offsets[] = {m_ctx.uniforms(PictureUniforms{{size, 0, 0, 0}})};
                cmd.bindDescriptorSet(0, m_params, offsets);
                cmd.bindDescriptorSet(1, c.from);
                cmd.draw(3);
                cmd.endRenderPass();
            }
        cmd.barrier(done);
        for (const Copy& c : copies) m_ctx.device.destroy(c.from); // once the frame is drawn
    }});
}

} // namespace ayana::render
