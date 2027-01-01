// Direct3D 12 implementation of the Ayana RHI (D-381).
//
// * Buffers are root descriptors: a dynamic offset is an address, and a structure's size comes from the shader. Textures and
//   samplers are descriptor tables, written once into the two heaps shaders see.
// * Slang numbers registers per kind (b, t, u, s) in (set, binding) order, all in space 0. rootSignature() counts the same way.
// * Textures' states are tracked as the Vulkan backend tracks layouts. Buffers' states follow from how each draw uses them.
// * Direct3D's SV_InstanceID and SV_VertexID leave the draw's first instance and vertex out. Shaders that need them read a
//   vertex buffer that counts 0, 1, 2...: the input assembler does add the first ones, also for draws the GPU wrote.
// * Destruction is deferred until the frame slot comes around again (3 frames in flight).

#include "Dxil.h"

#include "ayana/core/Assert.h"
#include "ayana/core/Log.h"
#include "ayana/rhi/Device.h"
#include "ayana/rhi/HandlePool.h"

#include <ayana/shaders/depth_resolve.h>

#include <windows.h>

#include <d3d12.h>
#include <d3d12sdklayers.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <D3D12MemAlloc.h>

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <numeric>
#include <string>
#include <vector>

namespace ayana::rhi::d3d12 {
namespace {

using Microsoft::WRL::ComPtr;

bool check(HRESULT hr, const char* what) {
    if (SUCCEEDED(hr)) return true;
    log::error("D3D12: {} failed (0x{:08x})", what, static_cast<u32>(hr));
    return false;
}

std::wstring wide(std::string_view s) { return {s.begin(), s.end()}; } // our names are ASCII

// --- Conversions ---------------------------------------------------------------------------

DXGI_FORMAT toDxgi(Format f) {
    switch (f) {
    case Format::R8Unorm: return DXGI_FORMAT_R8_UNORM;
    case Format::RG8Unorm: return DXGI_FORMAT_R8G8_UNORM;
    case Format::RGBA8Unorm: return DXGI_FORMAT_R8G8B8A8_UNORM;
    case Format::RGBA8UnormSrgb: return DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    case Format::BGRA8Unorm: return DXGI_FORMAT_B8G8R8A8_UNORM;
    case Format::BGRA8UnormSrgb: return DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
    case Format::R16Float: return DXGI_FORMAT_R16_FLOAT;
    case Format::RGBA16Float: return DXGI_FORMAT_R16G16B16A16_FLOAT;
    case Format::R32Float: return DXGI_FORMAT_R32_FLOAT;
    case Format::RG32Float: return DXGI_FORMAT_R32G32_FLOAT;
    case Format::RGB32Float: return DXGI_FORMAT_R32G32B32_FLOAT;
    case Format::RGBA32Float: return DXGI_FORMAT_R32G32B32A32_FLOAT;
    case Format::R32Uint: return DXGI_FORMAT_R32_UINT;
    case Format::RGBA16Uint: return DXGI_FORMAT_R16G16B16A16_UINT;
    case Format::RGBA16Unorm: return DXGI_FORMAT_R16G16B16A16_UNORM;
    case Format::D32Float: return DXGI_FORMAT_D32_FLOAT;
    case Format::D32FloatS8Uint: return DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
    case Format::BC7Unorm: return DXGI_FORMAT_BC7_UNORM;
    case Format::BC7UnormSrgb: return DXGI_FORMAT_BC7_UNORM_SRGB;
    case Format::BC5Unorm: return DXGI_FORMAT_BC5_UNORM;
    case Format::Unknown: break;
    }
    return DXGI_FORMAT_UNKNOWN;
}

// A depth texture's memory has no kind of its own, so that it can be drawn to and read.
DXGI_FORMAT resourceFormat(Format f) {
    if (f == Format::D32Float) return DXGI_FORMAT_R32_TYPELESS;
    if (f == Format::D32FloatS8Uint) return DXGI_FORMAT_R32G8X24_TYPELESS;
    return toDxgi(f);
}
DXGI_FORMAT shaderFormat(Format f) {
    if (f == Format::D32Float) return DXGI_FORMAT_R32_FLOAT;
    if (f == Format::D32FloatS8Uint) return DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS;
    return toDxgi(f);
}

D3D12_COMPARISON_FUNC toD3D(CompareOp c) {
    switch (c) {
    case CompareOp::Never: return D3D12_COMPARISON_FUNC_NEVER;
    case CompareOp::Less: return D3D12_COMPARISON_FUNC_LESS;
    case CompareOp::LessEqual: return D3D12_COMPARISON_FUNC_LESS_EQUAL;
    case CompareOp::Equal: return D3D12_COMPARISON_FUNC_EQUAL;
    case CompareOp::GreaterEqual: return D3D12_COMPARISON_FUNC_GREATER_EQUAL;
    case CompareOp::Greater: return D3D12_COMPARISON_FUNC_GREATER;
    case CompareOp::NotEqual: return D3D12_COMPARISON_FUNC_NOT_EQUAL;
    case CompareOp::Always: return D3D12_COMPARISON_FUNC_ALWAYS;
    }
    return D3D12_COMPARISON_FUNC_ALWAYS;
}

D3D12_BLEND toD3D(BlendFactor b) {
    switch (b) {
    case BlendFactor::Zero: return D3D12_BLEND_ZERO;
    case BlendFactor::One: return D3D12_BLEND_ONE;
    case BlendFactor::SrcAlpha: return D3D12_BLEND_SRC_ALPHA;
    case BlendFactor::OneMinusSrcAlpha: return D3D12_BLEND_INV_SRC_ALPHA;
    case BlendFactor::DstAlpha: return D3D12_BLEND_DEST_ALPHA;
    case BlendFactor::OneMinusDstAlpha: return D3D12_BLEND_INV_DEST_ALPHA;
    }
    return D3D12_BLEND_ONE;
}

D3D12_TEXTURE_ADDRESS_MODE toD3D(AddressMode a) {
    switch (a) {
    case AddressMode::Repeat: return D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    case AddressMode::ClampToEdge: return D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    case AddressMode::MirrorRepeat: return D3D12_TEXTURE_ADDRESS_MODE_MIRROR;
    }
    return D3D12_TEXTURE_ADDRESS_MODE_WRAP;
}

constexpr D3D12_RESOURCE_STATES kShaderRead = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;

D3D12_RESOURCE_STATES stateFor(ResourceState s) {
    switch (s) {
    case ResourceState::Undefined:
    case ResourceState::Present: return D3D12_RESOURCE_STATE_COMMON;
    case ResourceState::RenderTarget: return D3D12_RESOURCE_STATE_RENDER_TARGET;
    case ResourceState::DepthWrite: return D3D12_RESOURCE_STATE_DEPTH_WRITE;
    case ResourceState::DepthRead: return D3D12_RESOURCE_STATE_DEPTH_READ | kShaderRead;
    case ResourceState::ShaderRead: return kShaderRead;
    case ResourceState::CopySrc: return D3D12_RESOURCE_STATE_COPY_SOURCE;
    case ResourceState::CopyDst: return D3D12_RESOURCE_STATE_COPY_DEST;
    case ResourceState::ShaderWrite: return D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    case ResourceState::IndirectRead: return D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT;
    }
    return D3D12_RESOURCE_STATE_COMMON;
}

constexpr bool isWrite(D3D12_RESOURCE_STATES s) { return (s & (D3D12_RESOURCE_STATE_UNORDERED_ACCESS | D3D12_RESOURCE_STATE_COPY_DEST)) != 0; }

D3D12_RESOURCE_DESC bufferDesc(u64 size, D3D12_RESOURCE_FLAGS flags = D3D12_RESOURCE_FLAG_NONE) {
    D3D12_RESOURCE_DESC d{};
    d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    d.Width = size;
    d.Height = 1;
    d.DepthOrArraySize = 1;
    d.MipLevels = 1;
    d.SampleDesc.Count = 1;
    d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    d.Flags = flags;
    return d;
}

// --- Resources -----------------------------------------------------------------------------

struct Buffer {
    ComPtr<ID3D12Resource> resource;
    ComPtr<D3D12MA::Allocation> allocation; // null: it has memory of its own
    void* mapped = nullptr;
    BufferDesc desc;
    u64 bytes = 0;
    bool fixed = false; // in the upload heap: always readable, and its state can't change
    // What the list being recorded has it in. A list starts with every buffer in the common state, which becomes what
    // it's first used as by itself ("promoted"); from then on changes need barriers.
    u64 list = 0;
    D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_COMMON;
    bool promoted = true;
};

struct Texture {
    ComPtr<ID3D12Resource> resource;
    ComPtr<D3D12MA::Allocation> allocation; // null for the window's images
    TextureDesc desc;
    D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_COMMON; // of every level and layer, at the current point of recording
    std::vector<u32> views; // to draw to it: one per mip level of each layer, made when first needed; 0 is none
};

struct Sampler {
    D3D12_SAMPLER_DESC desc{};
    u64 id = 0; // never reused: tables of samplers are found by it
};

struct Shader {
    std::vector<u8> code;
    DxilInfo info;
    std::string name;
};

// Where a binding of a layout is among its kind.
struct Slot {
    DescriptorBinding binding;
    u32 index = 0; // among the set's buffers, textures or samplers
};

struct SetLayout {
    std::vector<Slot> slots; // by binding
    u32 buffers = 0, textures = 0, samplers = 0;
    const Slot* find(u32 binding) const {
        const auto it = std::ranges::find(slots, binding, [](const Slot& s) { return s.binding.binding; });
        return it == slots.end() ? nullptr : &*it;
    }
    bool sameAs(const SetLayout& o) const {
        return this == &o || std::ranges::equal(slots, o.slots, [](const Slot& a, const Slot& b) {
                   return a.binding.binding == b.binding.binding && a.binding.type == b.binding.type && a.binding.writes == b.binding.writes;
               });
    }
};

bool isBuffer(DescriptorType t) { return t == DescriptorType::UniformBuffer || t == DescriptorType::UniformBufferDynamic || t == DescriptorType::StorageBuffer; }

struct DescriptorSet {
    std::shared_ptr<const SetLayout> layout;
    struct BufferRef {
        BufferHandle buffer;
        u64 offset = 0;
    };
    std::vector<BufferRef> buffers;
    std::vector<SamplerHandle> samplers;
    u32 textures = 0;     // where its table starts in the views' heap
    u32 samplerTable = 0; // and in the samplers' heap: shared between sets with the same samplers
};

struct RootSignature {
    ComPtr<ID3D12RootSignature> signature;
    struct Param {
        DxilRegister kind = DxilRegister::Constant;
        u32 number = 0; // the register
    };
    struct Set {
        std::shared_ptr<const SetLayout> layout;
        std::vector<Param> buffers; // each a root parameter, from `firstBuffer` on
        u32 firstBuffer = 0;
        i32 textures = -1, samplers = -1; // the root parameter of its table
    };
    std::vector<Set> sets;
    std::vector<DxilResource> all; // what it has: a shader that wants more can't run
};

struct Pipeline {
    ComPtr<ID3D12PipelineState> state;
    std::shared_ptr<const RootSignature> root;
    D3D12_PRIMITIVE_TOPOLOGY topology = D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
    bool compute = false;
    bool countsVertices = false, countsInstances = false; // reads the buffer that counts
    std::array<u32, kMaxVertexBuffers> strides{};
    std::array<u32, kMaxDescriptorSets> usedBuffers{}; // of each set, a bit for each buffer the shaders read or write
};

constexpr u32 kCountVertices = kMaxVertexBuffers, kCountInstances = kMaxVertexBuffers + 1; // vertex buffer slots

// Descriptors only the CPU sees: views to draw to. Number 0 is none.
class CpuDescriptors {
public:
    void init(ID3D12Device* device, D3D12_DESCRIPTOR_HEAP_TYPE type) {
        m_device = device;
        m_type = type;
        m_size = device->GetDescriptorHandleIncrementSize(type);
    }
    u32 allocate() {
        if (m_free.empty()) {
            D3D12_DESCRIPTOR_HEAP_DESC d{};
            d.Type = m_type;
            d.NumDescriptors = kPage;
            ComPtr<ID3D12DescriptorHeap> heap;
            if (!check(m_device->CreateDescriptorHeap(&d, IID_PPV_ARGS(&heap)), "a descriptor heap")) return 0;
            const u32 first = static_cast<u32>(m_heaps.size()) * kPage;
            m_heaps.push_back(std::move(heap));
            for (u32 i = kPage; i > 0; --i) m_free.push_back(first + i);
        }
        const u32 n = m_free.back();
        m_free.pop_back();
        return n;
    }
    void free(u32 n) {
        if (n) m_free.push_back(n);
    }
    D3D12_CPU_DESCRIPTOR_HANDLE at(u32 n) const {
        D3D12_CPU_DESCRIPTOR_HANDLE h = m_heaps[(n - 1) / kPage]->GetCPUDescriptorHandleForHeapStart();
        h.ptr += SIZE_T{(n - 1) % kPage} * m_size;
        return h;
    }

private:
    static constexpr u32 kPage = 256;
    ID3D12Device* m_device = nullptr;
    D3D12_DESCRIPTOR_HEAP_TYPE m_type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    u32 m_size = 0;
    std::vector<ComPtr<ID3D12DescriptorHeap>> m_heaps;
    std::vector<u32> m_free;
};

// Descriptors shaders see. There's one heap of each kind, as changing it can stall a GPU. Runs of the same length are reused.
class GpuDescriptors {
public:
    static constexpr u32 kNone = ~0u;
    bool init(ID3D12Device* device, D3D12_DESCRIPTOR_HEAP_TYPE type, u32 count) {
        D3D12_DESCRIPTOR_HEAP_DESC d{};
        d.Type = type;
        d.NumDescriptors = m_count = count;
        d.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        m_size = device->GetDescriptorHandleIncrementSize(type);
        return check(device->CreateDescriptorHeap(&d, IID_PPV_ARGS(&m_heap)), "the shaders' descriptor heap");
    }
    u32 allocate(u32 n) {
        if (auto& reuse = m_free[n]; !reuse.empty()) {
            const u32 first = reuse.back();
            reuse.pop_back();
            return first;
        }
        if (m_count - m_next < n) return kNone;
        return std::exchange(m_next, m_next + n);
    }
    void free(u32 first, u32 n) { m_free[n].push_back(first); }
    D3D12_CPU_DESCRIPTOR_HANDLE cpu(u32 n) const {
        D3D12_CPU_DESCRIPTOR_HANDLE h = m_heap->GetCPUDescriptorHandleForHeapStart();
        h.ptr += SIZE_T{n} * m_size;
        return h;
    }
    D3D12_GPU_DESCRIPTOR_HANDLE gpu(u32 n) const {
        D3D12_GPU_DESCRIPTOR_HANDLE h = m_heap->GetGPUDescriptorHandleForHeapStart();
        h.ptr += u64{n} * m_size;
        return h;
    }
    ID3D12DescriptorHeap* heap() const { return m_heap.Get(); }

private:
    ComPtr<ID3D12DescriptorHeap> m_heap;
    u32 m_count = 0, m_next = 0, m_size = 0;
    std::map<u32, std::vector<u32>> m_free;
};

class D3D12Device;

// --- Swapchain -------------------------------------------------------------------------------

class D3D12Swapchain final : public Swapchain {
public:
    D3D12Swapchain(D3D12Device& device, ComPtr<IDXGISwapChain3> swapchain, const SwapchainDesc& desc, bool tearing);
    ~D3D12Swapchain() override;
    void resize(u32 width, u32 height) override;
    void setVsync(bool on) override { m_vsync = on; }
    bool vsync() const override { return m_vsync; }
    TextureHandle acquireNextImage() override;
    Format format() const override { return m_format; }
    u32 width() const override { return m_width; }
    u32 height() const override { return m_height; }

