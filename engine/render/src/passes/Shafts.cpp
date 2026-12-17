#include "Post.h"

#include <ayana/shaders/shafts.h>

#include <algorithm>

namespace ayana::render {

using namespace math;

namespace {
struct alignas(16) ShaftUniforms {
    vec4 sun, color;
};
} // namespace

Shafts::Shafts(Context& ctx) : m_ctx(ctx) {
    const auto shader = [&](rhi::ShaderStage stage, std::string_view entry, std::string_view name) {
        return ctx.shader(shaders::shafts::metalCode(), shaders::shafts::spirvCode(), stage, entry, name);
    };
    const rhi::DescriptorSetLayoutHandle layouts[] = {ctx.textureLayout, ctx.uniformLayout};
    rhi::GraphicsPipelineDesc desc{.vertexShader = shader(rhi::ShaderStage::Vertex, "vsMain", "shafts.vs"),
                                   .fragmentShader = shader(rhi::ShaderStage::Fragment, "fsMain", "shafts.gather"),
                                   .setLayouts = layouts,
                                   .cullMode = rhi::CullMode::None,
                                   .colorFormats = kHdrFormats,
                                   .debugName = "Shafts"};
    m_gather = ctx.pipeline(desc);
    const rhi::BlendState sum[] = {{.enable = true,
                                    .srcColor = rhi::BlendFactor::One,
                                    .dstColor = rhi::BlendFactor::One,
                                    .srcAlpha = rhi::BlendFactor::Zero,
                                    .dstAlpha = rhi::BlendFactor::One}};
    desc.fragmentShader = shader(rhi::ShaderStage::Fragment, "fsAdd", "shafts.add");
    desc.blend = sum;
    desc.debugName = "ShaftsAdd";
    m_add = ctx.pipeline(desc);
    m_params = ctx.uniformSet(sizeof(ShaftUniforms));
}

Shafts::~Shafts() {
    destroyHalf();
    m_ctx.device.destroy(m_params);
}

void Shafts::destroyHalf() {
    if (m_halfSet) m_ctx.device.destroy(m_halfSet);
    if (m_half) m_ctx.device.destroy(m_half);
    m_halfSet = {};
    m_half = {};
}

void Shafts::add(PassList& passes, const SceneTarget& scene, const RenderWorld& world, const Camera& camera) {
    const vec3 toSun = normalize(world.sun.direction) * -1.0f;
    const float ahead = dot(camera.forward(), toSun);
    if (world.environment.sunShafts <= 0.0f || world.sun.intensity <= 0.0f || camera.orthoHeight > 0.0f || ahead <= 0.02f) return;
    const float aspect = static_cast<float>(scene.width) / static_cast<float>(scene.height);
    const vec4 at = camera.projection(aspect) * camera.view() * vec4(camera.position + toSun * 100.0f, 1.0f);
    const float fade = std::clamp((ahead - 0.02f) / 0.4f, 0.0f, 1.0f); // in as the view turns towards it
    const ShaftUniforms u{vec4(at.x / at.w * 0.5f + 0.5f, 0.5f - at.y / at.w * 0.5f, aspect, 0.0f),
                          vec4(world.sun.color * (world.sun.intensity * world.environment.sunShafts * fade * 0.6f), 0.0f)};
    const u32 width = std::max(1u, scene.width / 2), height = std::max(1u, scene.height / 2);
    if (!m_half || width != m_width || height != m_height) {
        destroyHalf();
        m_width = width;
        m_height = height;
        m_half = m_ctx.device.createTexture({.width = width, .height = height, .format = kHdrFormat,
                                             .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::Sampled, .debugName = "Shafts"});
        m_halfSet = m_ctx.textureSet(m_half, m_ctx.linearClamp);
    }
    const auto step = [&](rhi::PipelineHandle pipeline, rhi::TextureHandle source, rhi::DescriptorSetHandle set, rhi::TextureHandle target, u32 w, u32 h, rhi::LoadOp load) {
        passes.add({.name = "Shafts", .reads = {source}, .color = {target, load}, .width = w, .height = h,
                    .record = [this, pipeline, set, u](rhi::CommandList& cmd) {
            const u32 offsets[1] = {m_ctx.uniforms(u)};
            cmd.setPipeline(pipeline);
            cmd.bindDescriptorSet(0, set);
            cmd.bindDescriptorSet(1, m_params, offsets);
            cmd.draw(3);
            ++m_ctx.stats.drawCalls;
        }});
    };
    step(m_gather, scene.hdr, scene.set, m_half, width, height, rhi::LoadOp::DontCare);
    step(m_add, m_half, m_halfSet, scene.hdr, scene.width, scene.height, rhi::LoadOp::Load);
}

} // namespace ayana::render
