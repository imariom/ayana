#pragma once

#include "Lights2D.h"

namespace ayana::render {

// 2D water (D-143): each visible Water 2D renders the band above it again, mirrored, into its own target, which its
// rectangle then draws with ripples, tint and fade.
class Water2D {
public:
    Water2D(Context& ctx, Sprites& sprites, Lights2D& lights);
    ~Water2D();

    // The reflections of these surfaces, in order. `pixelsPerUnit`: the main view's.
    void addReflections(PassList& passes, const RenderWorld& world, std::span<const Water2DDraw* const> waters, float pixelsPerUnit,
                        bool lit);
    rhi::TextureHandle reflection(usize index) const { return m_targets[index].color; }
    // Draws surface `index` into the open pass, which declares its reflection as read.
    void draw(rhi::CommandList& cmd, const RenderWorld& world, const Water2DDraw& water, usize index, const math::mat4& viewProj);

private:
    struct Target {
        rhi::TextureHandle color; // HDR
        rhi::TextureHandle depth;
        rhi::DescriptorSetHandle set; // color + linear sampler
        Lights2D::Target light;
        u32 width = 0, height = 0;
    };
    void ensure(Target& target, u32 width, u32 height);
    void destroy(Target& target); // all but its light buffer, which sizes itself
    void drawReflected(rhi::CommandList& cmd, const RenderWorld& world, const Water2DDraw& water, const Target& target,
                       const math::mat4& viewProj, bool lit);

    Context& m_ctx;
    Sprites& m_sprites;
    Lights2D& m_lights;
    rhi::PipelineHandle m_pipeline;
    rhi::DescriptorSetHandle m_set;
    std::vector<Target> m_targets;
};

} // namespace ayana::render