    TextureHandle currentImage() const { return m_current; }
    void present();

private:
    void takeImages();
    void dropImages();

    D3D12Device& m_device;
    ComPtr<IDXGISwapChain3> m_swapchain;
    Format m_format;
    bool m_vsync = true, m_tearing = false, m_dirty = false;
    u32 m_width = 0, m_height = 0;
    std::vector<TextureHandle> m_images;
    TextureHandle m_current;
};

// --- Command list ----------------------------------------------------------------------------

class D3D12CommandList final : public CommandList {
public:
    explicit D3D12CommandList(D3D12Device& device) : m_device(device) {}
    bool begin(ID3D12CommandAllocator* allocator, u64 number);
    ID3D12GraphicsCommandList* handle() const { return m_cmd.Get(); }
    void transition(Texture& t, D3D12_RESOURCE_STATES to);

    void beginRenderPass(const RenderPassDesc& desc) override;
    void endRenderPass() override;
    void beginComputePass(std::string_view debugName) override;
    void endComputePass() override;
    void dispatch(u32 x, u32 y, u32 z) override;
    void drawIndexedIndirect(BufferHandle arguments, u64 offset, u32 count, u32 instances) override;
    void setPipeline(PipelineHandle pipeline) override;
    void setViewport(const Viewport& vp) override;
    void setScissor(const Rect& rect) override;
    void setVertexBuffer(u32 slot, BufferHandle buffer, u64 offset) override;
    void setIndexBuffer(BufferHandle buffer, IndexType type, u64 offset) override;
    void bindDescriptorSet(u32 setIndex, DescriptorSetHandle set, std::span<const u32> dynamicOffsets) override;
    void draw(u32 vertexCount, u32 instanceCount, u32 firstVertex, u32 firstInstance) override;
    void drawIndexed(u32 indexCount, u32 instanceCount, u32 firstIndex, i32 vertexOffset, u32 firstInstance) override;
    void barrier(std::span<const TextureBarrier> textures, std::span<const BufferBarrier> buffers) override;
    void copyBuffer(BufferHandle src, u64 srcOffset, BufferHandle dst, u64 dstOffset, u64 size) override;
    void copyTextureToBuffer(TextureHandle src, BufferHandle dst, u64 dstOffset, u32 mip, u32 layer) override;
    void copyBufferToTexture(BufferHandle src, u64 srcOffset, u32 bytesPerRow, TextureHandle dst,
                             const Rect& region, u32 mip, u32 layer) override;
    void pushDebugGroup(std::string_view name) override;
    void popDebugGroup() override;
    NativeCommandList native() const override { return {m_cmd.Get(), nullptr, nullptr}; }

private:
    struct BoundSet {
        DescriptorSetHandle set;
        std::array<u32, kMaxBindingsPerSet> offsets{};
        bool dirty = false;
    };
    struct BoundBuffer {
        BufferHandle buffer;
        u64 offset = 0;
    };
    struct Resolve {
        TextureHandle from, to;
        bool depth = false, furthest = false;
    };
    void need(Buffer& b, D3D12_RESOURCE_STATES state); // for what's recorded next
    void flushBarriers();
    void writesDone(); // what shaders wrote is there for those after
    // Everything a draw or a dispatch reads: sets, vertex buffers and the states of buffers. `numbers`: how far the counting
    // buffer has to go.
    void flush(u64 numbers);
    void resolveDepth(const Resolve& r);

    D3D12Device& m_device;
    ComPtr<ID3D12GraphicsCommandList> m_cmd;
    u64 m_number = 0;
    std::vector<D3D12_RESOURCE_BARRIER> m_barriers;
    const Pipeline* m_pipeline = nullptr;
    const RootSignature* m_root = nullptr;
    std::array<BoundSet, kMaxDescriptorSets> m_sets{};
    std::array<BoundBuffer, kMaxVertexBuffers> m_vertices{};
    BoundBuffer m_indices;
    IndexType m_indexType = IndexType::U16;
    bool m_vertexDirty = false, m_statesDirty = false;
    std::vector<TextureHandle> m_passTargets; // attachments of the open pass whose content is kept for reading
    std::vector<Resolve> m_resolves;
    bool m_passHasDebugGroup = false, m_passTimed = false;
    bool m_inPass = false, m_inCompute = false;
};

// --- Device ------------------------------------------------------------------------------------

class D3D12Device final : public Device {
public:
    bool init(const DeviceDesc& desc);
    ~D3D12Device() override;

    const DeviceInfo& info() const override { return m_info; }

    BufferHandle createBuffer(const BufferDesc& desc) override;
    bool supports(Format) const override { return true; } // every Direct3D 12 GPU has the compressed ones
    TextureHandle createTexture(const TextureDesc& desc) override;
    SamplerHandle createSampler(const SamplerDesc& desc) override;
    ShaderHandle createShader(const ShaderDesc& desc) override;
    PipelineHandle createGraphicsPipeline(const GraphicsPipelineDesc& desc) override;
    PipelineHandle createComputePipeline(const ComputePipelineDesc& desc) override;
    DescriptorSetLayoutHandle createDescriptorSetLayout(const DescriptorSetLayoutDesc& desc) override;
    DescriptorSetHandle createDescriptorSet(DescriptorSetLayoutHandle layout) override;
    void updateDescriptorSet(DescriptorSetHandle set, std::span<const DescriptorWrite> writes) override;

    void destroy(BufferHandle h) override;
    void destroy(TextureHandle h) override;
    void destroy(SamplerHandle h) override;
    void destroy(ShaderHandle h) override;
    void destroy(PipelineHandle h) override;
    void destroy(DescriptorSetLayoutHandle h) override;
    void destroy(DescriptorSetHandle h) override;

    void* mappedPointer(BufferHandle h) override {
        Buffer* b = m_buffers.get(h);
        return b ? b->mapped : nullptr;
    }
    const TextureDesc* textureDesc(TextureHandle h) const override {
        const Texture* t = m_textures.get(h);
        return t ? &t->desc : nullptr;
    }
    void* nativeTexture(TextureHandle h) const override {
        const Texture* t = m_textures.get(h);
        return t ? t->resource.Get() : nullptr;
    }
    void* nativeDevice() const override { return m_device.Get(); }

    std::unique_ptr<Swapchain> createSwapchain(const SwapchainDesc& desc) override;

    void beginFrame() override;
    void endFrame() override;
    u32 frameIndex() const override { return m_frameIndex; }
    u64 frameNumber() const override { return m_frameNumber; }
    bool timingsSupported() const override { return m_ticksPerSecond != 0; }
    void setTimings(bool on) override;
    void timeNextFrames() override;
    void makeTimings();
    const GpuFrameTimes& gpuTimes() const override { return m_gpuTimes; }
    GpuMemory memory() override;
    CommandList* beginCommandList() override;
    void submit(CommandList* list, const SubmitDesc& desc) override;
    void waitIdle() override;

    // --- Internals used by the command list and swapchain ---
    ID3D12Device* d3d() const { return m_device.Get(); }
    Buffer* buffer(BufferHandle h) { return m_buffers.get(h); }
    Texture* texture(TextureHandle h) { return m_textures.get(h); }
    const Pipeline* pipeline(PipelineHandle h) {
        const auto* p = m_pipelines.get(h);
        return p ? p->get() : nullptr;
    }
    DescriptorSet* descriptorSet(DescriptorSetHandle h) { return m_sets.get(h); }
    GpuDescriptors& views() { return m_views; }
    GpuDescriptors& samplerHeap() { return m_samplerHeap; }
    D3D12_CPU_DESCRIPTOR_HANDLE attachmentView(Texture& t, u32 mip, u32 layer);
    TextureHandle addTexture(Texture&& t) { return m_textures.add(std::move(t)); }
    void dropTexture(TextureHandle h) { freeViews(m_textures.take(h)); }
    void defer(std::function<void()> fn) { m_deletion[m_frameIndex].push_back(std::move(fn)); }
    ID3D12CommandSignature* drawSignature() const { return m_drawSignature.Get(); }
    // The buffer that counts 0, 1, 2..., with at least `count` numbers.
    const Buffer& numbers(u64 count);
    // A buffer on the GPU that lives until this frame is done.
    ComPtr<ID3D12Resource> scratch(u64 bytes);
    struct DepthResolve {
        ComPtr<ID3D12RootSignature> root;
        std::map<std::pair<Format, bool>, ComPtr<ID3D12PipelineState>> states;
    };
    ID3D12PipelineState* depthResolve(Format to, bool furthest);
    ID3D12RootSignature* depthResolveRoot() const { return m_depthResolve.root.Get(); }
    // Records `fn` into a list of its own and waits for it (uploads at creation time).
    void immediate(const std::function<void(ID3D12GraphicsCommandList*)>& fn);
    // Writes the pass's start time, when this frame is measured; timePassEnd writes its end.
    bool timePassStart(ID3D12GraphicsCommandList* cmd, std::string_view name);
    void timePassEnd(ID3D12GraphicsCommandList* cmd);
    void explainRemoval(); // when the GPU is gone

private:
    std::shared_ptr<const RootSignature> rootSignature(std::span<const DescriptorSetLayoutHandle> layouts, std::string_view name);
    // Says which of a pipeline's buffers its shaders use. False, with the reason logged, when they want what the layouts don't have.
    bool matchResources(const Shader& shader, const RootSignature& root, Pipeline& p, std::string_view name) const;
    D3D12_CPU_DESCRIPTOR_HANDLE writeSamplers(DescriptorSet& set);
    void writeTexture(const DescriptorSet& set, const Slot& slot, Texture* t, const DescriptorWrite& w);
    void freeViews(const Texture& t);
    void wait(u64 value);
    void readMessages();

    struct Frame {
        std::vector<ComPtr<ID3D12CommandAllocator>> allocators;
        usize used = 0;
        u64 done = 0; // the fence's value once the GPU has finished it
        // Pass timings: a start and an end for each pass, copied to where the CPU reads them.
        ComPtr<ID3D12QueryHeap> queries;
        ComPtr<ID3D12Resource> ticks;
        std::vector<std::string> passes;
        u64 timed = 0; // the frame being measured, 0 when it isn't
    };
    static constexpr u32 kTimedPasses = 128; // a frame; later ones aren't measured
    void readTimings(Frame& f);

    ComPtr<IDXGIFactory6> m_factory;
    ComPtr<IDXGIAdapter1> m_adapter;
    ComPtr<ID3D12Device> m_device;
    ComPtr<ID3D12InfoQueue> m_messages; // the debug layer's
    ComPtr<ID3D12CommandQueue> m_queue;
    ComPtr<ID3D12Fence> m_fence;
    HANDLE m_event = nullptr;
    u64 m_fenceValue = 0;
    ComPtr<D3D12MA::Allocator> m_allocator;
    ComPtr<ID3D12CommandSignature> m_drawSignature;
    DepthResolve m_depthResolve;
    DeviceInfo m_info;
    bool m_tearing = false, m_removed = false;

    CpuDescriptors m_colorViews, m_depthViews;
    GpuDescriptors m_views, m_samplerHeap;
    std::map<std::vector<u64>, u32> m_samplerTables; // by their samplers' ids
    u64 m_nextSampler = 1;
    std::map<std::string, std::shared_ptr<const RootSignature>> m_roots;

