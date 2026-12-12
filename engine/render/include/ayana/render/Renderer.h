#pragma once

#include "ayana/render/Camera.h"
#include "ayana/render/Camera2D.h"
#include "ayana/render/Mesh.h"
#include "ayana/render/RenderWorld.h"
#include "ayana/rhi/Device.h"

#include <array>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ayana::render {

struct RenderStats {
    u32 drawCalls = 0;
    u32 triangles = 0;
};

// Simple forward renderer:
//   3D: HDR pass (RGBA16F + D32F, reverse-Z): sky -> opaque meshes -> sprites -> grid,
//       then ACES tonemap + sRGB encode into the caller's target.
//   2D: HDR pass: clear -> sprites -> 2D grid, then sRGB encode only (pixel-exact colors).
class Renderer {
public:
    // Pipelines built from the embedded shaders: (ready, total). For the editor's status bar.
    std::pair<u32, u32> pipelineStatus() const;
    // outputFormat: format of the textures passed to render() (UNORM, non-sRGB).
    bool init(rhi::Device& device, rhi::Format outputFormat);
    void shutdown();

    // Records the frame into `cmd`. `target` must be `width` x `height` pixels.
    void render(rhi::CommandList& cmd, const RenderWorld& world, const Camera& camera, rhi::TextureHandle target,
                u32 width, u32 height);

    // 2D view of the same world (orthographic camera, sprites only).
    void render2D(rhi::CommandList& cmd, const RenderWorld& world, const Camera2D& camera, rhi::TextureHandle target,
                  u32 width, u32 height, float framebufferScale);

    const RenderStats& stats() const { return m_stats; }

private:
    struct UniformAlloc {
        u32 offset = 0;
        void* cpu = nullptr;
    };
    UniformAlloc allocUniform(usize size);
    void ensureTargets(u32 width, u32 height);
    rhi::ShaderHandle loadShader(std::span<const u8> msl, std::span<const u8> spirv, rhi::ShaderStage stage, std::string_view entry,
                                 std::string_view name);
    const GpuMesh* mesh(MeshId id) const;
    // One pipeline per blend mode, indexed by SpriteBlend.
    using SpritePipelines = std::array<rhi::PipelineHandle, 2>;
    // Game UI over the finished image (D-102); leaves `target` a render target.
    void drawUi(rhi::CommandList& cmd, const RenderWorld& world, rhi::TextureHandle target, u32 width, u32 height);
    void drawSprites(rhi::CommandList& cmd, std::span<const SpriteDraw> sprites, const math::mat4& viewProj,
                     const SpritePipelines& pipelines, rhi::DescriptorSetHandle light);
    // Space in this frame's instance ring: `count` is lowered to what fits. Returns the first instance's index.
    u32 allocInstances(u32& count, void*& cpu);
    void ensureBloomTargets(u32 width, u32 height);
    void destroyBloomTargets();
    // Adds the halo of the HDR target's brighter-than-white parts onto it (it stays a render target).
    void applyBloom(rhi::CommandList& cmd, float strength, float spread);
    void ensureLightTarget(u32 width, u32 height);
    // Fills the light buffer for a 2D view.
    void drawLights(rhi::CommandList& cmd, const RenderWorld& world, const math::mat4& viewProj);
    void ensureShadowMap(u32 rows);
    void uploadShadows(rhi::CommandList& cmd, const RenderWorld& world);
    rhi::DescriptorSetHandle spriteSet(rhi::TextureHandle texture, SpriteFilter filter);
    void releaseStaleSpriteSets();
    void resolve(rhi::CommandList& cmd, rhi::TextureHandle target, u32 width, u32 height, rhi::PipelineHandle pipeline);

    rhi::Device* m_device = nullptr;
    rhi::Format m_outputFormat = rhi::Format::BGRA8Unorm;

    // Per-frame uniform ring (one region per frame in flight).
    static constexpr u32 kRingBytesPerFrame = 256 * 1024;
    static constexpr u32 kUniformAlign = 256;
    rhi::BufferHandle m_uniformRing;
    u8* m_ringCpu = nullptr;
    u64 m_ringFrame = ~0ull;
    u32 m_ringHead = 0;

