// Metal backend for the Ayana RHI, implemented with metal-cpp.

#include "ayana/core/Assert.h"
#include "ayana/core/Log.h"
#include "ayana/rhi/Device.h"
#include "ayana/rhi/HandlePool.h"

#include <Foundation/Foundation.hpp>
#include <Metal/Metal.hpp>
#include <QuartzCore/QuartzCore.hpp>

#include <algorithm>
#include <array>
#include <cstring>
#include <memory>
#include <semaphore>
#include <string>
#include <unordered_map>
#include <vector>

namespace ayana::rhi::metal {
namespace {

// Metal argument-table layout. Slang assigns [[buffer(n)]], [[texture(n)]] and
// [[sampler(n)]] indices per resource kind in declaration order, so the
// backend assigns the same indices by walking the descriptor set layouts in
// (set, binding) order. Vertex buffers live at the top of the buffer table.
constexpr u32 kVertexBufferTop = 30; // slot s -> buffer index 30 - s

// RAII autorelease pool for code paths that create autoreleased objects.
struct ScopedPool {
    NS::AutoreleasePool* pool = NS::AutoreleasePool::alloc()->init();
    ~ScopedPool() { pool->release(); }
    ScopedPool() = default;
    ScopedPool(const ScopedPool&) = delete;
    ScopedPool& operator=(const ScopedPool&) = delete;
};

NS::String* nsString(std::string_view s) {
    return NS::String::string(std::string(s).c_str(), NS::UTF8StringEncoding);
}

MTL::PixelFormat toMtl(Format f) {
    switch (f) {
    case Format::Unknown: return MTL::PixelFormatInvalid;
    case Format::R8Unorm: return MTL::PixelFormatR8Unorm;
    case Format::RG8Unorm: return MTL::PixelFormatRG8Unorm;
    case Format::RGBA8Unorm: return MTL::PixelFormatRGBA8Unorm;
    case Format::RGBA8UnormSrgb: return MTL::PixelFormatRGBA8Unorm_sRGB;
    case Format::BGRA8Unorm: return MTL::PixelFormatBGRA8Unorm;
    case Format::BGRA8UnormSrgb: return MTL::PixelFormatBGRA8Unorm_sRGB;
    case Format::R16Float: return MTL::PixelFormatR16Float;
    case Format::RGBA16Float: return MTL::PixelFormatRGBA16Float;
    case Format::R32Float: return MTL::PixelFormatR32Float;
    case Format::RG32Float: return MTL::PixelFormatRG32Float;
    case Format::RGB32Float:
    case Format::RGBA16Uint:
    case Format::RGBA16Unorm: return MTL::PixelFormatInvalid; // vertex-only
    case Format::RGBA32Float: return MTL::PixelFormatRGBA32Float;
    case Format::R32Uint: return MTL::PixelFormatR32Uint;
    case Format::D32Float: return MTL::PixelFormatDepth32Float;
    case Format::BC7Unorm: return MTL::PixelFormatBC7_RGBAUnorm;
    case Format::BC7UnormSrgb: return MTL::PixelFormatBC7_RGBAUnorm_sRGB;
    case Format::BC5Unorm: return MTL::PixelFormatBC5_RGUnorm;
    case Format::D32FloatS8Uint: return MTL::PixelFormatDepth32Float_Stencil8;
    }
    return MTL::PixelFormatInvalid;
}

MTL::VertexFormat toMtlVertex(Format f) {
    switch (f) {
    case Format::R32Float: return MTL::VertexFormatFloat;
    case Format::RG32Float: return MTL::VertexFormatFloat2;
    case Format::RGB32Float: return MTL::VertexFormatFloat3;
    case Format::RGBA32Float: return MTL::VertexFormatFloat4;
    case Format::RGBA8Unorm: return MTL::VertexFormatUChar4Normalized;
    case Format::R32Uint: return MTL::VertexFormatUInt;
    case Format::RGBA16Uint: return MTL::VertexFormatUShort4;
    case Format::RGBA16Unorm: return MTL::VertexFormatUShort4Normalized;
    default: return MTL::VertexFormatInvalid;
    }
}

MTL::CompareFunction toMtl(CompareOp op) {
    switch (op) {
    case CompareOp::Never: return MTL::CompareFunctionNever;
    case CompareOp::Less: return MTL::CompareFunctionLess;
    case CompareOp::LessEqual: return MTL::CompareFunctionLessEqual;
    case CompareOp::Equal: return MTL::CompareFunctionEqual;
    case CompareOp::GreaterEqual: return MTL::CompareFunctionGreaterEqual;
    case CompareOp::Greater: return MTL::CompareFunctionGreater;
    case CompareOp::NotEqual: return MTL::CompareFunctionNotEqual;
    case CompareOp::Always: return MTL::CompareFunctionAlways;
    }
    return MTL::CompareFunctionAlways;
}

MTL::BlendFactor toMtl(BlendFactor f) {
    switch (f) {
    case BlendFactor::Zero: return MTL::BlendFactorZero;
    case BlendFactor::One: return MTL::BlendFactorOne;
    case BlendFactor::SrcAlpha: return MTL::BlendFactorSourceAlpha;
    case BlendFactor::OneMinusSrcAlpha: return MTL::BlendFactorOneMinusSourceAlpha;
    case BlendFactor::DstAlpha: return MTL::BlendFactorDestinationAlpha;
    case BlendFactor::OneMinusDstAlpha: return MTL::BlendFactorOneMinusDestinationAlpha;
    }
    return MTL::BlendFactorOne;
}

MTL::BlendOperation toMtl(BlendOp op) {
    return op == BlendOp::Subtract ? MTL::BlendOperationSubtract : MTL::BlendOperationAdd;
}

MTL::SamplerAddressMode toMtl(AddressMode m) {
    switch (m) {
    case AddressMode::Repeat: return MTL::SamplerAddressModeRepeat;
    case AddressMode::ClampToEdge: return MTL::SamplerAddressModeClampToEdge;
    case AddressMode::MirrorRepeat: return MTL::SamplerAddressModeMirrorRepeat;
    }
    return MTL::SamplerAddressModeRepeat;
}

MTL::PrimitiveType toMtl(PrimitiveTopology t) {
    switch (t) {
    case PrimitiveTopology::TriangleList: return MTL::PrimitiveTypeTriangle;
    case PrimitiveTopology::TriangleStrip: return MTL::PrimitiveTypeTriangleStrip;
    case PrimitiveTopology::LineList: return MTL::PrimitiveTypeLine;
    case PrimitiveTopology::PointList: return MTL::PrimitiveTypePoint;
    }
    return MTL::PrimitiveTypeTriangle;
}

enum class SlotKind : u8 { Buffer, Texture, Sampler };

SlotKind slotKind(DescriptorType t) {
    switch (t) {
    case DescriptorType::StorageTexture:
    case DescriptorType::SampledTexture: return SlotKind::Texture;
    case DescriptorType::Sampler: return SlotKind::Sampler;
    default: return SlotKind::Buffer;
    }
}

// --- Backend objects ---------------------------------------------------------------

struct Buffer {
    MTL::Buffer* buffer = nullptr;
    BufferDesc desc;
};

struct Texture {
    MTL::Texture* texture = nullptr;
    TextureDesc desc;
    bool owned = true; // false for swapchain images
    std::vector<MTL::Texture*> views; // of one level of one layer, made when first bound
};

struct Sampler {
    MTL::SamplerState* state = nullptr;
};

struct Shader {
    MTL::Library* library = nullptr;
    MTL::Function* function = nullptr;
    ShaderStage stage = ShaderStage::None;
};

struct Acceleration {
    MTL::AccelerationStructure* structure = nullptr;
    MTL::AccelerationStructureDescriptor* desc = nullptr; // what it's built from
    NS::UInteger scratchSize = 0;
    MTL::Buffer* scratch = nullptr;   // kept while it's built again and again
    MTL::Buffer* instances = nullptr; // of one of instances: a region for each frame in flight
    u32 maxInstances = 0;
    NS::Array* of = nullptr; // the structures of triangles that it was last built with
    std::vector<const MTL::Resource*> resources; // the same: a pass that traces has to name them
};

struct SetLayout {
    struct Entry {
        DescriptorBinding binding;
        u32 localIndex = 0; // index among bindings of the same SlotKind in this set
    };
    std::vector<Entry> entries; // sorted by binding
    std::array<u32, 3> counts{}; // per SlotKind
};

struct Pipeline {
    MTL::RenderPipelineState* state = nullptr;
    MTL::ComputePipelineState* compute = nullptr; // instead of `state`
    MTL::Size group{1, 1, 1};
    MTL::DepthStencilState* depthState = nullptr;
    MTL::PrimitiveType primitive = MTL::PrimitiveTypeTriangle;
    MTL::CullMode cull = MTL::CullModeBack;
    MTL::Winding winding = MTL::WindingCounterClockwise;
    MTL::TriangleFillMode fill = MTL::TriangleFillModeFill;
    float biasConstant = 0.0f, biasSlope = 0.0f;
    // Base Metal index per (set, SlotKind), for the sets this pipeline declares.
    std::array<std::array<u32, 3>, kMaxDescriptorSets> setBase{};
    u32 setCount = 0;
};

struct DescriptorSet {
    DescriptorSetLayoutHandle layout;
    std::vector<DescriptorWrite> writes; // indexed like layout entries
};

class MetalDevice;

// --- Swapchain ---------------------------------------------------------------------

class MetalSwapchain final : public Swapchain {
public:
    MetalSwapchain(MetalDevice& device, CA::MetalLayer* layer, const SwapchainDesc& desc);
    ~MetalSwapchain() override;