    HandlePool<BufferHandle, Buffer> m_buffers;
    HandlePool<TextureHandle, Texture> m_textures;
    HandlePool<SamplerHandle, Sampler> m_samplers;
    HandlePool<ShaderHandle, Shader> m_shaders;
    HandlePool<PipelineHandle, std::shared_ptr<Pipeline>> m_pipelines;
    HandlePool<DescriptorSetLayoutHandle, std::shared_ptr<const SetLayout>> m_setLayouts;
    HandlePool<DescriptorSetHandle, DescriptorSet> m_sets;
    BufferHandle m_numbers;
    u64 m_numbersCount = 0;

    std::array<Frame, kMaxFramesInFlight> m_frames{};
    std::array<std::vector<std::function<void()>>, kMaxFramesInFlight> m_deletion;
    std::vector<std::unique_ptr<D3D12CommandList>> m_lists;
    usize m_usedLists = 0;
    u64 m_listNumber = 0;
    ComPtr<ID3D12CommandAllocator> m_immediateAllocator;
    ComPtr<ID3D12GraphicsCommandList> m_immediateList;
    u64 m_frameNumber = 0;
    u32 m_frameIndex = 0;
    u64 m_ticksPerSecond = 0; // 0: the queue has no timestamps
    bool m_timingsOn = false;
    u64 m_timedUntil = 0; // a frame
    u64 m_lastEnd = 0;    // ticks: when the last measured frame was done
    GpuFrameTimes m_gpuTimes;
};

bool D3D12Device::init(const DeviceDesc& desc) {
    const char* envValidation = std::getenv("AYANA_VALIDATION");
    const bool wantValidation = desc.enableValidation || (envValidation && *envValidation == '1');
    bool validation = false;
    UINT factoryFlags = 0;
    if (wantValidation) {
        ComPtr<ID3D12Debug> debug;
        if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)))) {
            debug->EnableDebugLayer();
            validation = true;
        } else {
            log::warn("D3D12: validation was asked for, but Windows' optional feature \"Graphics Tools\" isn't installed");
        }
    }
    if (!check(CreateDXGIFactory2(factoryFlags, IID_PPV_ARGS(&m_factory)), "CreateDXGIFactory2")) return false;

    // The fastest GPU that can. Without one, or when it's asked for, Windows' software adapter.
    const char* envAdapter = std::getenv("AYANA_D3D12_ADAPTER");
    const bool wantWarp = envAdapter && std::string_view(envAdapter) == "warp";
    constexpr D3D_FEATURE_LEVEL kLevel = D3D_FEATURE_LEVEL_11_0;
    DXGI_ADAPTER_DESC1 adapter{};
    for (UINT i = 0; !wantWarp; ++i) {
        ComPtr<IDXGIAdapter1> a;
        if (FAILED(m_factory->EnumAdapterByGpuPreference(i, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&a)))) break;
        a->GetDesc1(&adapter);
        if (adapter.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) continue;
        if (SUCCEEDED(D3D12CreateDevice(a.Get(), kLevel, IID_PPV_ARGS(&m_device)))) {
            m_adapter = std::move(a);
            break;
        }
    }
    if (!m_device) {
        if (!wantWarp) log::warn("D3D12: there's no GPU that can do Direct3D 12, so Windows' software adapter draws, which is slow");
        if (!check(m_factory->EnumWarpAdapter(IID_PPV_ARGS(&m_adapter)), "finding the software adapter")) return false;
        m_adapter->GetDesc1(&adapter);
        if (!check(D3D12CreateDevice(m_adapter.Get(), kLevel, IID_PPV_ARGS(&m_device)), "D3D12CreateDevice")) return false;
    }
    if (validation && SUCCEEDED(m_device.As(&m_messages))) {
        // Clearing to another color than a texture was made for is only slower on some GPUs, and ours aren't made for one.
        D3D12_MESSAGE_ID hidden[] = {D3D12_MESSAGE_ID_CLEARRENDERTARGETVIEW_MISMATCHINGCLEARVALUE, D3D12_MESSAGE_ID_CLEARDEPTHSTENCILVIEW_MISMATCHINGCLEARVALUE};
        D3D12_MESSAGE_SEVERITY quiet[] = {D3D12_MESSAGE_SEVERITY_INFO};
        D3D12_INFO_QUEUE_FILTER filter{};
        filter.DenyList.NumIDs = static_cast<UINT>(std::size(hidden));
        filter.DenyList.pIDList = hidden;
        filter.DenyList.NumSeverities = 1;
        filter.DenyList.pSeverityList = quiet;
        m_messages->PushStorageFilter(&filter);
    }

    D3D12_FEATURE_DATA_SHADER_MODEL model{D3D_SHADER_MODEL_6_0};
    if (FAILED(m_device->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &model, sizeof(model))) || model.HighestShaderModel < D3D_SHADER_MODEL_6_0) {
        log::error("D3D12: the GPU's driver has no shader model 6.0; a newer driver may");
        return false;
    }
    D3D12_FEATURE_DATA_D3D12_OPTIONS options{};
    m_device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &options, sizeof(options));
    if (!options.TypedUAVLoadAdditionalFormats) log::warn("D3D12: this GPU can't read every texture that compute shaders write, so some effects may be wrong");
    BOOL tearing = FALSE;
    m_tearing = SUCCEEDED(m_factory->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &tearing, sizeof(tearing))) && tearing;

    D3D12_COMMAND_QUEUE_DESC qd{};
    qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    if (!check(m_device->CreateCommandQueue(&qd, IID_PPV_ARGS(&m_queue)), "CreateCommandQueue")) return false;
    if (!check(m_device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&m_fence)), "CreateFence")) return false;
    m_event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!m_event) return false;
    UINT64 frequency = 0;
    if (SUCCEEDED(m_queue->GetTimestampFrequency(&frequency))) m_ticksPerSecond = frequency;

    D3D12MA::ALLOCATOR_DESC ad{};
    ad.pDevice = m_device.Get();
    ad.pAdapter = m_adapter.Get();
    if (!check(D3D12MA::CreateAllocator(&ad, &m_allocator), "the memory allocator")) return false;

    m_colorViews.init(m_device.Get(), D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    m_depthViews.init(m_device.Get(), D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
    if (!m_views.init(m_device.Get(), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 262144)) return false;
    if (!m_samplerHeap.init(m_device.Get(), D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER, D3D12_MAX_SHADER_VISIBLE_SAMPLER_HEAP_SIZE)) return false;

    if (!check(m_device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&m_immediateAllocator)), "CreateCommandAllocator") ||
        !check(m_device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, m_immediateAllocator.Get(), nullptr, IID_PPV_ARGS(&m_immediateList)), "CreateCommandList"))
        return false;
    m_immediateList->Close();

    static_assert(sizeof(DrawIndexedArguments) == sizeof(D3D12_DRAW_INDEXED_ARGUMENTS));
    D3D12_INDIRECT_ARGUMENT_DESC argument{};
    argument.Type = D3D12_INDIRECT_ARGUMENT_TYPE_DRAW_INDEXED;
    D3D12_COMMAND_SIGNATURE_DESC sd{};
    sd.ByteStride = sizeof(D3D12_DRAW_INDEXED_ARGUMENTS);
    sd.NumArgumentDescs = 1;
    sd.pArgumentDescs = &argument;
    if (!check(m_device->CreateCommandSignature(&sd, nullptr, IID_PPV_ARGS(&m_drawSignature)), "CreateCommandSignature")) return false;

    m_info.backend = Backend::D3D12;
    for (const wchar_t* c = adapter.Description; *c; ++c) m_info.adapterName += *c < 128 ? static_cast<char>(*c) : '?';
    m_info.shaderFormat = ShaderCodeFormat::Dxil;
    log::info("RHI: Direct3D 12 on {}{}", m_info.adapterName, validation ? " (validation)" : "");
    return true;
}

D3D12Device::~D3D12Device() {
    if (m_queue && m_fence && m_event) waitIdle();
    for (auto& q : m_deletion) {
        for (auto& fn : q) fn();
        q.clear();
    }
    readMessages();
    if (m_event) CloseHandle(m_event);
}

// What the debug layer has to say. It keeps its messages until they're read.
void D3D12Device::readMessages() {
    if (!m_messages) return;
    const u64 count = m_messages->GetNumStoredMessages();
    for (u64 i = 0; i < count; ++i) {
        SIZE_T size = 0;
        if (FAILED(m_messages->GetMessage(i, nullptr, &size)) || size == 0) continue;
        std::vector<u64> bytes(size / sizeof(u64) + 1); // aligned for the message
        auto* m = reinterpret_cast<D3D12_MESSAGE*>(bytes.data());
        if (FAILED(m_messages->GetMessage(i, m, &size))) continue;
        if (m->Severity <= D3D12_MESSAGE_SEVERITY_ERROR) log::error("D3D12: {}", m->pDescription);
        else if (m->Severity == D3D12_MESSAGE_SEVERITY_WARNING) log::warn("D3D12: {}", m->pDescription);
    }
    m_messages->ClearStoredMessages();
}

void D3D12Device::explainRemoval() {
    const HRESULT reason = m_device->GetDeviceRemovedReason();
    if (m_removed || SUCCEEDED(reason)) return;
    m_removed = true;
    readMessages();
    log::error("D3D12: the GPU stopped (0x{:08x}): {}", static_cast<u32>(reason),
               reason == DXGI_ERROR_DEVICE_HUNG     ? "it hung on what it was given"
               : reason == DXGI_ERROR_DEVICE_RESET  ? "it was reset, by another program's work"
               : reason == DXGI_ERROR_DEVICE_REMOVED ? "it was removed, or its driver was updated"
                                                    : "an error inside its driver");
}

void D3D12Device::wait(u64 value) {
    if (m_fence->GetCompletedValue() >= value) return; // (all ones when the GPU is gone)
    if (SUCCEEDED(m_fence->SetEventOnCompletion(value, m_event))) WaitForSingleObject(m_event, INFINITE);
}

void D3D12Device::waitIdle() {
    if (FAILED(m_queue->Signal(m_fence.Get(), ++m_fenceValue))) return explainRemoval();
    wait(m_fenceValue);
}

void D3D12Device::immediate(const std::function<void(ID3D12GraphicsCommandList*)>& fn) {
    m_immediateAllocator->Reset(); // the last one was waited for
    if (!check(m_immediateList->Reset(m_immediateAllocator.Get(), nullptr), "starting an upload")) return;
    fn(m_immediateList.Get());
    if (!check(m_immediateList->Close(), "recording an upload")) return;
    ID3D12CommandList* lists[] = {m_immediateList.Get()};
    m_queue->ExecuteCommandLists(1, lists);
    waitIdle();
}

D3D12_RESOURCE_BARRIER barrierOf(ID3D12Resource* r, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = r;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = from;
    b.Transition.StateAfter = to;
    return b;
}

// --- Buffers and textures ----------------------------------------------------------------------

BufferHandle D3D12Device::createBuffer(const BufferDesc& desc) {
    Buffer b;
    b.desc = desc;
    b.desc.initialData = nullptr;
    b.desc.debugName = {};
    b.bytes = (std::max<u64>(desc.size, 4) + 255) & ~u64{255}; // a constant buffer's size is a multiple of 256
    const bool written = any(desc.usage & BufferUsage::Storage) && desc.memory != MemoryType::Upload;
    const D3D12_RESOURCE_DESC rd = bufferDesc(b.bytes, written ? D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS : D3D12_RESOURCE_FLAG_NONE);
    HRESULT hr = S_OK;
    if (desc.memory == MemoryType::Readback) {
        // The system's own readback heap can only be copied to. This is the same memory, which shaders can write as well.
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_CUSTOM;
        heap.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_WRITE_BACK;
        heap.MemoryPoolPreference = D3D12_MEMORY_POOL_L0;
        hr = m_device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&b.resource));
    } else {
        D3D12MA::ALLOCATION_DESC ad{};
        ad.HeapType = desc.memory == MemoryType::Upload ? D3D12_HEAP_TYPE_UPLOAD : D3D12_HEAP_TYPE_DEFAULT;
        b.fixed = desc.memory == MemoryType::Upload;
        hr = m_allocator->CreateResource(&ad, &rd, b.fixed ? D3D12_RESOURCE_STATE_GENERIC_READ : D3D12_RESOURCE_STATE_COMMON, nullptr, &b.allocation,
                                         IID_PPV_ARGS(&b.resource));
    }
    if (FAILED(hr)) {
        log::error("D3D12: failed to create a {} byte buffer (0x{:08x})", desc.size, static_cast<u32>(hr));
        explainRemoval();
        return {};
    }
    if (!desc.debugName.empty()) b.resource->SetName(wide(desc.debugName).c_str());
    if (desc.memory != MemoryType::GpuOnly) {
        const D3D12_RANGE none{0, 0};
        if (!check(b.resource->Map(0, desc.memory == MemoryType::Upload ? &none : nullptr, &b.mapped), "mapping a buffer")) return {};
    }
    if (desc.initialData && desc.size > 0) {
        if (b.mapped) {
            std::memcpy(b.mapped, desc.initialData, desc.size);
        } else { // on the GPU: through a buffer that's written here
            const BufferHandle staging = createBuffer({.size = desc.size, .usage = BufferUsage::CopySrc, .memory = MemoryType::Upload, .initialData = desc.initialData});
            if (!staging) return {};
            const Buffer source = m_buffers.take(staging);
            immediate([&](ID3D12GraphicsCommandList* cmd) { cmd->CopyBufferRegion(b.resource.Get(), 0, source.resource.Get(), 0, desc.size); });
        }
    }
    return m_buffers.add(std::move(b));
}

