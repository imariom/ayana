#include "SelectionOutline.h"

#include <ayana/shaders/selection_outline.h>

namespace ayana::render {

using namespace math;

namespace {
struct alignas(16) OutlineUniforms { // mirrors Outline in selection_outline.slang
    vec4 color, params;
};
} // namespace

SelectionOutline::~SelectionOutline() {
    drop();
    for (const rhi::DescriptorSetHandle set : {m_set, m_params})
        if (set) m_ctx.device.destroy(set);
    if (m_layout) m_ctx.device.destroy(m_layout);
}

void SelectionOutline::destroy(Shape& shape) {
    if (shape.texture) m_ctx.device.destroy(shape.texture);
    shape = {};
}

void SelectionOutline::drop() {
    destroy(m_meshes);
    destroy(m_sprites);
}

rhi::TextureHandle SelectionOutline::sized(Shape& shape, u32 width, u32 height, rhi::Format format, rhi::TextureUsage usage) {
    if (shape.texture && shape.width == width && shape.height == height) return shape.texture;
    destroy(shape);
    shape = {m_ctx.device.createTexture({.width = width, .height = height, .format = format, .usage = usage | rhi::TextureUsage::Sampled, .debugName = "Selected"}), width, height};
    return shape.texture;
}

rhi::TextureHandle SelectionOutline::meshes(u32 width, u32 height) { return sized(m_meshes, width, height, kDepthFormat, rhi::TextureUsage::DepthStencil); }
rhi::TextureHandle SelectionOutline::sprites(u32 width, u32 height) { return sized(m_sprites, width, height, kHdrFormat, rhi::TextureUsage::RenderTarget); }

void SelectionOutline::add(PassList& passes, rhi::TextureHandle target, u32 width, u32 height, vec4 color, float pixels, bool hasMeshes, bool hasSprites) {
    if (!m_pipeline) {
        const rhi::DescriptorBinding bindings[] = {{0, rhi::DescriptorType::SampledTexture, rhi::ShaderStage::Fragment}, {1, rhi::DescriptorType::SampledTexture, rhi::ShaderStage::Fragment}};
        m_layout = m_ctx.device.createDescriptorSetLayout({bindings});
        const auto shader = [&](rhi::ShaderStage stage, const char* entry) { return m_ctx.shader(shaders::selection_outline::codes(), stage, entry, entry); };
        const rhi::DescriptorSetLayoutHandle layouts[] = {m_layout, m_ctx.uniformLayout};
        const rhi::Format format[] = {m_ctx.outputFormat};
        const rhi::BlendState blend[] = {{.enable = true}};
        m_pipeline = m_ctx.pipeline({.vertexShader = shader(rhi::ShaderStage::Vertex, "vsMain"), .fragmentShader = shader(rhi::ShaderStage::Fragment, "fsMain"), .setLayouts = layouts,
                                     .cullMode = rhi::CullMode::None, .colorFormats = format, .blend = blend, .debugName = "SelectionOutline"});
        m_params = m_ctx.uniformSet(sizeof(OutlineUniforms));
    }
    const rhi::TextureHandle meshes = hasMeshes ? m_meshes.texture : m_ctx.white, sprites = hasSprites ? m_sprites.texture : m_ctx.white; // white: not looked at
    if (!m_set || meshes != m_setMeshes || sprites != m_setSprites) {
        if (m_set) m_ctx.device.destroy(m_set); // once the frames that use it are done
        m_set = m_ctx.device.createDescriptorSet(m_layout);
        const rhi::DescriptorWrite writes[] = {{.binding = 0, .texture = meshes}, {.binding = 1, .texture = sprites}};
        m_ctx.device.updateDescriptorSet(m_set, writes);
        m_setMeshes = meshes;
        m_setSprites = sprites;
    }
    std::vector<rhi::TextureHandle> reads;
    if (hasMeshes) reads.push_back(meshes);
    if (hasSprites) reads.push_back(sprites);
    passes.add({.name = "Selection outline",
                .reads = std::move(reads),
                .color = {target, rhi::LoadOp::Load},
                .width = width,
                .height = height,
                .record = [this, u = OutlineUniforms{color, {pixels, hasMeshes ? 1.0f : 0.0f, hasSprites ? 1.0f : 0.0f, 0.0f}}](rhi::CommandList& cmd) {
        const u32 offsets[] = {m_ctx.uniforms(u)};
        cmd.setPipeline(m_pipeline);
        cmd.bindDescriptorSet(0, m_set);
        cmd.bindDescriptorSet(1, m_params, offsets);
        cmd.draw(3);
        ++m_ctx.stats.drawCalls;
    }});
}

} // namespace ayana::render