    void resize(u32 width, u32 height) override;
    void setVsync(bool on) override {
        m_vsync = on;
        m_layer->setDisplaySyncEnabled(on);
    }
    bool vsync() const override { return m_vsync; }
    TextureHandle acquireNextImage() override;
    Format format() const override { return m_format; }
    u32 width() const override { return m_width; }
    u32 height() const override { return m_height; }

    CA::MetalDrawable* takeDrawable() {
        CA::MetalDrawable* d = m_drawable;
        m_drawable = nullptr;
        return d;
    }

private:
    MetalDevice& m_device;
    CA::MetalLayer* m_layer;
    CA::MetalDrawable* m_drawable = nullptr;
    TextureHandle m_image;
    Format m_format;
    u32 m_width, m_height;
    bool m_vsync = true;
};

// --- Command list --------------------------------------------------------------------

class MetalCommandList final : public CommandList {
public:
    explicit MetalCommandList(MetalDevice& device) : m_device(device) {}

    void begin(MTL::CommandBuffer* cb) {
        m_cb = cb;
        m_pipeline = nullptr;
        m_sets = {};
        m_dirtySets = 0;
    }
    MTL::CommandBuffer* commandBuffer() const { return m_cb; }
    void finish() {
        endBlit();
        AYANA_ASSERT(m_render == nullptr && m_compute == nullptr, "pass still open at submit");
    }

    void beginRenderPass(const RenderPassDesc& desc) override;
    void endRenderPass() override;
    void beginComputePass(std::string_view debugName) override;
    void endComputePass() override;
    void dispatch(u32 x, u32 y, u32 z) override;
    void buildAccelerations(std::span<const AccelerationHandle> triangles) override;
    void buildInstances(AccelerationHandle of, std::span<const AccelerationInstance> instances) override;
    void drawIndexedIndirect(BufferHandle arguments, u64 offset, u32 count, u32 instances) override;
    void setPipeline(PipelineHandle pipeline) override;
    void setViewport(const Viewport& vp) override;
    void setScissor(const Rect& rect) override;
    void setVertexBuffer(u32 slot, BufferHandle buffer, u64 offset) override;
    void setIndexBuffer(BufferHandle buffer, IndexType type, u64 offset) override;
    void bindDescriptorSet(u32 setIndex, DescriptorSetHandle set, std::span<const u32> dynamicOffsets) override;
    void draw(u32 vertexCount, u32 instanceCount, u32 firstVertex, u32 firstInstance) override;
    void drawIndexed(u32 indexCount, u32 instanceCount, u32 firstIndex, i32 vertexOffset,
                     u32 firstInstance) override;
    void barrier(std::span<const TextureBarrier>, std::span<const BufferBarrier>) override {
        // Metal tracks hazards for resources created with the default
        // (tracked) hazard mode, so explicit barriers need no commands here.
        // They are kept in the API for the D3D12/Vulkan backends.
    }
    void copyBuffer(BufferHandle src, u64 srcOffset, BufferHandle dst, u64 dstOffset, u64 size) override;
    void copyTextureToBuffer(TextureHandle src, BufferHandle dst, u64 dstOffset, u32 mip, u32 layer) override;
    void copyBufferToTexture(BufferHandle src, u64 srcOffset, u32 bytesPerRow, TextureHandle dst,
                             const Rect& region, u32 mip, u32 layer) override;
    void pushDebugGroup(std::string_view name) override;
    void popDebugGroup() override;
    NativeCommandList native() const override { return {m_cb, m_render, m_passDesc}; }

private:
    MTL::BlitCommandEncoder* blit();
    void endBlit() {
        if (m_blit) {
            m_blit->endEncoding();
            m_blit = nullptr;
        }
    }
    void flushBindings();

    struct BoundSet {
        DescriptorSetHandle set;
        std::array<u32, kMaxBindingsPerSet> dynamicOffsets{};
        u32 dynamicCount = 0;
    };

    MetalDevice& m_device;
    MTL::CommandBuffer* m_cb = nullptr;
    MTL::RenderCommandEncoder* m_render = nullptr;
    MTL::ComputeCommandEncoder* m_compute = nullptr;
    MTL::RenderPassDescriptor* m_passDesc = nullptr;
    MTL::BlitCommandEncoder* m_blit = nullptr;
    Pipeline* m_pipeline = nullptr;
    MTL::Buffer* m_indexBuffer = nullptr;
    u64 m_indexOffset = 0;
    MTL::IndexType m_indexType = MTL::IndexTypeUInt16;
    std::array<BoundSet, kMaxDescriptorSets> m_sets{};
    u32 m_dirtySets = 0;
    AccelerationHandle m_traced; // whose structures the open pass has been told of
};

// --- Device --------------------------------------------------------------------------

class MetalDevice final : public Device {
public:
    explicit MetalDevice(const DeviceDesc& desc) {
        ScopedPool pool;
        m_device = MTL::CreateSystemDefaultDevice();
        AYANA_VERIFY(m_device != nullptr, "no Metal device available");
        m_queue = m_device->newCommandQueue();
        m_info.backend = Backend::Metal;
        m_info.adapterName = m_device->name()->utf8String();
        m_info.rayQueries = m_device->supportsRaytracing() && m_device->supportsRaytracingFromRender();
        if (m_device->supportsCounterSampling(MTL::CounterSamplingPointAtStageBoundary))
            if (const NS::Array* sets = m_device->counterSets())
                for (NS::UInteger i = 0; i < sets->count(); ++i)
                    if (auto* set = sets->object<MTL::CounterSet>(i); set->name()->isEqualToString(MTL::CommonCounterSetTimestamp))
                        m_timestamps = set->retain();
        log::info("RHI: Metal on {}{}", m_info.adapterName, desc.enableValidation ? " (validation)" : "");
    }

    ~MetalDevice() override {
        waitIdle();
        for (auto& q : m_deletionQueues) flush(q);
        m_buffers.forEach([](Buffer& b) { b.buffer->release(); });
        m_textures.forEach([](Texture& t) {
            for (MTL::Texture* v : t.views)
                if (v) v->release();
            if (t.owned && t.texture) t.texture->release();
        });
        m_samplers.forEach([](Sampler& s) { s.state->release(); });
        m_shaders.forEach([](Shader& s) {
            s.function->release();
            s.library->release();
        });
        m_pipelines.forEach([](Pipeline& p) {
            if (p.state) p.state->release();
            if (p.compute) p.compute->release();
            if (p.depthState) p.depthState->release();
        });
        m_accelerations.forEach([](Acceleration& a) {
            for (NS::Object* o : std::initializer_list<NS::Object*>{a.structure, a.desc, a.scratch, a.instances, a.of})
                if (o) o->release();
        });
        for (Timing& t : m_timing)
            if (t.samples) t.samples->release();
        if (m_timestamps) m_timestamps->release();
        m_queue->release();
        m_device->release();
    }

    const DeviceInfo& info() const override { return m_info; }

    // --- Resources ---
    BufferHandle createBuffer(const BufferDesc& desc) override {
        ScopedPool pool;
        const NS::UInteger size = static_cast<NS::UInteger>(desc.size);
        MTL::Buffer* buffer = nullptr;
        if (desc.memory == MemoryType::GpuOnly) {
            buffer = m_device->newBuffer(size, MTL::ResourceStorageModePrivate);
            if (desc.initialData) uploadToPrivateBuffer(buffer, desc.initialData, size);
        } else {
            buffer = m_device->newBuffer(size, MTL::ResourceStorageModeShared);
            if (desc.initialData) std::memcpy(buffer->contents(), desc.initialData, size);
        }
        if (!desc.debugName.empty()) buffer->setLabel(nsString(desc.debugName));
        Buffer b{buffer, desc};
        b.desc.initialData = nullptr;
        b.desc.debugName = {};
        return m_buffers.add(std::move(b));
    }

    bool supports(Format f) const override { return !isCompressedFormat(f) || m_device->supportsBCTextureCompression(); }

