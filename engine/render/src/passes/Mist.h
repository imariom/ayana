#pragma once

#include "Context.h"

#include <array>

namespace ayana::render {

// Light in the fog (TODO 5.8, D-359): the view cut into boxes, in which the sun and the lamps light the fog, with their shadows. Drawn surfaces and the sky
// look up what's before them (shaders/mist.slang), and past its range the plain fog goes on.
class Mist {
public:
    explicit Mist(Context& ctx);
    ~Mist();

    static constexpr u32 kWidth = 160, kHeight = 90, kLayers = 64, kAcross = 8;

    // Before the frame's uniforms are written: whether there's light in this view's fog, and from where.
    void fill(FrameUniforms& fu, const RenderWorld& world, const Camera& camera, bool wanted);
    bool on() const { return m_on; }
    rhi::TextureHandle picture() const { return m_gathered; }

    struct Lit { // the view's lights and shadow maps
        rhi::TextureHandle sun, lamps;
        rhi::SamplerHandle sampler;
        const StorageRing *lights, *cells, *views;
    };
    void add(PassList& passes, const Lit& lit, u32 frame); // when on()

private:
    void drop();

    Context& m_ctx;
    rhi::DescriptorSetLayoutHandle m_layout;
    rhi::PipelineHandle m_light, m_gather;
    std::array<rhi::TextureHandle, 2> m_lit; // this frame's and the last one's
    rhi::TextureHandle m_gathered;
    std::array<rhi::DescriptorSetHandle, 2> m_lightSets, m_gatherSets; // into, and from, each of m_lit
    std::array<u32, 6> m_setsFor{};
    u32 m_latest = 0, m_frames = 0; // how many there have been, one after another
    u64 m_frame = 0;
    bool m_on = false;
    float m_range = 0.0f;
    math::mat4 m_viewProj; // of the last one
    math::vec4 m_ahead;
};

} // namespace ayana::render
