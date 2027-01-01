#pragma once
#include <unordered_map>
#include <memory>
#include <array>

#include "ayana/math/Math.h"
#include "ayana/render/PassList.h"
#include "ayana/render/MaterialCache.h"
#include "ayana/render/Renderer.h"
#include "ayana/rhi/Device.h"

#include <cstring>
#include <functional>
#include <span>
#include <string_view>
#include <vector>

namespace ayana::render {

inline constexpr rhi::Format kHdrFormat = rhi::Format::RGBA16Float;
inline constexpr rhi::Format kDepthFormat = rhi::Format::D32Float;
inline constexpr rhi::Format kHdrFormats[] = {kHdrFormat};

// Mirrors FrameData in shaders/common.slang.
struct alignas(16) FrameUniforms {
    math::mat4 view, proj, viewProj, invViewProj;
    math::vec4 cameraPos, lightDir, lightColor, skyColor, groundColor, params;
    math::mat4 cascades[4]; // the sun's shadow maps: world to their picture (0 to 1, down) and depth
    math::vec4 cascadeTexels; // how large a pixel of each is in the world
    math::vec4 shadow;        // how many, the strength, the distance, and 1 / their width
    u32 lights[4]{};    // the first point or spot light's number, the first cell's, how many lights, and the first shadow map's matrix
    math::vec4 lightSlices; // LightGrid::start and scale
    math::vec4 skyTop, skyHorizon, skyBelow, cloudColor, fogColor, fog; // render::Environment
    math::vec4 picture;   // 1: there's one, its last mip level, how bright it looks, and how much it lights
    math::vec4 turn;      // the cosine and the sine of how far it's turned
    math::vec4 around[9]; // GpuSky::around
    math::mat4 steady, before; // viewProj without the jitter, and the last frame's
    math::vec4 post;           // ambient occlusion's strength and radius, and 1 when there's a last frame
    math::vec4 focus;          // depth of field (D-281): the focus distance, its range, the largest blur in pixels
    // Global illumination's probes (D-290): where the first is (w: their brightness, 0: none), how far apart, how many.
    math::vec4 giLow, giSpacing;
    u32 giCounts[4]{};
    // Reflections (D-358): probes there, the screen's strength, whether there's a last picture; its viewProj; and the probes.
    math::vec4 reflect;
    math::mat4 reflectBefore;
    math::vec4 probePlace[8], probeHalf[8], probeTurn[8];
    // Light in the fog (D-359): its strength, how far, this frame's share, patches; where in the boxes, the sun's strength; the patches; and the last frame's view.
    math::vec4 mist, mistNow, mistMore;
    math::mat4 mistView;
    math::vec4 mistAhead;
    // Decals (D-360): the first one's number, the first cell's, how many; and LightGrid::start and scale of theirs.
    u32 decals[4]{};
    math::vec4 decalSlices;
    // The weather (D-369): the map from above; how wet, how white, the stars, 1 + that map's layer; what falls: its velocity and how much, and how far it has come.
    math::mat4 above;
    math::vec4 weather, rain, snow, rainCome, snowCome, tracks; // and the tracks in the snow (D-445): their map's middle, their depth, the time
    math::vec4 blur; // motion blur (D-450): half the shutter's time in frames, the longest half of a trail in pixels, the full picture's size
    math::vec4 rays; // traced reflections (D-385): their strength, how many lights they see, and how much wider a pixel is one unit further
};

// Mirrors ObjectData in shaders/common.slang: a mesh's, for its draw.
struct alignas(16) ObjectInstance {
    math::mat4 model, normalMatrix;
    math::vec4 baseColor, material, emissive, uvScale;
    u32 joints[4]{}; // where they start, and did in the last frame
    math::mat4 before; // the model matrix of the last frame
    math::vec4 coat, sheen, through; // D-361
};
static_assert(sizeof(ObjectInstance) == 320); // occlusion.slang copies them whole, as 20 float4: change its number too

// Per-frame data that shaders read by index (sprites, objects): one region per frame in flight. It starts small and
// doubles when a frame needs more (D-140, D-227), up to `maxPerFrame`.
struct StorageRing {
    const char* what = ""; // for the log, "sprites"
    u32 stride = 0;        // bytes
    u32 perFrame = 0;
    u32 maxPerFrame = 0;
    u64 uniformRange = 0; // of the uniform block beside it, binding 0; 0: it has no set of its own
    rhi::BufferHandle buffer;
    rhi::DescriptorSetHandle set;
    u8* cpu = nullptr;
    u64 frame = ~0ull;
    u32 head = 0;
};

// The pipelines of the project's shaders (D-354), made when they're first drawn and let go of when a shader is made again.
class CustomPipelines {
public:
    explicit CustomPipelines(rhi::Device& device) : m_device(device) {}
    ~CustomPipelines();
    CustomPipelines(const CustomPipelines&) = delete;
    CustomPipelines& operator=(const CustomPipelines&) = delete;