    TextureHandle createTexture(const TextureDesc& desc) override {
        if (const char* error = textureError(desc)) {
            log::error("Metal: texture '{}' ({}x{}) wasn't created: {}", desc.debugName, desc.width, desc.height, error);
            return {};
        }
        ScopedPool pool;
        MTL::TextureDescriptor* td = MTL::TextureDescriptor::texture2DDescriptor(
            toMtl(desc.format), desc.width, desc.height, desc.mipLevels > 1);
        if (desc.type == TextureType::Array2D) {
            td->setTextureType(MTL::TextureType2DArray);
            td->setArrayLength(desc.layers);
        } else if (desc.type == TextureType::Cube) {
            td->setTextureType(MTL::TextureTypeCube);
        }
        td->setMipmapLevelCount(desc.mipLevels);
        if (desc.sampleCount > 1) {
            td->setTextureType(MTL::TextureType2DMultisample);
            td->setSampleCount(desc.sampleCount);
        }
        MTL::TextureUsage usage = MTL::TextureUsageUnknown;
        if (any(desc.usage & TextureUsage::Sampled)) usage |= MTL::TextureUsageShaderRead;
        if (any(desc.usage & TextureUsage::Storage)) usage |= MTL::TextureUsageShaderRead | MTL::TextureUsageShaderWrite;
        if (any(desc.usage & (TextureUsage::RenderTarget | TextureUsage::DepthStencil)))
            usage |= MTL::TextureUsageRenderTarget;
        td->setUsage(usage);
        // Unified memory: textures with initial data use shared storage so we
        // can fill them directly; everything else stays private to the GPU.
        td->setStorageMode(desc.initialData ? MTL::StorageModeShared : MTL::StorageModePrivate);
        MTL::Texture* tex = m_device->newTexture(td);
        if (!tex) {
            log::error("Metal: failed to create texture {}x{}", desc.width, desc.height);
            return {};
        }
        if (desc.initialData) {
            const auto* data = static_cast<const u8*>(desc.initialData);
            for (u32 layer = 0; layer < desc.layers; ++layer)
                for (u32 mip = 0; mip < desc.mipLevels; ++mip) {
                    const u32 w = mipSize(desc.width, mip), h = mipSize(desc.height, mip);
                    const ImageLayout rows = imageLayout(desc.format, w, h);
                    tex->replaceRegion(MTL::Region(0, 0, w, h), mip, layer, data, rows.bytesPerRow, rows.size());
                    data += rows.size();
                }
        }
        if (!desc.debugName.empty()) tex->setLabel(nsString(desc.debugName));
        Texture t{tex, desc, true};
        t.desc.initialData = nullptr;
        t.desc.debugName = {};
        return m_textures.add(std::move(t));
    }

    SamplerHandle createSampler(const SamplerDesc& desc) override {
        ScopedPool pool;
        MTL::SamplerDescriptor* sd = MTL::SamplerDescriptor::alloc()->init();
        sd->setMinFilter(desc.minFilter == Filter::Linear ? MTL::SamplerMinMagFilterLinear
                                                          : MTL::SamplerMinMagFilterNearest);
        sd->setMagFilter(desc.magFilter == Filter::Linear ? MTL::SamplerMinMagFilterLinear
                                                          : MTL::SamplerMinMagFilterNearest);
        sd->setMipFilter(desc.mipFilter == Filter::Linear ? MTL::SamplerMipFilterLinear
                                                          : MTL::SamplerMipFilterNearest);
        sd->setSAddressMode(toMtl(desc.addressU));
        sd->setTAddressMode(toMtl(desc.addressV));
        sd->setRAddressMode(toMtl(desc.addressW));
        sd->setMaxAnisotropy(desc.maxAnisotropy);
        if (desc.compareEnable) sd->setCompareFunction(toMtl(desc.compare));
        MTL::SamplerState* state = m_device->newSamplerState(sd);
        sd->release();
        return m_samplers.add(Sampler{state});
    }

    ShaderHandle createShader(const ShaderDesc& desc) override {
        ScopedPool pool;
        NS::Error* error = nullptr;
        MTL::Library* lib = nullptr;
        // The build embeds libraries when it can (D-371); a shader that the editor compiled live is source.
        const bool library = desc.format == ShaderCodeFormat::MetalLibrary || (desc.code.size() > 4 && std::memcmp(desc.code.data(), "MTLB", 4) == 0);
        if (desc.format == ShaderCodeFormat::MetalSource && !library) {
            std::string source(reinterpret_cast<const char*>(desc.code.data()), desc.code.size());
            MTL::CompileOptions* opts = MTL::CompileOptions::alloc()->init();
            opts->setLanguageVersion(MTL::LanguageVersion3_0);
            lib = m_device->newLibrary(nsString(source), opts, &error);
            opts->release();
        } else if (library && desc.format != ShaderCodeFormat::SpirV) {
            dispatch_data_t data = dispatch_data_create(desc.code.data(), desc.code.size(), nullptr,
                                                        DISPATCH_DATA_DESTRUCTOR_DEFAULT);
            lib = m_device->newLibrary(data, &error);
            dispatch_release(data);
        } else {
            log::error("Metal: unsupported shader code format for '{}'", desc.debugName);
            return {};
        }
        if (!lib) {
            log::error("Metal: shader '{}' failed to compile: {}", desc.debugName,
                       error ? error->localizedDescription()->utf8String() : "unknown error");
            return {};
        }
        MTL::Function* fn = lib->newFunction(nsString(desc.entryPoint));
        if (!fn) {
            log::error("Metal: entry point '{}' not found in shader '{}'", desc.entryPoint, desc.debugName);
            lib->release();
            return {};
        }
        return m_shaders.add(Shader{lib, fn, desc.stage});
    }

    DescriptorSetLayoutHandle createDescriptorSetLayout(const DescriptorSetLayoutDesc& desc) override {
        SetLayout layout;
        for (const DescriptorBinding& b : desc.bindings) layout.entries.push_back({b, 0});
        std::sort(layout.entries.begin(), layout.entries.end(),
                  [](const auto& a, const auto& b) { return a.binding.binding < b.binding.binding; });
        for (auto& e : layout.entries) {
            const auto kind = static_cast<usize>(slotKind(e.binding.type));
            e.localIndex = layout.counts[kind]++;
        }
        return m_setLayouts.add(std::move(layout));
    }

    DescriptorSetHandle createDescriptorSet(DescriptorSetLayoutHandle layoutHandle) override {
        const SetLayout* layout = m_setLayouts.get(layoutHandle);
        AYANA_VERIFY(layout != nullptr, "invalid descriptor set layout");
        DescriptorSet set{layoutHandle, std::vector<DescriptorWrite>(layout->entries.size())};
        return m_sets.add(std::move(set));
    }

    void updateDescriptorSet(DescriptorSetHandle handle, std::span<const DescriptorWrite> writes) override {
        DescriptorSet* set = m_sets.get(handle);
        const SetLayout* layout = set ? m_setLayouts.get(set->layout) : nullptr;
        AYANA_VERIFY(layout != nullptr, "invalid descriptor set");
        for (const DescriptorWrite& w : writes) {
            bool found = false;
            for (usize i = 0; i < layout->entries.size(); ++i) {
                if (layout->entries[i].binding.binding == w.binding) {
                    set->writes[i] = w;
                    found = true;
                }
            }
            AYANA_VERIFY(found, "descriptor write to a binding that is not in the layout");
        }
    }