TextureHandle D3D12Device::createTexture(const TextureDesc& desc) {
    if (const char* error = textureError(desc)) {
        log::error("D3D12: texture '{}' ({}x{}) wasn't created: {}", desc.debugName, desc.width, desc.height, error);
        return {};
    }
    D3D12_RESOURCE_DESC rd{};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    rd.Width = desc.width;
    rd.Height = desc.height;
    rd.DepthOrArraySize = static_cast<UINT16>(desc.layers);
    rd.MipLevels = static_cast<UINT16>(desc.mipLevels);
    rd.Format = resourceFormat(desc.format);
    rd.SampleDesc.Count = desc.sampleCount == 4 ? 4 : 1; // every GPU has both
    if (any(desc.usage & TextureUsage::RenderTarget)) rd.Flags |= D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    if (any(desc.usage & TextureUsage::DepthStencil)) rd.Flags |= D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
    if (any(desc.usage & TextureUsage::Storage)) rd.Flags |= D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    Texture t;
    t.desc = desc;
    t.desc.initialData = nullptr;
    t.desc.debugName = {};
    D3D12MA::ALLOCATION_DESC ad{};
    ad.HeapType = D3D12_HEAP_TYPE_DEFAULT;
    // What's drawn to has memory of its own: in shared memory it would have to be cleared whole before its first use.
    if (rd.Flags & (D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET | D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL)) ad.Flags = D3D12MA::ALLOCATION_FLAG_COMMITTED;
    const HRESULT hr = m_allocator->CreateResource(&ad, &rd, D3D12_RESOURCE_STATE_COMMON, nullptr, &t.allocation, IID_PPV_ARGS(&t.resource));
    if (FAILED(hr)) {
        log::error("D3D12: failed to create a {}x{} texture (0x{:08x})", desc.width, desc.height, static_cast<u32>(hr));
        explainRemoval();
        return {};
    }
    if (!desc.debugName.empty()) t.resource->SetName(wide(desc.debugName).c_str());
    if (desc.initialData) {
        // Tightly packed as it comes; rows are aligned to 256 bytes on the way to the GPU.
        const u32 count = desc.layers * desc.mipLevels;
        std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> places(count);
        std::vector<UINT> rows(count);
        std::vector<UINT64> rowBytes(count);
        UINT64 total = 0;
        m_device->GetCopyableFootprints(&rd, 0, count, 0, places.data(), rows.data(), rowBytes.data(), &total);
        const BufferHandle staging = createBuffer({.size = total, .usage = BufferUsage::CopySrc, .memory = MemoryType::Upload});
        if (!staging) return {};
        const Buffer source = m_buffers.take(staging);
        const u8* from = static_cast<const u8*>(desc.initialData);
        for (u32 i = 0; i < count; ++i) { // mip levels of layer 0, then of layer 1: as Direct3D numbers them
            const ImageLayout tight = imageLayout(desc.format, mipSize(desc.width, i % desc.mipLevels), mipSize(desc.height, i % desc.mipLevels));
            u8* to = static_cast<u8*>(source.mapped) + places[i].Offset;
            for (u64 y = 0; y < tight.rows; ++y, from += tight.bytesPerRow) std::memcpy(to + y * places[i].Footprint.RowPitch, from, tight.bytesPerRow);
        }
        immediate([&](ID3D12GraphicsCommandList* cmd) {
            const auto before = barrierOf(t.resource.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST);
            cmd->ResourceBarrier(1, &before);
            for (u32 i = 0; i < count; ++i) {
                D3D12_TEXTURE_COPY_LOCATION dst{}, src{};
                dst.pResource = t.resource.Get();
                dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
                dst.SubresourceIndex = i;
                src.pResource = source.resource.Get();
                src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
                src.PlacedFootprint = places[i];
                cmd->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
            }
            const auto after = barrierOf(t.resource.Get(), D3D12_RESOURCE_STATE_COPY_DEST, kShaderRead);
            cmd->ResourceBarrier(1, &after);
        });
        t.state = kShaderRead;
    }
    return m_textures.add(std::move(t));
}

D3D12_CPU_DESCRIPTOR_HANDLE D3D12Device::attachmentView(Texture& t, u32 mip, u32 layer) {
    AYANA_VERIFY(mip < t.desc.mipLevels && layer < t.desc.layers, "attachment: no such mip level or layer");
    const bool depth = isDepthFormat(t.desc.format), array = t.desc.layers > 1, samples = t.desc.sampleCount > 1;
    CpuDescriptors& heap = depth ? m_depthViews : m_colorViews;
    if (t.views.empty()) t.views.resize(usize{t.desc.mipLevels} * t.desc.layers, 0);
    u32& view = t.views[usize{layer} * t.desc.mipLevels + mip];
    if (view) return heap.at(view);
    view = heap.allocate();
    AYANA_VERIFY(view, "no descriptors left");
    if (depth) {
        D3D12_DEPTH_STENCIL_VIEW_DESC d{};
        d.Format = toDxgi(t.desc.format);
        d.ViewDimension = samples ? D3D12_DSV_DIMENSION_TEXTURE2DMS : array ? D3D12_DSV_DIMENSION_TEXTURE2DARRAY : D3D12_DSV_DIMENSION_TEXTURE2D;
        if (array) d.Texture2DArray = {mip, layer, 1};
        else if (!samples) d.Texture2D.MipSlice = mip;
        m_device->CreateDepthStencilView(t.resource.Get(), &d, heap.at(view));
    } else {
        D3D12_RENDER_TARGET_VIEW_DESC d{};
        d.Format = toDxgi(t.desc.format);
        d.ViewDimension = samples ? D3D12_RTV_DIMENSION_TEXTURE2DMS : array ? D3D12_RTV_DIMENSION_TEXTURE2DARRAY : D3D12_RTV_DIMENSION_TEXTURE2D;
        if (array) d.Texture2DArray = {mip, layer, 1, 0};
        else if (!samples) d.Texture2D.MipSlice = mip;
        m_device->CreateRenderTargetView(t.resource.Get(), &d, heap.at(view));
    }
    return heap.at(view);
}

void D3D12Device::freeViews(const Texture& t) {
    CpuDescriptors& heap = isDepthFormat(t.desc.format) ? m_depthViews : m_colorViews;
    for (const u32 v : t.views) heap.free(v);
}

ComPtr<ID3D12Resource> D3D12Device::scratch(u64 bytes) {
    D3D12MA::ALLOCATION_DESC ad{};
    ad.HeapType = D3D12_HEAP_TYPE_DEFAULT;
    const D3D12_RESOURCE_DESC rd = bufferDesc(bytes);
    ComPtr<D3D12MA::Allocation> allocation;
    ComPtr<ID3D12Resource> resource;
    // Buffers are always made in the common state, and become what they're first used as.
    if (!check(m_allocator->CreateResource(&ad, &rd, D3D12_RESOURCE_STATE_COMMON, nullptr, &allocation, IID_PPV_ARGS(&resource)), "a buffer to copy through")) return {};
    defer([resource, allocation]() mutable {
        resource.Reset();
        allocation.Reset();
    });
    return resource;
}

const Buffer& D3D12Device::numbers(u64 count) {
    if (count > m_numbersCount) {
        u64 grown = std::max<u64>(m_numbersCount, 1u << 16);
        while (grown < count) grown *= 2;
        std::vector<u32> all(grown);
        std::iota(all.begin(), all.end(), 0u);
        const BufferHandle made = createBuffer({.size = grown * 4, .usage = BufferUsage::Vertex, .initialData = all.data(), .debugName = "Numbers"});
        AYANA_VERIFY(made, "no memory for the numbers of vertices and instances");
        destroy(m_numbers); // what's recorded already reads it until the frame is done
        m_numbers = made;
        m_numbersCount = grown;
    }
    return *m_buffers.get(m_numbers);
}

// --- Samplers, shaders and descriptor sets -------------------------------------------------------

SamplerHandle D3D12Device::createSampler(const SamplerDesc& desc) {
    Sampler s;
    s.id = m_nextSampler++;
    const auto kind = [](Filter f) { return f == Filter::Linear ? D3D12_FILTER_TYPE_LINEAR : D3D12_FILTER_TYPE_POINT; };
    const auto reduction = desc.compareEnable ? D3D12_FILTER_REDUCTION_TYPE_COMPARISON : D3D12_FILTER_REDUCTION_TYPE_STANDARD;
    s.desc.Filter = desc.maxAnisotropy > 1 ? D3D12_ENCODE_ANISOTROPIC_FILTER(reduction)
                                           : D3D12_ENCODE_BASIC_FILTER(kind(desc.minFilter), kind(desc.magFilter), kind(desc.mipFilter), reduction);
    s.desc.AddressU = toD3D(desc.addressU);
    s.desc.AddressV = toD3D(desc.addressV);
    s.desc.AddressW = toD3D(desc.addressW);
    s.desc.MaxAnisotropy = std::clamp(desc.maxAnisotropy, 1u, 16u);
    s.desc.ComparisonFunc = desc.compareEnable ? toD3D(desc.compare) : D3D12_COMPARISON_FUNC_NEVER;
    s.desc.MaxLOD = D3D12_FLOAT32_MAX;
    return m_samplers.add(std::move(s));
}

ShaderHandle D3D12Device::createShader(const ShaderDesc& desc) {
    const auto code = desc.format == ShaderCodeFormat::Dxil ? findEntry(desc.code, desc.entryPoint) : std::span<const u8>{};
    auto info = inspect(code);
    if (!info) {
        log::error("D3D12: shader '{}' has no DXIL for '{}'", desc.debugName, desc.entryPoint);
        return {};
    }
    return m_shaders.add({.code = {code.begin(), code.end()}, .info = std::move(*info), .name = std::string(desc.debugName)});
}

DescriptorSetLayoutHandle D3D12Device::createDescriptorSetLayout(const DescriptorSetLayoutDesc& desc) {
    auto layout = std::make_shared<SetLayout>();
    for (const DescriptorBinding& b : desc.bindings) layout->slots.push_back({.binding = b});
    std::ranges::sort(layout->slots, {}, [](const Slot& s) { return s.binding.binding; });
    for (Slot& s : layout->slots)
        s.index = isBuffer(s.binding.type) ? layout->buffers++ : s.binding.type == DescriptorType::Sampler ? layout->samplers++ : layout->textures++;
    return m_setLayouts.add(std::move(layout));
}

DescriptorSetHandle D3D12Device::createDescriptorSet(DescriptorSetLayoutHandle layoutHandle) {
    const auto* layout = m_setLayouts.get(layoutHandle);
    AYANA_VERIFY(layout, "invalid descriptor set layout");
    DescriptorSet s{.layout = *layout};
    s.buffers.resize(s.layout->buffers);
    s.samplers.resize(s.layout->samplers);
    if (s.layout->textures > 0) {
        s.textures = m_views.allocate(s.layout->textures);
        if (s.textures == GpuDescriptors::kNone) {
            log::error("D3D12: there are too many textures in descriptor sets");
            return {};
        }
        for (const Slot& slot : s.layout->slots) // what isn't written reads as black
            if (!isBuffer(slot.binding.type) && slot.binding.type != DescriptorType::Sampler) writeTexture(s, slot, nullptr, {});
    }
    if (s.layout->samplers > 0) writeSamplers(s);
    return m_sets.add(std::move(s));
}

void D3D12Device::writeTexture(const DescriptorSet& set, const Slot& slot, Texture* t, const DescriptorWrite& w) {
    const D3D12_CPU_DESCRIPTOR_HANDLE to = m_views.cpu(set.textures + slot.index);
    const bool array = t && t->desc.layers > 1;
    ID3D12Resource* resource = t ? t->resource.Get() : nullptr;
    if (slot.binding.type == DescriptorType::StorageTexture) {
        D3D12_UNORDERED_ACCESS_VIEW_DESC d{};
        d.Format = t ? toDxgi(t->desc.format) : DXGI_FORMAT_R8G8B8A8_UNORM;
        const u32 mip = w.mip == kAllMips ? 0 : w.mip;
        d.ViewDimension = array ? D3D12_UAV_DIMENSION_TEXTURE2DARRAY : D3D12_UAV_DIMENSION_TEXTURE2D;
        if (array) d.Texture2DArray = {mip, w.layer, 1, 0};
        else d.Texture2D.MipSlice = mip;
        m_device->CreateUnorderedAccessView(resource, nullptr, &d, to);
        return;
    }
    D3D12_SHADER_RESOURCE_VIEW_DESC d{};
    d.Format = t ? shaderFormat(t->desc.format) : DXGI_FORMAT_R8G8B8A8_UNORM;
    d.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    const TextureType type = t ? t->desc.type : TextureType::Tex2D;
    if (t && w.mip != kAllMips) { // one level of one layer
        d.ViewDimension = array ? D3D12_SRV_DIMENSION_TEXTURE2DARRAY : D3D12_SRV_DIMENSION_TEXTURE2D;
        if (array) d.Texture2DArray = {w.mip, 1, w.layer, 1, 0, 0.0f};
        else d.Texture2D = {w.mip, 1, 0, 0.0f};
    } else if (type == TextureType::Cube) {
        d.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
        d.TextureCube = {0, t->desc.mipLevels, 0.0f};
    } else if (type == TextureType::Array2D) {
        d.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
        d.Texture2DArray = {0, t->desc.mipLevels, 0, t->desc.layers, 0, 0.0f};
    } else {
        d.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        d.Texture2D = {0, t ? t->desc.mipLevels : 1, 0, 0.0f};
    }
    m_device->CreateShaderResourceView(resource, &d, to);
}