    // `variant`: what else tells its pipelines apart. `desc`'s shaders are the ones with these names in the shader's code. Null: it can't be made.
    rhi::PipelineHandle get(const std::shared_ptr<const GpuShader>& shader, ShaderUse use, u64 variant, rhi::GraphicsPipelineDesc desc, std::string_view vertex, std::string_view fragment);
    void sweep(); // the old ones

private:
    struct Of {
        std::weak_ptr<const GpuShader> shader;
        std::unordered_map<u64, rhi::PipelineHandle> pipelines;
    };
    rhi::Device& m_device;
    std::unordered_map<u64, Of> m_all; // by GpuShader::id
};

// What the passes share: the per-frame buffers, the common layouts and samplers, and the pipelines, which it destroys.
class Context {
public:
    // `made` is called after each pipeline: they take most of a first start
    Context(rhi::Device& device, rhi::Format outputFormat, std::function<void()> made = {});
    ~Context(); // after the passes have let go of theirs
    Context(const Context&) = delete;
    Context& operator=(const Context&) = delete;

    rhi::Device& device;
    const rhi::Format outputFormat;
    RenderStats stats; // of the view being drawn
    float time = 0.0f; // and its RenderWorld::time

    // --- Layouts: set 0 is one of the first two, textures come after ---
    rhi::DescriptorSetLayoutHandle uniformLayout; // a uniform block
    rhi::DescriptorSetLayoutHandle ringLayout;    // a uniform block + a storage buffer (sprites, meshes)
    rhi::DescriptorSetLayoutHandle textureLayout; // a texture + a sampler
    rhi::SamplerHandle linearClamp, nearestClamp;
    rhi::TextureHandle white; // one pixel
    rhi::DescriptorSetHandle whiteSet; // stands in for the light buffer when a view is unlit

    rhi::ShaderHandle shader(const shaders::ShaderCodes& codes, rhi::ShaderStage stage, std::string_view entry, std::string_view name);
    rhi::PipelineHandle pipeline(const rhi::GraphicsPipelineDesc& desc);
    rhi::PipelineHandle computePipeline(const rhi::ComputePipelineDesc& desc);
    void started() { m_made = nullptr; }
    u32 pipelinesReady() const { return m_ready; }
    u32 pipelinesTotal() const { return static_cast<u32>(m_pipelines.size()) + m_failed; }

    // Sets are the caller's to destroy.
    rhi::DescriptorSetHandle textureSet(rhi::TextureHandle texture, rhi::SamplerHandle sampler);
    rhi::DescriptorSetHandle uniformSet(u64 range);                                              // uniformLayout
    rhi::DescriptorSetHandle ringSet(u64 uniformRange, rhi::BufferHandle storage, u64 bytes); // ringLayout

    // For a set of one's own: the uniform blocks, at a binding with a dynamic offset.
    rhi::DescriptorWrite uniformWrite(u32 binding, u64 range) const { return {.binding = binding, .buffer = m_uniformRing, .range = range}; }

    // Copies a uniform block into this frame's ring. Returns its dynamic offset.
    template <typename T>
    u32 uniforms(const T& block) {
        u8* cpu = nullptr;
        const u32 offset = allocUniform(sizeof(T), cpu);
        std::memcpy(cpu, &block, sizeof(T));
        return offset;
    }

    // A material's numbers for its shader, in this frame's ring. An object's own `values` take the place of the material's. There's room for
    // 1024 in a frame; after that they're all as the last one.
    u32 customBlock(const GpuMaterial& material, const std::vector<MaterialSetting>* values, math::vec2 textureSize = {});
    // The bindings of a project's shader (custom.slangh): the numbers, its textures and their sampler.
    static constexpr u32 kFirstCustomBinding = 6;
    static std::array<rhi::DescriptorBinding, ShaderAsset::kMaxTextures + 2> customBindings();
    std::array<rhi::DescriptorWrite, ShaderAsset::kMaxTextures + 2> customWrites(const std::array<rhi::TextureHandle, ShaderAsset::kMaxTextures>& textures) const;
    rhi::SamplerHandle repeat; // smooth

    void createRing(StorageRing& ring, u32 perFrame);
    void destroyRing(StorageRing& ring);
    // Space in this frame's region: `count` is lowered to what fits. Returns the first one's index.
    u32 allocFrom(StorageRing& ring, u32& count, void*& cpu);

private:
    rhi::PipelineHandle counted(rhi::PipelineHandle p);
    u32 allocUniform(usize size, u8*& cpu);

    // Per-frame uniform ring (one region per frame in flight).
    static constexpr u32 kRingBytesPerFrame = 512 * 1024;
    static constexpr u32 kUniformAlign = 256;
    rhi::BufferHandle m_uniformRing;
    u8* m_ringCpu = nullptr;
    u64 m_ringFrame = ~0ull;
    u32 m_ringHead = 0;
    u64 m_customFrame = ~0ull;
    u32 m_customCount = 0, m_customLast = 0;

    std::vector<rhi::ShaderHandle> m_shaders;
    std::vector<rhi::PipelineHandle> m_pipelines;
    u32 m_ready = 0, m_failed = 0;
    std::function<void()> m_made; // called after each pipeline, until started()
};

} // namespace ayana::render
