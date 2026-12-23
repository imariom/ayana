#pragma once

#include "Context.h"

namespace ayana::render {

// Haze between the sprites of a 2D view (TODO 5.5, D-356).
class Haze2D {
public:
    explicit Haze2D(Context& ctx);
    ~Haze2D();
    // Over the picture so far. `light`: the view's light buffer, or white.
    void draw(rhi::CommandList& cmd, const Haze2DDraw& haze, const math::mat4& viewProj, rhi::DescriptorSetHandle light, u32 width, u32 height);

private:
    Context& m_ctx;
    rhi::PipelineHandle m_pipeline;
    rhi::DescriptorSetHandle m_set;
};

} // namespace ayana::render