// Direct3D has room for 2048 samplers only, so sets with the same ones share a table. There are few combinations.
D3D12_CPU_DESCRIPTOR_HANDLE D3D12Device::writeSamplers(DescriptorSet& set) {
    std::vector<u64> ids;
    for (const SamplerHandle h : set.samplers) {
        const Sampler* s = m_samplers.get(h);
        ids.push_back(s ? s->id : 0);
    }
    const auto [it, isNew] = m_samplerTables.try_emplace(std::move(ids), 0);
    if (isNew) {
        it->second = m_samplerHeap.allocate(static_cast<u32>(set.samplers.size()));
        AYANA_VERIFY(it->second != GpuDescriptors::kNone, "too many different samplers");
        for (usize i = 0; i < set.samplers.size(); ++i) {
            D3D12_SAMPLER_DESC plain{};
            plain.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
            plain.AddressU = plain.AddressV = plain.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
            plain.MaxAnisotropy = 1;
            plain.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
            plain.MaxLOD = D3D12_FLOAT32_MAX;
            const Sampler* s = m_samplers.get(set.samplers[i]);
            m_device->CreateSampler(s ? &s->desc : &plain, m_samplerHeap.cpu(it->second + static_cast<u32>(i)));
        }
    }
    set.samplerTable = it->second;
    return m_samplerHeap.cpu(it->second);
}

void D3D12Device::updateDescriptorSet(DescriptorSetHandle h, std::span<const DescriptorWrite> writes) {
    DescriptorSet* set = m_sets.get(h);
    AYANA_VERIFY(set, "invalid descriptor set");
    bool samplers = false;
    for (const DescriptorWrite& w : writes) {
        const Slot* slot = set->layout->find(w.binding);
        if (!slot) continue;
        if (isBuffer(slot->binding.type)) {
            if (m_buffers.get(w.buffer)) set->buffers[slot->index] = {w.buffer, w.offset};
        } else if (slot->binding.type == DescriptorType::Sampler) {
            if (!m_samplers.get(w.sampler)) continue;
            set->samplers[slot->index] = w.sampler;
            samplers = true;
        } else if (Texture* t = m_textures.get(w.texture)) {
            writeTexture(*set, *slot, t, w);
        }
    }
    if (samplers) writeSamplers(*set);
}

// --- Pipelines ---------------------------------------------------------------------------------

std::shared_ptr<const RootSignature> D3D12Device::rootSignature(std::span<const DescriptorSetLayoutHandle> layouts, std::string_view name) {
    auto root = std::make_shared<RootSignature>();
    std::string key;
    std::vector<D3D12_ROOT_PARAMETER> params;
    std::vector<std::vector<D3D12_DESCRIPTOR_RANGE>> ranges; // the parameters point into them
    ranges.reserve(layouts.size() * 2);
    u32 constants = 0, textures = 0, writes = 0, samplers = 0; // the next register of each kind
    for (const DescriptorSetLayoutHandle h : layouts) {
        const auto* layout = m_setLayouts.get(h);
        if (!layout) continue;
        RootSignature::Set& set = root->sets.emplace_back();
        set.layout = *layout;
        set.firstBuffer = static_cast<u32>(params.size());
        std::vector<D3D12_DESCRIPTOR_RANGE> views, samplerRanges;
        const auto range = [](std::vector<D3D12_DESCRIPTOR_RANGE>& to, D3D12_DESCRIPTOR_RANGE_TYPE type, u32 number, u32 at) {
            if (!to.empty() && to.back().RangeType == type && to.back().BaseShaderRegister + to.back().NumDescriptors == number) ++to.back().NumDescriptors;
            else to.push_back({type, 1, number, 0, at});
        };
        key += '|';
        for (const Slot& s : (*layout)->slots) {
            D3D12_ROOT_PARAMETER p{};
            p.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
            RootSignature::Param reg;
            switch (s.binding.type) {
            case DescriptorType::UniformBuffer:
            case DescriptorType::UniformBufferDynamic:
                key += 'b';
                p.ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
                reg = {DxilRegister::Constant, constants++};
                break;
            case DescriptorType::StorageBuffer:
                key += s.binding.writes ? 'w' : 'r';
                p.ParameterType = s.binding.writes ? D3D12_ROOT_PARAMETER_TYPE_UAV : D3D12_ROOT_PARAMETER_TYPE_SRV;
                reg = s.binding.writes ? RootSignature::Param{DxilRegister::Write, writes++} : RootSignature::Param{DxilRegister::Texture, textures++};
                break;
            case DescriptorType::SampledTexture:
                key += 't';
                reg = {DxilRegister::Texture, textures++};
                range(views, D3D12_DESCRIPTOR_RANGE_TYPE_SRV, reg.number, s.index);
                break;
            case DescriptorType::StorageTexture:
                key += 'u';
                reg = {DxilRegister::Write, writes++};
                range(views, D3D12_DESCRIPTOR_RANGE_TYPE_UAV, reg.number, s.index);
                break;
            case DescriptorType::Sampler:
                key += 's';
                reg = {DxilRegister::Sampler, samplers++};
                range(samplerRanges, D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER, reg.number, s.index);
                break;
            case DescriptorType::Acceleration: // there are no rayQueries here, but the shader declares it, so its register counts
                key += 'a';
                reg = {DxilRegister::Texture, textures++};
                break;
            }
            root->all.push_back({reg.kind, reg.number});
            if (!isBuffer(s.binding.type)) continue;
            p.Descriptor.ShaderRegister = reg.number;
            set.buffers.push_back(reg);
            params.push_back(p);
        }
        const auto table = [&](std::vector<D3D12_DESCRIPTOR_RANGE>&& from) -> i32 {
            if (from.empty()) return -1;
            const auto& kept = ranges.emplace_back(std::move(from));
            D3D12_ROOT_PARAMETER p{};
            p.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
            p.DescriptorTable = {static_cast<UINT>(kept.size()), kept.data()};
            p.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
            params.push_back(p);
            return static_cast<i32>(params.size()) - 1;
        };
        set.textures = table(std::move(views));
        set.samplers = table(std::move(samplerRanges));
    }
    if (const auto it = m_roots.find(key); it != m_roots.end()) return it->second;

    D3D12_ROOT_SIGNATURE_DESC d{};
    d.NumParameters = static_cast<UINT>(params.size());
    d.pParameters = params.data();
    d.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
    ComPtr<ID3DBlob> blob, error;
    if (FAILED(D3D12SerializeRootSignature(&d, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &error)) ||
        FAILED(m_device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&root->signature)))) {
        log::error("D3D12: pipeline '{}' has bindings that don't fit: {}", name, error ? static_cast<const char*>(error->GetBufferPointer()) : "no reason given");
        return nullptr;
    }
    m_roots.emplace(std::move(key), root);
    return root;
}

bool D3D12Device::matchResources(const Shader& shader, const RootSignature& root, Pipeline& p, std::string_view name) const {
    for (const DxilResource& r : shader.info.resources) {
        if (std::ranges::find(root.all, r) == root.all.end()) {
            constexpr char kLetters[] = {'b', 't', 'u', 's'};
            log::error("D3D12: pipeline '{}': shader '{}' uses register {}{}, which its descriptor set layouts don't have. Is a buffer that it writes "
                       "marked so (DescriptorBinding::writes)?",
                       name, shader.name, kLetters[static_cast<usize>(r.kind)], r.number);
            return false;
        }
        for (usize s = 0; s < root.sets.size(); ++s)
            for (usize b = 0; b < root.sets[s].buffers.size(); ++b)
                if (root.sets[s].buffers[b].kind == r.kind && root.sets[s].buffers[b].number == r.number) p.usedBuffers[s] |= 1u << b;
    }
    return true;
}

PipelineHandle D3D12Device::createGraphicsPipeline(const GraphicsPipelineDesc& desc) {
    const Shader* vs = m_shaders.get(desc.vertexShader);
    const Shader* fs = m_shaders.get(desc.fragmentShader);
    if (!vs) {
        log::error("D3D12: pipeline '{}' has no vertex shader", desc.debugName);
        return {};
    }
    auto p = std::make_shared<Pipeline>();
    p->root = rootSignature(desc.setLayouts, desc.debugName);
    if (!p->root || !matchResources(*vs, *p->root, *p, desc.debugName) || (fs && !matchResources(*fs, *p->root, *p, desc.debugName))) return {};

    // The RHI knows a vertex's values by their location, Direct3D by their name: both are in the shader's order.
    std::vector<VertexAttribute> attributes(desc.vertexAttributes.begin(), desc.vertexAttributes.end());
    std::ranges::sort(attributes, {}, &VertexAttribute::location);
    std::vector<D3D12_INPUT_ELEMENT_DESC> inputs;
    usize next = 0;
    for (const DxilInput& in : vs->info.inputs) {
        D3D12_INPUT_ELEMENT_DESC e{};
        e.SemanticName = in.semantic.c_str();
        e.SemanticIndex = in.index;
        const bool instances = in.semantic == "AYANA_INSTANCE";
        if (instances || in.semantic == "AYANA_VERTEX") {
            (instances ? p->countsInstances : p->countsVertices) = true;
            e.Format = DXGI_FORMAT_R32_UINT;
            e.InputSlot = instances ? kCountInstances : kCountVertices;
            e.InputSlotClass = instances ? D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA : D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA;
            e.InstanceDataStepRate = instances ? 1 : 0;
        } else {
            if (next == attributes.size()) break;
            const VertexAttribute& a = attributes[next++];
            const bool each = a.bufferSlot < desc.vertexBuffers.size() && desc.vertexBuffers[a.bufferSlot].perInstance;
            e.Format = toDxgi(a.format);
            e.InputSlot = a.bufferSlot;
            e.AlignedByteOffset = a.offset;
            e.InputSlotClass = each ? D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA : D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA;
            e.InstanceDataStepRate = each ? 1 : 0;
        }
        inputs.push_back(e);
    }
    if (inputs.size() != vs->info.inputs.size() || next != attributes.size()) {
        log::error("D3D12: pipeline '{}' gives {} vertex values, and its vertex shader '{}' takes others", desc.debugName, attributes.size(), vs->name);
        return {};
    }
    for (usize i = 0; i < std::min<usize>(desc.vertexBuffers.size(), kMaxVertexBuffers); ++i) p->strides[i] = desc.vertexBuffers[i].stride;

    D3D12_GRAPHICS_PIPELINE_STATE_DESC d{};
    d.pRootSignature = p->root->signature.Get();
    d.VS = {vs->code.data(), vs->code.size()};
    if (fs) d.PS = {fs->code.data(), fs->code.size()};
    d.InputLayout = {inputs.data(), static_cast<UINT>(inputs.size())};
    switch (desc.topology) {
    case PrimitiveTopology::TriangleList:
        p->topology = D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
        d.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        break;
    case PrimitiveTopology::TriangleStrip:
        p->topology = D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP;
        d.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        break;
    case PrimitiveTopology::LineList:
        p->topology = D3D_PRIMITIVE_TOPOLOGY_LINELIST;
        d.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE;
        break;
    case PrimitiveTopology::PointList:
        p->topology = D3D_PRIMITIVE_TOPOLOGY_POINTLIST;
        d.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_POINT;
        break;
    }
    d.RasterizerState.FillMode = desc.wireframe ? D3D12_FILL_MODE_WIREFRAME : D3D12_FILL_MODE_SOLID;
    d.RasterizerState.CullMode = desc.cullMode == CullMode::None ? D3D12_CULL_MODE_NONE : desc.cullMode == CullMode::Front ? D3D12_CULL_MODE_FRONT : D3D12_CULL_MODE_BACK;
    d.RasterizerState.FrontCounterClockwise = desc.frontFace == FrontFace::CounterClockwise;
    d.RasterizerState.DepthBias = static_cast<INT>(std::lround(desc.depth.biasConstant));
    d.RasterizerState.SlopeScaledDepthBias = desc.depth.biasSlope;
    d.RasterizerState.DepthClipEnable = TRUE;
    d.RasterizerState.MultisampleEnable = desc.sampleCount == 4;
    d.DepthStencilState.DepthEnable = desc.depth.testEnable;
    d.DepthStencilState.DepthWriteMask = desc.depth.writeEnable ? D3D12_DEPTH_WRITE_MASK_ALL : D3D12_DEPTH_WRITE_MASK_ZERO;
    d.DepthStencilState.DepthFunc = toD3D(desc.depth.compare);
    d.BlendState.IndependentBlendEnable = TRUE;
    d.NumRenderTargets = static_cast<UINT>(desc.colorFormats.size());
    for (usize i = 0; i < desc.colorFormats.size(); ++i) {
        d.RTVFormats[i] = toDxgi(desc.colorFormats[i]);
        D3D12_RENDER_TARGET_BLEND_DESC& b = d.BlendState.RenderTarget[i];
        b.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        if (i >= desc.blend.size() || !desc.blend[i].enable) continue;
        const BlendState& s = desc.blend[i];
        b.BlendEnable = TRUE;
        b.SrcBlend = toD3D(s.srcColor);
        b.DestBlend = toD3D(s.dstColor);
        b.BlendOp = s.colorOp == BlendOp::Add ? D3D12_BLEND_OP_ADD : D3D12_BLEND_OP_SUBTRACT;
        b.SrcBlendAlpha = toD3D(s.srcAlpha);
        b.DestBlendAlpha = toD3D(s.dstAlpha);
        b.BlendOpAlpha = s.alphaOp == BlendOp::Add ? D3D12_BLEND_OP_ADD : D3D12_BLEND_OP_SUBTRACT;
    }
    d.DSVFormat = toDxgi(desc.depthFormat);
    d.SampleMask = UINT_MAX;
    d.SampleDesc.Count = desc.sampleCount == 4 ? 4 : 1;
    if (const HRESULT hr = m_device->CreateGraphicsPipelineState(&d, IID_PPV_ARGS(&p->state)); FAILED(hr)) {
        readMessages();
        log::error("D3D12: pipeline '{}' failed (0x{:08x})", desc.debugName, static_cast<u32>(hr));
        return {};
    }
    return m_pipelines.add(std::move(p));
}

