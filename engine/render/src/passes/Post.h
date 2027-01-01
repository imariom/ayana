#pragma once

#include "Context.h"

#include <array>

namespace ayana::render {

// What a view is drawn into, before the output pass. Both kinds of view use the same.
struct SceneTarget {
    rhi::TextureHandle hdr, depth;
    rhi::TextureHandle hdrSamples, depthSamples; // with 4 samples a pixel, for an anti-aliased 3D view; else null
    rhi::DescriptorSetHandle set; // hdr + linear sampler
    u32 width = 0, height = 0;
};

// Adds the halo of the brighter-than-white parts onto the scene (D-088): a chain of half-size HDR levels. How many
// follows the view's height (D-140), so the halo covers the same share of the picture at every size.
class Bloom {
public:
    explicit Bloom(Context& ctx);
    ~Bloom();
    void add(PassList& passes, const SceneTarget& scene, float strength, float spread);

private:
    struct Level {
        rhi::TextureHandle texture;
        rhi::DescriptorSetHandle set; // texture + sampler
        u32 width = 0, height = 0;
    };
    void ensureLevels(u32 width, u32 height);
    void destroyLevels();

    Context& m_ctx;
    rhi::DescriptorSetHandle m_params;
    rhi::PipelineHandle m_bright, m_down;
    rhi::PipelineHandle m_up; // additive: between levels and onto the scene
    std::array<Level, Renderer::kBloomLevels> m_chain;
    u32 m_levels = 0;
    u32 m_width = 0, m_height = 0; // the scene size the chain was made for
};

// The sun's rays between what stands before it, added onto a 3D scene (D-255).
class Shafts {
public:
    explicit Shafts(Context& ctx);
    ~Shafts();
    // Nothing when there's no sun in front of the camera.
    void add(PassList& passes, const SceneTarget& scene, const RenderWorld& world, const Camera& camera);

private:
    void destroyHalf();
    Context& m_ctx;
    rhi::DescriptorSetHandle m_params;
    rhi::PipelineHandle m_gather, m_add;
    rhi::TextureHandle m_half; // half the scene's size
    rhi::DescriptorSetHandle m_halfSet;
    u32 m_width = 0, m_height = 0;
};

// The finished scene into the caller's texture, sRGB encoded.
class Output {
public:
    enum class Curve { Filmic, None }; // 3D: the ACES curve; 2D: colors come out exactly as authored
    explicit Output(Context& ctx);
    ~Output();
    void add(PassList& passes, const SceneTarget& scene, rhi::TextureHandle target, Curve curve);
    // A view with a look of its own; `flat`: a 2D one. `time`: the world's, in seconds.
    void addGraded(PassList& passes, const SceneTarget& scene, rhi::TextureHandle target, const PostProcess& look, float time, bool flat = false);

    // `drawn` as a texture that encodes its colors itself (D-451).
    void addPicture(PassList& passes, rhi::TextureHandle drawn, rhi::TextureHandle picture, u32 width, u32 height);

    // Cameras' parts of the screen, side by side (D-452).
    void addParts(PassList& passes, std::span<const Renderer::Part> parts, rhi::TextureHandle target, u32 width, u32 height);

    // Everything before it is drawn into this, when the world's colors are filtered (D-382), and then through the filter into the caller's texture.
    rhi::TextureHandle beforeFilter(u32 width, u32 height);
    void addFilter(PassList& passes, rhi::TextureHandle target, const std::array<math::vec3, 3>& rows);
    void dropFilter(); // its texture isn't needed anymore

private:
    using Looks = std::array<rhi::TextureHandle, 1 + PostProcess::kMostFadingLooks>; // the one that's set, and the ones that fade
    void useLooks(const Looks& looks);
    void addMeter(PassList& passes, const SceneTarget& scene, const PostProcess& look, float time);
    Context& m_ctx;
    rhi::PipelineHandle m_filmic, m_plain, m_graded, m_meter, m_filter, m_picture, m_part;
    rhi::TextureHandle m_unfiltered;
    rhi::DescriptorSetHandle m_unfilteredSet, m_filterParams, m_pictureSet;
    rhi::TextureHandle m_pictureSetFor;
    std::vector<std::pair<rhi::TextureHandle, rhi::DescriptorSetHandle>> m_partSets;
    u32 m_filterWidth = 0, m_filterHeight = 0;
    rhi::DescriptorSetLayoutHandle m_gradeLayout, m_meterLayout;
    rhi::DescriptorSetHandle m_gradeSet, m_meterSet;
    rhi::TextureHandle m_meterSetFor;
    Looks m_gradeSetFor{};
    rhi::BufferHandle m_adapted; // the exposure that the eye got used to
    float m_meteredAt = -1.0f;   // below 0: it isn't used to anything yet
    u64 m_meteredFrame = 0;
};

} // namespace ayana::render
