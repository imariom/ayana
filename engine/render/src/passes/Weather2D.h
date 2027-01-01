#pragma once

#include "Context.h"

namespace ayana::render {

// Rain, snow and what lies on the ground in a 2D view (TODO 9.3 c, D-447).
class Weather2D {
public:
    explicit Weather2D(Context& ctx);
    ~Weather2D();
    // Once for a view: what the parts below draw from. `seen`: left, bottom, right, top.
    void prepare(const Weather2DDraw& weather, const math::mat4& viewProj, math::vec4 seen, float pixelsPerUnit, u32 width, u32 height);
    // `light`: the view's light buffer, or white.
    void drawGround(rhi::CommandList& cmd, const Weather2DDraw& weather, rhi::DescriptorSetHandle light);
    void drawFalling(rhi::CommandList& cmd, const Weather2DDraw& weather, rhi::DescriptorSetHandle light);

private:
    struct Uniforms;
    void draw(rhi::CommandList& cmd, usize which, u32 uniforms, u32 quads, rhi::DescriptorSetHandle light);

    Context& m_ctx;
    rhi::PipelineHandle m_pipelines[4]; // rain, splashes, snow, the ground
    StorageRing m_ring; // the heights
    u32 m_rain = 0, m_snow = 0; // their uniform blocks
    u32 m_drops = 0, m_splashes = 0, m_flakes = 0;
};

} // namespace ayana::render
