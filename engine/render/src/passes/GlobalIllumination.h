#pragma once

#include "Context.h"

#include <span>

namespace ayana::render {

// Real-time global illumination (TODO 4.15, D-290). A grid of probes in the world's GlobalLight box, each with the light
// reaching it from every side (nine spherical harmonics) and how far it sees each way (an 8 x 8 octahedral map of the
// distance and its square, as DDGI keeps). Each frame some of them trace 64 rays into a simple copy of the scene, its
// meshes as boxes and balls, lit by the sun, the lamps and the probes themselves, and blend that into what they had.
// The mesh shaders then take their ambient light from the probes around them that can see them.
class GlobalIllumination {
public:
    explicit GlobalIllumination(Context& ctx);
    ~GlobalIllumination();

    // At the start of a view: brings probes up to date, once a frame however many views there are, and tells `fu` where
    // they are (none when the world has no GlobalLight).
    void update(PassList& passes, const RenderWorld& world, std::span<const DrawItem> draws, FrameUniforms& fu);

    // For the mesh shaders (the view set): the probes' light and distances.
    rhi::BufferHandle light() const { return m_light; }
    rhi::BufferHandle moments() const { return m_moments; }
    u64 lightBytes() const { return u64{m_probes} * 9 * 16; }
    u64 momentBytes() const { return u64{m_probes} * 64 * 8; }

    static constexpr u32 kMaxProbes = 16384;
    static constexpr u32 kProbesPerFrame = 2048; // more than that: they take turns
    static constexpr u32 kMaxShapes = 1024;
    static constexpr u32 kMaxLamps = 16;

private:
    void make(u32 probes); // the buffers for this many, empty
    void bindSet();

    Context& m_ctx;
    rhi::DescriptorSetLayoutHandle m_layout;
    rhi::PipelineHandle m_trace, m_update;
    rhi::BufferHandle m_light, m_moments, m_rays;
    u32 m_probes = 0;
    StorageRing m_shapes, m_lamps, m_cells, m_inCells;
    rhi::DescriptorSetHandle m_set;
    rhi::BufferHandle m_setShapes, m_setLamps, m_setCells, m_setInCells; // the rings' buffers it was made with
    u64 m_updated = ~0ull; // the device frame the probes were last brought up to date in
    u32 m_next = 0;        // the probe whose turn is next
    u32 m_counts[4]{};     // the grid's, for the frame uniforms
    math::vec4 m_low{}, m_spacing{};
    math::vec3 m_gridFor{}, m_sizeFor{}; // what the probes were placed for: moved, they start again
    float m_spacingFor = 0.0f;
    u32 m_seed = 1;
    bool m_warned = false;
};

} // namespace ayana::render