    PipelineHandle createGraphicsPipeline(const GraphicsPipelineDesc& desc) override {
        ScopedPool pool;
        const Shader* vs = m_shaders.get(desc.vertexShader);
        const Shader* fs = m_shaders.get(desc.fragmentShader);
        if (!vs) {
            log::error("Metal: pipeline '{}' has no valid vertex shader", desc.debugName);
            return {};
        }
        MTL::RenderPipelineDescriptor* pd = MTL::RenderPipelineDescriptor::alloc()->init();
        pd->setVertexFunction(vs->function);
        if (fs) pd->setFragmentFunction(fs->function);
        for (usize i = 0; i < desc.colorFormats.size(); ++i) {
            auto* ca = pd->colorAttachments()->object(i);
            ca->setPixelFormat(toMtl(desc.colorFormats[i]));
            if (i < desc.blend.size() && desc.blend[i].enable) {
                const BlendState& b = desc.blend[i];
                ca->setBlendingEnabled(true);
                ca->setSourceRGBBlendFactor(toMtl(b.srcColor));
                ca->setDestinationRGBBlendFactor(toMtl(b.dstColor));
                ca->setRgbBlendOperation(toMtl(b.colorOp));
                ca->setSourceAlphaBlendFactor(toMtl(b.srcAlpha));
                ca->setDestinationAlphaBlendFactor(toMtl(b.dstAlpha));
                ca->setAlphaBlendOperation(toMtl(b.alphaOp));
            }
        }
        pd->setDepthAttachmentPixelFormat(toMtl(desc.depthFormat));
        if (desc.depthFormat == Format::D32FloatS8Uint) pd->setStencilAttachmentPixelFormat(toMtl(desc.depthFormat));
        pd->setRasterSampleCount(desc.sampleCount);
        if (!desc.debugName.empty()) pd->setLabel(nsString(desc.debugName));

        if (!desc.vertexAttributes.empty()) {
            MTL::VertexDescriptor* vd = MTL::VertexDescriptor::vertexDescriptor();
            for (const VertexAttribute& a : desc.vertexAttributes) {
                auto* attr = vd->attributes()->object(a.location);
                attr->setFormat(toMtlVertex(a.format));
                attr->setOffset(a.offset);
                attr->setBufferIndex(kVertexBufferTop - a.bufferSlot);
            }
            for (usize slot = 0; slot < desc.vertexBuffers.size(); ++slot) {
                auto* layout = vd->layouts()->object(kVertexBufferTop - slot);
                layout->setStride(desc.vertexBuffers[slot].stride);
                layout->setStepFunction(desc.vertexBuffers[slot].perInstance ? MTL::VertexStepFunctionPerInstance
                                                                            : MTL::VertexStepFunctionPerVertex);
            }
            pd->setVertexDescriptor(vd);
        }

        NS::Error* error = nullptr;
        MTL::RenderPipelineState* state = m_device->newRenderPipelineState(pd, &error);
        pd->release();
        if (!state) {
            log::error("Metal: pipeline '{}' failed: {}", desc.debugName,
                       error ? error->localizedDescription()->utf8String() : "unknown error");
            return {};
        }

        Pipeline p;
        p.state = state;
        p.primitive = toMtl(desc.topology);
        p.cull = desc.cullMode == CullMode::None    ? MTL::CullModeNone
                 : desc.cullMode == CullMode::Front ? MTL::CullModeFront
                                                    : MTL::CullModeBack;
        p.winding = desc.frontFace == FrontFace::CounterClockwise ? MTL::WindingCounterClockwise
                                                                  : MTL::WindingClockwise;
        p.fill = desc.wireframe ? MTL::TriangleFillModeLines : MTL::TriangleFillModeFill;
        p.biasConstant = desc.depth.biasConstant;
        p.biasSlope = desc.depth.biasSlope;
        if (desc.depthFormat != Format::Unknown) {
            MTL::DepthStencilDescriptor* dd = MTL::DepthStencilDescriptor::alloc()->init();
            dd->setDepthCompareFunction(desc.depth.testEnable ? toMtl(desc.depth.compare)
                                                              : MTL::CompareFunctionAlways);
            dd->setDepthWriteEnabled(desc.depth.writeEnable);
            p.depthState = m_device->newDepthStencilState(dd);
            dd->release();
        }
        placeSets(p, desc.setLayouts);
        return m_pipelines.add(std::move(p));
    }

    PipelineHandle createComputePipeline(const ComputePipelineDesc& desc) override {
        ScopedPool pool;
        const Shader* shader = m_shaders.get(desc.shader);
        if (!shader) {
            log::error("Metal: pipeline '{}' has no valid shader", desc.debugName);
            return {};
        }
        NS::Error* error = nullptr;
        Pipeline p;
        p.compute = m_device->newComputePipelineState(shader->function, &error);
        if (!p.compute) {
            log::error("Metal: pipeline '{}' failed: {}", desc.debugName, error ? error->localizedDescription()->utf8String() : "unknown error");
            return {};
        }
        p.group = MTL::Size(desc.groupX, desc.groupY, desc.groupZ);
        placeSets(p, desc.setLayouts);
        return m_pipelines.add(std::move(p));
    }

    // Where each set's bindings begin in Metal's argument tables.
    void placeSets(Pipeline& p, std::span<const DescriptorSetLayoutHandle> layouts) {
        std::array<u32, 3> running{};
        AYANA_VERIFY(layouts.size() <= kMaxDescriptorSets, "too many descriptor sets");
        p.setCount = static_cast<u32>(layouts.size());
        for (usize s = 0; s < layouts.size(); ++s) {
            p.setBase[s] = running;
            if (const SetLayout* l = m_setLayouts.get(layouts[s]))
                for (usize k = 0; k < 3; ++k) running[k] += l->counts[k];
        }
        AYANA_VERIFY(running[0] + kMaxVertexBuffers <= kVertexBufferTop + 1, "too many buffer bindings for the Metal argument table");
    }

    AccelerationHandle createAcceleration(const AccelerationDesc& desc) override {
        if (!m_info.rayQueries) return {};
        ScopedPool pool;
        Acceleration a;
        if (desc.maxInstances > 0) {
            a.maxInstances = desc.maxInstances;
            a.instances = m_device->newBuffer(desc.maxInstances * sizeof(MTL::AccelerationStructureUserIDInstanceDescriptor) * kMaxFramesInFlight,
                                              MTL::ResourceStorageModeShared);
            auto* d = MTL::InstanceAccelerationStructureDescriptor::alloc()->init();
            d->setInstanceDescriptorType(MTL::AccelerationStructureInstanceDescriptorTypeUserID);
            d->setInstanceDescriptorStride(sizeof(MTL::AccelerationStructureUserIDInstanceDescriptor));
            d->setInstanceDescriptorBuffer(a.instances);
            d->setInstanceCount(desc.maxInstances); // what it needs at most
            d->setUsage(MTL::AccelerationStructureUsagePreferFastBuild);
            a.desc = d;
        } else {
            const Buffer* vertices = m_buffers.get(desc.vertices);
            const Buffer* indices = m_buffers.get(desc.indices);
            const u32 triangles = (indices ? desc.indexCount : desc.vertexCount) / 3;
            if (!vertices || triangles == 0) {
                log::error("Metal: acceleration structure '{}' has no triangles", desc.debugName);
                return {};
            }
            auto* g = MTL::AccelerationStructureTriangleGeometryDescriptor::alloc()->init();
            g->setVertexBuffer(vertices->buffer);
            g->setVertexBufferOffset(desc.vertexOffset);
            g->setVertexStride(desc.vertexStride);
            g->setVertexFormat(MTL::AttributeFormatFloat3);
            if (indices) {
                g->setIndexBuffer(indices->buffer);
                g->setIndexBufferOffset(desc.indexOffset);
                g->setIndexType(desc.indexType == IndexType::U16 ? MTL::IndexTypeUInt16 : MTL::IndexTypeUInt32);
            }
            g->setTriangleCount(triangles);
            g->setOpaque(true); // an instance can say otherwise
            auto* d = MTL::PrimitiveAccelerationStructureDescriptor::alloc()->init();
            d->setGeometryDescriptors(NS::Array::array(g));
            d->setUsage(desc.rebuilt ? MTL::AccelerationStructureUsagePreferFastBuild : MTL::AccelerationStructureUsageNone);
            g->release();
            a.desc = d;
        }
        const MTL::AccelerationStructureSizes sizes = m_device->accelerationStructureSizes(a.desc);
        a.structure = m_device->newAccelerationStructure(sizes.accelerationStructureSize);
        a.scratchSize = std::max<NS::UInteger>(sizes.buildScratchBufferSize, 16);
        if (desc.rebuilt || desc.maxInstances > 0) a.scratch = m_device->newBuffer(a.scratchSize, MTL::ResourceStorageModePrivate);
        if (!desc.debugName.empty()) a.structure->setLabel(nsString(desc.debugName));
        return m_accelerations.add(std::move(a));
    }

    // --- Destruction (deferred) ---
    void destroy(AccelerationHandle h) override {
        if (!m_accelerations.get(h)) return;
        const Acceleration a = m_accelerations.take(h);
        for (NS::Object* o : std::initializer_list<NS::Object*>{a.structure, a.desc, a.scratch, a.instances, a.of}) defer(o);
    }
    void destroy(BufferHandle h) override { defer(m_buffers.take(h).buffer); }
    void destroy(TextureHandle h) override {
        Texture t = m_textures.take(h);
        for (MTL::Texture* v : t.views) defer(v);
        if (t.owned) defer(t.texture);
    }
    void destroy(SamplerHandle h) override { defer(m_samplers.take(h).state); }
    void destroy(ShaderHandle h) override {
        Shader s = m_shaders.take(h);
        defer(s.function);
        defer(s.library);
    }
    void destroy(PipelineHandle h) override {
        Pipeline p = m_pipelines.take(h);
        defer(p.state);
        defer(p.compute);
        if (p.depthState) defer(p.depthState);
    }
    void destroy(DescriptorSetLayoutHandle h) override { m_setLayouts.take(h); }
    void destroy(DescriptorSetHandle h) override { m_sets.take(h); }

    void* mappedPointer(BufferHandle h) override {
        Buffer* b = m_buffers.get(h);
        return (b && b->desc.memory != MemoryType::GpuOnly) ? b->buffer->contents() : nullptr;
    }
    const TextureDesc* textureDesc(TextureHandle h) const override {
        const Texture* t = m_textures.get(h);
        return t ? &t->desc : nullptr;
    }
    void* nativeTexture(TextureHandle h) const override {
        const Texture* t = m_textures.get(h);
        return t ? t->texture : nullptr;
    }
    void* nativeDevice() const override { return m_device; }

