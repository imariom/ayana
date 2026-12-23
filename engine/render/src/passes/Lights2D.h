#pragma once

#include "Sprites.h"

#include <functional>
#include <span>
#include <utility>
#include <vector>

namespace ayana::render {

// 2D lighting (D-088): a half-resolution HDR buffer that sprites multiply by, with shadows (D-141).
class Lights2D {
public:
    // A light buffer for one view: the main view's, and one per water reflection (D-143).
    struct Target {
        rhi::TextureHandle texture;
        rhi::DescriptorSetHandle set;
        u32 width = 0, height = 0;
    };

    Lights2D(Context& ctx, Sprites& sprites);
    ~Lights2D();

    // Copies the world's shadow rows to the GPU; once, before the views that use them.
    void addShadows(PassList& passes, const RenderWorld& world);
    // Fills `target`, resized to half of width x height, with the light in a view. With `normals` (a normal buffer of
    // width x height, D-278) it's full size, and normal maps turn the light.
    void add(PassList& passes, const RenderWorld& world, const math::mat4& viewProj, Target& target, u32 width, u32 height,
             const Target* normals = nullptr);
    void destroyTarget(Target& target);
    // The light that shows in the air (D-356), over the picture so far: that of the lights whose beams are at `order`.
    void drawBeams(rhi::CommandList& cmd, const RenderWorld& world, i64 order, const math::mat4& viewProj);

private:
    void ensureShadowMap(u32 rows);
    void draw(rhi::CommandList& cmd, std::span<const Light2DDraw> lights, const std::function<float(const Light2DDraw&)>& amount, rhi::PipelineHandle pipeline,
              const math::mat4& viewProj, rhi::DescriptorSetHandle normals);
    void uploadShadows(rhi::CommandList& cmd, const RenderWorld& world, u32 rows);

    Context& m_ctx;
    Sprites& m_sprites;
    rhi::PipelineHandle m_pipeline, m_beams;
    // A set for each pattern in use, dropped when its texture is.
    std::vector<std::pair<rhi::TextureHandle, rhi::DescriptorSetHandle>> m_patterns;
    rhi::DescriptorSetHandle patternSet(rhi::TextureHandle pattern);

    // The world's 1D shadow map rows as an R32Float texture, kShadowDirections wide, a row per light, uploaded each
    // frame through a staging ring (one region per frame in flight, shared by every view).
    rhi::TextureHandle m_shadowMap;
    rhi::DescriptorSetHandle m_shadowSet;
    u32 m_shadowRows = 0;
    rhi::BufferHandle m_staging;
    u8* m_stagingCpu = nullptr;
    u64 m_stagingBytes = 0; // per frame
    u64 m_stagingHead = 0;
    u64 m_stagingFrame = ~0ull;
};

} // namespace ayana::render
