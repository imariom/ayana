#include "Post.h"

#include <ayana/shaders/tonemap.h>

namespace ayana::render {

Output::Output(Context& ctx) : m_ctx(ctx) {
    const auto shader = [&](rhi::ShaderStage stage, std::string_view entry, std::string_view name) {
        return ctx.shader(shaders::tonemap::metalCode(), shaders::tonemap::spirvCode(), stage, entry, name);
    };
    const rhi::Format output[] = {ctx.outputFormat};
    const rhi::DescriptorSetLayoutHandle layouts[] = {ctx.textureLayout};
    rhi::GraphicsPipelineDesc desc{.vertexShader = shader(rhi::ShaderStage::Vertex, "vsMain", "tonemap.vs"),
                                   .fragmentShader = shader(rhi::ShaderStage::Fragment, "fsMain", "tonemap.fs"),
                                   .setLayouts = layouts,
                                   .cullMode = rhi::CullMode::None,
                                   .colorFormats = output,
                                   .debugName = "Tonemap"};
    m_filmic = ctx.pipeline(desc);
    desc.fragmentShader = shader(rhi::ShaderStage::Fragment, "fsPassthrough", "passthrough.fs");
    desc.debugName = "Passthrough";
    m_plain = ctx.pipeline(desc);
}

void Output::add(PassList& passes, const SceneTarget& scene, rhi::TextureHandle target, Curve curve) {
    passes.add({.name = "Resolve",
                .reads = {scene.hdr},
                .color = {target, rhi::LoadOp::DontCare},
                .width = scene.width,
                .height = scene.height,
                .record = [this, set = scene.set, pipeline = curve == Curve::Filmic ? m_filmic : m_plain](rhi::CommandList& cmd) {
        cmd.setPipeline(pipeline);
        cmd.bindDescriptorSet(0, set);
        cmd.draw(3);
        ++m_ctx.stats.drawCalls;
    }});
}

} // namespace ayana::render