    std::unique_ptr<Swapchain> createSwapchain(const SwapchainDesc& desc) override {
        if (desc.surface.kind != platform::SurfaceKind::MetalLayer || !desc.surface.handle) {
            log::error("Metal: swapchain needs a CAMetalLayer surface");
            return nullptr;
        }
        return std::make_unique<MetalSwapchain>(*this, static_cast<CA::MetalLayer*>(desc.surface.handle), desc);
    }

    // --- Frames ---
    void beginFrame() override {
        m_frameSemaphore.acquire();
        ++m_frameNumber;
        m_frameIndex = static_cast<u32>(m_frameNumber % kMaxFramesInFlight);
        // The frame that last used this slot has completed: release its garbage.
        flush(m_deletionQueues[m_frameIndex]);
        readTimings(m_timing[m_frameIndex]);
        m_timing[m_frameIndex].frame = m_timestamps && (m_timingsOn || m_frameNumber < m_timedUntil) ? m_frameNumber : 0;
        m_framePool = NS::AutoreleasePool::alloc()->init();
        m_usedLists = 0;
    }

    void endFrame() override {
        // An empty command buffer at the end of the frame signals completion
        // of everything submitted before it (the queue executes in order).
        MTL::CommandBuffer* cb = m_queue->commandBuffer();
        cb->addCompletedHandler([this](MTL::CommandBuffer*) { m_frameSemaphore.release(); });
        cb->commit();
        if (m_framePool) {
            m_framePool->release();
            m_framePool = nullptr;
        }
    }

    u32 frameIndex() const override { return m_frameIndex; }
    u64 frameNumber() const override { return m_frameNumber; }

    bool timingsSupported() const override { return m_timestamps != nullptr; }
    void setTimings(bool on) override {
        m_timingsOn = on && m_timestamps;
        if (m_timingsOn) makeTimings();
    }
    void timeNextFrames() override {
        m_timedUntil = m_frameNumber + kAskedFrames;
        if (m_timestamps && !m_timing[0].samples) makeTimings();
    }
    void makeTimings() {
        ScopedPool pool;
        for (Timing& t : m_timing) {
            if (t.samples) continue;
            MTL::CounterSampleBufferDescriptor* d = MTL::CounterSampleBufferDescriptor::alloc()->init();
            d->setCounterSet(m_timestamps);
            d->setStorageMode(MTL::StorageModeShared);
            d->setSampleCount(kTimedPasses * 4);
            NS::Error* error = nullptr;
            t.samples = m_device->newCounterSampleBuffer(d, &error);
            d->release();
            if (!t.samples) {
                log::warn("Metal: no GPU timings: {}", error ? error->localizedDescription()->utf8String() : "unknown error");
                m_timestamps->release();
                m_timestamps = nullptr;
                m_timingsOn = false;
                return;
            }
        }
        m_device->sampleTimestamps(&m_cpuStart, &m_gpuStart);
    }
    const GpuFrameTimes& gpuTimes() const override { return m_gpuTimes; }
    GpuMemory memory() override {
        GpuMemory out;
        m_buffers.forEach([&](Buffer& b) {
            ++out.buffers;
            out.bufferBytes += b.buffer->allocatedSize();
        });
        m_textures.forEach([&](Texture& t) {
            if (!t.owned || !t.texture) return; // the window's images aren't ours
            ++out.textures;
            out.textureBytes += t.texture->allocatedSize();
        });
        out.heapBytes = m_device->currentAllocatedSize();
        out.budgetBytes = m_device->recommendedMaxWorkingSetSize();
        return out;
    }
    // Asks the GPU for the pass's start and end times, when this frame is measured.
    void timePass(MTL::RenderPassDescriptor* rp, std::string_view name) {
        Timing& t = m_timing[m_frameIndex];
        if (t.frame == 0 || t.passes.size() == kTimedPasses) return;
        const NS::UInteger at = t.passes.size() * 4;
        MTL::RenderPassSampleBufferAttachmentDescriptor* a = rp->sampleBufferAttachments()->object(0);
        a->setSampleBuffer(t.samples);
        a->setStartOfVertexSampleIndex(at);
        a->setEndOfVertexSampleIndex(at + 1);
        a->setStartOfFragmentSampleIndex(at + 2);
        a->setEndOfFragmentSampleIndex(at + 3);
        t.passes.emplace_back(name.empty() ? "(unnamed)" : name);
        t.compute.push_back(false);
    }
    void timePass(MTL::ComputePassDescriptor* cp, std::string_view name) {
        Timing& t = m_timing[m_frameIndex];
        if (t.frame == 0 || t.passes.size() == kTimedPasses) return;
        const NS::UInteger at = t.passes.size() * 4;
        MTL::ComputePassSampleBufferAttachmentDescriptor* a = cp->sampleBufferAttachments()->object(0);
        a->setSampleBuffer(t.samples);
        a->setStartOfEncoderSampleIndex(at);
        a->setEndOfEncoderSampleIndex(at + 1);
        t.passes.emplace_back(name.empty() ? "(unnamed)" : name);
        t.compute.push_back(true);
    }

    CommandList* beginCommandList() override {
        if (m_usedLists == m_lists.size()) m_lists.push_back(std::make_unique<MetalCommandList>(*this));
        MetalCommandList* list = m_lists[m_usedLists++].get();
        list->begin(m_queue->commandBuffer());
        return list;
    }

    void submit(CommandList* list, const SubmitDesc& desc) override {
        auto* ml = static_cast<MetalCommandList*>(list);
        ml->finish();
        if (desc.present) {
            if (CA::MetalDrawable* d = static_cast<MetalSwapchain*>(desc.present)->takeDrawable()) {
                ml->commandBuffer()->presentDrawable(d);
                d->release();
            }
        }
        ml->commandBuffer()->commit();
    }

    void waitIdle() override {
        ScopedPool pool;
        MTL::CommandBuffer* cb = m_queue->commandBuffer();
        cb->commit();
        cb->waitUntilCompleted();
    }

    // --- Backend internals ---
    Buffer* buffer(BufferHandle h) { return m_buffers.get(h); }
    Texture* texture(TextureHandle h) { return m_textures.get(h); }
    // What a binding shows of a texture: all of it, or one level of one layer.
    MTL::Texture* bound(Texture& t, const DescriptorWrite& w, bool storage) {
        if (w.mip == kAllMips && !(storage && (t.desc.mipLevels > 1 || t.desc.layers > 1))) return t.texture;
        const u32 mip = w.mip == kAllMips ? 0 : w.mip;
        AYANA_VERIFY(mip < t.desc.mipLevels && w.layer < t.desc.layers, "a descriptor of no such mip level or layer");
        if (t.desc.mipLevels == 1 && t.desc.layers == 1) return t.texture;
        if (t.views.empty()) t.views.resize(usize{t.desc.mipLevels} * t.desc.layers, nullptr);
        MTL::Texture*& view = t.views[usize{w.layer} * t.desc.mipLevels + mip];
        if (!view) view = t.texture->newTextureView(t.texture->pixelFormat(), MTL::TextureType2D, NS::Range::Make(mip, 1), NS::Range::Make(w.layer, 1));
        return view;
    }
    Sampler* sampler(SamplerHandle h) { return m_samplers.get(h); }
    Pipeline* pipeline(PipelineHandle h) { return m_pipelines.get(h); }
    DescriptorSet* descriptorSet(DescriptorSetHandle h) { return m_sets.get(h); }
    Acceleration* acceleration(AccelerationHandle h) { return m_accelerations.get(h); }
    // A buffer for one frame's building.
    MTL::Buffer* scratch(NS::UInteger size) {
        MTL::Buffer* b = m_device->newBuffer(size, MTL::ResourceStorageModePrivate);
        defer(b);
        return b;
    }
    void defer(NS::Object* obj) {
        if (obj) m_deletionQueues[m_frameIndex].push_back(obj);
    }
    SetLayout* setLayout(DescriptorSetLayoutHandle h) { return m_setLayouts.get(h); }
    MTL::Device* mtlDevice() { return m_device; }

    TextureHandle registerExternalTexture(MTL::Texture* tex, const TextureDesc& desc) {
        return m_textures.add(Texture{tex, desc, false});
    }
    void updateExternalTexture(TextureHandle h, MTL::Texture* tex, u32 w, u32 hgt) {
        if (Texture* t = m_textures.get(h)) {
            t->texture = tex;
            t->desc.width = w;
            t->desc.height = hgt;
        }
    }
    void releaseExternalTexture(TextureHandle h) { m_textures.take(h); }

private:
    static constexpr usize kTimedPasses = 128; // a frame; later ones aren't measured
    static constexpr u64 kAskedFrames = 8;
    struct Timing {
        MTL::CounterSampleBuffer* samples = nullptr; // vertex start, end, fragment start, end for each pass
        std::vector<std::string> passes;
        std::vector<bool> compute; // which have only the first two
        u64 frame = 0; // 0: not measured
    };