PipelineHandle D3D12Device::createComputePipeline(const ComputePipelineDesc& desc) {
    const Shader* shader = m_shaders.get(desc.shader);
    if (!shader) {
        log::error("D3D12: pipeline '{}' has no shader", desc.debugName);
        return {};
    }
    auto p = std::make_shared<Pipeline>();
    p->compute = true;
    p->root = rootSignature(desc.setLayouts, desc.debugName);
    if (!p->root || !matchResources(*shader, *p->root, *p, desc.debugName)) return {};
    D3D12_COMPUTE_PIPELINE_STATE_DESC d{};
    d.pRootSignature = p->root->signature.Get();
    d.CS = {shader->code.data(), shader->code.size()};
    if (const HRESULT hr = m_device->CreateComputePipelineState(&d, IID_PPV_ARGS(&p->state)); FAILED(hr)) {
        readMessages();
        log::error("D3D12: pipeline '{}' failed (0x{:08x})", desc.debugName, static_cast<u32>(hr));
        return {};
    }
    return m_pipelines.add(std::move(p));
}

ID3D12PipelineState* D3D12Device::depthResolve(Format to, bool furthest) {
    auto& made = m_depthResolve.states[{to, furthest}];
    if (made) return made.Get();
    if (!m_depthResolve.root) {
        const D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0, 0, 0};
        D3D12_ROOT_PARAMETER param{};
        param.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        param.DescriptorTable = {1, &range};
        D3D12_ROOT_SIGNATURE_DESC rd{};
        rd.NumParameters = 1;
        rd.pParameters = &param;
        ComPtr<ID3DBlob> blob, error;
        if (!check(D3D12SerializeRootSignature(&rd, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &error), "the depth resolve's root signature") ||
            !check(m_device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&m_depthResolve.root)), "CreateRootSignature"))
            return nullptr;
    }
    const auto pack = shaders::depth_resolve::codes().dxil;
    const auto vs = findEntry(pack, "vsResolve"), fs = findEntry(pack, furthest ? "fsFurthest" : "fsFirst");
    D3D12_GRAPHICS_PIPELINE_STATE_DESC d{};
    d.pRootSignature = m_depthResolve.root.Get();
    d.VS = {vs.data(), vs.size()};
    d.PS = {fs.data(), fs.size()};
    d.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    d.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    d.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    d.DepthStencilState.DepthEnable = TRUE;
    d.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
    d.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_ALWAYS;
    d.DSVFormat = toDxgi(to);
    d.SampleMask = UINT_MAX;
    d.SampleDesc.Count = 1;
    check(m_device->CreateGraphicsPipelineState(&d, IID_PPV_ARGS(&made)), "the depth resolve's pipeline");
    return made.Get();
}

// --- Destruction: once the GPU is done with it ----------------------------------------------------

void D3D12Device::destroy(BufferHandle h) {
    if (!m_buffers.get(h)) return;
    defer([b = std::make_shared<Buffer>(m_buffers.take(h))] {});
}
void D3D12Device::destroy(TextureHandle h) {
    if (!m_textures.get(h)) return;
    defer([this, t = std::make_shared<Texture>(m_textures.take(h))] { freeViews(*t); });
}
void D3D12Device::destroy(SamplerHandle h) {
    if (m_samplers.get(h)) m_samplers.take(h); // tables keep their copy
}
void D3D12Device::destroy(ShaderHandle h) {
    if (m_shaders.get(h)) m_shaders.take(h); // only used at pipeline creation
}
void D3D12Device::destroy(PipelineHandle h) {
    if (!m_pipelines.get(h)) return;
    defer([p = m_pipelines.take(h)] {});
}
void D3D12Device::destroy(DescriptorSetLayoutHandle h) {
    if (m_setLayouts.get(h)) m_setLayouts.take(h); // its sets and pipelines hold on to it
}
void D3D12Device::destroy(DescriptorSetHandle h) {
    if (!m_sets.get(h)) return;
    const DescriptorSet s = m_sets.take(h);
    if (s.layout->textures > 0) defer([this, first = s.textures, n = s.layout->textures] { m_views.free(first, n); });
}

// --- Frames ------------------------------------------------------------------------------------

void D3D12Device::beginFrame() {
    ++m_frameNumber;
    m_frameIndex = static_cast<u32>(m_frameNumber % kMaxFramesInFlight);
    Frame& f = m_frames[m_frameIndex];
    wait(f.done);
    std::vector<std::function<void()>> dead;
    dead.swap(m_deletion[m_frameIndex]); // this slot's previous frame has finished
    for (auto& fn : dead) fn();
    for (usize i = 0; i < f.used; ++i) f.allocators[i]->Reset();
    f.used = 0;
    m_usedLists = 0;
    readTimings(f);
    f.timed = timingsSupported() && (m_timingsOn || m_frameNumber < m_timedUntil) ? m_frameNumber : 0;
}

void D3D12Device::endFrame() {
    if (FAILED(m_queue->Signal(m_fence.Get(), ++m_fenceValue))) explainRemoval();
    m_frames[m_frameIndex].done = m_fenceValue;
    readMessages();
}

CommandList* D3D12Device::beginCommandList() {
    Frame& f = m_frames[m_frameIndex];
    if (f.used == f.allocators.size()) {
        ComPtr<ID3D12CommandAllocator> a;
        AYANA_VERIFY(check(m_device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&a)), "CreateCommandAllocator"), "no memory for commands");
        f.allocators.push_back(std::move(a));
    }
    if (m_usedLists == m_lists.size()) m_lists.push_back(std::make_unique<D3D12CommandList>(*this));
    D3D12CommandList* list = m_lists[m_usedLists++].get();
    AYANA_VERIFY(list->begin(f.allocators[f.used++].Get(), ++m_listNumber), "a command list couldn't be started");
    return list;
}

void D3D12Device::submit(CommandList* list, const SubmitDesc& desc) {
    auto* dl = static_cast<D3D12CommandList*>(list);
    auto* swap = static_cast<D3D12Swapchain*>(desc.present);
    Texture* image = swap ? texture(swap->currentImage()) : nullptr;
    if (image) dl->transition(*image, D3D12_RESOURCE_STATE_PRESENT);
    if (check(dl->handle()->Close(), "recording the frame")) {
        ID3D12CommandList* lists[] = {dl->handle()};
        m_queue->ExecuteCommandLists(1, lists);
    }
    readMessages();
    if (image) swap->present();
}

void D3D12Device::setTimings(bool on) {
    m_timingsOn = on && timingsSupported();
    if (m_timingsOn) makeTimings();
}

void D3D12Device::timeNextFrames() {
    m_timedUntil = m_frameNumber + 8;
    if (timingsSupported() && !m_frames[0].queries) makeTimings();
}

void D3D12Device::makeTimings() {
    for (Frame& f : m_frames) {
        if (f.queries) continue;
        D3D12_QUERY_HEAP_DESC qd{};
        qd.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
        qd.Count = kTimedPasses * 2;
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_READBACK;
        const D3D12_RESOURCE_DESC rd = bufferDesc(u64{kTimedPasses} * 2 * sizeof(u64));
        if (FAILED(m_device->CreateQueryHeap(&qd, IID_PPV_ARGS(&f.queries))) ||
            FAILED(m_device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&f.ticks)))) {
            log::warn("D3D12: no GPU timings: there's no memory for them");
            f.queries.Reset();
            m_ticksPerSecond = 0;
            m_timingsOn = false;
            return;
        }
    }
}

bool D3D12Device::timePassStart(ID3D12GraphicsCommandList* cmd, std::string_view name) {
    Frame& f = m_frames[m_frameIndex];
    if (f.timed == 0 || f.passes.size() == kTimedPasses) return false;
    cmd->EndQuery(f.queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, static_cast<UINT>(f.passes.size()) * 2);
    f.passes.emplace_back(name.empty() ? "(unnamed)" : name);
    return true;
}

void D3D12Device::timePassEnd(ID3D12GraphicsCommandList* cmd) {
    Frame& f = m_frames[m_frameIndex];
    const UINT first = static_cast<UINT>(f.passes.size() - 1) * 2;
    cmd->EndQuery(f.queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, first + 1);
    cmd->ResolveQueryData(f.queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, first, 2, f.ticks.Get(), u64{first} * sizeof(u64));
}

// The GPU has finished the frame that last used this slot.
void D3D12Device::readTimings(Frame& f) {
    if (f.timed == 0 || f.passes.empty()) return;
    const usize count = f.passes.size() * 2;
    const D3D12_RANGE read{0, count * sizeof(u64)}, none{0, 0};
    void* mapped = nullptr;
    if (SUCCEEDED(f.ticks->Map(0, &read, &mapped))) {
        std::vector<u64> ticks(count);
        std::memcpy(ticks.data(), mapped, count * sizeof(u64));
        f.ticks->Unmap(0, &none);
        const auto ms = [&](u64 from, u64 to) { return to > from ? static_cast<f64>(to - from) * 1000.0 / static_cast<f64>(m_ticksPerSecond) : 0.0; };
        m_gpuTimes.frame = f.timed;
        m_gpuTimes.passes.clear();
        m_gpuTimes.totalMs = 0.0;
        for (usize i = 0; i < f.passes.size(); ++i) {
            m_gpuTimes.passes.push_back({std::move(f.passes[i]), ms(ticks[i * 2], ticks[i * 2 + 1])});
            m_gpuTimes.totalMs = std::max(m_gpuTimes.totalMs, ms(ticks[0], ticks[i * 2 + 1]));
        }
        u64 end = 0;
        for (usize i = 0; i < f.passes.size(); ++i) end = std::max(end, ticks[i * 2 + 1]);
        m_gpuTimes.busyMs = ms(std::max(ticks[0], m_lastEnd), end);
        m_lastEnd = std::max(m_lastEnd, end);
    }
    f.passes.clear();
}

GpuMemory D3D12Device::memory() {
    GpuMemory out;
    m_buffers.forEach([&](Buffer& b) {
        ++out.buffers;
        out.bufferBytes += b.allocation ? b.allocation->GetSize() : b.bytes;
    });
    m_textures.forEach([&](Texture& t) {
        if (!t.allocation) return; // the window's images aren't ours
        ++out.textures;
        out.textureBytes += t.allocation->GetSize();
    });
    D3D12MA::Budget local{}, shared{};
    m_allocator->GetBudget(&local, &shared);
    out.heapBytes = local.Stats.BlockBytes + shared.Stats.BlockBytes;
    out.budgetBytes = local.BudgetBytes;
    return out;
}

// --- Swapchain -----------------------------------------------------------------------------------

std::unique_ptr<Swapchain> D3D12Device::createSwapchain(const SwapchainDesc& desc) {
    if (desc.surface.kind != platform::SurfaceKind::Win32Window) {
        log::error("D3D12: this isn't a Windows window");
        return nullptr;
    }
    DXGI_SWAP_CHAIN_DESC1 d{};
    d.Width = std::max(desc.width, 1u);
    d.Height = std::max(desc.height, 1u);
    d.Format = desc.format == Format::BGRA8UnormSrgb ? DXGI_FORMAT_B8G8R8A8_UNORM : toDxgi(desc.format); // sRGB is up to the views
    d.SampleDesc.Count = 1;
    d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    d.BufferCount = kMaxFramesInFlight;
    d.Scaling = DXGI_SCALING_NONE;
    d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    d.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
    d.Flags = m_tearing ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0u;
    const HWND window = static_cast<HWND>(desc.surface.handle);
    ComPtr<IDXGISwapChain1> made;
    ComPtr<IDXGISwapChain3> swapchain;
    if (!check(m_factory->CreateSwapChainForHwnd(m_queue.Get(), window, &d, nullptr, nullptr, &made), "CreateSwapChainForHwnd") ||
        !check(made.As(&swapchain), "IDXGISwapChain3"))
        return nullptr;
    m_factory->MakeWindowAssociation(window, DXGI_MWA_NO_ALT_ENTER); // full screen is the window's business (platform::Window)
    return std::make_unique<D3D12Swapchain>(*this, std::move(swapchain), desc, m_tearing);
}

D3D12Swapchain::D3D12Swapchain(D3D12Device& device, ComPtr<IDXGISwapChain3> swapchain, const SwapchainDesc& desc, bool tearing)
    : m_device(device), m_swapchain(std::move(swapchain)), m_format(desc.format), m_vsync(desc.vsync), m_tearing(tearing),
      m_width(std::max(desc.width, 1u)), m_height(std::max(desc.height, 1u)) {
    takeImages();
}

D3D12Swapchain::~D3D12Swapchain() {
    m_device.waitIdle();
    dropImages();
}

void D3D12Swapchain::takeImages() {
    for (u32 i = 0; i < kMaxFramesInFlight; ++i) {
        Texture t;
        if (!check(m_swapchain->GetBuffer(i, IID_PPV_ARGS(&t.resource)), "the window's images")) return;
        t.desc = {.width = m_width, .height = m_height, .format = m_format, .usage = TextureUsage::RenderTarget | TextureUsage::CopySrc};
        m_images.push_back(m_device.addTexture(std::move(t)));
    }
}

void D3D12Swapchain::dropImages() {
    for (const TextureHandle h : m_images) m_device.dropTexture(h);
    m_images.clear();
    m_current = {};
}

