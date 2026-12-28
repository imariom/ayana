#pragma once

#include "ayana/core/Types.h"

#include <span>
#include <string_view>

// Render Hardware Interface: plain data types shared by every backend.
//
// The RHI is modeled on explicit APIs (D3D12, Vulkan, Metal 3): resources are
// referenced through typed generational handles, work is recorded into
// command lists, resource bindings go through descriptor sets, and resource
// state transitions are declared with explicit barriers.

namespace ayana::rhi {

inline constexpr u32 kMaxFramesInFlight = 3;
inline constexpr u32 kMaxColorAttachments = 4;
inline constexpr u32 kMaxDescriptorSets = 4;
inline constexpr u32 kMaxVertexBuffers = 4;
inline constexpr u32 kMaxVertexAttributes = 8;
inline constexpr u32 kMaxBindingsPerSet = 16;
inline constexpr u32 kMaxTextureLayers = 256; // what every Vulkan device can do

enum class Backend : u8 { Metal, D3D12, Vulkan, WebGPU, Custom };
const char* toString(Backend b);

// --- Handles -----------------------------------------------------------------
// index 0 is reserved for "null"; generation guards against use-after-free.
template <typename Tag>
struct Handle {
    u32 index = 0;
    u32 generation = 0;
    constexpr bool valid() const { return index != 0; }
    constexpr explicit operator bool() const { return valid(); }
    friend constexpr bool operator==(Handle a, Handle b) = default;
};

using BufferHandle = Handle<struct BufferTag>;
using TextureHandle = Handle<struct TextureTag>;
using SamplerHandle = Handle<struct SamplerTag>;
using ShaderHandle = Handle<struct ShaderTag>;
using PipelineHandle = Handle<struct PipelineTag>;
using DescriptorSetLayoutHandle = Handle<struct DescriptorSetLayoutTag>;
using DescriptorSetHandle = Handle<struct DescriptorSetTag>;
using AccelerationHandle = Handle<struct AccelerationTag>;

// --- Flags helper --------------------------------------------------------------
#define AYANA_RHI_FLAGS(E)                                                                                   \
    constexpr E operator|(E a, E b) { return static_cast<E>(static_cast<u32>(a) | static_cast<u32>(b)); }    \
    constexpr E operator&(E a, E b) { return static_cast<E>(static_cast<u32>(a) & static_cast<u32>(b)); }    \
    constexpr bool any(E a) { return static_cast<u32>(a) != 0; }

// --- Formats -------------------------------------------------------------------
enum class Format : u8 {
    Unknown,
    R8Unorm,
    RG8Unorm,
    RGBA8Unorm,
    RGBA8UnormSrgb,
    BGRA8Unorm,
    BGRA8UnormSrgb,
    R16Float,
    RGBA16Float,
    R32Float,
    RG32Float,
    RGB32Float, // vertex data only
    RGBA32Float,
    R32Uint,
    RGBA16Uint,  // vertex data only
    RGBA16Unorm, // vertex data only
    D32Float,
    D32FloatS8Uint,
    // Compressed, in blocks of 4 x 4 pixels of 16 bytes: only sampled, and only where Device::supports() says so.
    BC7Unorm,
    BC7UnormSrgb,
    BC5Unorm, // red and green alone: normal maps
};

u32 formatBytesPerPixel(Format f); // 0 for a compressed one
bool isCompressedFormat(Format f);
// How the pixels of an image lie in memory: bytes in a row, and rows. Of blocks, when it's compressed.
struct ImageLayout {
    u64 bytesPerRow = 0, rows = 0;
    u64 size() const { return bytesPerRow * rows; }
};
ImageLayout imageLayout(Format f, u32 width, u32 height);
bool isDepthFormat(Format f);

// --- Buffers -------------------------------------------------------------------
enum class BufferUsage : u32 {
    None = 0,
    Vertex = 1 << 0,
    Index = 1 << 1,
    Uniform = 1 << 2,
    Storage = 1 << 3,
    CopySrc = 1 << 4,
    CopyDst = 1 << 5,
    Indirect = 1 << 6, // what draws are read from (DrawIndexedArguments)
    Rays = 1 << 7,     // the vertices and indices of an AccelerationDesc
};
AYANA_RHI_FLAGS(BufferUsage)

enum class MemoryType : u8 {
    GpuOnly,  // device-local; filled through initial data or copies
    Upload,   // CPU-writable, persistently mapped
    Readback, // CPU-readable after GPU writes
};

struct BufferDesc {
    u64 size = 0;
    BufferUsage usage = BufferUsage::None;
    MemoryType memory = MemoryType::GpuOnly;
    const void* initialData = nullptr; // optional, `size` bytes
    std::string_view debugName;
};

enum class IndexType : u8 { U16, U32 };

// A drawIndexed() that's kept in a buffer, for drawIndexedIndirect(): the GPU may have written it.
struct DrawIndexedArguments {
    u32 indexCount = 0;
    u32 instanceCount = 0; // 0: nothing is drawn
    u32 firstIndex = 0;
    i32 vertexOffset = 0;
    u32 firstInstance = 0;
};

// --- Textures ------------------------------------------------------------------
enum class TextureUsage : u32 {
    None = 0,
    Sampled = 1 << 0,
    RenderTarget = 1 << 1,
    DepthStencil = 1 << 2,
    Storage = 1 << 3,
    CopySrc = 1 << 4,
    CopyDst = 1 << 5,
};
AYANA_RHI_FLAGS(TextureUsage)

// What a shader reads it as: Texture2D, Texture2DArray or TextureCube.
enum class TextureType : u8 { Tex2D, Array2D, Cube };

struct TextureDesc {
    TextureType type = TextureType::Tex2D;
    u32 width = 1;
    u32 height = 1;
    u32 layers = 1;    // Array2D: 1 to kMaxTextureLayers; Cube: 6, in the order +X, -X, +Y, -Y, +Z, -Z
    u32 mipLevels = 1; // up to maxMipLevels(width, height)
    u32 sampleCount = 1; // 4: for anti-aliased drawing only. One 2D level that shaders can't read: a pass resolves it
    Format format = Format::RGBA8Unorm;
    TextureUsage usage = TextureUsage::Sampled;
    // Optional: textureDataSize() bytes, tightly packed. Every mip level of layer 0 from the largest down, then layer 1...
    const void* initialData = nullptr;
    std::string_view debugName;
};

// The size of a mip level along one side: halved each time, never below 1.
constexpr u32 mipSize(u32 size, u32 mip) { return mip < 32 && (size >> mip) > 0 ? size >> mip : 1; }
u32 maxMipLevels(u32 width, u32 height); // down to 1 x 1
u64 textureDataSize(const TextureDesc& desc);
// Why no backend can make this texture, or null if it's fine.
const char* textureError(const TextureDesc& desc);

enum class Filter : u8 { Nearest, Linear };
enum class AddressMode : u8 { Repeat, ClampToEdge, MirrorRepeat };
enum class CompareOp : u8 { Never, Less, LessEqual, Equal, GreaterEqual, Greater, NotEqual, Always };

struct SamplerDesc {
    Filter minFilter = Filter::Linear;
    Filter magFilter = Filter::Linear;
    Filter mipFilter = Filter::Linear;
    AddressMode addressU = AddressMode::Repeat;
    AddressMode addressV = AddressMode::Repeat;
    AddressMode addressW = AddressMode::Repeat;
    u32 maxAnisotropy = 1;
    // For a SamplerComparisonState in the shader (shadow maps): instead of the depth it gives 1 where
    // `the shader's depth` compare `the texture's depth` holds, else 0. Linear filters blend the four results.
    bool compareEnable = false;
    CompareOp compare = CompareOp::GreaterEqual; // reverse-Z: 1 where nothing is nearer to the light
};

// --- Shaders -------------------------------------------------------------------
enum class ShaderStage : u32 {
    None = 0,
    Vertex = 1 << 0,
    Fragment = 1 << 1,
    Compute = 1 << 2,
    AllGraphics = Vertex | Fragment,
};
AYANA_RHI_FLAGS(ShaderStage)

enum class ShaderCodeFormat : u8 {
    MetalSource,  // MSL text, compiled by the driver at load time
    MetalLibrary, // precompiled .metallib
    SpirV,
    Dxil, // a pack with a container for each entry point (engine/rhi/d3d12/Dxil.h)
    Wgsl,
};

struct ShaderDesc {
    ShaderStage stage = ShaderStage::Vertex;
    ShaderCodeFormat format = ShaderCodeFormat::MetalSource;
    std::span<const u8> code;
    std::string_view entryPoint = "main";
    std::string_view debugName;
};

// --- Descriptor sets -----------------------------------------------------------
enum class DescriptorType : u8 {
    UniformBuffer,
    UniformBufferDynamic, // offset supplied at bind time (per-frame uniform rings)
    StorageBuffer,
    SampledTexture,
    Sampler,
    Acceleration,   // the scene that rays are traced through: only where DeviceInfo::rayQueries, elsewhere the binding is left out
    StorageTexture, // one mip level of one layer, which a compute shader reads and writes (TextureUsage::Storage)
};

struct DescriptorBinding {
    u32 binding = 0;
    DescriptorType type = DescriptorType::UniformBuffer;
    ShaderStage stages = ShaderStage::AllGraphics;
    bool writes = false; // a StorageBuffer that a shader declares as RWStructuredBuffer: Direct3D binds those another way
};

struct DescriptorSetLayoutDesc {
    std::span<const DescriptorBinding> bindings;
};

inline constexpr u32 kAllMips = ~0u;

struct DescriptorWrite {
    u32 binding = 0;
    BufferHandle buffer;
    u64 offset = 0;
    u64 range = 0;
    TextureHandle texture;
    SamplerHandle sampler;
    u32 mip = kAllMips; // of a texture: only this level. A storage texture is always one: the first, unless said
    u32 layer = 0;      // then also only this layer
    AccelerationHandle acceleration;
};

// --- Ray tracing (D-385) ---------------------------------------------------------
// What the hardware finds a ray's nearest triangle in. There are two kinds: one of triangles, which is built once for a mesh, and
// one of instances of those, which is built again whenever something moves and is what a shader's RayQuery is given.
struct AccelerationDesc {
    // Of triangles: 3 floats a vertex, at the start of each `vertexStride` bytes. The buffers need BufferUsage::Rays.
    BufferHandle vertices;
    u64 vertexOffset = 0;
    u32 vertexStride = 0, vertexCount = 0;
    BufferHandle indices; // null: every three vertices are a triangle
    IndexType indexType = IndexType::U32;
    u64 indexOffset = 0;
    u32 indexCount = 0;
    // Of instances, when it isn't 0: at most how many.
    u32 maxInstances = 0;
    bool rebuilt = false; // of triangles that change: it's quick to build, where the others are quick to trace
    std::string_view debugName;
};

struct AccelerationInstance {
    AccelerationHandle triangles;
    f32 transform[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0}; // to the world, three rows of four
    u32 id = 0;         // what the shader is told it hit: CommittedInstanceID(). Below 2^24
    bool opaque = true; // else the shader is asked about each triangle a ray meets
    u8 mask = 0xff;     // rays that share none of these bits pass by
};

// --- Pipelines -----------------------------------------------------------------
enum class PrimitiveTopology : u8 { TriangleList, TriangleStrip, LineList, PointList };
enum class CullMode : u8 { None, Front, Back };
enum class FrontFace : u8 { CounterClockwise, Clockwise };
enum class BlendFactor : u8 { Zero, One, SrcAlpha, OneMinusSrcAlpha, DstAlpha, OneMinusDstAlpha };
enum class BlendOp : u8 { Add, Subtract };

struct VertexAttribute {
    u32 location = 0;
    u32 bufferSlot = 0;
    Format format = Format::RGB32Float;
    u32 offset = 0;
};

struct VertexBufferLayout {
    u32 stride = 0;
    bool perInstance = false;
};

struct BlendState {
    bool enable = false;
    BlendFactor srcColor = BlendFactor::SrcAlpha;
    BlendFactor dstColor = BlendFactor::OneMinusSrcAlpha;
    BlendOp colorOp = BlendOp::Add;
    BlendFactor srcAlpha = BlendFactor::One;
    BlendFactor dstAlpha = BlendFactor::OneMinusSrcAlpha;
    BlendOp alphaOp = BlendOp::Add;
};

struct DepthState {
    bool testEnable = false;
    bool writeEnable = false;
    CompareOp compare = CompareOp::Greater; // reverse-Z by default
    // Added to the depth of every pixel drawn. With reverse-Z, negative is further away, which is what a shadow map
    // needs so that surfaces don't shadow themselves.
    f32 biasConstant = 0.0f; // in the smallest steps the depth format has at that depth
    f32 biasSlope = 0.0f;    // times how much the depth changes from one pixel to the next
};

struct GraphicsPipelineDesc {
    ShaderHandle vertexShader;
    ShaderHandle fragmentShader; // null: only depth is written
    std::span<const VertexAttribute> vertexAttributes;
    std::span<const VertexBufferLayout> vertexBuffers;
    // Descriptor set layouts, indexed by set number.
    std::span<const DescriptorSetLayoutHandle> setLayouts;
    PrimitiveTopology topology = PrimitiveTopology::TriangleList;
    CullMode cullMode = CullMode::Back;
    FrontFace frontFace = FrontFace::CounterClockwise;
    bool wireframe = false; // only the triangles' edges, where DeviceInfo::wireframe
    DepthState depth;
    std::span<const Format> colorFormats;
    std::span<const BlendState> blend; // one per color format, or empty (blending off)
    Format depthFormat = Format::Unknown;
    u32 sampleCount = 1; // that of the textures it draws into
    std::string_view debugName;
};

struct ComputePipelineDesc {
    ShaderHandle shader;
    std::span<const DescriptorSetLayoutHandle> setLayouts; // indexed by set number
    u32 groupX = 1, groupY = 1, groupZ = 1; // the shader's [numthreads]: Metal has to be told
    std::string_view debugName;
};

// --- Render passes -------------------------------------------------------------
enum class LoadOp : u8 { Load, Clear, DontCare };
enum class StoreOp : u8 { Store, DontCare };

struct ClearColor {
    f32 r = 0, g = 0, b = 0, a = 1;
};

// An attachment is one mip level of one layer; the pass covers that level. The texture's others keep their content.
struct ColorAttachment {
    TextureHandle texture;
    LoadOp load = LoadOp::Clear;
    StoreOp store = StoreOp::Store;
    ClearColor clear;
    u32 mip = 0;
    u32 layer = 0;
    TextureHandle resolve; // for a texture with 4 samples: their average goes into this one when the pass ends
};

// Kept (StoreOp::Store) and Sampled, it can be read by shaders right after the pass, as colors can.
struct DepthAttachment {
    TextureHandle texture;
    LoadOp load = LoadOp::Clear;
    StoreOp store = StoreOp::DontCare;
    f32 clearDepth = 0.0f; // reverse-Z: far plane is 0
    u32 mip = 0;
    u32 layer = 0;
    TextureHandle resolve; // for a texture with 4 samples: one of them goes into this one (depths have no average): the first,
    bool resolveFurthest = false; // or the smallest, which is the furthest with reverse-Z
};

struct RenderPassDesc {
    std::span<const ColorAttachment> colors;
    DepthAttachment depth; // texture may be null
    std::string_view debugName;
};

struct Viewport {
    f32 x = 0, y = 0, width = 0, height = 0, minDepth = 0, maxDepth = 1;
};

struct Rect {
    i32 x = 0, y = 0;
    u32 width = 0, height = 0;
};

// --- Barriers --------------------------------------------------------------------
enum class ResourceState : u8 {
    Undefined,
    RenderTarget,
    DepthWrite,
    DepthRead,
    ShaderRead,
    CopySrc,
    CopyDst,
    Present,
    ShaderWrite,  // a storage texture or buffer in a compute pass, which may read it too
    IndirectRead, // a buffer of draws
};

struct TextureBarrier {
    TextureHandle texture;
    ResourceState before = ResourceState::Undefined;
    ResourceState after = ResourceState::ShaderRead;
};

struct BufferBarrier {
    BufferHandle buffer;
    ResourceState before = ResourceState::Undefined;
    ResourceState after = ResourceState::ShaderRead;
};

} // namespace ayana::rhi
