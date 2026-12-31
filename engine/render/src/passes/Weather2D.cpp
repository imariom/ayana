#include "Weather2D.h"

#include <ayana/shaders/weather2d.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>

namespace ayana::render {

using namespace math;

struct alignas(16) Weather2D::Uniforms { // weather2d.slang
    mat4 viewProj;
    vec4 view, roof, ground, fall, look, tiles, cover;
};

Weather2D::Weather2D(Context& ctx) : m_ctx(ctx) {
    const rhi::DescriptorSetLayoutHandle layouts[] = {ctx.ringLayout, ctx.textureLayout};
    const rhi::BlendState mixed[] = {{.enable = true}};
    static constexpr const char* kNames[] = {"Rain", "Splash", "Snow", "Ground"};
    for (usize i = 0; i < 4; ++i) {
        const std::string vs = std::string("vs") + kNames[i], fs = std::string("fs") + kNames[i];
        m_pipelines[i] = ctx.pipeline({.vertexShader = ctx.shader(shaders::weather2d::codes(), rhi::ShaderStage::Vertex, vs, "weather2d." + vs),
                                       .fragmentShader = ctx.shader(shaders::weather2d::codes(), rhi::ShaderStage::Fragment, fs, "weather2d." + fs),
                                       .setLayouts = layouts,
                                       .cullMode = rhi::CullMode::None,
                                       .depth = {false, false, rhi::CompareOp::Always},
                                       .colorFormats = kHdrFormats,
                                       .blend = mixed,
                                       .depthFormat = kDepthFormat,
                                       .debugName = kNames[i]});
    }
    m_ring.what = "weather heights";
    m_ring.stride = sizeof(vec4);
    m_ring.maxPerFrame = 64 * 1024;
    m_ring.uniformRange = sizeof(Uniforms);
    ctx.createRing(m_ring, 4 * 1024); // the Scene and the Game view
}

Weather2D::~Weather2D() { m_ctx.destroyRing(m_ring); }

void Weather2D::prepare(const Weather2DDraw& w, const mat4& viewProj, vec4 seen, float pixelsPerUnit, u32 width, u32 height) {
    m_drops = m_splashes = m_flakes = 0;
    const vec4 none[] = {{-1e9f, -1e9f, -1e9f, 0}, {-1e9f, -1e9f, -1e9f, 0}}; // nothing keeps anything dry
    const std::span<const vec4> heights = w.heights.size() >= 2 ? std::span<const vec4>(w.heights) : std::span<const vec4>(none);
    auto count = static_cast<u32>(heights.size());
    void* cpu = nullptr;
    const u32 first = m_ctx.allocFrom(m_ring, count, cpu);
    if (count < 2) return;
    std::memcpy(cpu, heights.data(), count * sizeof(vec4));

    const float size = std::max(w.size, 0.01f);
    const vec2 box{kWeatherBox.x * size, kWeatherBox.y * size};
    const vec2 low{std::floor(seen.x / box.x - 0.05f), std::floor(seen.y / box.y - 0.05f)}; // a little further, as snow sways
    const u32 across = static_cast<u32>(std::clamp(std::ceil(seen.z / box.x + 0.05f) - low.x, 1.0f, 16.0f)), up = static_cast<u32>(std::clamp(std::ceil(seen.w / box.y + 0.05f) - low.y, 1.0f, 16.0f));
    const auto each = [&](float share, float most) { return static_cast<u32>(std::min(std::clamp(share, 0.0f, 1.0f) * most, 60000.0f / static_cast<float>(across * up))); };
    const u32 drops = each(w.rain, 1500.0f), flakes = each(w.snow, 1900.0f);
    const auto columns = static_cast<float>(count);
    Uniforms u{.viewProj = viewProj,
               .view = seen,
               .roof = {w.from.x, w.columnsPerUnit.x, columns, static_cast<float>(first)},
               .ground = {w.from.z, w.columnsPerUnit.z, 0.0f, static_cast<float>(first)},
               .fall = {w.rainCome.x, w.rainCome.y, w.rainLean, w.rain},
               .look = {size, m_ctx.time, pixelsPerUnit, w.above ? 1.0f : 0.0f},
               .tiles = {low.x, low.y, static_cast<float>(across), static_cast<float>(std::max(drops, 1u))},
               .cover = {w.wet, w.white, 1.0f / static_cast<float>(width), 1.0f / static_cast<float>(height)}};
    m_rain = m_ctx.uniforms(u);
    m_drops = drops * across * up;
    if (w.rain > 0.0f) {
        const float wide = seen.z - seen.x, high = seen.w - seen.y;
        const float cells = w.above ? (std::ceil(wide / (4.0f * size)) + 1.0f) * (std::ceil(high / (4.0f * size)) + 1.0f)
                                    : wide / size + std::abs(w.rainLean) * high / size + 2.0f;
        m_splashes = static_cast<u32>(std::min(cells, 3000.0f)) * 7;
        if (w.rain < 0.5f) m_splashes = static_cast<u32>(static_cast<float>(m_splashes) * w.rain * 2.0f);
    }
    if (flakes) {
        u.roof.x = w.from.y;
        u.roof.y = w.columnsPerUnit.y;
        u.ground.z = 1.0f;
        u.fall = {w.snowCome.x, w.snowCome.y, w.snowLean, w.snow};
        u.tiles.w = static_cast<float>(flakes);
        m_snow = m_ctx.uniforms(u);
        m_flakes = flakes * across * up;
    }
}

void Weather2D::draw(rhi::CommandList& cmd, usize which, u32 uniforms, u32 quads, rhi::DescriptorSetHandle light) {
    if (quads == 0) return;
    const u32 offsets[1] = {uniforms};
    cmd.setPipeline(m_pipelines[which]);
    cmd.bindDescriptorSet(0, m_ring.set, offsets);
    cmd.bindDescriptorSet(1, light);
    cmd.draw(quads * 6);
    ++m_ctx.stats.drawCalls;
    m_ctx.stats.triangles += quads * 2;
}

void Weather2D::drawGround(rhi::CommandList& cmd, const Weather2DDraw& w, rhi::DescriptorSetHandle light) {
    if (!w.above && w.heights.size() >= 2 && (w.wet > 0.0f || w.white > 0.0f)) draw(cmd, 3, m_rain, 1, light);
}

void Weather2D::drawFalling(rhi::CommandList& cmd, const Weather2DDraw&, rhi::DescriptorSetHandle light) {
    draw(cmd, 0, m_rain, m_drops, light);
    draw(cmd, 1, m_rain, m_splashes, light);
    draw(cmd, 2, m_snow, m_flakes, light);
}

} // namespace ayana::render