void D3D12Swapchain::resize(u32 width, u32 height) {
    if (width == 0 || height == 0 || (width == m_width && height == m_height)) return;
    m_width = width;
    m_height = height;
    m_dirty = true; // at the next acquire
}

TextureHandle D3D12Swapchain::acquireNextImage() {
    m_current = {};
    if (m_dirty) {
        m_device.waitIdle();
        dropImages();
        if (!check(m_swapchain->ResizeBuffers(kMaxFramesInFlight, m_width, m_height, DXGI_FORMAT_UNKNOWN, m_tearing ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0u),
                   "ResizeBuffers")) {
            m_device.explainRemoval();
            return {};
        }
        takeImages();
        m_dirty = false;
    }
    const u32 i = m_swapchain->GetCurrentBackBufferIndex();
    if (i >= m_images.size()) return {};
    return m_current = m_images[i];
}

void D3D12Swapchain::present() {
    const HRESULT hr = m_swapchain->Present(m_vsync ? 1 : 0, !m_vsync && m_tearing ? DXGI_PRESENT_ALLOW_TEARING : 0);
    if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) m_device.explainRemoval();
    m_current = {};
}

// --- Command list: states --------------------------------------------------------------------------

bool D3D12CommandList::begin(ID3D12CommandAllocator* allocator, u64 number) {
    if (!m_cmd) {
        if (!check(m_device.d3d()->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator, nullptr, IID_PPV_ARGS(&m_cmd)), "CreateCommandList")) return false;
    } else if (!check(m_cmd->Reset(allocator, nullptr), "starting a command list")) {
        return false;
    }
    m_number = number;
    m_barriers.clear();
    m_pipeline = nullptr;
    m_root = nullptr;
    m_sets = {};
    m_vertices = {};
    m_indices = {};
    m_inPass = m_inCompute = false;
    m_vertexDirty = m_statesDirty = true;
    ID3D12DescriptorHeap* heaps[] = {m_device.views().heap(), m_device.samplerHeap().heap()};
    m_cmd->SetDescriptorHeaps(2, heaps);
    return true;
}

void D3D12CommandList::transition(Texture& t, D3D12_RESOURCE_STATES to) {
    if (t.state == to) return;
    AYANA_VERIFY(!m_inPass, "a texture's state changes inside a render pass");
    m_barriers.push_back(barrierOf(t.resource.Get(), t.state, to));
    t.state = to;
    flushBarriers();
}

void D3D12CommandList::need(Buffer& b, D3D12_RESOURCE_STATES to) {
    if (b.fixed) return;
    if (b.list != m_number) {
        b.list = m_number;
        b.state = D3D12_RESOURCE_STATE_COMMON;
        b.promoted = true;
    }
    const bool reads = !isWrite(b.state);
    if (b.state != D3D12_RESOURCE_STATE_COMMON && (b.state & to) == to) return;
    if (!isWrite(to) && reads) {
        // One more way to read it, besides those it's in already.
        const D3D12_RESOURCE_STATES all = b.state | to;
        if (!b.promoted) m_barriers.push_back(barrierOf(b.resource.Get(), b.state, all));
        b.state = all;
    } else if (b.state == D3D12_RESOURCE_STATE_COMMON) {
        b.state = to; // its first use
    } else {
        m_barriers.push_back(barrierOf(b.resource.Get(), b.state, to));
        b.state = to;
        b.promoted = false;
    }
}

void D3D12CommandList::flushBarriers() {
    if (m_barriers.empty()) return;
    m_cmd->ResourceBarrier(static_cast<UINT>(m_barriers.size()), m_barriers.data());
    m_barriers.clear();
}

void D3D12CommandList::writesDone() {
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV; // of every resource
    m_barriers.push_back(b);
}

// --- Command list: passes ----------------------------------------------------------------------------

void D3D12CommandList::beginRenderPass(const RenderPassDesc& desc) {
    AYANA_VERIFY(!m_inPass && !m_inCompute, "a pass is already open");
    std::array<D3D12_CPU_DESCRIPTOR_HANDLE, kMaxColorAttachments> colors{};
    u32 width = 0, height = 0;
    m_passTargets.clear();
    m_resolves.clear();
    m_passHasDebugGroup = !desc.debugName.empty();
    if (m_passHasDebugGroup) pushDebugGroup(desc.debugName);
    m_passTimed = m_device.timePassStart(m_cmd.Get(), desc.debugName);
    UINT count = 0;
    for (const ColorAttachment& c : desc.colors) {
        Texture* t = m_device.texture(c.texture);
        if (!t) continue;
        transition(*t, D3D12_RESOURCE_STATE_RENDER_TARGET);
        colors[count] = m_device.attachmentView(*t, c.mip, c.layer);
        if (c.load == LoadOp::Clear) {
            const float clear[] = {c.clear.r, c.clear.g, c.clear.b, c.clear.a};
            m_cmd->ClearRenderTargetView(colors[count], clear, 0, nullptr);
        }
        ++count;
        width = mipSize(t->desc.width, c.mip);
        height = mipSize(t->desc.height, c.mip);
        m_passTargets.push_back(c.texture);
        if (m_device.texture(c.resolve)) {
            m_resolves.push_back({.from = c.texture, .to = c.resolve});
            m_passTargets.push_back(c.resolve);
        }
    }
    D3D12_CPU_DESCRIPTOR_HANDLE depth{};
    Texture* d = m_device.texture(desc.depth.texture);
    if (d) {
        transition(*d, D3D12_RESOURCE_STATE_DEPTH_WRITE);
        depth = m_device.attachmentView(*d, desc.depth.mip, desc.depth.layer);
        if (desc.depth.load == LoadOp::Clear) {
            const D3D12_CLEAR_FLAGS both = d->desc.format == Format::D32FloatS8Uint ? D3D12_CLEAR_FLAG_DEPTH | D3D12_CLEAR_FLAG_STENCIL : D3D12_CLEAR_FLAG_DEPTH;
            m_cmd->ClearDepthStencilView(depth, both, desc.depth.clearDepth, 0, 0, nullptr);
        }
        if (desc.depth.store == StoreOp::Store) m_passTargets.push_back(desc.depth.texture);
        if (m_device.texture(desc.depth.resolve)) {
            m_resolves.push_back({.from = desc.depth.texture, .to = desc.depth.resolve, .depth = true, .furthest = desc.depth.resolveFurthest});
            m_passTargets.push_back(desc.depth.resolve);
        }
        if (width == 0) {
            width = mipSize(d->desc.width, desc.depth.mip);
            height = mipSize(d->desc.height, desc.depth.mip);
        }
    }
    m_cmd->OMSetRenderTargets(count, colors.data(), FALSE, d ? &depth : nullptr);
    m_inPass = true;
    m_statesDirty = true;
    // The full target as viewport and scissor, as in the other backends.
    setViewport({0.0f, 0.0f, static_cast<f32>(width), static_cast<f32>(height), 0.0f, 1.0f});
    setScissor({0, 0, width, height});
}

void D3D12CommandList::endRenderPass() {
    m_inPass = false;
    for (const Resolve& r : m_resolves) {
        if (r.depth) {
            resolveDepth(r);
            continue;
        }
        Texture *from = m_device.texture(r.from), *to = m_device.texture(r.to);
        transition(*from, D3D12_RESOURCE_STATE_RESOLVE_SOURCE);
        transition(*to, D3D12_RESOURCE_STATE_RESOLVE_DEST);
        m_cmd->ResolveSubresource(to->resource.Get(), 0, from->resource.Get(), 0, toDxgi(to->desc.format));
    }
    if (m_passTimed) m_device.timePassEnd(m_cmd.Get());
    if (m_passHasDebugGroup) popDebugGroup();
    // Attachments that can be sampled are ready for it right away.
    for (const TextureHandle h : m_passTargets)
        if (Texture* t = m_device.texture(h); t && any(t->desc.usage & TextureUsage::Sampled)) transition(*t, kShaderRead);
    m_passTargets.clear();
}

// Direct3D resolves depths only on GPUs with programmable sample positions, so a triangle over the whole picture does it.
void D3D12CommandList::resolveDepth(const Resolve& r) {
    Texture *from = m_device.texture(r.from), *to = m_device.texture(r.to);
    ID3D12PipelineState* state = m_device.depthResolve(to->desc.format, r.furthest);
    GpuDescriptors& views = m_device.views();
    const u32 view = views.allocate(1);
    if (!state || view == GpuDescriptors::kNone) return;
    m_device.defer([&views, view] { views.free(view, 1); });
    transition(*from, kShaderRead);
    transition(*to, D3D12_RESOURCE_STATE_DEPTH_WRITE);
    D3D12_SHADER_RESOURCE_VIEW_DESC d{};
    d.Format = shaderFormat(from->desc.format);
    d.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DMS;
    d.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    m_device.d3d()->CreateShaderResourceView(from->resource.Get(), &d, views.cpu(view));
    const D3D12_CPU_DESCRIPTOR_HANDLE depth = m_device.attachmentView(*to, 0, 0);
    m_cmd->OMSetRenderTargets(0, nullptr, FALSE, &depth);
    setViewport({0.0f, 0.0f, static_cast<f32>(to->desc.width), static_cast<f32>(to->desc.height), 0.0f, 1.0f});
    setScissor({0, 0, to->desc.width, to->desc.height});
    m_cmd->SetGraphicsRootSignature(m_device.depthResolveRoot());
    m_cmd->SetPipelineState(state);
    m_cmd->SetGraphicsRootDescriptorTable(0, views.gpu(view));
    m_cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    m_cmd->DrawInstanced(3, 1, 0, 0);
    m_pipeline = nullptr; // it has to be set again
    m_root = nullptr;
}

void D3D12CommandList::beginComputePass(std::string_view debugName) {
    AYANA_VERIFY(!m_inPass && !m_inCompute, "a pass is already open");
    m_passHasDebugGroup = !debugName.empty();
    if (m_passHasDebugGroup) pushDebugGroup(debugName);
    writesDone();
    m_passTimed = m_device.timePassStart(m_cmd.Get(), debugName);
    m_inCompute = true;
    m_statesDirty = true;
}

void D3D12CommandList::endComputePass() {
    AYANA_VERIFY(m_inCompute, "no compute pass open");
    m_inCompute = false;
    writesDone();
    flushBarriers();
    if (m_passTimed) m_device.timePassEnd(m_cmd.Get());
    if (m_passHasDebugGroup) popDebugGroup();
}

// --- Command list: draws -----------------------------------------------------------------------------

void D3D12CommandList::setPipeline(PipelineHandle h) {
    const Pipeline* p = m_device.pipeline(h);
    AYANA_VERIFY(p, "invalid pipeline");
    AYANA_VERIFY(p->compute == m_inCompute, "the pipeline isn't for this kind of pass");
    if (p == m_pipeline) return;
    const bool kindChanged = !m_pipeline || m_pipeline->compute != p->compute;
    m_pipeline = p;
    m_cmd->SetPipelineState(p->state.Get());
    if (!p->compute) m_cmd->IASetPrimitiveTopology(p->topology);
    m_vertexDirty = m_statesDirty = true;
    if (p->root.get() == m_root && !kindChanged) return;
    m_root = p->root.get();
    if (p->compute) m_cmd->SetComputeRootSignature(m_root->signature.Get());
    else m_cmd->SetGraphicsRootSignature(m_root->signature.Get());
    for (BoundSet& s : m_sets) s.dirty = true; // another root signature forgets what was bound
}

void D3D12CommandList::setViewport(const Viewport& v) {
    const D3D12_VIEWPORT vp{v.x, v.y, v.width, v.height, v.minDepth, v.maxDepth};
    m_cmd->RSSetViewports(1, &vp);
}

void D3D12CommandList::setScissor(const Rect& r) {
    const i32 x = std::max(0, r.x), y = std::max(0, r.y);
    const D3D12_RECT rect{x, y, x + static_cast<LONG>(r.width), y + static_cast<LONG>(r.height)};
    m_cmd->RSSetScissorRects(1, &rect);
}

void D3D12CommandList::setVertexBuffer(u32 slot, BufferHandle h, u64 offset) {
    AYANA_VERIFY(slot < kMaxVertexBuffers, "vertex buffer slot out of range");
    m_vertices[slot] = {h, offset};
    m_vertexDirty = m_statesDirty = true;
}

void D3D12CommandList::setIndexBuffer(BufferHandle h, IndexType type, u64 offset) {
    Buffer* b = m_device.buffer(h);
    if (!b) return;
    m_indices = {h, offset};
    m_indexType = type;
    m_statesDirty = true;
    const D3D12_INDEX_BUFFER_VIEW view{b->resource->GetGPUVirtualAddress() + offset, static_cast<UINT>(b->bytes - offset),
                                       type == IndexType::U16 ? DXGI_FORMAT_R16_UINT : DXGI_FORMAT_R32_UINT};
    m_cmd->IASetIndexBuffer(&view);
}

void D3D12CommandList::bindDescriptorSet(u32 setIndex, DescriptorSetHandle set, std::span<const u32> offsets) {
    AYANA_VERIFY(setIndex < kMaxDescriptorSets, "descriptor set index out of range");
    BoundSet& b = m_sets[setIndex];
    b.set = set;
    b.offsets = {};
    std::copy_n(offsets.begin(), std::min<usize>(offsets.size(), b.offsets.size()), b.offsets.begin());
    b.dirty = true;
}

