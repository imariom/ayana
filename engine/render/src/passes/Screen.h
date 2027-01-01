#pragma once

#include "Context.h"

#include <algorithm>
#include <array>

namespace ayana::render {

struct SceneTarget;

// What's worked out for each pixel of a 3D view from its early pass (TODO 3.4, D-271), in which the solid meshes are drawn once more: their depth and how
// they moved. Ambient occlusion comes before the scene is drawn, temporal anti-aliasing after.
class Screen {
public:
    explicit Screen(Context& ctx);
    ~Screen();

    static constexpr rhi::Format kMotionFormat = rhi::Format::RG32Float;
    // `fullWidth`, `fullHeight`: what it's upscaled to (D-363); else the same.
    void prepare(u32 width, u32 height, u32 fullWidth, u32 fullHeight, bool upscales, bool occlusion, bool temporal, bool focus = false, bool blurs = false); // makes the textures there's need for
    rhi::TextureHandle depth() const { return m_depth; }
    rhi::TextureHandle motion() const { return m_motion; }
    rhi::TextureHandle occlusion() const { return m_smooth; }

    void addOcclusion(PassList& passes, u32 frame); // `frame`: the offset of the FrameUniforms
    // The scene so far with those before it, back into it. Whether there's a last picture: hasHistory(), before this.
    // One of another size, or made without upscaling when there is now, is thrown away by prepare(): that's none.
    bool hasHistory(u32 fullWidth, u32 fullHeight, bool upscaling) const {
        return m_historyFrame != 0 && m_ctx.device.frameNumber() <= m_historyFrame + 4 && fullWidth == m_fullWidth && fullHeight == m_fullHeight && upscaling == m_upscaling;
    }
    void addTemporal(PassList& passes, const SceneTarget& scene, u32 frame);
    // The same, from a smaller picture into a full one (D-363), and its depth too if there's something to be drawn onto it.
    void addUpscale(PassList& passes, const SceneTarget& small, const SceneTarget& full, u32 frame, bool depth);
    void forgetHistory() { m_historyFrame = 0; }
    // The last picture, for reflections (D-358): made when it's asked for, and gone when it isn't.
    void prepareBefore(u32 width, u32 height, bool wanted);
    rhi::TextureHandle before() const { return m_before; }
    bool hasBefore() const { return m_beforeFrame != 0 && m_ctx.device.frameNumber() <= m_beforeFrame + 4; }
    void keepBefore(PassList& passes, const SceneTarget& scene, u32 frame);
    // Depth of field (TODO 4.1, D-281): the scene blurred by each pixel's distance from the focus, back into it.
    void addDepthOfField(PassList& passes, const SceneTarget& scene, u32 frame);
    // Motion blur (D-450): the scene along each pixel's motion, back into it. Its tiles are this wide, in pixels.
    static u32 blurTile(u32 height) { return std::clamp((height + 26) / 27, 4u, 96u); }
    void addMotionBlur(PassList& passes, const SceneTarget& scene, u32 frame);

private:
    void makeMotionBlur();
    void drop(rhi::TextureHandle& t);
    void drop(rhi::DescriptorSetHandle& s);
    rhi::DescriptorSetHandle screenSet(rhi::TextureHandle from, rhi::TextureHandle second); // the temporal layout

    Context& m_ctx;
    rhi::DescriptorSetLayoutHandle m_openLayout, m_temporalLayout;
    rhi::PipelineHandle m_roughPipeline, m_smoothPipeline, m_temporal, m_copy, m_focus, m_motionBlur, m_tilesPipeline, m_aroundPipeline;
    rhi::TextureHandle m_focused;                       // depth of field's picture, and motion blur's, copied back
    rhi::DescriptorSetHandle m_focusSet, m_focusCopySet; // from the scene, and from m_focused
    rhi::TextureHandle m_focusFor;                      // the scene's picture they read
    rhi::TextureHandle m_tiles, m_around;               // the fastest motion in each tile, and near it
    rhi::DescriptorSetHandle m_tilesSet, m_aroundSet, m_blurSet;
    rhi::TextureHandle m_blurFor;
    rhi::TextureHandle m_depth, m_motion, m_rough, m_smooth;
    std::array<rhi::TextureHandle, 2> m_history;
    rhi::DescriptorSetHandle m_roughSet, m_smoothSet;
    std::array<rhi::DescriptorSetHandle, 2> m_temporalSets, m_copySets; // into each of m_history, and from it
    rhi::TextureHandle m_temporalFor; // the scene's picture that they read
    u32 m_width = 0, m_height = 0, m_latest = 0;
    u32 m_fullWidth = 0, m_fullHeight = 0;
    bool m_upscaling = false;
    rhi::DescriptorSetLayoutHandle m_upscaleLayout;
    rhi::PipelineHandle m_upscale, m_sharpen, m_depthUp;
    std::array<rhi::TextureHandle, 2> m_ages; // beside m_history, when it's upscaled into
    std::array<rhi::DescriptorSetHandle, 2> m_upscaleSets, m_sharpenSets;
    rhi::DescriptorSetHandle m_depthUpSet;
    rhi::TextureHandle m_upscaleFor; // the small picture they read
    rhi::TextureHandle m_before, m_beforeFor;
    rhi::DescriptorSetHandle m_beforeSet; // from the scene
    u32 m_beforeWidth = 0, m_beforeHeight = 0;
    u64 m_beforeFrame = 0; // when it was last drawn; 0: never
    u64 m_historyFrame = 0; // when m_history was last drawn; 0: never
};

} // namespace ayana::render
