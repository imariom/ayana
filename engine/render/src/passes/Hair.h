#pragma once

#include "Context.h"

#include <array>
#include <unordered_map>

namespace ayana::render {

// Hair (TODO 4.20, D-295): each Hair's strands live on the GPU by its id, moved in compute once a frame however many views
// draw them, and drawn as thin ribbons in the view's scene pass, lit along the strand (hair.slang).
class HairPass {
public:
    static constexpr u32 kShadowStrands = 5000; // about so many are drawn for its shadow (hair.slang)
    HairPass(Context& ctx, rhi::DescriptorSetLayoutHandle lamplight);
    ~HairPass();

    void simulate(PassList& passes, const RenderWorld& world);
    // Into the open scene pass: every hair of the world.
    void draw(rhi::CommandList& cmd, const RenderWorld& world, u32 frame, rhi::DescriptorSetHandle mist, rhi::DescriptorSetHandle lamplight, bool samples);
    // Its shadow (D-456), into the open pass of a shadow map. `frame`: the FrameUniforms of the light's view, params.y the map's size.
    void drawShadow(rhi::CommandList& cmd, const HairDraw& hair, u32 frame);

private:
    struct State {
        u32 strands = 0, points = 0, generation = 0;
        rhi::BufferHandle strandPoints, earlier;
        rhi::DescriptorSetHandle set;
        u64 simulated = ~0ull;
        u32 offset = 0;          // this frame's Hair uniforms
        bool fresh = true;       // its strands to be placed afresh
        math::mat4 before;       // where the scalp was
        float time = 0.0f;
    };
    void drop(State& s);

    Context& m_ctx;
    rhi::DescriptorSetLayoutHandle m_layout;
    rhi::PipelineHandle m_simulate;
    rhi::DescriptorSetLayoutHandle m_lamplight;
    std::array<rhi::PipelineHandle, 4> m_draw; // with 1 and with 4 samples; the last two in the light of lamps, made when one first needs them
    rhi::PipelineHandle m_shadow;               // the same
    rhi::PipelineHandle pipeline(u32 which);
    std::unordered_map<u64, State> m_states;
};

} // namespace ayana::render