void D3D12CommandList::flush(u64 numbers) {
    if (!m_pipeline) return;
    const bool compute = m_pipeline->compute;
    const usize setCount = m_pipeline->root->sets.size(); // a set bound higher up is another pipeline's
    for (usize i = 0; i < setCount; ++i) {
        BoundSet& bound = m_sets[i];
        if (!bound.dirty) continue;
        const DescriptorSet* s = m_device.descriptorSet(bound.set);
        const RootSignature::Set& root = m_pipeline->root->sets[i];
        if (!s || !s->layout->sameAs(*root.layout)) continue; // left by an earlier pipeline, at a place that this one's shaders don't read
        u32 dynamic = 0;
        for (const Slot& slot : root.layout->slots) {
            if (!isBuffer(slot.binding.type)) continue;
            const u32 offset = slot.binding.type == DescriptorType::UniformBufferDynamic ? bound.offsets[dynamic++] : 0;
            const Buffer* b = m_device.buffer(s->buffers[slot.index].buffer);
            if (!b) continue;
            const D3D12_GPU_VIRTUAL_ADDRESS at = b->resource->GetGPUVirtualAddress() + s->buffers[slot.index].offset + offset;
            const UINT param = root.firstBuffer + slot.index;
            switch (root.buffers[slot.index].kind) {
            case DxilRegister::Constant: compute ? m_cmd->SetComputeRootConstantBufferView(param, at) : m_cmd->SetGraphicsRootConstantBufferView(param, at); break;
            case DxilRegister::Write:
                // A buffer the CPU writes can't be written by shaders: only a mistake asks for it, and it would stop the GPU.
                if (b->fixed) break;
                compute ? m_cmd->SetComputeRootUnorderedAccessView(param, at) : m_cmd->SetGraphicsRootUnorderedAccessView(param, at);
                break;
            default: compute ? m_cmd->SetComputeRootShaderResourceView(param, at) : m_cmd->SetGraphicsRootShaderResourceView(param, at); break;
            }
        }
        const auto table = [&](i32 param, D3D12_GPU_DESCRIPTOR_HANDLE at) {
            if (param < 0) return;
            if (compute) m_cmd->SetComputeRootDescriptorTable(static_cast<UINT>(param), at);
            else m_cmd->SetGraphicsRootDescriptorTable(static_cast<UINT>(param), at);
        };
        if (root.textures >= 0) table(root.textures, m_device.views().gpu(s->textures));
        if (root.samplers >= 0) table(root.samplers, m_device.samplerHeap().gpu(s->samplerTable));
        bound.dirty = false;
        m_statesDirty = true;
    }

    if (!compute && m_vertexDirty) {
        std::array<D3D12_VERTEX_BUFFER_VIEW, kMaxVertexBuffers> views{};
        for (u32 i = 0; i < kMaxVertexBuffers; ++i) {
            const Buffer* b = m_pipeline->strides[i] ? m_device.buffer(m_vertices[i].buffer) : nullptr;
            if (b) views[i] = {b->resource->GetGPUVirtualAddress() + m_vertices[i].offset, static_cast<UINT>(b->bytes - m_vertices[i].offset), m_pipeline->strides[i]};
        }
        m_cmd->IASetVertexBuffers(0, kMaxVertexBuffers, views.data());
        m_vertexDirty = false;
    }
    if (m_pipeline->countsVertices || m_pipeline->countsInstances) {
        const Buffer& b = m_device.numbers(numbers);
        const D3D12_VERTEX_BUFFER_VIEW view{b.resource->GetGPUVirtualAddress(), static_cast<UINT>(b.bytes), sizeof(u32)};
        const D3D12_VERTEX_BUFFER_VIEW both[] = {view, view};
        static_assert(kCountInstances == kCountVertices + 1);
        m_cmd->IASetVertexBuffers(kCountVertices, 2, both);
    }

    if (m_statesDirty) {
        for (usize i = 0; i < setCount; ++i) {
            const DescriptorSet* s = m_device.descriptorSet(m_sets[i].set);
            const RootSignature::Set& root = m_pipeline->root->sets[i];
            if (!s || !s->layout->sameAs(*root.layout)) continue;
            for (usize b = 0; b < root.buffers.size(); ++b) {
                Buffer* buffer = m_pipeline->usedBuffers[i] & (1u << b) ? m_device.buffer(s->buffers[b].buffer) : nullptr;
                if (!buffer) continue;
                const DxilRegister kind = root.buffers[b].kind;
                need(*buffer, kind == DxilRegister::Constant ? D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER
                              : kind == DxilRegister::Write  ? D3D12_RESOURCE_STATE_UNORDERED_ACCESS
                                                             : kShaderRead);
            }
        }
        if (!compute) {
            for (u32 i = 0; i < kMaxVertexBuffers; ++i)
                if (Buffer* b = m_pipeline->strides[i] ? m_device.buffer(m_vertices[i].buffer) : nullptr) need(*b, D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER);
            if (Buffer* b = m_device.buffer(m_indices.buffer)) need(*b, D3D12_RESOURCE_STATE_INDEX_BUFFER);
        }
        m_statesDirty = false;
    }
    flushBarriers();
}

void D3D12CommandList::dispatch(u32 x, u32 y, u32 z) {
    AYANA_VERIFY(m_inCompute && m_pipeline, "dispatch needs a compute pass and a pipeline");
    if (x == 0 || y == 0 || z == 0) return;
    flush(0);
    m_cmd->Dispatch(x, y, z);
}

void D3D12CommandList::draw(u32 vertexCount, u32 instanceCount, u32 firstVertex, u32 firstInstance) {
    flush(std::max(u64{firstVertex} + vertexCount, u64{firstInstance} + instanceCount));
    m_cmd->DrawInstanced(vertexCount, instanceCount, firstVertex, firstInstance);
}

void D3D12CommandList::drawIndexed(u32 indexCount, u32 instanceCount, u32 firstIndex, i32 vertexOffset, u32 firstInstance) {
    flush(u64{firstInstance} + instanceCount);
    m_cmd->DrawIndexedInstanced(indexCount, instanceCount, firstIndex, vertexOffset, firstInstance);
}

void D3D12CommandList::drawIndexedIndirect(BufferHandle arguments, u64 offset, u32 count, u32 instances) {
    Buffer* b = m_device.buffer(arguments);
    AYANA_VERIFY(b, "invalid buffer in drawIndexedIndirect");
    need(*b, D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT);
    flush(instances);
    m_cmd->ExecuteIndirect(m_device.drawSignature(), count, m_device.buffer(arguments)->resource.Get(), offset, nullptr, 0); // (flush may have made a buffer)
}

// --- Command list: barriers and copies ------------------------------------------------------------------

void D3D12CommandList::barrier(std::span<const TextureBarrier> textures, std::span<const BufferBarrier> buffers) {
    if (m_inPass) return; // states were prepared when the pass began
    bool written = !buffers.empty();
    for (const TextureBarrier& tb : textures)
        if (Texture* t = m_device.texture(tb.texture)) {
            const D3D12_RESOURCE_STATES to = stateFor(tb.after);
            if (t->state == to && to == D3D12_RESOURCE_STATE_UNORDERED_ACCESS) written = true;
            transition(*t, to);
        }
    if (written) writesDone();
    m_statesDirty = true;
    flushBarriers();
}

void D3D12CommandList::copyBuffer(BufferHandle src, u64 srcOffset, BufferHandle dst, u64 dstOffset, u64 size) {
    Buffer* s = m_device.buffer(src);
    Buffer* d = m_device.buffer(dst);
    AYANA_VERIFY(s && d, "invalid buffer in copyBuffer");
    AYANA_VERIFY(!m_inPass && !m_inCompute, "copyBuffer inside a pass");
    need(*s, D3D12_RESOURCE_STATE_COPY_SOURCE);
    need(*d, D3D12_RESOURCE_STATE_COPY_DEST);
    flushBarriers();
    m_cmd->CopyBufferRegion(d->resource.Get(), dstOffset, s->resource.Get(), srcOffset, size);
    m_statesDirty = true;
}

void D3D12CommandList::copyTextureToBuffer(TextureHandle src, BufferHandle dst, u64 dstOffset, u32 mip, u32 layer) {
    Texture* t = m_device.texture(src);
    Buffer* d = m_device.buffer(dst);
    AYANA_VERIFY(t && d, "invalid resource in copyTextureToBuffer");
    AYANA_VERIFY(!m_inPass && !m_inCompute, "copyTextureToBuffer inside a pass");
    AYANA_VERIFY(mip < t->desc.mipLevels && layer < t->desc.layers, "copyTextureToBuffer: no such mip level or layer");
    const D3D12_RESOURCE_STATES before = t->state;
    transition(*t, D3D12_RESOURCE_STATE_COPY_SOURCE);
    need(*d, D3D12_RESOURCE_STATE_COPY_DEST);
    flushBarriers();
    D3D12_TEXTURE_COPY_LOCATION from{}, to{};
    from.pResource = t->resource.Get();
    from.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    from.SubresourceIndex = mip + layer * t->desc.mipLevels;
    const D3D12_RESOURCE_DESC rd = t->resource->GetDesc();
    UINT64 total = 0;
    to.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    m_device.d3d()->GetCopyableFootprints(&rd, from.SubresourceIndex, 1, 0, &to.PlacedFootprint, nullptr, nullptr, &total);
    const ImageLayout tight = imageLayout(t->desc.format, mipSize(t->desc.width, mip), mipSize(t->desc.height, mip));
    if (to.PlacedFootprint.Footprint.RowPitch == tight.bytesPerRow && dstOffset % D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT == 0) {
        to.pResource = d->resource.Get();
        to.PlacedFootprint.Offset = dstOffset;
        m_cmd->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    } else if (const ComPtr<ID3D12Resource> between = m_device.scratch(total)) {
        // Direct3D wants rows aligned to 256 bytes, so they're packed after.
        to.pResource = between.Get();
        m_cmd->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
        m_barriers.push_back(barrierOf(between.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COPY_SOURCE));
        flushBarriers();
        for (u64 y = 0; y < tight.rows; ++y)
            m_cmd->CopyBufferRegion(d->resource.Get(), dstOffset + y * tight.bytesPerRow, between.Get(), y * to.PlacedFootprint.Footprint.RowPitch, tight.bytesPerRow);
    }
    if (before != D3D12_RESOURCE_STATE_COMMON) transition(*t, before);
    m_statesDirty = true;
}

void D3D12CommandList::copyBufferToTexture(BufferHandle src, u64 srcOffset, u32 bytesPerRow, TextureHandle dst, const Rect& r, u32 mip, u32 layer) {
    Buffer* s = m_device.buffer(src);
    Texture* t = m_device.texture(dst);
    AYANA_VERIFY(s && t, "invalid resource in copyBufferToTexture");
    AYANA_VERIFY(!m_inPass && !m_inCompute, "copyBufferToTexture inside a pass");
    AYANA_VERIFY(mip < t->desc.mipLevels && layer < t->desc.layers, "copyBufferToTexture: no such mip level or layer");
    if (r.width == 0 || r.height == 0) return;
    transition(*t, D3D12_RESOURCE_STATE_COPY_DEST);
    need(*s, D3D12_RESOURCE_STATE_COPY_SOURCE);
    flushBarriers();
    const ImageLayout tight = imageLayout(t->desc.format, r.width, r.height);
    const u32 block = isCompressedFormat(t->desc.format) ? 4 : 1;
    D3D12_TEXTURE_COPY_LOCATION from{}, to{};
    to.pResource = t->resource.Get();
    to.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    to.SubresourceIndex = mip + layer * t->desc.mipLevels;
    from.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    from.PlacedFootprint.Footprint = {shaderFormat(t->desc.format), (r.width + block - 1) / block * block, (r.height + block - 1) / block * block, 1, bytesPerRow};
    if (bytesPerRow % D3D12_TEXTURE_DATA_PITCH_ALIGNMENT == 0 && srcOffset % D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT == 0) {
        from.pResource = s->resource.Get();
        from.PlacedFootprint.Offset = srcOffset;
        m_cmd->CopyTextureRegion(&to, static_cast<UINT>(r.x), static_cast<UINT>(r.y), 0, &from, nullptr);
    } else {
        const u64 pitch = (tight.bytesPerRow + D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1) & ~u64{D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1};
        if (const ComPtr<ID3D12Resource> between = m_device.scratch(pitch * tight.rows)) {
            for (u64 y = 0; y < tight.rows; ++y)
                m_cmd->CopyBufferRegion(between.Get(), y * pitch, s->resource.Get(), srcOffset + y * bytesPerRow, tight.bytesPerRow);
            m_barriers.push_back(barrierOf(between.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COPY_SOURCE));
            flushBarriers();
            from.pResource = between.Get();
            from.PlacedFootprint.Footprint.RowPitch = static_cast<UINT>(pitch);
            m_cmd->CopyTextureRegion(&to, static_cast<UINT>(r.x), static_cast<UINT>(r.y), 0, &from, nullptr);
        }
    }
    if (any(t->desc.usage & TextureUsage::Sampled)) transition(*t, kShaderRead);
    m_statesDirty = true;
}

void D3D12CommandList::pushDebugGroup(std::string_view name) {
    const std::string label(name);
    m_cmd->BeginEvent(1, label.c_str(), static_cast<UINT>(label.size() + 1)); // 1: it's ANSI text
}

void D3D12CommandList::popDebugGroup() { m_cmd->EndEvent(); }

std::unique_ptr<Device> createD3D12Device(const DeviceDesc& desc) {
    auto device = std::make_unique<D3D12Device>();
    if (!device->init(desc)) return nullptr;
    return device;
}

} // namespace
} // namespace ayana::rhi::d3d12

extern "C" void ayana_register_ayana_rhi_d3d12() {
    ayana::rhi::registerBackend({"d3d12", ayana::rhi::Backend::D3D12, ayana::platform::SurfaceKind::Win32Window, ayana::rhi::d3d12::createD3D12Device});
}
