#pragma once

#include "ayana/render/Camera.h"
#include "ayana/render/Camera2D.h"
#include "ayana/render/Mesh.h"
#include "ayana/render/RenderWorld.h"
#include "ayana/rhi/Device.h"

#include <array>
#include <memory>
#include <optional>
#include <span>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ayana::render {

struct RenderStats {
    u32 drawCalls = 0;
    u32 triangles = 0;
    u32 chunksUploaded = 0; // sprite chunks written to the GPU: new or changed ones only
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
    // A half-resolution light buffer for one view: the main view's, and one per water reflection (D-143).
    struct LightTarget {
        rhi::TextureHandle texture;
        rhi::DescriptorSetHandle set;
        u32 width = 0, height = 0;
    };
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
    // `targetWidth` x `targetHeight`: the view's size in pixels, for the light buffer lookup (0: the main target).
    void drawSprites(rhi::CommandList& cmd, std::span<const SpriteDraw> sprites,
                     std::span<const std::shared_ptr<const SpriteChunk>> chunks, const math::mat4& viewProj,
                     const SpritePipelines& pipelines, rhi::DescriptorSetHandle light, u32 targetWidth = 0,
                     u32 targetHeight = 0);
    // Per-frame data that shaders read by index (sprites, objects): one region per frame in flight. It starts small and
    // doubles when a frame needs more (D-140, D-227), up to `maxPerFrame`.
    struct StorageRing {
        const char* what;     // for the log, "sprites"
        u32 stride;           // bytes
        u32 perFrame;
        u32 maxPerFrame;
        u64 uniformRange;     // of the uniform block beside it, binding 0
        rhi::BufferHandle buffer;
        rhi::DescriptorSetHandle set;
        u8* cpu = nullptr;
        u64 frame = ~0ull;
        u32 head = 0;
    };
    void createRing(StorageRing& ring, u32 perFrame);
    // Space in this frame's region: `count` is lowered to what fits. Returns the first one's index.
    u32 allocFrom(StorageRing& ring, u32& count, void*& cpu);
    void ensureBloomTargets(u32 width, u32 height);
    void destroyBloomTargets();
    // Adds the halo of the HDR target's brighter-than-white parts onto it (it stays a render target).
    void applyBloom(rhi::CommandList& cmd, float strength, float spread);

    // Fills the light buffer for a 2D view.
    // Into `target`, a half-size light buffer for a view of width x height pixels.
    void drawLights(rhi::CommandList& cmd, const RenderWorld& world, const math::mat4& viewProj, LightTarget& target,
                    u32 width, u32 height);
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
    rhi::DescriptorSetLayoutHandle m_ringLayout; // set 0 of sprite and mesh pipelines: frame + storage ring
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

    static constexpr u32 kSpriteInstanceBytes = 64;
    StorageRing m_spriteRing; // set up in init
    StorageRing m_objectRing; // 3D meshes
    bool m_warnedObjects = false;
    std::unordered_map<u64, rhi::DescriptorSetHandle> m_spriteSets; // (texture, filter) -> set
    std::vector<u32> m_spriteOrder;

    // Sprite chunks (D-217) keep a slot in one buffer for as long as they're drawn. When it's full, slots that no frame
    // in flight uses are taken; when there are none, it doubles and what's drawn is written again.
    static constexpr u32 kInitialChunkSlots = 64; // 4 MB
    static constexpr u32 kMaxChunkSlots = 4096;
    struct ChunkSlot {
        u32 slot = 0;
        u64 lastFrame = 0;
    };
    std::unordered_map<u64, ChunkSlot> m_chunkSlots; // by SpriteChunk::id
    std::vector<u32> m_freeChunkSlots;
    u32 m_chunkSlotCount = 0;
    rhi::BufferHandle m_chunkBuffer;
    rhi::DescriptorSetHandle m_chunkSet;
    u8* m_chunkCpu = nullptr;
    bool m_warnedChunks = false;
    void createChunkBuffer(u32 slots);
    // Its first sprite's index in the buffer; nothing when there's no room left.
    std::optional<u32> chunkOnGpu(const SpriteChunk& chunk);

    // 2D lighting (D-088): a half-resolution HDR buffer; sprites multiply by it. The white texture stands
    // in when a view is unlit, which leaves colors exactly as they were.
    rhi::PipelineHandle m_lightPipeline;
    LightTarget m_mainLight;
    void ensureLightTarget(LightTarget& target, u32 width, u32 height);
    void destroyLightTarget(LightTarget& target);

    // 2D water (D-143): each visible Water 2D renders the band above it again, mirrored, into its own target, which
    // its rectangle then draws with ripples, tint and fade.
    struct ReflectionTarget {
        rhi::TextureHandle color; // HDR
        rhi::TextureHandle depth;
        rhi::DescriptorSetHandle set; // color + linear sampler
        LightTarget light;
        u32 width = 0, height = 0;
    };
    std::vector<ReflectionTarget> m_reflections;
    void ensureReflection(ReflectionTarget& target, u32 width, u32 height);
    void destroyReflection(ReflectionTarget& target);
    void renderReflection(rhi::CommandList& cmd, const RenderWorld& world, const Water2DDraw& water, ReflectionTarget& target,
                          bool lit);
    void drawWater(rhi::CommandList& cmd, const RenderWorld& world, const Water2DDraw& water, const ReflectionTarget& target,
                   const math::mat4& viewProj);
    rhi::DescriptorSetLayoutHandle m_waterLayout;
    rhi::DescriptorSetHandle m_waterSet; // the uniform ring, made on first use
    rhi::PipelineHandle m_waterPipeline;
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
