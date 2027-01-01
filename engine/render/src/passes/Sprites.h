#pragma once

#include "Context.h"

#include <array>
#include <memory>
#include <optional>
#include <unordered_map>

namespace ayana::render {

// Mirrors `SpriteData` in shaders/sprite.slang (64 bytes).
struct SpriteInstance {
    float center[2];
    float size[2];
    float uvRect[4];
    float color[4];
    float rotDepth[2];
    float emissive;
    float pad;
};
static_assert(sizeof(SpriteInstance) == 64);

// The second record of a shape (D-379), after the one it has as a sprite. Its gradient follows, and a path's corners, two to a record. Mirrors `ShapeData`.
struct ShapeInstance {
    float outlineColor[4];
    float kind, rounding, tips, inner;
    float outline, glow, tiles[2];
    float half[2], noInnerGlow, pad;
};
static_assert(sizeof(ShapeInstance) == sizeof(SpriteInstance));
inline constexpr u32 kShapeRecords = 3; // these two and its gradient (D-461)

struct alignas(16) SpriteFrameUniforms {
    math::mat4 viewProj;
    math::vec4 params; // x = alpha cutoff, y = the first sprite (light2d only; sprites use the vertex id), zw = 1 / target size
    math::vec4 clip{};     // game UI only (params.y: there's one): a clip rectangle that's turned (UiQuad::turnedClip)
    math::vec4 clipTurn{};
};

// One pipeline per blend mode, indexed by SpriteBlend; then the same for sprites with meshes (D-299): 2 + SpriteBlend.
using SpritePipelines = std::array<rhi::PipelineHandle, 4>;

// Draws sprites and tile chunks into the open pass, and the game's UI (a pass of its own). Not a pass: the 2D scene, the
// 3D one and the water's reflections all use it.
class Sprites {
public:
    explicit Sprites(Context& ctx);
    ~Sprites();

    SpritePipelines in3D, in3DSamples, in2D; // Samples: into textures with 4 samples
    SpritePipelines normals2D; // the normal pass (D-278): into an RGBA8 normal buffer, both blends alike
    SpritePipelines flat2D;    // as in2D, without a depth buffer: 2D global illumination's own pictures (D-297)
    static constexpr rhi::Format kNormalFormat = rhi::Format::RGBA8Unorm;

    // What a view draws sprites with. `light`: the light buffer's set, or Context::whiteSet.
    struct View {
        math::mat4 viewProj;
        const SpritePipelines& pipelines;
        rhi::DescriptorSetHandle light;
        u32 width = 0, height = 0; // in pixels, for the light buffer lookup
        bool asGiven = false;      // in the order they come in, not sorted
        bool normals = false;      // the normal pass: normal maps in set 2, and no glows (additive sprites)
        rhi::DescriptorSetHandle air = {}; // in 3D, where fog is before them (D-448): airLayout()
        u32 airOffset = 0;
    };
    void draw(rhi::CommandList& cmd, std::span<const SpriteDraw> sprites, std::span<const std::shared_ptr<const SpriteChunk>> chunks,
              const View& view);

    rhi::DescriptorSetLayoutHandle airLayout() const { return m_airLayout; } // the view's numbers, the light in the fog and its sampler

    // Game UI over the finished image (D-102).
    void addUi(PassList& passes, const RenderWorld& world, rhi::TextureHandle target, u32 width, u32 height);

    // Shared with the 2D lights, which are quads too.
    StorageRing ring;

private:
    void drawUi(rhi::CommandList& cmd, const RenderWorld& world, u32 width, u32 height);
    // The pipeline that draws a batch with its material's shader, and binds the shader's own set. Null: the engine's draws it.
    rhi::PipelineHandle shapePipeline(const SpriteBatch& batch, bool path, const View& view); // D-379
    std::array<rhi::PipelineHandle, 20> m_shapePipelines{};
    rhi::PipelineHandle airPipeline(const SpriteBatch& b, bool path, const View& view);
    rhi::DescriptorSetLayoutHandle m_airLayout;
    std::array<rhi::PipelineHandle, 16> m_airPipelines{}; // made when the first is drawn
    rhi::ShaderHandle m_shapeVs, m_pathVs, m_shapeFs, m_shapeNormalFs;
    rhi::PipelineHandle customPipeline(const SpriteBatch& batch, const View& view);
    rhi::DescriptorSetHandle customSet(const GpuMaterial& material);
    rhi::DescriptorSetHandle textureSet(rhi::TextureHandle texture, SpriteFilter filter);
    void releaseStaleSets();
    void createChunkBuffer(u32 slots);
    // Its first sprite's index in the buffer; nothing when there's no room left.
    std::optional<u32> chunkOnGpu(const SpriteChunk& chunk);

    Context& m_ctx;
    rhi::PipelineHandle m_uiPipeline;
    std::unordered_map<u64, rhi::DescriptorSetHandle> m_sets; // (texture, filter) -> set
    CustomPipelines m_custom;
    rhi::DescriptorSetLayoutHandle m_customLayout;
    std::vector<std::pair<std::array<rhi::TextureHandle, ShaderAsset::kMaxTextures>, rhi::DescriptorSetHandle>> m_customSets;
    std::vector<u32> m_order;
    std::vector<u32> m_slots; // each sorted sprite's first record: a mesh takes one a corner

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
};

} // namespace ayana::render