    // The GPU has finished the frame that last used this slot.
    void readTimings(Timing& t) {
        if (t.frame == 0 || !t.samples) return;
        if (!t.passes.empty()) {
            ScopedPool pool;
            NS::Data* data = t.samples->resolveCounterRange(NS::Range::Make(0, t.passes.size() * 4));
            if (!data || data->length() < t.passes.size() * 4 * sizeof(u64)) {
                t.passes.clear();
                t.compute.clear();
                return;
            }
            // GPU ticks to nanoseconds, from how far both clocks went since timings were switched on.
            MTL::Timestamp cpu = 0, gpu = 0;
            m_device->sampleTimestamps(&cpu, &gpu);
            const f64 nsPerTick = gpu > m_gpuStart && cpu > m_cpuStart
                                      ? static_cast<f64>(cpu - m_cpuStart) / static_cast<f64>(gpu - m_gpuStart) : 1.0;
            const u64* s = static_cast<const u64*>(data->mutableBytes());
            const auto valid = [](u64 v) { return v != 0 && v != MTL::CounterErrorValue; };
            m_gpuTimes.frame = t.frame;
            m_gpuTimes.passes.clear();
            u64 first = ~u64{0}, last = 0;
            for (usize i = 0; i < t.passes.size(); ++i) {
                u64 ticks = 0;
                for (const u64* stage : {s + i * 4, s + i * 4 + 2}) { // a pass without triangles has no vertex stage
                    if (t.compute[i] && stage != s + i * 4) continue;
                    if (!valid(stage[0]) || !valid(stage[1]) || stage[1] < stage[0]) continue;
                    ticks += stage[1] - stage[0];
                    first = std::min(first, stage[0]);
                    last = std::max(last, stage[1]);
                }
                m_gpuTimes.passes.push_back({std::move(t.passes[i]), static_cast<f64>(ticks) * nsPerTick / 1e6});
            }
            m_gpuTimes.totalMs = last > first ? static_cast<f64>(last - first) * nsPerTick / 1e6 : 0.0;
            const u64 begun = std::max(first, m_lastEnd);
            m_gpuTimes.busyMs = last > begun ? static_cast<f64>(last - begun) * nsPerTick / 1e6 : 0.0;
            m_lastEnd = std::max(m_lastEnd, last);
        }
        t.passes.clear();
        t.compute.clear();
    }

    static void flush(std::vector<NS::Object*>& q) {
        for (NS::Object* o : q) o->release();
        q.clear();
    }

    void uploadToPrivateBuffer(MTL::Buffer* dst, const void* data, NS::UInteger size) {
        MTL::Buffer* staging = m_device->newBuffer(data, size, MTL::ResourceStorageModeShared);
        MTL::CommandBuffer* cb = m_queue->commandBuffer();
        MTL::BlitCommandEncoder* blit = cb->blitCommandEncoder();
        blit->copyFromBuffer(staging, 0, dst, 0, size);
        blit->endEncoding();
        cb->commit();
        cb->waitUntilCompleted();
        staging->release();
    }

    MTL::Device* m_device = nullptr;
    MTL::CommandQueue* m_queue = nullptr;
    DeviceInfo m_info;

    HandlePool<BufferHandle, Buffer> m_buffers;
    HandlePool<TextureHandle, Texture> m_textures;
    HandlePool<SamplerHandle, Sampler> m_samplers;
    HandlePool<ShaderHandle, Shader> m_shaders;
    HandlePool<PipelineHandle, Pipeline> m_pipelines;
    HandlePool<DescriptorSetLayoutHandle, SetLayout> m_setLayouts;
    HandlePool<DescriptorSetHandle, DescriptorSet> m_sets;
    HandlePool<AccelerationHandle, Acceleration> m_accelerations;

    std::counting_semaphore<kMaxFramesInFlight> m_frameSemaphore{kMaxFramesInFlight};
    std::array<std::vector<NS::Object*>, kMaxFramesInFlight> m_deletionQueues;
    NS::AutoreleasePool* m_framePool = nullptr;
    u64 m_frameNumber = 0;
    u32 m_frameIndex = 0;

    MTL::CounterSet* m_timestamps = nullptr; // nullptr: this GPU can't time passes
    bool m_timingsOn = false;
    u64 m_timedUntil = 0; // a frame
    u64 m_lastEnd = 0;    // GPU ticks: when the last measured frame was done
    MTL::Timestamp m_cpuStart = 0, m_gpuStart = 0;
    std::array<Timing, kMaxFramesInFlight> m_timing;
    GpuFrameTimes m_gpuTimes;

