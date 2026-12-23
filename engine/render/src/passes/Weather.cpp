#include "Weather.h"

#include <ayana/shaders/weather.h>

#include <algorithm>
#include <string>

namespace ayana::render {

namespace {
constexpr u32 kDrops = 16000, kSplashes = 2200, kFlakes = 22000; // at most
}

Weather::Weather(Context& ctx) : m_ctx(ctx) {
    const rhi::DescriptorBinding above[] = {{0, rhi::DescriptorType::SampledTexture, rhi::ShaderStage::Vertex}};
    m_layout = ctx.device.createDescriptorSetLayout({above});
    const rhi::DescriptorSetLayoutHandle layouts[] = {ctx.uniformLayout, m_layout};
    const rhi::BlendState mixed[] = {{.enable = true}};
    static constexpr const char* kNames[] = {"Rain", "Splash", "Snow"};
    for (usize s = 0; s < 2; ++s)
        for (usize i = 0; i < 3; ++i) {
            const std::string vs = std::string("vs") + kNames[i], fs = std::string("fs") + kNames[i];
            m_pipelines[s][i] = ctx.pipeline({.vertexShader = ctx.shader(shaders::weather::metalCode(), shaders::weather::spirvCode(), rhi::ShaderStage::Vertex, vs, vs),
                                              .fragmentShader = ctx.shader(shaders::weather::metalCode(), shaders::weather::spirvCode(), rhi::ShaderStage::Fragment, fs, fs),
                                              .setLayouts = layouts,
                                              .cullMode = rhi::CullMode::None,
                                              .depth = {true, false, rhi::CompareOp::Greater},
                                              .colorFormats = kHdrFormats,
                                              .blend = mixed,
                                              .depthFormat = kDepthFormat,
                                              .sampleCount = s ? 4u : 1u,
                                              .debugName = kNames[i]});
        }
}

Weather::~Weather() {
    if (m_set) m_ctx.device.destroy(m_set);
    m_ctx.device.destroy(m_layout);
}

void Weather::draw(rhi::CommandList& cmd, const WeatherDraw& weather, u32 frame, rhi::DescriptorSetHandle frameSet, rhi::TextureHandle above, bool samples) {
    if (weather.rain <= 0.0f && weather.snow <= 0.0f) return;
    if (m_setFor != above) {
        if (m_set) m_ctx.device.destroy(m_set);
        m_set = m_ctx.device.createDescriptorSet(m_layout);
        const rhi::DescriptorWrite writes[] = {{.binding = 0, .texture = above}};
        m_ctx.device.updateDescriptorSet(m_set, writes);
        m_setFor = above;
    }
    const auto some = [&](usize which, u32 most, float share) {
        const auto count = static_cast<u32>(static_cast<float>(most) * std::clamp(share, 0.0f, 1.0f));
        if (count == 0) return;
        const u32 offsets[] = {frame};
        cmd.setPipeline(m_pipelines[samples][which]);
        cmd.bindDescriptorSet(0, frameSet, offsets);
        cmd.bindDescriptorSet(1, m_set);
        cmd.draw(count * 6);
        ++m_ctx.stats.drawCalls;
    };
    some(0, kDrops, weather.rain);
    some(1, kSplashes, weather.rain);
    some(2, kFlakes, weather.snow);
}

} // namespace ayana::render
