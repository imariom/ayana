#include "FarPictures.h"

#include "ayana/core/Profile.h"

#include <ayana/shaders/far.h>

#include <algorithm>
#include <bit>

namespace ayana::render {

using namespace math;
using rhi::ResourceState;

namespace {
constexpr u32 kWide = 768, kHigh = 64; // a row of pictures, at most
constexpr rhi::Format kFormats[] = {rhi::Format::RGBA8UnormSrgb, rhi::Format::RGBA8Unorm, rhi::Format::RGBA8Unorm, rhi::Format::RGBA8UnormSrgb}; // as far.slang's Kept
struct alignas(16) Take { // far.slang
    vec4 inner, color, glow, surface, more;
    u32 sheet[4]{};
};
// The simplest level that's no further off than half of a picture's pixel.
MeshLevel levelOf(const GpuMesh& m, float radius, u32 pixels) { return m.level(m.levelFor(radius / static_cast<float>(pixels))); }
} // namespace

FarPictures::FarPictures(Context& ctx, rhi::DescriptorSetLayoutHandle maps, rhi::DescriptorSetLayoutHandle joints, rhi::SamplerHandle repeats) : m_ctx(ctx), m_maps(maps), m_joints(joints), m_repeats(repeats) {
    MeshData card; // where its corners are is worked out from their number
    card.vertices.resize(4);
    card.indices = {0, 1, 3, 0, 3, 2};
    m_card = uploadMesh(ctx.device, card, "FarCard");
    m_takes = ctx.uniformSet(sizeof(Take));
    const u8 flat[] = {128, 128, 255, 255};
    m_flat = ctx.device.createTexture({.format = rhi::Format::RGBA8Unorm, .usage = rhi::TextureUsage::Sampled, .initialData = flat, .debugName = "FarFlat"});
}

FarPictures::~FarPictures() {
    rhi::Device& d = m_ctx.device;
    for (auto& [key, m] : m_models) letGo(*m);
    for (const auto& list : {m_samples, m_row})
        for (const rhi::TextureHandle t : list)
            if (t) d.destroy(t);
    if (m_depth) d.destroy(m_depth);
    d.destroy(m_flat);
    d.destroy(m_takes);
    destroyMesh(d, m_card);
}

void FarPictures::letGo(Model& m) {
    if (m.picture.material.baseColor) m_bytes -= m.picture.sheet.bytes();
    for (rhi::TextureHandle* t : {&m.picture.material.baseColor, &m.picture.material.metallicRoughness, &m.picture.material.normal, &m.picture.material.emissive})
        if (*t) m_ctx.device.destroy(std::exchange(*t, {}));
}

bool FarPictures::can(const DrawItem& item) {
    if (!item.gpuMesh || item.gpuMesh->moving || (item.firstJoint >= 0 && (!item.moments || !item.gpuMesh->skinBuffer || item.decalCount > 0)) || item.sprite || item.shape || item.morph || item.values || item.foam.x > 0.0f || item.thin) return false;
    const GpuMaterial* m = item.gpuMaterial;
    return !m || (!m->shader && !m->bare && (m->asset.blend == MaterialBlend::Opaque || m->asset.blend == MaterialBlend::Cutout));
}

const FarPictures::Picture* FarPictures::of(std::span<const DrawItem> parts) {
    // Everything that they'd show.
    m_key.clear();
    m_key.push_back(parts[0].firstJoint >= 0 ? parts[0].moments->id : 0);
    const auto add = [&](auto... values) { (m_key.push_back(std::bit_cast<u32>(values)), ...); };
    const auto texture = [&](rhi::TextureHandle t) { m_key.push_back(u64{t.index} << 32 | t.generation); };
    for (const DrawItem& d : parts) {
        m_key.push_back(u64{d.gpuMesh->vertexBuffer.index} << 32 | d.gpuMesh->vertexBuffer.generation);
        if (!d.gpuMaterial) {
            add(d.material.baseColor.x, d.material.baseColor.y, d.material.baseColor.z, d.material.metallic, d.material.roughness);
            continue;
        }
        const GpuMaterial& g = *d.gpuMaterial;
        const MaterialAsset& m = g.asset;
        for (const rhi::TextureHandle t : {g.baseColor, g.metallicRoughness, g.normal, g.emissive}) texture(t);
        add(m.baseColor.x, m.baseColor.y, m.baseColor.z, m.opacity, m.metallic, m.roughness, m.normalStrength, m.emissive.x, m.emissive.y, m.emissive.z, m.emissiveStrength, m.cutoff, m.tiling.x, m.tiling.y,
            m.clearCoat, m.coatRoughness, m.sheen.x, m.sheen.y, m.sheen.z, m.sheenRoughness, m.lightThrough, m.throughDepth, m.throughColor.x, m.throughColor.y, m.throughColor.z,
            static_cast<u32>(m.blend) | (m.doubleSided ? 16u : 0u));
    }
    if (m_last && m_key == m_lastKey) return m_last->seen = m_ctx.device.frameNumber(), m_last->ready ? &m_last->picture : nullptr;
    auto it = m_models.find(m_key);
    if (it == m_models.end()) {
        it = m_models.emplace(m_key, std::make_unique<Model>()).first;
        Model& m = *it->second;
        vec3 low = parts[0].gpuMesh->boundsMin, high = parts[0].gpuMesh->boundsMax;
        usize most = 0;
        for (const DrawItem& d : parts) {
            low = math::min(low, d.gpuMesh->boundsMin);
            high = math::max(high, d.gpuMesh->boundsMax);
            Part& p = m.parts.emplace_back();
            p.mesh = *d.gpuMesh;
            if (d.gpuMaterial) {
                p.look = d.gpuMaterial->asset;
                p.textures = {d.gpuMaterial->baseColor, d.gpuMaterial->metallicRoughness, d.gpuMaterial->normal, d.gpuMaterial->emissive};
            } else {
                p.look.baseColor = d.material.baseColor;
                p.look.metallic = d.material.metallic;
                p.look.roughness = d.material.roughness;
                p.look.emissive = {};
            }
            if (d.gpuMesh->indexCount > m.parts[most].mesh.indexCount) most = m.parts.size() - 1;
        }
        Sheet& sheet = m.picture.sheet;
        if (parts[0].firstJoint >= 0) {
            m.moments = parts[0].moments;
            low = m.moments->boxMin;
            high = m.moments->boxMax;
            sheet = {.sides = 8, .pixels = 32, .columns = std::min(3u, m.moments->count), .rows = (m.moments->count + 2) / 3, .moments = m.moments->count, .above = true};
        }
        sheet.plain = std::ranges::all_of(m.parts, [&](const Part& p) { return !p.textures[1] && p.look.metallic == m.parts[0].look.metallic && p.look.roughness == m.parts[0].look.roughness && p.look.emissive == vec3{}; });
        m.picture.card = m_card;
        m.picture.card.boundsMin = low;
        m.picture.card.boundsMax = high;
        GpuMaterial& look = m.picture.material;
        look.asset = m.parts[most].look; // a coat, a sheen, light that passes through: as the largest part has them
        look.asset.baseColor = {1, 1, 1};
        look.asset.opacity = 1.0f;
        if (!sheet.plain) look.asset.metallic = look.asset.roughness = 1.0f;
        look.asset.normalStrength = 0.0f; // how strong its glow is, here
        for (const Part& p : m.parts) {
            const vec3 glow = p.look.emissive * p.look.emissiveStrength;
            look.asset.normalStrength = std::max({look.asset.normalStrength, glow.x, glow.y, glow.z});
        }
        look.asset.blend = MaterialBlend::Cutout;
        look.asset.doubleSided = true;
        look.sampling = GpuMaterial::Sampling::SpriteSmooth;
    }
    m_lastKey = m_key;
    m_last = it->second.get();
    m_last->seen = m_ctx.device.frameNumber();
    return m_last->ready ? &m_last->picture : nullptr;
}

rhi::PipelineHandle FarPictures::taking(VertexStreams streams, bool doubleSided) {
    const bool mapped = has(streams, VertexStreams::Tangents), colored = has(streams, VertexStreams::Colors), posed = has(streams, VertexStreams::Skin);
    rhi::PipelineHandle& p = m_pipelines[(mapped ? 1u : 0u) | (colored ? 2u : 0u) | (doubleSided ? 4u : 0u) | (posed ? 8u : 0u)];
    if (p) return p;
    const VertexInput input = vertexInput(streams);
    const std::string entry = posed || mapped || colored ? std::string("vs") + (posed ? "Posed" : "") + (mapped ? "Mapped" : "") + (colored ? "Colored" : "") : "vsMain";
    const rhi::DescriptorSetLayoutHandle layouts[] = {m_ctx.uniformLayout, m_maps, m_joints};
    return p = m_ctx.pipeline({.vertexShader = m_ctx.shader(shaders::far::codes(), rhi::ShaderStage::Vertex, entry, entry),
                               .fragmentShader = m_ctx.shader(shaders::far::codes(), rhi::ShaderStage::Fragment, "fsTake", "fsTake"),
                               .vertexAttributes = input.attributes,
                               .vertexBuffers = input.buffers,
                               .setLayouts = std::span(layouts).first(posed ? 3 : 2),
                               .cullMode = doubleSided ? rhi::CullMode::None : rhi::CullMode::Back,
                               .depth = {true, true, rhi::CompareOp::Greater},
                               .colorFormats = kFormats,
                               .depthFormat = kDepthFormat,
                               .sampleCount = 4,
                               .debugName = "FarTake"});
}

rhi::DescriptorSetHandle FarPictures::maps(const std::array<rhi::TextureHandle, 4>& t, rhi::SamplerHandle sampler) {
    const rhi::DescriptorSetHandle set = m_ctx.device.createDescriptorSet(m_maps);
    const auto or_ = [&](rhi::TextureHandle a, rhi::TextureHandle other) { return a ? a : other; };
    const rhi::DescriptorWrite w[] = {{.binding = 0, .texture = or_(t[0], m_ctx.white)}, {.binding = 1, .texture = or_(t[1], m_ctx.white)}, {.binding = 2, .texture = or_(t[2], m_flat)},
                                              {.binding = 3, .texture = or_(t[3], m_ctx.white)}, {.binding = 4, .texture = m_ctx.white}, {.binding = 5, .sampler = sampler}};
    m_ctx.device.updateDescriptorSet(set, w);
    return set;
}

void FarPictures::make(PassList& passes) {
    rhi::Device& d = m_ctx.device;
    const u64 now = d.frameNumber();
    std::erase_if(m_models, [&](auto& entry) {
        if (entry.second->seen + 600 >= now) return false;
        letGo(*entry.second);
        m_last = nullptr;
        return true;
    });
    Model* next = nullptr;
    for (auto& [key, m] : m_models)
        if (!m->ready && m->seen == now && m_bytes + m->picture.sheet.bytes() <= kMostBytes) {
            next = m.get();
            break;
        }
    if (!next) return;
    for (const Part& p : next->parts) { // gone since: it's asked for again with what it has now
        bool there = true;
        for (const rhi::TextureHandle t : p.textures) there &= !t || d.textureDesc(t) != nullptr;
        if (there) continue;
        next->seen = 0;
        return;
    }
    AYANA_PROFILE_SCOPE_IN(Render, "Take a model's pictures");
    const Sheet sheet = next->picture.sheet;
    const usize targets = sheet.plain ? 2 : 4;
    m_bytes += sheet.bytes();
    std::array<rhi::TextureHandle, 4> kept;
    for (usize i = 0; i < 4; ++i) {
        if (!m_samples[i]) {
            m_samples[i] = d.createTexture({.width = kWide * 2, .height = kHigh * 2, .sampleCount = 4, .format = kFormats[i], .usage = rhi::TextureUsage::RenderTarget, .debugName = "FarSamples"});
            m_row[i] = d.createTexture({.width = kWide * 2, .height = kHigh * 2, .format = kFormats[i], .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::Sampled, .debugName = "FarRow"});
        }
        if (i < targets) kept[i] = d.createTexture({.width = sheet.wide(), .height = sheet.high(), .mipLevels = kMips, .format = kFormats[i], .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::Sampled, .debugName = "FarPictures"});
    }
    if (!m_depth) m_depth = d.createTexture({.width = kWide * 2, .height = kHigh * 2, .sampleCount = 4, .format = kDepthFormat, .usage = rhi::TextureUsage::DepthStencil, .debugName = "FarDepth"});
    rhi::PipelineHandle& shrinks = sheet.plain ? m_smallerPlain : m_smaller;
    if (!shrinks) {
        const char* entry = sheet.plain ? "fsSmallerPlain" : "fsSmaller";
        const rhi::DescriptorSetLayoutHandle layouts[] = {m_ctx.uniformLayout, m_maps};
        shrinks = m_ctx.pipeline({.vertexShader = m_ctx.shader(shaders::far::codes(), rhi::ShaderStage::Vertex, "vsWhole", "vsWhole"),
                                    .fragmentShader = m_ctx.shader(shaders::far::codes(), rhi::ShaderStage::Fragment, entry, entry),
                                    .setLayouts = layouts,
                                    .cullMode = rhi::CullMode::None,
                                    .colorFormats = std::span(kFormats).first(targets),
                                    .debugName = "FarSmaller"});
    }
    GpuMaterial& look = next->picture.material;
    look.baseColor = kept[0];
    look.metallicRoughness = kept[2];
    look.normal = kept[1];
    look.emissive = kept[3];
    next->ready = true;
    struct Drawing {
        rhi::PipelineHandle pipeline;
        rhi::DescriptorSetHandle maps;
        GpuMesh mesh;
        MeshLevel level;
        VertexStreams streams;
        Take take;
    };
    const vec3 low = next->picture.card.boundsMin, high = next->picture.card.boundsMax;
    const vec4 inner((low + high) * 0.5f, std::max(length(high - low) * 0.5f, 1e-5f));
    std::vector<Drawing> drawings;
    rhi::BufferHandle places;
    rhi::DescriptorSetHandle joints;
    if (next->moments) {
        const std::vector<mat4>& all = next->moments->places;
        places = d.createBuffer({.size = all.size() * sizeof(mat4), .usage = rhi::BufferUsage::Storage, .memory = rhi::MemoryType::GpuOnly, .initialData = all.data(), .debugName = "FarMoments"});
        joints = d.createDescriptorSet(m_joints);
        const rhi::DescriptorWrite w[] = {{.binding = 0, .buffer = places}};
        d.updateDescriptorSet(joints, w);
    }
    for (const Part& p : next->parts) {
        const MaterialAsset& m = p.look;
        const bool mapped = p.textures[2] && p.mesh.tangentBuffer, colored = p.mesh.colorBuffer.valid();
        const VertexStreams streams = (mapped ? VertexStreams::Tangents : VertexStreams::None) | (colored ? VertexStreams::Colors : VertexStreams::None) | (next->moments ? VertexStreams::Skin : VertexStreams::None);
        drawings.push_back({taking(streams, m.doubleSided || m.blend == MaterialBlend::Cutout), maps(p.textures, m_repeats), p.mesh, levelOf(p.mesh, inner.w, sheet.pixels), streams,
                            {inner, vec4(m.baseColor, m.blend == MaterialBlend::Cutout ? m.opacity : 1.0f), vec4(m.emissive * (m.emissiveStrength / std::max(look.asset.normalStrength, 1e-4f)), m.blend == MaterialBlend::Cutout ? m.cutoff : 0.0f),
                             {m.metallic, m.roughness, m.normalStrength, 0.0f}, {m.tiling.x, m.tiling.y, 0.0f, 0.0f}, {sheet.packed(0)[0], sheet.packed(0)[1], next->moments ? next->moments->joints : 0u, sheet.moments}}});
    }
    next->parts.clear();
    next->moments = nullptr;
    passes.add({.name = "FarPictures", .color = {}, .depth = {}, .own = true, .record = [this, kept, drawings, sheet, targets, shrinks, places, joints](rhi::CommandList& cmd) {
        const u32 rowWide = sheet.wide(), rowHigh = sheet.pixels;
        const auto all = [&](const std::array<rhi::TextureHandle, 4>& t, ResourceState from, ResourceState to) {
            const rhi::TextureBarrier b[] = {{t[0], from, to}, {t[1], from, to}, {t[2], from, to}, {t[3], from, to}};
            cmd.barrier(std::span(b).first(t[2] ? 4 : 2));
        };
        const auto smaller = [&](rhi::DescriptorSetHandle from, u32 mip, u32 y) {
            const u32 wide = rowWide >> mip, high = rowHigh >> mip;
            const rhi::Rect into{0, static_cast<i32>(y * high), wide, high};
            rhi::ColorAttachment colors[4];
            for (usize i = 0; i < targets; ++i) colors[i] = {.texture = kept[i], .load = y == 0 ? rhi::LoadOp::Clear : rhi::LoadOp::Load, .mip = mip};
            cmd.beginRenderPass({.colors = std::span(colors).first(targets), .depth = {}, .debugName = "FarSmaller"});
            cmd.setViewport({static_cast<float>(into.x), static_cast<float>(into.y), static_cast<float>(into.width), static_cast<float>(into.height), 0, 1});
            cmd.setScissor(into);
            cmd.setPipeline(shrinks);
            const u32 offset[] = {m_ctx.uniforms(Take{.surface = {0.0f, 0.0f, 0.0f, static_cast<float>(rowHigh) / static_cast<float>(kHigh)}, .more = {static_cast<float>(wide * kWide / rowWide), static_cast<float>(high * kHigh / rowHigh), static_cast<float>(rowWide) / static_cast<float>(kWide), static_cast<float>(1u << mip)}})};
            cmd.bindDescriptorSet(0, m_takes, offset);
            cmd.bindDescriptorSet(1, from);
            cmd.draw(3);
            cmd.endRenderPass();
        };
        const rhi::DescriptorSetHandle row = maps({m_row[0], m_row[2], m_row[1], m_row[3]}, m_ctx.linearClamp);
        all(kept, ResourceState::Undefined, ResourceState::RenderTarget);
        for (u32 y = 0; y < sheet.sides * sheet.rows; ++y) {
            all(m_samples, ResourceState::Undefined, ResourceState::RenderTarget);
            all(m_row, ResourceState::Undefined, ResourceState::RenderTarget);
            const rhi::TextureBarrier depth[] = {{m_depth, ResourceState::Undefined, ResourceState::DepthWrite}};
            cmd.barrier(depth);
            rhi::ColorAttachment colors[4];
            for (usize i = 0; i < 4; ++i) colors[i] = {.texture = m_samples[i], .store = rhi::StoreOp::DontCare, .clear = {0, 0, 0, 0}, .resolve = m_row[i]};
            cmd.beginRenderPass({.colors = colors, .depth = {.texture = m_depth}, .debugName = "FarTake"});
            cmd.setViewport({0, 0, static_cast<float>(rowWide * 2), static_cast<float>(rowHigh * 2), 0, 1});
            cmd.setScissor({0, 0, rowWide * 2, rowHigh * 2});
            for (const Drawing& p : drawings) {
                Take take = p.take;
                take.more.z = static_cast<float>(y);
                const u32 offset[] = {m_ctx.uniforms(take)};
                cmd.setPipeline(p.pipeline);
                cmd.bindDescriptorSet(0, m_takes, offset);
                cmd.bindDescriptorSet(1, p.maps);
                if (joints) cmd.bindDescriptorSet(2, joints);
                bindVertices(cmd, p.mesh, p.streams);
                cmd.setIndexBuffer(p.mesh.indexBuffer, p.mesh.indexType);
                cmd.drawIndexed(p.level.indexCount, sheet.sides * sheet.columns, p.level.firstIndex);
            }
            cmd.endRenderPass();
            all(m_row, ResourceState::RenderTarget, ResourceState::ShaderRead);
            for (u32 mip = 0; mip < kMips; ++mip) smaller(row, mip, y); // always from the row: a texture that is drawn into can't be read as well
        }
        all(kept, ResourceState::RenderTarget, ResourceState::ShaderRead);
        m_ctx.device.destroy(row);
        if (joints) m_ctx.device.destroy(joints), m_ctx.device.destroy(places);
        for (const Drawing& p : drawings) m_ctx.device.destroy(p.maps);
    }});
}

} // namespace ayana::render
