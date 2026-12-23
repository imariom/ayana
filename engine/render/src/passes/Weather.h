#pragma once

#include "Context.h"
#include "ayana/render/RenderWorld.h"

#include <array>

namespace ayana::render {

// Rain, its splashes and snow (TODO 5.18, D-369), around the camera. The vertex shader works out where each drop is, so nothing is kept. What they do to surfaces
// is in mesh_pbr.slang, and the map that says what's under the open sky is Scene3D's.
class Weather {
public:
    explicit Weather(Context& ctx);
    ~Weather();
    // Into the scene, after what's solid. `above`: the depths with that map; `frame`: the view's uniforms.
    void draw(rhi::CommandList& cmd, const WeatherDraw& weather, u32 frame, rhi::DescriptorSetHandle frameSet, rhi::TextureHandle above, bool samples);

private:
    Context& m_ctx;
    rhi::DescriptorSetLayoutHandle m_layout;
    std::array<std::array<rhi::PipelineHandle, 3>, 2> m_pipelines; // by samples
    rhi::DescriptorSetHandle m_set;
    rhi::TextureHandle m_setFor;
};

} // namespace ayana::render
