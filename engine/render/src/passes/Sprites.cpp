#include "Sprites.h"

#include "ayana/core/Log.h"

#include <ayana/shaders/sprite.h>
#include <ayana/shaders/sprite_air.h>

#include <algorithm>
#include <cstring>

namespace ayana::render {

using namespace math;

Sprites::Sprites(Context& ctx) : m_ctx(ctx), m_custom(ctx.device) {
    m_customLayout = ctx.device.createDescriptorSetLayout({Context::customBindings()});
    const rhi::DescriptorBinding air[] = {{0, rhi::DescriptorType::UniformBufferDynamic, rhi::ShaderStage::Fragment}, {1, rhi::DescriptorType::SampledTexture, rhi::ShaderStage::Fragment}, {2, rhi::DescriptorType::Sampler, rhi::ShaderStage::Fragment}};
    m_airLayout = ctx.device.createDescriptorSetLayout({air});
    ring = {.what = "sprites", .stride = sizeof(SpriteInstance), .perFrame = 32768, .maxPerFrame = 1u << 20,
            .uniformRange = sizeof(SpriteFrameUniforms)};
    ctx.createRing(ring, ring.perFrame);

    using rhi::ShaderStage;
    const auto vs = ctx.shader(shaders::sprite::codes(), ShaderStage::Vertex, "vsMain", "sprite.vs");
    const auto meshVs = ctx.shader(shaders::sprite::codes(), ShaderStage::Vertex, "vsMesh", "spriteMesh.vs");
    const auto fs = ctx.shader(shaders::sprite::codes(), ShaderStage::Fragment, "fsMain", "sprite.fs");
    const rhi::DescriptorSetLayoutHandle layouts[] = {ctx.ringLayout, ctx.textureLayout, ctx.textureLayout};
    const rhi::BlendState alphaBlend[] = {{.enable = true}};
    // Additive: add the sprite's color, weighted by its alpha, and leave the target's alpha alone.
    const rhi::BlendState additiveBlend[] = {{.enable = true,
                                              .srcColor = rhi::BlendFactor::SrcAlpha,
                                              .dstColor = rhi::BlendFactor::One,
                                              .srcAlpha = rhi::BlendFactor::Zero,
                                              .dstAlpha = rhi::BlendFactor::One}};
    // Each blend's pipeline, for quads and for meshes (D-299).
    const auto make = [&](SpritePipelines& set, usize blend, rhi::GraphicsPipelineDesc desc) {
        set[blend] = ctx.pipeline(desc);
        desc.vertexShader = meshVs;
        set[2 + blend] = ctx.pipeline(desc);
    };
    rhi::GraphicsPipelineDesc desc{.vertexShader = vs,
                                   .fragmentShader = fs,
                                   .setLayouts = layouts,
                                   .cullMode = rhi::CullMode::None,
                                   .depth = {true, true, rhi::CompareOp::GreaterEqual}, // those in one plane, over each other in their order
                                   .colorFormats = kHdrFormats,
                                   .blend = alphaBlend,
                                   .depthFormat = kDepthFormat,
                                   .debugName = "Sprites3D"};
    make(in3D, 0, desc);
    desc.sampleCount = 4;
    make(in3DSamples, 0, desc);
    desc.blend = additiveBlend;
    desc.depth = {true, false, rhi::CompareOp::GreaterEqual}; // glows don't hide what's behind them
    desc.debugName = "Sprites3DAdditive";
    make(in3DSamples, 1, desc);
    desc.sampleCount = 1;
    make(in3D, 1, desc);
    desc.depth = {false, false, rhi::CompareOp::Always};
    desc.debugName = "Sprites2DAdditive";
    make(in2D, 1, desc);
    desc.blend = alphaBlend;
    desc.debugName = "Sprites2D";
    make(in2D, 0, desc);
    desc.depthFormat = rhi::Format::Unknown;
    desc.debugName = "Sprites2DFlat";
    make(flat2D, 0, desc);
    desc.blend = additiveBlend;
    desc.debugName = "Sprites2DFlatAdditive";
    make(flat2D, 1, desc);

    // The normal pass (D-278): written as they are, no depth, onto RGBA8.
    const auto normalFs = ctx.shader(shaders::sprite::codes(), ShaderStage::Fragment, "fsNormal", "normal.fs");
    const rhi::Format normalFormats[] = {kNormalFormat};
    make(normals2D, 0, {.vertexShader = vs,
                        .fragmentShader = normalFs,
                        .setLayouts = layouts,
                        .cullMode = rhi::CullMode::None,
                        .colorFormats = normalFormats,
                        .debugName = "SpriteNormals2D"});
    normals2D[1] = normals2D[0];
    normals2D[3] = normals2D[2];

    // Game UI: the sprite shader onto the output format, alpha-blended, no depth (D-102).
    const auto uiVs = ctx.shader(shaders::sprite::codes(), ShaderStage::Vertex, "vsUi", "ui.vs");
    const auto uiFs = ctx.shader(shaders::sprite::codes(), ShaderStage::Fragment, "fsUi", "ui.fs");
    const rhi::Format output[] = {ctx.outputFormat};
    m_uiPipeline = ctx.pipeline({.vertexShader = uiVs,
                                 .fragmentShader = uiFs,
                                 .setLayouts = layouts,
                                 .cullMode = rhi::CullMode::None,
                                 .colorFormats = output,
                                 .blend = alphaBlend,
                                 .debugName = "UI"});
}

Sprites::~Sprites() {
    rhi::Device& d = m_ctx.device;
    for (auto& [key, set] : m_sets) d.destroy(set);
    for (auto& [key, set] : m_customSets) d.destroy(set);
    d.destroy(m_customLayout);
    d.destroy(m_airLayout);
    m_ctx.destroyRing(ring);
    if (m_chunkSet) d.destroy(m_chunkSet);
    if (m_chunkBuffer) d.destroy(m_chunkBuffer);
}

rhi::DescriptorSetHandle Sprites::textureSet(rhi::TextureHandle texture, SpriteFilter filter) {
    const u64 key = (u64{texture.index} << 32) | (u64{texture.generation} << 1) | (filter == SpriteFilter::Linear ? 1u : 0u);
    if (auto it = m_sets.find(key); it != m_sets.end()) return it->second;
    return m_sets.emplace(key, m_ctx.textureSet(texture, filter == SpriteFilter::Linear ? m_ctx.linearClamp : m_ctx.nearestClamp))
        .first->second;
}

void Sprites::releaseStaleSets() {
    // Sets whose texture was destroyed (e.g. reloaded asset) are no longer reachable.
    for (auto it = m_sets.begin(); it != m_sets.end();) {
        const rhi::TextureHandle tex{static_cast<u32>(it->first >> 32), static_cast<u32>((it->first >> 1) & 0x7fffffffu)};
        if (!m_ctx.device.textureDesc(tex)) {
            m_ctx.device.destroy(it->second);
            it = m_sets.erase(it);
        } else {
            ++it;
        }
    }
    std::erase_if(m_customSets, [&](const auto& entry) {
        if (std::ranges::none_of(entry.first, [&](rhi::TextureHandle t) { return t && !m_ctx.device.textureDesc(t); })) return false;
        m_ctx.device.destroy(entry.second);
        return true;
    });
    m_custom.sweep();
}

rhi::DescriptorSetHandle Sprites::customSet(const GpuMaterial& material) {
    for (const auto& [textures, set] : m_customSets)
        if (textures == material.textures) return set;
    const rhi::DescriptorSetHandle set = m_ctx.device.createDescriptorSet(m_customLayout);
    m_ctx.device.updateDescriptorSet(set, m_ctx.customWrites(material.textures));
    return m_customSets.emplace_back(material.textures, set).second;
}

rhi::PipelineHandle Sprites::customPipeline(const SpriteBatch& b, const View& view) {
    // Normal maps and tiles are drawn as always: the shader has no say in which way a sprite faces the 2D light.
    if (view.normals || b.chunk || !b.material || !b.material->shaderFor(ShaderUse::Sprite)) return {};
    const bool flat = &view.pipelines == &flat2D, is2D = flat || &view.pipelines == &in2D, samples = &view.pipelines == &in3DSamples, adds = b.blend == SpriteBlend::Additive;
    const rhi::DescriptorSetLayoutHandle layouts[] = {m_ctx.ringLayout, m_ctx.textureLayout, m_ctx.textureLayout, m_customLayout};
    const rhi::BlendState blend[] = {adds ? rhi::BlendState{.enable = true, .srcColor = rhi::BlendFactor::SrcAlpha, .dstColor = rhi::BlendFactor::One, .srcAlpha = rhi::BlendFactor::Zero, .dstAlpha = rhi::BlendFactor::One}
                                          : rhi::BlendState{.enable = true}};
    rhi::GraphicsPipelineDesc desc{.setLayouts = layouts,
                                   .cullMode = rhi::CullMode::None,
                                   .depth = {!is2D, !is2D && !adds, is2D ? rhi::CompareOp::Always : rhi::CompareOp::GreaterEqual},
                                   .colorFormats = kHdrFormats,
                                   .blend = blend,
                                   .depthFormat = flat ? rhi::Format::Unknown : kDepthFormat,
                                   .sampleCount = samples ? 4u : 1u,
                                   .debugName = "SpritesCustom"};
    const u64 variant = (flat ? 0u : is2D ? 1u : samples ? 2u : 3u) | (adds ? 4u : 0u) | (b.mesh ? 8u : 0u);
    return m_custom.get(b.material->shader, ShaderUse::Sprite, variant, desc, b.mesh ? "vsCustomMesh" : "vsCustom", "fsCustom");
}

rhi::PipelineHandle Sprites::shapePipeline(const SpriteBatch& b, bool path, const View& view) {
    const bool flat = &view.pipelines == &flat2D, is2D = flat || &view.pipelines == &in2D, samples = &view.pipelines == &in3DSamples, adds = b.blend == SpriteBlend::Additive;
    const usize which = (view.normals ? 0u : flat ? 1u : is2D ? 2u : samples ? 3u : 4u) * 4u + (adds ? 2u : 0u) + (path ? 1u : 0u);
    rhi::PipelineHandle& made = m_shapePipelines[which];
    if (made) return made;
    // Made when the first shape is drawn: most games have none, and each one costs time at the start (D-371).
    using rhi::ShaderStage;
    if (!m_shapeVs) {
        m_shapeVs = m_ctx.shader(shaders::sprite::codes(), ShaderStage::Vertex, "vsShape", "shape.vs");
        m_pathVs = m_ctx.shader(shaders::sprite::codes(), ShaderStage::Vertex, "vsPath", "path.vs");
        m_shapeFs = m_ctx.shader(shaders::sprite::codes(), ShaderStage::Fragment, "fsShape", "shape.fs");
        m_shapeNormalFs = m_ctx.shader(shaders::sprite::codes(), ShaderStage::Fragment, "fsShapeNormal", "shapeNormal.fs");
    }
    const rhi::DescriptorSetLayoutHandle layouts[] = {m_ctx.ringLayout, m_ctx.textureLayout, m_ctx.textureLayout};
    const rhi::Format normalFormats[] = {kNormalFormat};
    const rhi::BlendState blend[] = {adds ? rhi::BlendState{.enable = true, .srcColor = rhi::BlendFactor::SrcAlpha, .dstColor = rhi::BlendFactor::One, .srcAlpha = rhi::BlendFactor::Zero, .dstAlpha = rhi::BlendFactor::One}
                                          : rhi::BlendState{.enable = true}};
    rhi::GraphicsPipelineDesc desc{.vertexShader = path ? m_pathVs : m_shapeVs, .fragmentShader = view.normals ? m_shapeNormalFs : m_shapeFs, .setLayouts = layouts, .cullMode = rhi::CullMode::None};
    if (view.normals) {
        desc.colorFormats = normalFormats;
    } else {
        desc.depth = {!is2D, !is2D && !adds, is2D ? rhi::CompareOp::Always : rhi::CompareOp::GreaterEqual};
        desc.colorFormats = kHdrFormats;
        desc.blend = blend;
        desc.depthFormat = flat ? rhi::Format::Unknown : kDepthFormat;
        desc.sampleCount = samples ? 4u : 1u;
    }
    desc.debugName = "Shapes";
    return made = m_ctx.pipeline(desc);
}

rhi::PipelineHandle Sprites::airPipeline(const SpriteBatch& b, bool path, const View& view) {
    const bool samples = &view.pipelines == &in3DSamples, adds = b.blend == SpriteBlend::Additive;
    rhi::PipelineHandle& made = m_airPipelines[(samples ? 8u : 0u) + (adds ? 4u : 0u) + (b.shape ? (path ? 3u : 2u) : b.mesh ? 1u : 0u)];
    if (made) return made;
    const char* vs = b.shape ? (path ? "vsPath" : "vsShape") : b.mesh ? "vsMesh" : "vsMain";
    const char* fs = b.shape ? (adds ? "fsShapeAdded" : "fsShape") : adds ? "fsAdded" : "fsMain";
    const rhi::DescriptorSetLayoutHandle layouts[] = {m_ctx.ringLayout, m_ctx.textureLayout, m_airLayout};
    const rhi::BlendState blend[] = {adds ? rhi::BlendState{.enable = true, .srcColor = rhi::BlendFactor::SrcAlpha, .dstColor = rhi::BlendFactor::One, .srcAlpha = rhi::BlendFactor::Zero, .dstAlpha = rhi::BlendFactor::One}
                                          : rhi::BlendState{.enable = true}};
    return made = m_ctx.pipeline({.vertexShader = m_ctx.shader(shaders::sprite_air::codes(), rhi::ShaderStage::Vertex, vs, "air." + std::string(vs)),
                                  .fragmentShader = m_ctx.shader(shaders::sprite_air::codes(), rhi::ShaderStage::Fragment, fs, "air." + std::string(fs)),
                                  .setLayouts = layouts,
                                  .cullMode = rhi::CullMode::None,
                                  .depth = {true, !adds, rhi::CompareOp::GreaterEqual},
                                  .colorFormats = kHdrFormats,
                                  .blend = blend,
                                  .depthFormat = kDepthFormat,
                                  .sampleCount = samples ? 4u : 1u,
                                  .debugName = "SpritesInAir"});
}

void Sprites::draw(rhi::CommandList& cmd, std::span<const SpriteDraw> sprites,
                   std::span<const std::shared_ptr<const SpriteChunk>> chunks, const View& view) {
    const std::vector<SpriteBatch> batches = buildSpriteBatches(sprites, m_order, view.asGiven);
    if (batches.empty()) return;
    releaseStaleSets();

    // A record for each sprite, and one for each corner of a mesh (D-299).
    m_slots.resize(m_order.size());
    u32 records = 0;
    for (usize i = 0; i < m_order.size(); ++i) {
        m_slots[i] = records;
        const SpriteDraw& s = sprites[m_order[i]];
        records += s.shape ? kShapeRecords + (s.shape->corners ? static_cast<u32>((s.shape->corners->size() + 1) / 2) : 0u)
                   : s.mesh ? static_cast<u32>(s.mesh->corners.size()) : 1u;
    }
    u32 count = records;
    void* cpu = nullptr;
    const u32 regionFirst = m_ctx.allocFrom(ring, count, cpu);
    if (count < records) log::warn("Sprite budget exceeded: drawing {} of {} sprites and corners", count, records);
    if (count == 0) return;

    auto* out = static_cast<SpriteInstance*>(cpu);
    for (usize i = 0; i < m_order.size(); ++i) {
        const SpriteDraw& s = sprites[m_order[i]];
        const u32 at = m_slots[i];
        if (s.shape) {
            const SpriteShape& shape = *s.shape;
            const usize corners = shape.corners ? shape.corners->size() : 0;
            if (at + kShapeRecords + (corners + 1) / 2 > count) break;
            out[at] = {{shape.origin.x, shape.origin.y},
                       {shape.scale.x, shape.scale.y},
                       {s.uvRect.x, s.uvRect.y, s.uvRect.z, s.uvRect.w},
                       {s.color.x, s.color.y, s.color.z, s.color.w},
                       {s.rotation, s.depth},
                       s.emissive,
                       0.0f};
            const ShapeInstance how{{shape.outlineColor.x, shape.outlineColor.y, shape.outlineColor.z, shape.outlineColor.w},
                                    static_cast<float>(shape.kind), shape.rounding, shape.tips, shape.inner,
                                    shape.outline * 0.5f, shape.glow, {shape.tiles.x, shape.tiles.y},
                                    {shape.units.x * 0.5f, shape.units.y * 0.5f}, shape.noInnerGlow ? 1.0f : 0.0f, 0.0f};
            std::memcpy(&out[at + 1], &how, sizeof(how));
            out[at + 2] = {{shape.gradientMid.x, shape.gradientMid.y}, // D-461
                           {shape.gradientPer.x, shape.gradientPer.y},
                           {static_cast<float>(shape.gradient), 0.0f, 0.0f, 0.0f},
                           {shape.second.x, shape.second.y, shape.second.z, shape.second.w},
                           {},
                           0.0f,
                           0.0f};
            struct Packed {
                float at[2], across[2], uv[2], pad[2];
            };
            static_assert(2 * sizeof(Packed) == sizeof(SpriteInstance));
            for (usize k = 0; k < corners; ++k) {
                const SpriteShape::Corner& c = (*shape.corners)[k];
                const Packed packed{{c.at.x, c.at.y}, {c.across.x, c.across.y}, {c.uv.x, c.uv.y}, {}};
                std::memcpy(reinterpret_cast<u8*>(&out[at + kShapeRecords]) + k * sizeof(Packed), &packed, sizeof(packed));
            }
            continue;
        }
        if (!s.mesh) {
            if (at >= count) break;
            out[at] = {{s.center.x, s.center.y},
                       {s.size.x, s.size.y},
                       {s.uvRect.x, s.uvRect.y, s.uvRect.z, s.uvRect.w},
                       {s.color.x, s.color.y, s.color.z, s.color.w},
                       {s.rotation, s.depth},
                       s.emissive,
                       s.normalMap ? 1.0f : 0.0f};
            continue;
        }
        const SpriteMesh& mesh = *s.mesh;
        if (at + mesh.corners.size() > count) break;
        for (usize k = 0; k < mesh.corners.size(); ++k) {
            const vec4 own = k < mesh.colors.size() ? mesh.colors[k] : vec4{1.0f, 1.0f, 1.0f, 1.0f};
            out[at + k] = {{mesh.corners[k].x, mesh.corners[k].y},
                           {mesh.flipped ? -1.0f : 1.0f, 1.0f},
                           {mesh.uvs[k].x, mesh.uvs[k].y, 0.0f, 0.0f},
                           {s.color.x * own.x, s.color.y * own.y, s.color.z * own.z, s.color.w * own.w},
                           {k < mesh.turns.size() ? mesh.turns[k] : 0.0f, s.depth},
                           s.emissive,
                           s.normalMap ? 1.0f : 0.0f};
        }
    }
    // One uniform block for the pass; each batch starts at its first sprite's first vertex (D-146), so a scene with
    // many textures doesn't run the uniform ring out.
    const SpriteFrameUniforms fu{view.viewProj,
                                 {0.01f, 0.0f, 1.0f / static_cast<float>(view.width), 1.0f / static_cast<float>(view.height)}, {0, 0, 1, 1}};
    const u32 offsets[1] = {m_ctx.uniforms(fu)};
    rhi::PipelineHandle bound;
    // Chunks are in their tilemap's space, so each tilemap has its own block.
    struct Placed {
        vec2 center, size;
        float depth;
        vec4 region; // of a normal map's picture
        bool mapped;
        u32 offset;
    };
    std::vector<Placed> places;
    const auto placeOf = [&](const SpriteDraw& s) {
        const bool mapped = view.normals && s.normalMap;
        for (const Placed& p : places)
            if (p.center == s.center && p.size == s.size && p.depth == s.depth && p.mapped == mapped && (!mapped || p.region == s.normalRegion)) return p.offset;
        SpriteFrameUniforms at{view.viewProj * math::translation({s.center.x, s.center.y, s.depth}) * math::scaling({s.size.x, s.size.y, 1.0f}), fu.params, s.normalRegion};
        if (mapped) at.params.y = 1.0f;
        places.push_back({s.center, s.size, s.depth, s.normalRegion, mapped, m_ctx.uniforms(at)});
        return places.back().offset;
    };
    std::vector<std::pair<vec4, u32>> regions; // of small pictures with a normal map
    for (const SpriteBatch& b : batches) {
        if (view.normals && b.blend == SpriteBlend::Additive) continue; // a glow doesn't hide which way things face
        const rhi::PipelineHandle custom = b.shape ? rhi::PipelineHandle{} : customPipeline(b, view);
        const bool path = b.shape && sprites[m_order[b.first]].shape->corners != nullptr;
        const bool air = view.air && !custom; // a project's shader has set 2 as the light
        const auto beside = [&](rhi::DescriptorSetHandle otherwise) {
            const u32 at[1] = {view.airOffset};
            if (air) cmd.bindDescriptorSet(2, view.air, at);
            else cmd.bindDescriptorSet(2, otherwise);
        };
        const rhi::PipelineHandle pipeline = air ? airPipeline(b, path, view) : b.shape ? shapePipeline(b, path, view) : custom ? custom : view.pipelines[static_cast<usize>(b.blend) + (b.mesh ? 2u : 0u)];
        if (pipeline != bound) {
            cmd.setPipeline(pipeline);
            bound = pipeline;
        }
        const u32 slot = m_slots[b.first];
        if (slot >= count) break;
        // Quads: six vertices each, from the batch's first. A mesh: a vertex a corner.
        u32 n = 0, first = regionFirst + slot, vertices = 6;
        if (b.shape) { // the first record goes along as the instance's number (D-379)
            const SpriteShape& shape = *sprites[m_order[b.first]].shape;
            const u32 corners = shape.corners ? static_cast<u32>(shape.corners->size()) : 0u;
            if (slot + kShapeRecords + (corners + 1) / 2 > count) break;
            cmd.bindDescriptorSet(0, ring.set, offsets);
            cmd.bindDescriptorSet(1, textureSet(b.texture, b.filter));
            beside(view.normals ? m_ctx.whiteSet : view.light);
            const u32 shapes = std::min(b.count, (count - slot) / kShapeRecords);
            if (shape.corners) cmd.draw(corners, 1, 2 * (first + kShapeRecords), first);
            else cmd.draw(6 * shapes, 1, 0, first);
            ++m_ctx.stats.drawCalls;
            m_ctx.stats.triangles += shape.corners ? corners / 3 : 2 * shapes;
            continue;
        }
        u32 mine[1] = {offsets[0]};
        if (const SpriteDraw& s = sprites[m_order[b.first]]; view.normals && s.normalMap && !b.chunk && !(s.normalRegion == vec4{0, 0, 1, 1})) { // D-458
            for (const auto& [region, offset] : regions)
                if (region == s.normalRegion) mine[0] = offset;
            if (mine[0] == offsets[0]) {
                SpriteFrameUniforms in = fu;
                in.clip = s.normalRegion;
                regions.emplace_back(s.normalRegion, mine[0] = m_ctx.uniforms(in));
            }
        }
        if (b.mesh) {
            const SpriteDraw& s = sprites[m_order[b.first]];
            n = static_cast<u32>(s.mesh->corners.size());
            if (slot + n > count) break;
            vertices = 1;
            cmd.bindDescriptorSet(0, ring.set, mine);
        } else if (b.chunk) {
            const SpriteDraw& s = sprites[m_order[b.first]];
            const std::optional<u32> at = chunkOnGpu(*chunks[static_cast<usize>(s.chunk)]);
            if (!at) continue;
            const u32 place[1] = {placeOf(s)};
            n = s.count;
            first = *at + s.first;
            cmd.bindDescriptorSet(0, m_chunkSet, place);
        } else {
            // Sprites in a batch are consecutive records: none of them is a mesh.
            n = std::min(b.count, count - slot);
            cmd.bindDescriptorSet(0, ring.set, mine);
        }
        cmd.bindDescriptorSet(1, textureSet(b.texture, b.filter));
        beside(!view.normals ? view.light : b.normalMap ? textureSet(b.normalMap, b.filter) : m_ctx.whiteSet);
        if (custom) {
            const rhi::TextureDesc* t = m_ctx.device.textureDesc(b.texture);
            const u32 block[1] = {m_ctx.customBlock(*b.material, b.values, t ? vec2{static_cast<float>(t->width), static_cast<float>(t->height)} : vec2{1, 1})};
            cmd.bindDescriptorSet(3, customSet(*b.material), block);
        }
        cmd.draw(vertices * n, 1, vertices * first, 0);
        ++m_ctx.stats.drawCalls;
        m_ctx.stats.triangles += vertices == 1 ? n / 3 : 2 * n;
    }
}

void Sprites::createChunkBuffer(u32 slots) {
    rhi::Device& d = m_ctx.device;
    // As with the ring: draws already recorded keep the old one until the GPU is done with it.
    if (m_chunkBuffer) d.destroy(m_chunkBuffer);
    if (m_chunkSet) d.destroy(m_chunkSet);
    m_chunkSlotCount = slots;
    const u64 bytes = u64{slots} * SpriteChunk::kMaxSprites * sizeof(SpriteInstance);
    m_chunkBuffer = d.createBuffer(
        {.size = bytes, .usage = rhi::BufferUsage::Storage, .memory = rhi::MemoryType::Upload, .debugName = "SpriteChunks"});
    m_chunkSet = m_ctx.ringSet(sizeof(SpriteFrameUniforms), m_chunkBuffer, bytes);
    m_chunkCpu = static_cast<u8*>(d.mappedPointer(m_chunkBuffer));
    m_chunkSlots.clear();
    m_freeChunkSlots.clear();
    for (u32 slot = slots; slot-- > 0;) m_freeChunkSlots.push_back(slot);
}

std::optional<u32> Sprites::chunkOnGpu(const SpriteChunk& chunk) {
    constexpr u32 kPerSlot = static_cast<u32>(SpriteChunk::kMaxSprites);
    const u64 frame = m_ctx.device.frameNumber();
    if (const auto it = m_chunkSlots.find(chunk.id); it != m_chunkSlots.end()) {
        it->second.lastFrame = frame;
        return it->second.slot * kPerSlot;
    }
    if (m_freeChunkSlots.empty() && m_chunkSlotCount > 0)
        std::erase_if(m_chunkSlots, [&](const auto& entry) {
            if (entry.second.lastFrame + rhi::kMaxFramesInFlight > frame) return false; // the GPU may be reading it
            m_freeChunkSlots.push_back(entry.second.slot);
            return true;
        });
    if (m_freeChunkSlots.empty()) {
        if (m_chunkSlotCount >= kMaxChunkSlots) {
            if (!m_warnedChunks) log::warn("Too many tiles in view: some blocks of tiles aren't drawn");
            m_warnedChunks = true;
            return std::nullopt;
        }
        createChunkBuffer(m_chunkSlotCount ? m_chunkSlotCount * 2 : kInitialChunkSlots);
    }
    const u32 slot = m_freeChunkSlots.back();
    m_freeChunkSlots.pop_back();
    m_chunkSlots[chunk.id] = {slot, frame};
    auto* out = reinterpret_cast<SpriteInstance*>(m_chunkCpu + u64{slot} * kPerSlot * sizeof(SpriteInstance));
    for (usize i = 0; i < std::min(chunk.quads.size(), SpriteChunk::kMaxSprites); ++i) {
        const SpriteChunk::Quad& q = chunk.quads[i];
        out[i] = {{q.center.x, q.center.y}, {q.size.x, q.size.y}, {q.uvRect.x, q.uvRect.y, q.uvRect.z, q.uvRect.w}, {1.0f, 1.0f, 1.0f, q.alpha},
                  {q.rotation, 0.0f}, 0.0f, 0.0f};
    }
    ++m_ctx.stats.chunksUploaded;
    return slot * kPerSlot;
}

void Sprites::addUi(PassList& passes, const RenderWorld& world, rhi::TextureHandle target, u32 width, u32 height) {
    if (world.ui.empty()) return;
    passes.add({.name = "UI",
                .color = {target, rhi::LoadOp::Load},
                .width = width,
                .height = height,
                .record = [this, &world, width, height](rhi::CommandList& cmd) { drawUi(cmd, world, width, height); }});
}

void Sprites::drawUi(rhi::CommandList& cmd, const RenderWorld& world, u32 width, u32 height) {
    releaseStaleSets();
    auto count = static_cast<u32>(world.ui.size());
    void* cpu = nullptr;
    const u32 regionFirst = m_ctx.allocFrom(ring, count, cpu);
    if (count < world.ui.size()) log::warn("UI budget exceeded: drawing {} of {} quads", count, world.ui.size());
    if (count == 0) return;
    auto* out = static_cast<SpriteInstance*>(cpu);
    for (u32 i = 0; i < count; ++i) {
        const UiQuad& q = world.ui[i];
        // The sprite shader puts uv.w at the quad's first row; with y down that row is the top.
        out[i] = {{q.rect.x + q.rect.z * 0.5f, q.rect.y + q.rect.w * 0.5f},
                  {q.rect.z, q.rect.w},
                  {q.uv.x, q.uv.w, q.uv.z, q.uv.y},
                  {q.color.x, q.color.y, q.color.z, q.color.w},
                  {q.rotation, 0.0f},
                  1.0f,
                  q.rotation != 0.0f ? static_cast<float>(q.edges) : 0.0f};
    }
    cmd.setPipeline(m_uiPipeline);
    // Pixels, y down.
    const mat4 proj = orthographicReverseZ(0.0f, static_cast<float>(width), static_cast<float>(height), 0.0f, -1.0f, 1.0f);
    const auto scissorOf = [&](const vec4& clip) -> rhi::Rect {
        if (clip.z < 0.0f) return {0, 0, width, height};
        const float x0 = std::clamp(clip.x, 0.0f, static_cast<float>(width));
        const float y0 = std::clamp(clip.y, 0.0f, static_cast<float>(height));
        const float x1 = std::clamp(clip.x + clip.z, x0, static_cast<float>(width));
        const float y1 = std::clamp(clip.y + clip.w, y0, static_cast<float>(height));
        return {static_cast<i32>(x0), static_cast<i32>(y0), static_cast<u32>(x1 - x0), static_cast<u32>(y1 - y0)};
    };
    // Runs of quads that share a texture, filter and clip are one draw, all with one uniform block (D-146), but for clips that are turned.
    const u32 plain = m_ctx.uniforms(SpriteFrameUniforms{proj, {-1.0f, 0.0f, 0.0f, 0.0f}});
    u32 turned = plain;
    const UiQuad* turnedFor = nullptr;
    const auto sameTurned = [](const UiQuad& a, const UiQuad& b) { return a.turnedClip == b.turnedClip && a.clipTurn == b.clipTurn; };
    for (u32 first = 0; first < count;) {
        const UiQuad& q = world.ui[first];
        u32 end = first + 1;
        while (end < count && world.ui[end].texture == q.texture && world.ui[end].filter == q.filter &&
               world.ui[end].clip == q.clip && sameTurned(world.ui[end], q))
            ++end;
        if (q.texture) {
            const rhi::Rect sc = scissorOf(q.clip);
            if (sc.width > 0 && sc.height > 0) {
                const bool clipped = q.turnedClip.z >= 0.0f;
                if (clipped && !(turnedFor && sameTurned(*turnedFor, q))) {
                    turned = m_ctx.uniforms(SpriteFrameUniforms{proj, {-1.0f, 1.0f, 0.0f, 0.0f}, q.turnedClip, q.clipTurn});
                    turnedFor = &q;
                }
                const u32 offsets[1] = {clipped ? turned : plain};
                cmd.setScissor(sc);
                cmd.bindDescriptorSet(0, ring.set, offsets);
                cmd.bindDescriptorSet(1, textureSet(q.texture, q.filter));
                cmd.bindDescriptorSet(2, m_ctx.whiteSet);
                cmd.draw(6 * (end - first), 1, 6 * (regionFirst + first), 0);
                ++m_ctx.stats.drawCalls;
                m_ctx.stats.triangles += 2 * (end - first);
            }
        }
        first = end;
    }
}

} // namespace ayana::render