    std::vector<std::unique_ptr<MetalCommandList>> m_lists;
    usize m_usedLists = 0;
};

// --- Swapchain implementation ---------------------------------------------------------------

MetalSwapchain::MetalSwapchain(MetalDevice& device, CA::MetalLayer* layer, const SwapchainDesc& desc)
    : m_device(device), m_layer(layer), m_format(desc.format), m_width(desc.width), m_height(desc.height),
      m_vsync(desc.vsync) {
    m_layer->setDevice(device.mtlDevice());
    m_layer->setPixelFormat(toMtl(desc.format));
    m_layer->setFramebufferOnly(false); // allow readback (screenshots)
    m_layer->setMaximumDrawableCount(kMaxFramesInFlight);
    m_layer->setDisplaySyncEnabled(desc.vsync);
    m_layer->setDrawableSize(CGSize{static_cast<CGFloat>(m_width), static_cast<CGFloat>(m_height)});
    TextureDesc td;
    td.width = m_width;
    td.height = m_height;
    td.format = desc.format;
    td.usage = TextureUsage::RenderTarget | TextureUsage::CopySrc;
    m_image = device.registerExternalTexture(nullptr, td);
}

MetalSwapchain::~MetalSwapchain() {
    if (m_drawable) m_drawable->release();
    m_device.releaseExternalTexture(m_image);
}

void MetalSwapchain::resize(u32 width, u32 height) {
    if (width == 0 || height == 0 || (width == m_width && height == m_height)) return;
    m_width = width;
    m_height = height;
    m_layer->setDrawableSize(CGSize{static_cast<CGFloat>(width), static_cast<CGFloat>(height)});
}

TextureHandle MetalSwapchain::acquireNextImage() {
    if (m_drawable) {
        m_drawable->release();
        m_drawable = nullptr;
    }
    CA::MetalDrawable* d = m_layer->nextDrawable();
    if (!d) return {};
    m_drawable = d->retain();
    MTL::Texture* tex = d->texture();
    m_device.updateExternalTexture(m_image, tex, static_cast<u32>(tex->width()), static_cast<u32>(tex->height()));
    return m_image;
}

// --- Command list implementation -----------------------------------------------------------

MTL::BlitCommandEncoder* MetalCommandList::blit() {
    AYANA_ASSERT(m_render == nullptr && m_compute == nullptr, "copy commands are not allowed inside a pass");
    if (!m_blit) m_blit = m_cb->blitCommandEncoder();
    return m_blit;
}

void MetalCommandList::beginRenderPass(const RenderPassDesc& desc) {
    endBlit();
    AYANA_ASSERT(m_render == nullptr && m_compute == nullptr, "a pass is already open");
    MTL::RenderPassDescriptor* rp = MTL::RenderPassDescriptor::renderPassDescriptor();
    for (usize i = 0; i < desc.colors.size(); ++i) {
        const ColorAttachment& c = desc.colors[i];
        auto* ca = rp->colorAttachments()->object(i);
        if (Texture* t = m_device.texture(c.texture)) {
            AYANA_VERIFY(c.mip < t->desc.mipLevels && c.layer < t->desc.layers, "color attachment: no such mip level or layer");
            ca->setTexture(t->texture);
            ca->setLevel(c.mip);
            ca->setSlice(c.layer);
        }
        ca->setLoadAction(c.load == LoadOp::Clear  ? MTL::LoadActionClear
                          : c.load == LoadOp::Load ? MTL::LoadActionLoad
                                                   : MTL::LoadActionDontCare);
        ca->setStoreAction(c.store == StoreOp::Store ? MTL::StoreActionStore : MTL::StoreActionDontCare);
        if (Texture* to = m_device.texture(c.resolve)) {
            ca->setResolveTexture(to->texture);
            ca->setStoreAction(c.store == StoreOp::Store ? MTL::StoreActionStoreAndMultisampleResolve : MTL::StoreActionMultisampleResolve);
        }
        ca->setClearColor(MTL::ClearColor::Make(c.clear.r, c.clear.g, c.clear.b, c.clear.a));
    }
    if (Texture* d = m_device.texture(desc.depth.texture)) {
        auto* da = rp->depthAttachment();
        AYANA_VERIFY(desc.depth.mip < d->desc.mipLevels && desc.depth.layer < d->desc.layers,
                     "depth attachment: no such mip level or layer");
        da->setTexture(d->texture);
        da->setLevel(desc.depth.mip);
        da->setSlice(desc.depth.layer);
        da->setLoadAction(desc.depth.load == LoadOp::Clear  ? MTL::LoadActionClear
                          : desc.depth.load == LoadOp::Load ? MTL::LoadActionLoad
                                                            : MTL::LoadActionDontCare);
        da->setStoreAction(desc.depth.store == StoreOp::Store ? MTL::StoreActionStore : MTL::StoreActionDontCare);
        if (Texture* to = m_device.texture(desc.depth.resolve)) {
            da->setResolveTexture(to->texture);
            da->setDepthResolveFilter(desc.depth.resolveFurthest ? MTL::MultisampleDepthResolveFilterMin : MTL::MultisampleDepthResolveFilterSample0);
            da->setStoreAction(desc.depth.store == StoreOp::Store ? MTL::StoreActionStoreAndMultisampleResolve : MTL::StoreActionMultisampleResolve);
        }
        da->setClearDepth(desc.depth.clearDepth);
    }
    m_device.timePass(rp, desc.debugName);
    m_passDesc = rp;
    m_render = m_cb->renderCommandEncoder(rp);
    if (!desc.debugName.empty()) m_render->setLabel(nsString(desc.debugName));
    m_pipeline = nullptr;
    m_dirtySets = ~0u;
    m_traced = {};
}

void MetalCommandList::endRenderPass() {
    AYANA_ASSERT(m_render != nullptr, "no render pass open");
    m_render->endEncoding();
    m_render = nullptr;
    m_passDesc = nullptr;
}

void MetalCommandList::beginComputePass(std::string_view debugName) {
    endBlit();
    AYANA_ASSERT(m_render == nullptr && m_compute == nullptr, "a pass is already open");
    MTL::ComputePassDescriptor* cp = MTL::ComputePassDescriptor::computePassDescriptor();
    m_device.timePass(cp, debugName);
    m_compute = m_cb->computeCommandEncoder(cp); // its dispatches run one after the other, each seeing what the last one wrote
    if (!debugName.empty()) m_compute->setLabel(nsString(debugName));
    m_pipeline = nullptr;
    m_dirtySets = ~0u;
    m_traced = {};
}

void MetalCommandList::endComputePass() {
    AYANA_ASSERT(m_compute != nullptr, "no compute pass open");
    m_compute->endEncoding();
    m_compute = nullptr;
}

void MetalCommandList::buildAccelerations(std::span<const AccelerationHandle> triangles) {
    AYANA_VERIFY(!m_render && !m_compute, "buildAccelerations inside a pass");
    endBlit();
    NS::UInteger shared = 0; // those built once share a buffer that goes after this frame, each with its part of it
    const auto part = [](NS::UInteger size) { return (size + 255) & ~NS::UInteger{255}; };
    bool any = false;
    for (const AccelerationHandle h : triangles)
        if (const Acceleration* a = m_device.acceleration(h)) {
            any = true;
            if (!a->scratch) shared += part(a->scratchSize);
        }
    if (!any) return;
    MTL::Buffer* scratch = shared ? m_device.scratch(shared) : nullptr;
    MTL::AccelerationStructureCommandEncoder* encoder = m_cb->accelerationStructureCommandEncoder();
    NS::UInteger at = 0;
    for (const AccelerationHandle h : triangles)
        if (const Acceleration* a = m_device.acceleration(h)) {
            encoder->buildAccelerationStructure(a->structure, a->desc, a->scratch ? a->scratch : scratch, a->scratch ? 0 : at);
            if (!a->scratch) at += part(a->scratchSize);
        }
    encoder->endEncoding();
}

void MetalCommandList::buildInstances(AccelerationHandle of, std::span<const AccelerationInstance> instances) {
    AYANA_VERIFY(!m_render && !m_compute, "buildInstances inside a pass");
    Acceleration* a = m_device.acceleration(of);
    if (!a || a->maxInstances == 0) return;
    ScopedPool pool;
    endBlit();
    using Instance = MTL::AccelerationStructureUserIDInstanceDescriptor;
    const NS::UInteger offset = u64{m_device.frameIndex()} * a->maxInstances * sizeof(Instance);
    auto* out = reinterpret_cast<Instance*>(static_cast<u8*>(a->instances->contents()) + offset);
    std::vector<const NS::Object*> parts;
    std::unordered_map<u32, u32> places; // of a handle's index, in `parts`
    u32 count = 0;
    for (const AccelerationInstance& i : instances) {
        const Acceleration* t = m_device.acceleration(i.triangles);
        if (!t || count == a->maxInstances) continue;
        const auto [place, fresh] = places.try_emplace(i.triangles.index, static_cast<u32>(parts.size()));
        if (fresh) parts.push_back(t->structure);
        Instance d{};
        for (int column = 0; column < 4; ++column)
            for (int row = 0; row < 3; ++row) d.transformationMatrix.columns[column][row] = i.transform[row * 4 + column];
        d.options = i.opaque ? MTL::AccelerationStructureInstanceOptionOpaque : MTL::AccelerationStructureInstanceOptionNonOpaque;
        d.mask = i.mask;
        d.accelerationStructureIndex = place->second;
        d.userID = i.id;
        std::memcpy(out + count++, &d, sizeof d);
    }
    m_device.defer(a->of);
    a->of = NS::Array::array(parts.data(), parts.size())->retain();
    a->resources.clear();
    for (const NS::Object* o : parts) a->resources.push_back(static_cast<const MTL::Resource*>(o));
    auto* desc = static_cast<MTL::InstanceAccelerationStructureDescriptor*>(a->desc);
    desc->setInstanceDescriptorBufferOffset(offset);
    desc->setInstanceCount(count);
    desc->setInstancedAccelerationStructures(a->of);
    MTL::AccelerationStructureCommandEncoder* encoder = m_cb->accelerationStructureCommandEncoder();
    if (!parts.empty()) encoder->useResources(a->resources.data(), a->resources.size(), MTL::ResourceUsageRead);
    encoder->buildAccelerationStructure(a->structure, desc, a->scratch, 0);
    encoder->endEncoding();
}

void MetalCommandList::dispatch(u32 x, u32 y, u32 z) {
    AYANA_VERIFY(m_compute && m_pipeline, "dispatch needs a compute pass and a pipeline");
    if (x == 0 || y == 0 || z == 0) return;
    flushBindings();
    m_compute->dispatchThreadgroups(MTL::Size(x, y, z), m_pipeline->group);
}

void MetalCommandList::drawIndexedIndirect(BufferHandle arguments, u64 offset, u32 count, u32 /*instances*/) {
    Buffer* b = m_device.buffer(arguments);
    AYANA_VERIFY(b != nullptr, "invalid buffer in drawIndexedIndirect");
    flushBindings();
    for (u32 i = 0; i < count; ++i)
        m_render->drawIndexedPrimitives(m_pipeline->primitive, m_indexType, m_indexBuffer, m_indexOffset, b->buffer, offset + i * sizeof(DrawIndexedArguments));
}

void MetalCommandList::setPipeline(PipelineHandle handle) {
    Pipeline* p = m_device.pipeline(handle);
    if (p && m_compute) {
        AYANA_VERIFY(p->compute != nullptr, "a compute pass needs a compute pipeline");
        m_compute->setComputePipelineState(p->compute);
        if (p != m_pipeline) m_dirtySets = ~0u;
        m_pipeline = p;
        return;
    }
    AYANA_VERIFY(!p || p->state != nullptr, "a render pass needs a graphics pipeline");
    AYANA_VERIFY(p != nullptr && m_render != nullptr, "setPipeline needs a valid pipeline inside a render pass");
    m_render->setRenderPipelineState(p->state);
    if (p->depthState) m_render->setDepthStencilState(p->depthState);
    m_render->setCullMode(p->cull);
    m_render->setFrontFacingWinding(p->winding);
    m_render->setTriangleFillMode(p->fill);
    m_render->setDepthBias(p->biasConstant, p->biasSlope, 0.0f);
    if (p != m_pipeline) m_dirtySets = ~0u; // set base indices may differ
    m_pipeline = p;
}

void MetalCommandList::setViewport(const Viewport& vp) {
    m_render->setViewport(MTL::Viewport{vp.x, vp.y, vp.width, vp.height, vp.minDepth, vp.maxDepth});
}

void MetalCommandList::setScissor(const Rect& r) {
    m_render->setScissorRect(MTL::ScissorRect{static_cast<NS::UInteger>(r.x), static_cast<NS::UInteger>(r.y),
                                              r.width, r.height});
}

void MetalCommandList::setVertexBuffer(u32 slot, BufferHandle handle, u64 offset) {
    Buffer* b = m_device.buffer(handle);
    AYANA_VERIFY(b != nullptr, "invalid vertex buffer");
    m_render->setVertexBuffer(b->buffer, offset, kVertexBufferTop - slot);
}

void MetalCommandList::setIndexBuffer(BufferHandle handle, IndexType type, u64 offset) {
    Buffer* b = m_device.buffer(handle);
    AYANA_VERIFY(b != nullptr, "invalid index buffer");
    m_indexBuffer = b->buffer;
    m_indexOffset = offset;
    m_indexType = type == IndexType::U16 ? MTL::IndexTypeUInt16 : MTL::IndexTypeUInt32;
}

void MetalCommandList::bindDescriptorSet(u32 setIndex, DescriptorSetHandle set, std::span<const u32> offsets) {
    AYANA_VERIFY(setIndex < kMaxDescriptorSets, "descriptor set index out of range");
    BoundSet& bs = m_sets[setIndex];
    bs.set = set;
    bs.dynamicCount = static_cast<u32>(std::min<usize>(offsets.size(), kMaxBindingsPerSet));
    for (u32 i = 0; i < bs.dynamicCount; ++i) bs.dynamicOffsets[i] = offsets[i];
    m_dirtySets |= 1u << setIndex;
}

void MetalCommandList::flushBindings() {
    if (!m_pipeline || m_dirtySets == 0) return;
    // Only sets the current pipeline declares: a set left bound by an earlier
    // pipeline has no slot range here and would overwrite slot 0.
    for (u32 s = 0; s < m_pipeline->setCount; ++s) {
        if (!(m_dirtySets & (1u << s))) continue;
        DescriptorSet* set = m_device.descriptorSet(m_sets[s].set);
        if (!set) continue;
        const SetLayout* layout = m_device.setLayout(set->layout);
        u32 dynamicIndex = 0;
        for (usize i = 0; i < layout->entries.size(); ++i) {
            const auto& entry = layout->entries[i];
            const DescriptorWrite& w = set->writes[i];
            const auto kind = slotKind(entry.binding.type);
            const NS::UInteger index = m_pipeline->setBase[s][static_cast<usize>(kind)] + entry.localIndex;
            const bool vs = any(entry.binding.stages & ShaderStage::Vertex);
            const bool fs = any(entry.binding.stages & ShaderStage::Fragment);
            const bool storage = entry.binding.type == DescriptorType::StorageTexture;
            switch (kind) {
            case SlotKind::Buffer: {
                if (entry.binding.type == DescriptorType::Acceleration) {
                    const Acceleration* a = m_device.acceleration(w.acceleration);
                    if (!a) break;
                    const auto count = static_cast<NS::UInteger>(m_traced == w.acceleration ? 0 : a->resources.size());
                    if (m_compute) {
                        m_compute->setAccelerationStructure(a->structure, index);
                        if (count) m_compute->useResources(a->resources.data(), count, MTL::ResourceUsageRead);
                    } else {
                        if (vs) m_render->setVertexAccelerationStructure(a->structure, index);
                        if (fs) m_render->setFragmentAccelerationStructure(a->structure, index);
                        if (count) m_render->useResources(a->resources.data(), count, MTL::ResourceUsageRead, MTL::RenderStageVertex | MTL::RenderStageFragment);
                    }
                    m_traced = w.acceleration;
                    break;
                }
                Buffer* b = m_device.buffer(w.buffer);
                if (!b) break;
                u64 offset = w.offset;
                if (entry.binding.type == DescriptorType::UniformBufferDynamic) {
                    if (dynamicIndex < m_sets[s].dynamicCount) offset += m_sets[s].dynamicOffsets[dynamicIndex];
                    ++dynamicIndex;
                }
                if (m_compute) {
                    m_compute->setBuffer(b->buffer, offset, index);
                    break;
                }
                if (vs) m_render->setVertexBuffer(b->buffer, offset, index);
                if (fs) m_render->setFragmentBuffer(b->buffer, offset, index);
                break;
            }
            case SlotKind::Texture: {
                Texture* t = m_device.texture(w.texture);
                if (!t) break;
                MTL::Texture* shown = m_device.bound(*t, w, storage);
                if (m_compute) {
                    m_compute->setTexture(shown, index);
                    break;
                }
                if (vs) m_render->setVertexTexture(shown, index);
                if (fs) m_render->setFragmentTexture(shown, index);
                break;
            }
            case SlotKind::Sampler: {
                Sampler* smp = m_device.sampler(w.sampler);
                if (!smp) break;
                if (m_compute) {
                    m_compute->setSamplerState(smp->state, index);
                    break;
                }
                if (vs) m_render->setVertexSamplerState(smp->state, index);
                if (fs) m_render->setFragmentSamplerState(smp->state, index);
                break;
            }
            }
        }
    }
    m_dirtySets = 0;
}

void MetalCommandList::draw(u32 vertexCount, u32 instanceCount, u32 firstVertex, u32 firstInstance) {
    flushBindings();
    m_render->drawPrimitives(m_pipeline->primitive, firstVertex, vertexCount, instanceCount, firstInstance);
}

void MetalCommandList::drawIndexed(u32 indexCount, u32 instanceCount, u32 firstIndex, i32 vertexOffset,
                                   u32 firstInstance) {
    flushBindings();
    const u64 indexSize = m_indexType == MTL::IndexTypeUInt16 ? 2 : 4;
    m_render->drawIndexedPrimitives(m_pipeline->primitive, indexCount, m_indexType, m_indexBuffer,
                                    m_indexOffset + firstIndex * indexSize, instanceCount, vertexOffset,
                                    firstInstance);
}

void MetalCommandList::copyBuffer(BufferHandle src, u64 srcOffset, BufferHandle dst, u64 dstOffset, u64 size) {
    Buffer* s = m_device.buffer(src);
    Buffer* d = m_device.buffer(dst);
    AYANA_VERIFY(s && d, "invalid buffer in copyBuffer");
    blit()->copyFromBuffer(s->buffer, srcOffset, d->buffer, dstOffset, size);
}

void MetalCommandList::copyTextureToBuffer(TextureHandle src, BufferHandle dst, u64 dstOffset, u32 mip, u32 layer) {
    Texture* t = m_device.texture(src);
    Buffer* d = m_device.buffer(dst);
    AYANA_VERIFY(t && d, "invalid resource in copyTextureToBuffer");
    AYANA_VERIFY(mip < t->desc.mipLevels && layer < t->desc.layers, "copyTextureToBuffer: no such mip level or layer");
    const NS::UInteger w = mipSize(static_cast<u32>(t->texture->width()), mip);
    const NS::UInteger h = mipSize(static_cast<u32>(t->texture->height()), mip);
    const NS::UInteger bpr = w * formatBytesPerPixel(t->desc.format);
    blit()->copyFromTexture(t->texture, layer, mip, MTL::Origin(0, 0, 0), MTL::Size(w, h, 1), d->buffer, dstOffset, bpr,
                            bpr * h);
}

void MetalCommandList::copyBufferToTexture(BufferHandle src, u64 srcOffset, u32 bytesPerRow, TextureHandle dst,
                                           const Rect& region, u32 mip, u32 layer) {
    Buffer* s = m_device.buffer(src);
    Texture* t = m_device.texture(dst);
    AYANA_VERIFY(s && t, "invalid resource in copyBufferToTexture");
    AYANA_VERIFY(!m_render, "copyBufferToTexture inside a render pass");
    AYANA_VERIFY(mip < t->desc.mipLevels && layer < t->desc.layers, "copyBufferToTexture: no such mip level or layer");
    const auto w = static_cast<NS::UInteger>(region.width), h = static_cast<NS::UInteger>(region.height);
    blit()->copyFromBuffer(s->buffer, srcOffset, bytesPerRow, bytesPerRow * h, MTL::Size(w, h, 1), t->texture, layer, mip,
                           MTL::Origin(static_cast<NS::UInteger>(region.x), static_cast<NS::UInteger>(region.y), 0));
}

void MetalCommandList::pushDebugGroup(std::string_view name) {
    if (m_render) m_render->pushDebugGroup(nsString(name));
    else m_cb->pushDebugGroup(nsString(name));
}

void MetalCommandList::popDebugGroup() {
    if (m_render) m_render->popDebugGroup();
    else m_cb->popDebugGroup();
}

std::unique_ptr<Device> createMetalDevice(const DeviceDesc& desc) { return std::make_unique<MetalDevice>(desc); }

} // namespace
} // namespace ayana::rhi::metal

extern "C" void ayana_register_ayana_rhi_metal() {
    ayana::rhi::registerBackend({"metal", ayana::rhi::Backend::Metal, ayana::platform::SurfaceKind::MetalLayer,
                                 &ayana::rhi::metal::createMetalDevice});
}
