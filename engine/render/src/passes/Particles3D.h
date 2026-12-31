#pragma once

#include "Context.h"

#include <unordered_map>

namespace ayana::render {

// GPU particles in 3D (TODO 4.12, D-287): each emitter's particles live in a buffer on the GPU, by the emitter's id. A
// compute pass moves them on and emits the new ones, once a frame however many views draw them; each view draws them as
// quads that face its camera.
class Particles3D {
public:
    explicit Particles3D(Context& ctx);
    ~Particles3D();

    // Before anything else of the frame is drawn: `depth` is last frame's (the early pass's), seen with `viewProjBefore`,
    // or null; `frame` the view's FrameUniforms.
    void simulate(PassList& passes, const RenderWorld& world, rhi::TextureHandle depth, u32 depthWidth, u32 depthHeight,
                  const math::mat4& viewProjBefore, u32 frame);
    // Draws one emitter into the open pass (the see-through part of a view).
    void draw(rhi::CommandList& cmd, const ParticleDraw3D& emitter, u32 frame, rhi::DescriptorSetHandle mist, bool samples);
    // Emitters gone since the last frame let go of their buffers.
    void forgetOthers(const RenderWorld& world);

private:
    struct State {
        rhi::BufferHandle buffer;
        rhi::DescriptorSetHandle set;
        u32 max = 0, generation = 0;
        u64 simulated = ~0ull; // the device frame it was last moved on in
        rhi::TextureHandle depth, picture; // what its set has
        u32 emitterOffset = 0; // this frame's uniforms
    };
    State& stateOf(const ParticleDraw3D& emitter, rhi::TextureHandle depth);
    void drop(State& s);

    Context& m_ctx;
    rhi::DescriptorSetLayoutHandle m_layout;
    rhi::PipelineHandle m_emit, m_simulate;
    std::array<rhi::PipelineHandle, 4> m_draw; // alpha, additive; and with 4 samples
    std::unordered_map<u64, State> m_states;
};

} // namespace ayana::render