    rhi::DescriptorSetLayoutHandle m_sceneLayout;
    rhi::DescriptorSetLayoutHandle m_tonemapLayout;
    rhi::DescriptorSetHandle m_sceneSet;
    rhi::DescriptorSetLayoutHandle m_spriteLayout; // set 0 of sprite pipelines: frame + sprite buffer
    rhi::DescriptorSetHandle m_spriteSet;
    rhi::DescriptorSetHandle m_tonemapSet;
    rhi::SamplerHandle m_linearClamp;
    rhi::SamplerHandle m_nearestClamp;

    std::vector<rhi::ShaderHandle> m_shaders;
    rhi::PipelineHandle m_skyPipeline;
    rhi::PipelineHandle m_meshPipeline;
    rhi::PipelineHandle m_gridPipeline;
    rhi::PipelineHandle m_tonemapPipeline;
    rhi::PipelineHandle m_passthroughPipeline;
    rhi::PipelineHandle m_uiPipeline;
    SpritePipelines m_spritePipelines3D;
    SpritePipelines m_spritePipelines2D;
    rhi::PipelineHandle m_grid2DPipeline;

    // Per-frame sprite instance ring (one region per frame in flight).
    // It starts with room for 32,768 sprites a frame and doubles when a frame needs more (D-140), up to 1,048,576.
    static constexpr u32 kSpriteInstanceBytes = 64;
    static constexpr u32 kInitialSpritesPerFrame = 32768;
    static constexpr u32 kMaxSpritesPerFrame = 1u << 20;
    u32 m_spritesPerFrame = kInitialSpritesPerFrame;
    void createInstanceRing(u32 spritesPerFrame);
    rhi::BufferHandle m_instanceRing;
    u8* m_instanceCpu = nullptr;
    u64 m_instanceFrame = ~0ull;
    u32 m_instanceHead = 0;
    std::unordered_map<u64, rhi::DescriptorSetHandle> m_spriteSets; // (texture, filter) -> set
    std::vector<u32> m_spriteOrder;

    // 2D lighting (D-088): a half-resolution HDR buffer; sprites multiply by it. The white texture stands
    // in when a view is unlit, which leaves colors exactly as they were.
    rhi::PipelineHandle m_lightPipeline;
    rhi::TextureHandle m_light;
    rhi::DescriptorSetHandle m_lightSet;
    u32 m_lightWidth = 0, m_lightHeight = 0;
    rhi::TextureHandle m_white;
    rhi::DescriptorSetHandle m_whiteSet;

    // 2D shadows (D-141): the world's 1D shadow map rows as an R32Float texture, kShadowDirections wide, a row per
    // light, uploaded each frame through a staging ring (one region per frame in flight, shared by every view).
    rhi::TextureHandle m_shadowMap;
    rhi::DescriptorSetHandle m_shadowSet;
    u32 m_shadowRows = 0;
    rhi::BufferHandle m_shadowStaging;
    u8* m_shadowCpu = nullptr;
    u64 m_shadowStagingBytes = 0; // per frame
    u64 m_shadowHead = 0;
    u64 m_shadowFrame = ~0ull;

public:
    // 2D bloom (D-088): a chain of half-size HDR levels. How many follows the view's height (D-140), so the
    // halo covers the same share of the picture at every size: the smallest level is about 22 pixels high.
    static constexpr u32 kBloomLevels = 8; // at most
    static u32 bloomLevelsFor(u32 height);

private:
    struct BloomLevel {
        rhi::TextureHandle texture;
        rhi::DescriptorSetHandle set; // texture + sampler
        u32 width = 0, height = 0;
    };
    rhi::DescriptorSetLayoutHandle m_bloomParamsLayout;
    rhi::DescriptorSetHandle m_bloomParamsSet;
    rhi::PipelineHandle m_bloomBrightPipeline;
    rhi::PipelineHandle m_bloomDownPipeline;
    rhi::PipelineHandle m_bloomUpPipeline; // additive: between levels and onto the scene
    std::array<BloomLevel, kBloomLevels> m_bloom;
    u32 m_bloomLevels = 0;
    u32 m_bloomWidth = 0, m_bloomHeight = 0; // the scene size the chain was made for

    rhi::TextureHandle m_hdr;
    rhi::TextureHandle m_depth;
    u32 m_width = 0, m_height = 0;

    GpuMesh m_cube;
    GpuMesh m_sphere;
    RenderStats m_stats;
};

} // namespace ayana::render
