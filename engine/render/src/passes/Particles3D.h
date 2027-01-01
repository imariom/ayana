#pragma once

#include "Context.h"

#include <unordered_map>

namespace ayana::render {

// GPU particles in 3D (TODO 4.12, D-287): each emitter's particles live in a buffer on the GPU, by the emitter's id. A
// compute pass moves them on and emits the new ones, once a frame however many views draw them; each view draws them as
// quads that face its camera.
class Particles3D {
public:
    Particles3D(Context& ctx, rhi::DescriptorSetLayoutHandle lamplight);
    ~Particles3D();

    // Before anything else of the frame is drawn: `depth` is last frame's (the early pass's), seen with `viewProjBefore`,
    // or null; `frame` the view's FrameUniforms.
    void simulate(PassList& passes, const RenderWorld& world, rhi::TextureHandle depth, u32 depthWidth, u32 depthHeight,
                  const math::mat4& viewProjBefore, u32 frame);
    // Draws one emitter into the open pass (the see-through part of a view).
    void draw(rhi::CommandList& cmd, const ParticleDraw3D& emitter, u32 frame, rhi::DescriptorSetHandle mist, rhi::DescriptorSetHandle lamplight, bool samples);
    // Its shadow (D-456), into the open pass of a shadow map. `frame`: the FrameUniforms of the light's view.
    void drawShadow(rhi::CommandList& cmd, const ParticleDraw3D& emitter, u32 frame);
    static bool casts(const ParticleDraw3D& e) { return e.shadow > 0.0f && e.blend == SpriteBlend::Alpha; } // what only adds light darkens nothing
    struct Ball {
        math::vec3 middle;
        float radius = 0.0f;
    };
    Ball around(const ParticleDraw3D& e) const; // all its particles, those too that it left behind as it moved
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
        struct Box {
            math::vec3 low{1e30f, 1e30f, 1e30f}, high{-1e30f, -1e30f, -1e30f};
        } places, placesBefore; // where the emitter was, in this span of a particle's life and the one before it
        float span = 0.0f;      // seconds into it
    };
    State& stateOf(const ParticleDraw3D& emitter, rhi::TextureHandle depth);
    void drop(State& s);

    Context& m_ctx;
    rhi::DescriptorSetLayoutHandle m_layout;
    rhi::PipelineHandle m_emit, m_simulate;
    rhi::DescriptorSetLayoutHandle m_lamplight;
    rhi::ShaderHandle m_fragment;
    std::array<rhi::PipelineHandle, 8> m_draw; // alpha, additive; with 4 samples; the last four in the light of lamps, made when one first needs them
    rhi::PipelineHandle m_shadow;               // the same
    rhi::PipelineHandle pipeline(u32 which);
    std::unordered_map<u64, State> m_states;
};

} // namespace ayana::render
