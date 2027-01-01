// Vulkan implementation of the Ayana RHI (D-028).
//
// * Vulkan 1.3: dynamic rendering + synchronization2, VMA for memory, volk to load
//   the loader at runtime. MoltenVK on macOS (portability enumeration).
// * Clip space matches Metal (y up) through a negative-height viewport.
// * Image layouts are tracked per texture at record time and transitioned where
//   the next use needs them (render pass, copy, present). After a render pass,
//   attachments that can be sampled go to SHADER_READ_ONLY, so the engine's
//   explicit barriers (written for Metal, which ignores them) aren't required.
// * Destruction is deferred until the frame slot comes around again (3 frames in flight).

#include "ayana/core/Assert.h"
#include "ayana/core/Files.h"
#include "ayana/core/Log.h"
#include "ayana/rhi/Device.h"
#include "ayana/rhi/HandlePool.h"
#include <ayana/shaders/depth_resolve.h>

#include <volk.h>
#include <vk_mem_alloc.h>

#if !defined(_WIN32) && !defined(__APPLE__)
// Window-system types for the X11 / Wayland surface extensions, declared here so
// building doesn't need the X11 or Wayland development headers.
struct _XDisplay;
typedef struct _XDisplay Display;
typedef unsigned long Window;
typedef unsigned long VisualID;
#include <vulkan/vulkan_wayland.h>
#include <vulkan/vulkan_xlib.h>
#endif

#if defined(__APPLE__)
#include <dlfcn.h>
#endif

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace ayana::rhi::vulkan {
namespace {

#define AYANA_VK_CHECK(expr)                                                                                       \
    do {                                                                                                           \
        const VkResult _r = (expr);                                                                                \
        if (_r != VK_SUCCESS) log::error("Vulkan: {} failed ({})", #expr, static_cast<int>(_r));                   \
    } while (false)

// --- Conversions ---------------------------------------------------------------------------

VkFormat toVk(Format f) {
    switch (f) {
    case Format::R8Unorm: return VK_FORMAT_R8_UNORM;
    case Format::RG8Unorm: return VK_FORMAT_R8G8_UNORM;
    case Format::RGBA8Unorm: return VK_FORMAT_R8G8B8A8_UNORM;
    case Format::RGBA8UnormSrgb: return VK_FORMAT_R8G8B8A8_SRGB;
    case Format::BGRA8Unorm: return VK_FORMAT_B8G8R8A8_UNORM;
    case Format::BGRA8UnormSrgb: return VK_FORMAT_B8G8R8A8_SRGB;
    case Format::R16Float: return VK_FORMAT_R16_SFLOAT;
    case Format::RGBA16Float: return VK_FORMAT_R16G16B16A16_SFLOAT;
    case Format::R32Float: return VK_FORMAT_R32_SFLOAT;
    case Format::RG32Float: return VK_FORMAT_R32G32_SFLOAT;
    case Format::RGB32Float: return VK_FORMAT_R32G32B32_SFLOAT;
    case Format::RGBA32Float: return VK_FORMAT_R32G32B32A32_SFLOAT;
    case Format::R32Uint: return VK_FORMAT_R32_UINT;
    case Format::RGBA16Uint: return VK_FORMAT_R16G16B16A16_UINT;
    case Format::RGBA16Unorm: return VK_FORMAT_R16G16B16A16_UNORM;
    case Format::D32Float: return VK_FORMAT_D32_SFLOAT;
    case Format::BC7Unorm: return VK_FORMAT_BC7_UNORM_BLOCK;
    case Format::BC7UnormSrgb: return VK_FORMAT_BC7_SRGB_BLOCK;
    case Format::BC5Unorm: return VK_FORMAT_BC5_UNORM_BLOCK;
    case Format::D32FloatS8Uint: return VK_FORMAT_D32_SFLOAT_S8_UINT;
    case Format::Unknown: break;
    }
    return VK_FORMAT_UNDEFINED;
}

VkShaderStageFlags toVk(ShaderStage s) {
    VkShaderStageFlags f = 0;
    if (any(s & ShaderStage::Vertex)) f |= VK_SHADER_STAGE_VERTEX_BIT;
    if (any(s & ShaderStage::Fragment)) f |= VK_SHADER_STAGE_FRAGMENT_BIT;
    if (any(s & ShaderStage::Compute)) f |= VK_SHADER_STAGE_COMPUTE_BIT;
    return f;
}

VkDescriptorType toVk(DescriptorType t) {
    switch (t) {
    case DescriptorType::UniformBuffer: return VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    case DescriptorType::UniformBufferDynamic: return VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
    case DescriptorType::StorageBuffer: return VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    case DescriptorType::SampledTexture: return VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    case DescriptorType::Sampler: return VK_DESCRIPTOR_TYPE_SAMPLER;
    case DescriptorType::StorageTexture: return VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
    case DescriptorType::Acceleration: return VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;
    }
    return VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
}

VkCompareOp toVk(CompareOp c) {
    switch (c) {
    case CompareOp::Never: return VK_COMPARE_OP_NEVER;
    case CompareOp::Less: return VK_COMPARE_OP_LESS;
    case CompareOp::LessEqual: return VK_COMPARE_OP_LESS_OR_EQUAL;
    case CompareOp::Equal: return VK_COMPARE_OP_EQUAL;
    case CompareOp::GreaterEqual: return VK_COMPARE_OP_GREATER_OR_EQUAL;
    case CompareOp::Greater: return VK_COMPARE_OP_GREATER;
    case CompareOp::NotEqual: return VK_COMPARE_OP_NOT_EQUAL;
    case CompareOp::Always: return VK_COMPARE_OP_ALWAYS;
    }
    return VK_COMPARE_OP_ALWAYS;
}

VkBlendFactor toVk(BlendFactor b) {
    switch (b) {
    case BlendFactor::Zero: return VK_BLEND_FACTOR_ZERO;
    case BlendFactor::One: return VK_BLEND_FACTOR_ONE;
    case BlendFactor::SrcAlpha: return VK_BLEND_FACTOR_SRC_ALPHA;
    case BlendFactor::OneMinusSrcAlpha: return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    case BlendFactor::DstAlpha: return VK_BLEND_FACTOR_DST_ALPHA;
    case BlendFactor::OneMinusDstAlpha: return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
    }
    return VK_BLEND_FACTOR_ONE;
}

VkFilter toVk(Filter f) { return f == Filter::Linear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST; }

VkSamplerAddressMode toVk(AddressMode a) {
    switch (a) {
    case AddressMode::Repeat: return VK_SAMPLER_ADDRESS_MODE_REPEAT;
    case AddressMode::ClampToEdge: return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    case AddressMode::MirrorRepeat: return VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT;
    }
    return VK_SAMPLER_ADDRESS_MODE_REPEAT;
}

VkImageLayout layoutFor(ResourceState s) {
    switch (s) {
    case ResourceState::Undefined: return VK_IMAGE_LAYOUT_UNDEFINED;
    case ResourceState::RenderTarget: return VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    case ResourceState::DepthWrite: return VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
    case ResourceState::DepthRead: return VK_IMAGE_LAYOUT_DEPTH_READ_ONLY_OPTIMAL;
    case ResourceState::ShaderRead: return VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    case ResourceState::CopySrc: return VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    case ResourceState::CopyDst: return VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    case ResourceState::Present: return VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    case ResourceState::ShaderWrite:
    case ResourceState::IndirectRead: return VK_IMAGE_LAYOUT_GENERAL;
    }
    return VK_IMAGE_LAYOUT_GENERAL;
}

// --- Resources -----------------------------------------------------------------------------

struct Buffer {
    VkBuffer buffer = VK_NULL_HANDLE;
    VmaAllocation allocation = nullptr;
    void* mapped = nullptr;
    BufferDesc desc;
};

struct Texture {
    VkImage image = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE; // all of it, for shaders
    std::vector<VkImageView> attachmentViews; // one per mip level of each layer, made when first rendered to
    VmaAllocation allocation = nullptr; // null for swapchain images
    TextureDesc desc;
    VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT;
    VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED; // of every level and layer, at the current point of recording
    bool single() const { return desc.mipLevels == 1 && desc.layers == 1; }
};

struct Sampler {
    VkSampler sampler = VK_NULL_HANDLE;
};

struct Shader {
    VkShaderModule module = VK_NULL_HANDLE;
    std::string entry;
    ShaderStage stage = ShaderStage::Vertex;
};

struct Acceleration {
    VkAccelerationStructureKHR structure = VK_NULL_HANDLE;
    VkDeviceAddress address = 0;
    Buffer memory;    // what holds it
    Buffer scratch;   // kept while it's built again and again
    Buffer instances; // of one of instances: a region for each frame in flight
    VkDeviceSize scratchSize = 0;
    VkAccelerationStructureGeometryKHR geometry{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR};
    VkBuildAccelerationStructureFlagsKHR flags = 0;
    u32 triangles = 0, maxInstances = 0;
};

struct SetLayout {
    VkDescriptorSetLayout layout = VK_NULL_HANDLE;
    std::vector<DescriptorBinding> bindings;
    u32 kind = 0; // the same for layouts that are defined the same: Vulkan takes one for the other
};

struct DescriptorSet {
    VkDescriptorSet set = VK_NULL_HANDLE;
    VkDescriptorPool pool = VK_NULL_HANDLE;
    std::vector<u32> storageTextures; // the bindings that are
    u32 kind = 0;                     // SetLayout::kind
};

struct Pipeline {
    VkPipeline pipeline = VK_NULL_HANDLE;
    VkPipelineLayout layout = VK_NULL_HANDLE;
    VkPipelineBindPoint point = VK_PIPELINE_BIND_POINT_GRAPHICS;
    std::vector<u32> setKinds; // SetLayout::kind of each set
};

class VulkanDevice;

// --- Swapchain -------------------------------------------------------------------------------

class VulkanSwapchain final : public Swapchain {
public:
    VulkanSwapchain(VulkanDevice& device, VkSurfaceKHR surface, const SwapchainDesc& desc);
    ~VulkanSwapchain() override;
    void resize(u32 width, u32 height) override;
    void setVsync(bool on) override {
        if (on == m_vsync) return;
        m_vsync = on;
        m_dirty = true; // made again at the next acquire
    }
    bool vsync() const override { return m_vsync; }
    TextureHandle acquireNextImage() override;
    Format format() const override { return m_format; }
    u32 width() const override { return m_width; }
    u32 height() const override { return m_height; }

    bool ok() const { return m_swapchain != VK_NULL_HANDLE; }
    // For submit(): the semaphore to wait on (once) and the image to present.
    VkSemaphore takeAcquireSemaphore() {
        VkSemaphore s = m_pendingAcquire;
        m_pendingAcquire = VK_NULL_HANDLE;
        return s;
    }
    bool hasImage() const { return m_imageIndex != UINT32_MAX; }
    TextureHandle currentImage() const { return m_images[m_imageIndex]; }
    VkSemaphore renderFinished() const { return m_renderFinished[m_imageIndex]; }
    void present(VkQueue queue);

private:
    void create();
    void destroySwapchain();

    VulkanDevice& m_device;
    VkSurfaceKHR m_surface = VK_NULL_HANDLE;
    VkSwapchainKHR m_swapchain = VK_NULL_HANDLE;
    Format m_format;
    bool m_vsync = true;
    u32 m_width = 0, m_height = 0;
    bool m_dirty = false;
    std::vector<TextureHandle> m_images;
    std::vector<VkSemaphore> m_renderFinished; // per image (reused only after that image is reacquired)
    std::array<VkSemaphore, kMaxFramesInFlight> m_acquired{};
    VkSemaphore m_pendingAcquire = VK_NULL_HANDLE;
    u32 m_imageIndex = UINT32_MAX;
};

// --- Command list ----------------------------------------------------------------------------

class VulkanCommandList final : public CommandList {
public:
    explicit VulkanCommandList(VulkanDevice& device) : m_device(device) {}
    void begin(VkCommandBuffer cb);
    VkCommandBuffer handle() const { return m_cb; }
    void transition(Texture& t, VkImageLayout newLayout);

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
    void drawIndexed(u32 indexCount, u32 instanceCount, u32 firstIndex, i32 vertexOffset, u32 firstInstance) override;
    void barrier(std::span<const TextureBarrier> textures, std::span<const BufferBarrier> buffers) override;
    void copyBuffer(BufferHandle src, u64 srcOffset, BufferHandle dst, u64 dstOffset, u64 size) override;
    void copyTextureToBuffer(TextureHandle src, BufferHandle dst, u64 dstOffset, u32 mip, u32 layer) override;
    void copyBufferToTexture(BufferHandle src, u64 srcOffset, u32 bytesPerRow, TextureHandle dst,
                             const Rect& region, u32 mip, u32 layer) override;
    void pushDebugGroup(std::string_view name) override;
    void popDebugGroup() override;
    NativeCommandList native() const override { return {m_cb, nullptr, nullptr}; }

private:
    struct DepthResolve {
        TextureHandle from, to; // null: the open pass has none
        bool furthest = false;
    };
    void resolveDepth(const DepthResolve& r);
    void flushBindings();
    void memoryBarrier();

    struct BoundSet {
        DescriptorSetHandle set;
        std::array<u32, kMaxBindingsPerSet> offsets{};
        u32 offsetCount = 0;
        bool dirty = false;
    };
    VulkanDevice& m_device;
    VkCommandBuffer m_cb = VK_NULL_HANDLE;
    Pipeline* m_pipeline = nullptr;
    std::array<BoundSet, kMaxDescriptorSets> m_sets{};
    std::vector<TextureHandle> m_passTargets; // attachments of the open pass whose content is kept for reading
    DepthResolve m_depthResolve;
    bool m_passHasDebugGroup = false;
    bool m_passTimed = false;
    bool m_inPass = false, m_inCompute = false;
};

// --- Device ------------------------------------------------------------------------------------

class VulkanDevice final : public Device {
public:
    bool init(const DeviceDesc& desc);
    void loadPipelines(const std::filesystem::path& folder);
    void savePipelines();
    ~VulkanDevice() override;

    const DeviceInfo& info() const override { return m_info; }

    BufferHandle createBuffer(const BufferDesc& desc) override;
    bool supports(Format f) const override { return !isCompressedFormat(f) || m_blockCompression; }
    TextureHandle createTexture(const TextureDesc& desc) override;
    SamplerHandle createSampler(const SamplerDesc& desc) override;
    ShaderHandle createShader(const ShaderDesc& desc) override;
    PipelineHandle createGraphicsPipeline(const GraphicsPipelineDesc& desc) override;
    PipelineHandle createComputePipeline(const ComputePipelineDesc& desc) override;
    DescriptorSetLayoutHandle createDescriptorSetLayout(const DescriptorSetLayoutDesc& desc) override;
    DescriptorSetHandle createDescriptorSet(DescriptorSetLayoutHandle layout) override;
    void updateDescriptorSet(DescriptorSetHandle set, std::span<const DescriptorWrite> writes) override;

    AccelerationHandle createAcceleration(const AccelerationDesc& desc) override;
    void destroy(AccelerationHandle h) override;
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
        return t ? reinterpret_cast<void*>(t->image) : nullptr;
    }
    void* nativeDevice() const override { return m_device; }

    std::unique_ptr<Swapchain> createSwapchain(const SwapchainDesc& desc) override;

    void beginFrame() override;
    void endFrame() override;
    u32 frameIndex() const override { return m_frameIndex; }
    u64 frameNumber() const override { return m_frameNumber; }
    bool timingsSupported() const override { return m_timestampBits != 0; }
    void setTimings(bool on) override;
    void timeNextFrames() override;
    void makeTimings();
    const GpuFrameTimes& gpuTimes() const override { return m_gpuTimes; }
    GpuMemory memory() override;
    CommandList* beginCommandList() override;
    bool multiDraw() const { return m_multiDraw; }
    void submit(CommandList* list, const SubmitDesc& desc) override;
    void waitIdle() override {
        if (m_device) vkDeviceWaitIdle(m_device);
    }

    // --- Internals used by the command list and swapchain ---
    VkDevice vkDevice() const { return m_device; }
    VkPhysicalDevice physicalDevice() const { return m_physical; }
    VkInstance instance() const { return m_instance; }
    u32 queueFamily() const { return m_queueFamily; }
    Buffer* buffer(BufferHandle h) { return m_buffers.get(h); }
    Acceleration* acceleration(AccelerationHandle h) { return m_accelerations.get(h); }
    // Memory for ray tracing's own use, at addresses that are multiples of what the device asks of any of it.
    Buffer rayMemory(VkDeviceSize size, VkBufferUsageFlags usage, bool written = false);
    VkDeviceAddress addressOf(const Buffer& b) const {
        VkBufferDeviceAddressInfo i{VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO};
        i.buffer = b.buffer;
        return vkGetBufferDeviceAddress(m_device, &i);
    }
    void release(const Buffer& b) { // once the GPU is done with it
        if (b.buffer) defer([this, b] { vmaDestroyBuffer(m_allocator, b.buffer, b.allocation); });
    }
    VkDeviceSize rayAlignment() const { return m_rayAlignment; }
    Texture* texture(TextureHandle h) { return m_textures.get(h); }
    VkImageView attachmentView(Texture& t, u32 mip, u32 layer);
    void destroyNow(const Texture& t); // once the GPU is done with it
    Pipeline* pipeline(PipelineHandle h) { return m_pipelines.get(h); }
    DescriptorSet* descriptorSet(DescriptorSetHandle h) { return m_sets.get(h); }
    bool debugUtils() const { return m_debugUtils; }
    // What resolves multisampled depth into a texture of this format, made when first asked for.
    PipelineHandle depthResolve(Format to, bool furthest);
    DescriptorSetLayoutHandle depthResolveLayout() const { return m_depthResolve.layout; }
    TextureHandle addTexture(Texture&& t) { return m_textures.add(std::move(t)); }
    void removeTexture(TextureHandle h) { m_textures.take(h); }
    void defer(std::function<void()> fn) { m_deletion[m_frameIndex].push_back(std::move(fn)); }
    // Records `fn` into a one-off command buffer and waits for it (uploads at creation time).
    void immediate(const std::function<void(VkCommandBuffer)>& fn);
    // Writes the pass's start time, when this frame is measured; timePassEnd writes its end.
    bool timePassStart(VkCommandBuffer cb, std::string_view name);
    void timePassEnd(VkCommandBuffer cb);
    void setActiveSwapchain(VulkanSwapchain* s) { m_activeSwapchain = s; }
    void forgetSwapchain(const VulkanSwapchain* s) {
        if (m_activeSwapchain == s) m_activeSwapchain = nullptr;
    }

private:
    VkDescriptorPool newDescriptorPool();
    VkInstance m_instance = VK_NULL_HANDLE;
    VkDebugUtilsMessengerEXT m_messenger = VK_NULL_HANDLE;
    VkPhysicalDevice m_physical = VK_NULL_HANDLE;
    VkDevice m_device = VK_NULL_HANDLE;
    VkPipelineCache m_pipelineCache = VK_NULL_HANDLE;
    std::filesystem::path m_pipelineFile;
    u64 m_pipelinesKept = 0; // the hash of what was read
    VkQueue m_queue = VK_NULL_HANDLE;
    u32 m_queueFamily = 0;
    VmaAllocator m_allocator = nullptr;
    DeviceInfo m_info;
    bool m_debugUtils = false;
    bool m_anisotropy = false, m_blockCompression = false, m_multiDraw = false;

    HandlePool<BufferHandle, Buffer> m_buffers;
    HandlePool<TextureHandle, Texture> m_textures;
    HandlePool<SamplerHandle, Sampler> m_samplers;
    HandlePool<ShaderHandle, Shader> m_shaders;
    HandlePool<PipelineHandle, Pipeline> m_pipelines;
    HandlePool<DescriptorSetLayoutHandle, SetLayout> m_setLayouts;
    std::vector<std::vector<DescriptorBinding>> m_layoutKinds; // by SetLayout::kind
    HandlePool<DescriptorSetHandle, DescriptorSet> m_sets;
    HandlePool<AccelerationHandle, Acceleration> m_accelerations;
    VkDeviceSize m_rayAlignment = 256;
    std::vector<VkDescriptorPool> m_pools;
    struct {
        DescriptorSetLayoutHandle layout;
        std::map<std::pair<Format, bool>, PipelineHandle> pipelines;
    } m_depthResolve;

    struct Frame {
        VkCommandPool pool = VK_NULL_HANDLE;
        VkFence fence = VK_NULL_HANDLE;
        std::vector<VkCommandBuffer> buffers;
        usize used = 0;
        // Pass timings: a start and an end timestamp for each pass.
        VkQueryPool queries = VK_NULL_HANDLE;
        std::vector<std::string> passes;
        u64 timed = 0; // the frame being measured, 0 when it isn't
    };
    static constexpr u32 kTimedPasses = 128; // a frame; later ones aren't measured
    void readTimings(Frame& f);
    std::array<Frame, kMaxFramesInFlight> m_frames{};
    std::array<std::vector<std::function<void()>>, kMaxFramesInFlight> m_deletion;
    std::vector<std::unique_ptr<VulkanCommandList>> m_lists;
    usize m_usedLists = 0;
    VkCommandPool m_immediatePool = VK_NULL_HANDLE;
    u64 m_frameNumber = 0;
    u32 m_frameIndex = 0;
    VulkanSwapchain* m_activeSwapchain = nullptr;
    u32 m_timestampBits = 0;    // how much of a timestamp counts; 0: the queue has none
    f64 m_timestampPeriod = 1.0; // nanoseconds a tick
    bool m_timingsOn = false;
    u64 m_timedUntil = 0; // a frame
    u64 m_lastEnd = 0;    // ticks: when the last measured frame was done
    GpuFrameTimes m_gpuTimes;
};

VKAPI_ATTR VkBool32 VKAPI_CALL debugCallback(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
                                             VkDebugUtilsMessageTypeFlagsEXT,
                                             const VkDebugUtilsMessengerCallbackDataEXT* data, void*) {
    if (severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT) log::error("Vulkan: {}", data->pMessage);
    else if (severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT) log::warn("Vulkan: {}", data->pMessage);
    return VK_FALSE;
}

bool loadVulkan() {
    if (volkInitialize() == VK_SUCCESS) return true;
#if defined(__APPLE__)
    // Homebrew's loader isn't on the default dlopen search path.
    for (const char* path : {"/opt/homebrew/lib/libvulkan.1.dylib", "/usr/local/lib/libvulkan.1.dylib"}) {
        if (void* lib = dlopen(path, RTLD_NOW | RTLD_LOCAL)) {
            auto gipa = reinterpret_cast<PFN_vkGetInstanceProcAddr>(dlsym(lib, "vkGetInstanceProcAddr"));
            if (gipa) {
                volkInitializeCustom(gipa);
                return true;
            }
        }
    }
#endif
    return false;
}

bool VulkanDevice::init(const DeviceDesc& desc) {
    if (!loadVulkan()) {
        log::error("Vulkan: no Vulkan loader found");
        return false;
    }
    if (volkGetInstanceVersion() < VK_API_VERSION_1_3) {
        log::error("Vulkan: version 1.3 or newer is required");
        return false;
    }

    // --- Instance ---
    u32 extCount = 0;
    vkEnumerateInstanceExtensionProperties(nullptr, &extCount, nullptr);
    std::vector<VkExtensionProperties> available(extCount);
    vkEnumerateInstanceExtensionProperties(nullptr, &extCount, available.data());
    auto hasExt = [&](const char* name) {
        return std::any_of(available.begin(), available.end(),
                           [&](const VkExtensionProperties& e) { return std::strcmp(e.extensionName, name) == 0; });
    };
    std::vector<const char*> exts = {VK_KHR_SURFACE_EXTENSION_NAME};
    for (const char* platformExt : {"VK_EXT_metal_surface", "VK_KHR_win32_surface", "VK_KHR_xlib_surface",
                                    "VK_KHR_wayland_surface"})
        if (hasExt(platformExt)) exts.push_back(platformExt);
    VkInstanceCreateFlags flags = 0;
    if (hasExt(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME)) { // MoltenVK
        exts.push_back(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME);
        flags |= VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
    }
    const char* envValidation = std::getenv("AYANA_VALIDATION");
    const bool wantValidation = desc.enableValidation || (envValidation && *envValidation == '1');
    std::vector<const char*> layers;
    if (wantValidation) {
        u32 layerCount = 0;
        vkEnumerateInstanceLayerProperties(&layerCount, nullptr);
        std::vector<VkLayerProperties> props(layerCount);
        vkEnumerateInstanceLayerProperties(&layerCount, props.data());
        for (const VkLayerProperties& l : props)
            if (std::strcmp(l.layerName, "VK_LAYER_KHRONOS_validation") == 0) layers.push_back("VK_LAYER_KHRONOS_validation");
        if (layers.empty()) log::warn("Vulkan: validation requested but VK_LAYER_KHRONOS_validation isn't installed");
    }
    if (hasExt(VK_EXT_DEBUG_UTILS_EXTENSION_NAME)) {
        exts.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
        m_debugUtils = true;
    }
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "Ayana";
    app.pEngineName = "Ayana";
    app.apiVersion = VK_API_VERSION_1_3;
    VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ici.flags = flags;
    ici.pApplicationInfo = &app;
    ici.enabledExtensionCount = static_cast<u32>(exts.size());
    ici.ppEnabledExtensionNames = exts.data();
    ici.enabledLayerCount = static_cast<u32>(layers.size());
    ici.ppEnabledLayerNames = layers.data();
    VkResult created = vkCreateInstance(&ici, nullptr, &m_instance);
    if (created == VK_ERROR_LAYER_NOT_PRESENT && !layers.empty()) {
        log::warn("Vulkan: the validation layer is listed but failed to load; continuing without it");
        layers.clear();
        ici.enabledLayerCount = 0;
        created = vkCreateInstance(&ici, nullptr, &m_instance);
    }
    if (const VkResult r = created; r != VK_SUCCESS) {
        log::error("Vulkan: vkCreateInstance failed ({})", static_cast<int>(r));
        return false;
    }
    volkLoadInstance(m_instance);
    if (m_debugUtils && !layers.empty()) {
        VkDebugUtilsMessengerCreateInfoEXT mci{VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT};
        mci.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
        mci.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT |
                          VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT;
        mci.pfnUserCallback = debugCallback;
        vkCreateDebugUtilsMessengerEXT(m_instance, &mci, nullptr, &m_messenger);
    }

    // --- Physical device: discrete first, Vulkan 1.3 ---
    u32 count = 0;
    vkEnumeratePhysicalDevices(m_instance, &count, nullptr);
    std::vector<VkPhysicalDevice> gpus(count);
    vkEnumeratePhysicalDevices(m_instance, &count, gpus.data());
    int bestScore = -1;
    for (VkPhysicalDevice gpu : gpus) {
        VkPhysicalDeviceProperties p;
        vkGetPhysicalDeviceProperties(gpu, &p);
        if (p.apiVersion < VK_API_VERSION_1_3) continue;
        const int score = p.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU     ? 3
                          : p.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 2
                                                                                   : 1;
        if (score > bestScore) {
            bestScore = score;
            m_physical = gpu;
        }
    }
    if (!m_physical) {
        log::error("Vulkan: no Vulkan 1.3 device");
        return false;
    }
    VkPhysicalDeviceProperties props;
    vkGetPhysicalDeviceProperties(m_physical, &props);
    u32 qfCount = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(m_physical, &qfCount, nullptr);
    std::vector<VkQueueFamilyProperties> qfs(qfCount);
    vkGetPhysicalDeviceQueueFamilyProperties(m_physical, &qfCount, qfs.data());
    m_queueFamily = UINT32_MAX;
    for (u32 i = 0; i < qfCount; ++i)
        if (qfs[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) {
            m_queueFamily = i;
            break;
        }
    if (m_queueFamily == UINT32_MAX) {
        log::error("Vulkan: no graphics queue");
        return false;
    }

    m_timestampBits = qfs[m_queueFamily].timestampValidBits;
    m_timestampPeriod = static_cast<f64>(props.limits.timestampPeriod);

    // --- Device ---
    u32 devExtCount = 0;
    vkEnumerateDeviceExtensionProperties(m_physical, nullptr, &devExtCount, nullptr);
    std::vector<VkExtensionProperties> devExts(devExtCount);
    vkEnumerateDeviceExtensionProperties(m_physical, nullptr, &devExtCount, devExts.data());
    std::vector<const char*> deviceExts = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
    const auto offers = [&](const char* name) { return std::ranges::any_of(devExts, [&](const VkExtensionProperties& e) { return std::strcmp(e.extensionName, name) == 0; }); };
    if (offers("VK_KHR_portability_subset")) deviceExts.push_back("VK_KHR_portability_subset");
    VkPhysicalDeviceFeatures supported{};
    vkGetPhysicalDeviceFeatures(m_physical, &supported);
    // Rays (D-385), where all that they take is there.
    VkPhysicalDeviceRayQueryFeaturesKHR rayQueries{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR};
    VkPhysicalDeviceAccelerationStructureFeaturesKHR accelerations{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR};
    accelerations.pNext = &rayQueries;
    VkPhysicalDeviceVulkan12Features f12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
    const bool rays = offers(VK_KHR_RAY_QUERY_EXTENSION_NAME) && offers(VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME) && offers(VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME);
    if (rays) f12.pNext = &accelerations;
    VkPhysicalDeviceFeatures2 has{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
    has.pNext = &f12;
    vkGetPhysicalDeviceFeatures2(m_physical, &has);
    m_info.rayQueries = rays && rayQueries.rayQuery && accelerations.accelerationStructure && f12.bufferDeviceAddress;
    // Only what's used of all that it has. Slang turns half floats into whole ones by way of 16-bit numbers.
    const VkBool32 halves = f12.shaderFloat16;
    f12 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
    f12.shaderFloat16 = halves;
    if (m_info.rayQueries) {
        VkPhysicalDeviceAccelerationStructurePropertiesKHR limits{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_PROPERTIES_KHR};
        VkPhysicalDeviceProperties2 of{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
        of.pNext = &limits;
        vkGetPhysicalDeviceProperties2(m_physical, &of);
        m_rayAlignment = std::max<VkDeviceSize>(limits.minAccelerationStructureScratchOffsetAlignment, 256);
        for (const char* name : {VK_KHR_RAY_QUERY_EXTENSION_NAME, VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME, VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME}) deviceExts.push_back(name);
        f12.bufferDeviceAddress = VK_TRUE;
        rayQueries.pNext = nullptr;
        accelerations = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR};
        accelerations.accelerationStructure = VK_TRUE;
        accelerations.pNext = &rayQueries;
        f12.pNext = &accelerations;
    }
    m_info.wireframe = supported.fillModeNonSolid == VK_TRUE;
    m_anisotropy = supported.samplerAnisotropy == VK_TRUE;
    m_blockCompression = supported.textureCompressionBC == VK_TRUE;
    m_multiDraw = supported.multiDrawIndirect == VK_TRUE;
    VkPhysicalDeviceVulkan13Features f13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    f13.dynamicRendering = VK_TRUE;
    f13.synchronization2 = VK_TRUE;
    // Slang's SPIR-V declares DrawParameters (SV_VertexID / SV_InstanceID).
    VkPhysicalDeviceVulkan11Features f11{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES};
    f11.shaderDrawParameters = VK_TRUE;
    f11.pNext = &f13;
    f13.pNext = &f12;
    VkPhysicalDeviceFeatures2 features{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
    features.pNext = &f11;
    features.features.samplerAnisotropy = supported.samplerAnisotropy;
    features.features.shaderInt16 = supported.shaderInt16;
    features.features.textureCompressionBC = supported.textureCompressionBC;
    features.features.fillModeNonSolid = supported.fillModeNonSolid;
    features.features.multiDrawIndirect = supported.multiDrawIndirect;
    features.features.drawIndirectFirstInstance = supported.drawIndirectFirstInstance; // every desktop GPU has it, and so do lavapipe and MoltenVK
    const float priority = 1.0f;
    VkDeviceQueueCreateInfo qci{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qci.queueFamilyIndex = m_queueFamily;
    qci.queueCount = 1;
    qci.pQueuePriorities = &priority;
    VkDeviceCreateInfo dci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    dci.pNext = &features;
    dci.queueCreateInfoCount = 1;
    dci.pQueueCreateInfos = &qci;
    dci.enabledExtensionCount = static_cast<u32>(deviceExts.size());
    dci.ppEnabledExtensionNames = deviceExts.data();
    if (vkCreateDevice(m_physical, &dci, nullptr, &m_device) != VK_SUCCESS) {
        log::error("Vulkan: vkCreateDevice failed (needs dynamic rendering + synchronization2)");
        return false;
    }
    volkLoadDevice(m_device);
    loadPipelines(desc.cacheFolder);
    vkGetDeviceQueue(m_device, m_queueFamily, 0, &m_queue);

    VmaVulkanFunctions vf{};
    vf.vkGetInstanceProcAddr = vkGetInstanceProcAddr;
    vf.vkGetDeviceProcAddr = vkGetDeviceProcAddr;
    VmaAllocatorCreateInfo aci{};
    aci.physicalDevice = m_physical;
    aci.device = m_device;
    aci.instance = m_instance;
    aci.vulkanApiVersion = VK_API_VERSION_1_3;
    aci.pVulkanFunctions = &vf;
    if (m_info.rayQueries) aci.flags |= VMA_ALLOCATOR_CREATE_BUFFER_DEVICE_ADDRESS_BIT;
    if (vmaCreateAllocator(&aci, &m_allocator) != VK_SUCCESS) {
        log::error("Vulkan: VMA init failed");
        return false;
    }

    for (Frame& f : m_frames) {
        VkCommandPoolCreateInfo pci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        pci.queueFamilyIndex = m_queueFamily;
        vkCreateCommandPool(m_device, &pci, nullptr, &f.pool);
        VkFenceCreateInfo fci{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        fci.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        vkCreateFence(m_device, &fci, nullptr, &f.fence);
    }
    VkCommandPoolCreateInfo ipci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    ipci.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
    ipci.queueFamilyIndex = m_queueFamily;
    vkCreateCommandPool(m_device, &ipci, nullptr, &m_immediatePool);
    m_pools.push_back(newDescriptorPool());

    m_info.backend = Backend::Vulkan;
    m_info.adapterName = props.deviceName;
    m_info.shaderFormat = ShaderCodeFormat::SpirV;
    log::info("RHI: Vulkan {}.{} on {}{}", VK_API_VERSION_MAJOR(props.apiVersion), VK_API_VERSION_MINOR(props.apiVersion),
              m_info.adapterName, layers.empty() ? "" : " (validation)");
    return true;
}

VulkanDevice::~VulkanDevice() {
    if (!m_device) {
        if (m_instance) vkDestroyInstance(m_instance, nullptr);
        return;
    }
    vkDeviceWaitIdle(m_device);
    savePipelines();
    for (auto& q : m_deletion) {
        for (auto& fn : q) fn();
        q.clear();
    }
    m_accelerations.forEach([&](Acceleration& a) {
        vkDestroyAccelerationStructureKHR(m_device, a.structure, nullptr);
        for (const Buffer& b : {a.memory, a.scratch, a.instances})
            if (b.buffer) vmaDestroyBuffer(m_allocator, b.buffer, b.allocation);
    });
    m_buffers.forEach([&](Buffer& b) { vmaDestroyBuffer(m_allocator, b.buffer, b.allocation); });
    m_textures.forEach([&](Texture& t) { destroyNow(t); });
    m_samplers.forEach([&](Sampler& s) { vkDestroySampler(m_device, s.sampler, nullptr); });
    m_shaders.forEach([&](Shader& s) { vkDestroyShaderModule(m_device, s.module, nullptr); });
    m_pipelines.forEach([&](Pipeline& p) {
        vkDestroyPipeline(m_device, p.pipeline, nullptr);
        vkDestroyPipelineLayout(m_device, p.layout, nullptr);
    });
    m_setLayouts.forEach([&](SetLayout& l) { vkDestroyDescriptorSetLayout(m_device, l.layout, nullptr); });
    for (VkDescriptorPool p : m_pools) vkDestroyDescriptorPool(m_device, p, nullptr);
    for (Frame& f : m_frames) {
        vkDestroyCommandPool(m_device, f.pool, nullptr);
        vkDestroyFence(m_device, f.fence, nullptr);
        if (f.queries) vkDestroyQueryPool(m_device, f.queries, nullptr);
    }
    vkDestroyCommandPool(m_device, m_immediatePool, nullptr);
    vmaDestroyAllocator(m_allocator);
    vkDestroyDevice(m_device, nullptr);
    if (m_messenger) vkDestroyDebugUtilsMessengerEXT(m_instance, m_messenger, nullptr);
    vkDestroyInstance(m_instance, nullptr);
}

// --- Pipelines kept on disk (D-438) --------------------------------------------------------------

namespace {
// Before the driver's own data, which says which card and driver it's for but not whether it's whole.
struct PipelineFile {
    char magic[4] = {'A', 'Y', 'P', 'C'};
    u32 version = 1;
    u64 size = 0, hash = 0;
};
u64 hashOf(std::span<const u8> bytes) { // FNV-1a
    u64 h = 14695981039346656037ull;
    for (const u8 b : bytes) h = (h ^ b) * 1099511628211ull;
    return h;
}
} // namespace

void VulkanDevice::loadPipelines(const std::filesystem::path& folder) {
    if (folder.empty()) return;
    m_pipelineFile = folder / "pipelines-vulkan.bin";
    std::span<const u8> kept;
    const std::optional<std::vector<u8>> file = readFile(m_pipelineFile);
    constexpr usize kMost = 64u << 20; // pipelines of older versions stay in it: once it's this large, it begins anew
    if (file && file->size() > sizeof(PipelineFile) && file->size() < kMost) {
        PipelineFile head;
        std::memcpy(&head, file->data(), sizeof(head));
        const std::span<const u8> data = std::span(*file).subspan(sizeof(head));
        const PipelineFile good;
        if (std::memcmp(head.magic, good.magic, sizeof(head.magic)) == 0 && head.version == good.version && head.size == data.size() && head.hash == hashOf(data)) kept = data;
    }
    VkPipelineCacheCreateInfo ci{VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
    ci.initialDataSize = kept.size(); // another card's or driver's: the driver begins an empty one
    ci.pInitialData = kept.data();
    if (vkCreatePipelineCache(m_device, &ci, nullptr, &m_pipelineCache) != VK_SUCCESS) m_pipelineCache = VK_NULL_HANDLE;
    m_pipelinesKept = kept.empty() ? 0 : hashOf(kept);
}

// Written beside it first: another Ayana may be reading, and a full disk leaves the old one.
void VulkanDevice::savePipelines() {
    if (!m_pipelineCache) return;
    usize size = 0;
    std::vector<u8> data;
    if (vkGetPipelineCacheData(m_device, m_pipelineCache, &size, nullptr) == VK_SUCCESS && size > 0) {
        data.resize(size);
        if (vkGetPipelineCacheData(m_device, m_pipelineCache, &size, data.data()) != VK_SUCCESS) size = 0;
        data.resize(size);
    }
    vkDestroyPipelineCache(m_device, m_pipelineCache, nullptr);
    m_pipelineCache = VK_NULL_HANDLE;
    PipelineFile head;
    head.size = data.size();
    head.hash = hashOf(data);
    if (data.empty() || head.hash == m_pipelinesKept) return;
    std::error_code ec;
    std::filesystem::create_directories(m_pipelineFile.parent_path(), ec);
    std::filesystem::path part = m_pipelineFile;
    part += std::format(".{:x}.part", static_cast<u64>(std::chrono::steady_clock::now().time_since_epoch().count()));
    bool whole = false;
    {
        std::ofstream out(part, std::ios::binary);
        out.write(reinterpret_cast<const char*>(&head), sizeof(head));
        out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
        out.close();
        whole = out.good();
    }
    if (whole) std::filesystem::rename(part, m_pipelineFile, ec);
    if (!whole || ec) std::filesystem::remove(part, ec);
}

VkDescriptorPool VulkanDevice::newDescriptorPool() {
    VkDescriptorPoolSize sizes[] = {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1024},
                                          {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1024},
                                          {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1024},
                                          {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 4096},
                                          {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 512},
                                          {VK_DESCRIPTOR_TYPE_SAMPLER, 4096},
                                          {VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, 256}};
    VkDescriptorPoolCreateInfo pci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    pci.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
    pci.maxSets = 4096;
    pci.poolSizeCount = static_cast<u32>(std::size(sizes)) - (m_info.rayQueries ? 0 : 1);
    pci.pPoolSizes = sizes;
    VkDescriptorPool pool = VK_NULL_HANDLE;
    AYANA_VK_CHECK(vkCreateDescriptorPool(m_device, &pci, nullptr, &pool));
    return pool;
}

void VulkanDevice::immediate(const std::function<void(VkCommandBuffer)>& fn) {
    VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    ai.commandPool = m_immediatePool;
    ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    ai.commandBufferCount = 1;
    VkCommandBuffer cb = VK_NULL_HANDLE;
    vkAllocateCommandBuffers(m_device, &ai, &cb);
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(cb, &bi);
    fn(cb);
    vkEndCommandBuffer(cb);
    VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    si.commandBufferCount = 1;
    si.pCommandBuffers = &cb;
    vkQueueSubmit(m_queue, 1, &si, VK_NULL_HANDLE);
    vkQueueWaitIdle(m_queue);
    vkFreeCommandBuffers(m_device, m_immediatePool, 1, &cb);
}

// What a barrier waits for, and what waits for it. Conservative stages / access: correct everywhere; refined when
// profiling asks for it. Within a compute pass only dispatches wait for each other, and the pass begins and ends with a
// full barrier, so there it's compute alone (D-352): a run of full ones between dispatches hangs Intel's Gen11 GPUs.
template <class Barrier>
void setScope(Barrier& b, bool inCompute) {
    b.srcStageMask = b.dstStageMask = inCompute ? VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT : VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    b.srcAccessMask = inCompute ? VK_ACCESS_2_SHADER_WRITE_BIT : VK_ACCESS_2_MEMORY_WRITE_BIT;
    b.dstAccessMask = inCompute ? VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT
                                : VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
}

void imageBarrier(VkCommandBuffer cb, VkImage image, VkImageAspectFlags aspect, VkImageLayout from, VkImageLayout to,
                  bool inCompute = false) {
    VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    setScope(b, inCompute);
    b.oldLayout = from;
    b.newLayout = to;
    b.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = image;
    b.subresourceRange = {aspect, 0, VK_REMAINING_MIP_LEVELS, 0, VK_REMAINING_ARRAY_LAYERS};
    VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    dep.imageMemoryBarrierCount = 1;
    dep.pImageMemoryBarriers = &b;
    vkCmdPipelineBarrier2(cb, &dep);
}

BufferHandle VulkanDevice::createBuffer(const BufferDesc& desc) {
    VkBufferCreateInfo bci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bci.size = std::max<u64>(desc.size, 4);
    bci.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    if (any(desc.usage & BufferUsage::Vertex)) bci.usage |= VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
    if (any(desc.usage & BufferUsage::Index)) bci.usage |= VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
    if (any(desc.usage & BufferUsage::Uniform)) bci.usage |= VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
    if (any(desc.usage & BufferUsage::Storage)) bci.usage |= VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    if (any(desc.usage & BufferUsage::Indirect)) bci.usage |= VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT;
    if (any(desc.usage & BufferUsage::Rays) && m_info.rayQueries)
        bci.usage |= VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
    VmaAllocationCreateInfo aci{};
    aci.usage = VMA_MEMORY_USAGE_AUTO;
    if (desc.memory == MemoryType::Upload)
        aci.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT;
    else if (desc.memory == MemoryType::Readback)
        aci.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT;
    Buffer b;
    VmaAllocationInfo info{};
    if (vmaCreateBuffer(m_allocator, &bci, &aci, &b.buffer, &b.allocation, &info) != VK_SUCCESS) {
        log::error("Vulkan: failed to create a {} byte buffer", desc.size);
        return {};
    }
    b.mapped = info.pMappedData;
    b.desc = desc;
    b.desc.initialData = nullptr;
    b.desc.debugName = {};
    if (desc.initialData) {
        if (b.mapped) {
            std::memcpy(b.mapped, desc.initialData, desc.size);
        } else { // device-local: through a staging buffer
            const BufferHandle staging = createBuffer({.size = desc.size, .usage = BufferUsage::CopySrc,
                                                       .memory = MemoryType::Upload, .initialData = desc.initialData});
            const VkBuffer src = m_buffers.get(staging)->buffer;
            immediate([&](VkCommandBuffer cb) {
                const VkBufferCopy region{0, 0, desc.size};
                vkCmdCopyBuffer(cb, src, b.buffer, 1, &region);
            });
            Buffer dead = m_buffers.take(staging);
            vmaDestroyBuffer(m_allocator, dead.buffer, dead.allocation);
        }
    }
    return m_buffers.add(std::move(b));
}

TextureHandle VulkanDevice::createTexture(const TextureDesc& desc) {
    if (const char* error = textureError(desc)) {
        log::error("Vulkan: texture '{}' ({}x{}) wasn't created: {}", desc.debugName, desc.width, desc.height, error);
        return {};
    }
    const bool depth = isDepthFormat(desc.format);
    VkImageCreateInfo ici{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ici.imageType = VK_IMAGE_TYPE_2D;
    ici.format = toVk(desc.format);
    ici.extent = {desc.width, desc.height, 1};
    ici.mipLevels = desc.mipLevels;
    ici.arrayLayers = desc.layers;
    if (desc.type == TextureType::Cube) ici.flags = VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT;
    ici.samples = desc.sampleCount == 4 ? VK_SAMPLE_COUNT_4_BIT : VK_SAMPLE_COUNT_1_BIT; // every device has both
    ici.tiling = VK_IMAGE_TILING_OPTIMAL;
    if (desc.sampleCount == 1) ici.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    if (any(desc.usage & TextureUsage::Sampled) || (depth && desc.sampleCount > 1)) ici.usage |= VK_IMAGE_USAGE_SAMPLED_BIT; // resolveDepth() reads it
    if (any(desc.usage & TextureUsage::RenderTarget)) ici.usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    if (any(desc.usage & TextureUsage::DepthStencil)) ici.usage |= VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    if (any(desc.usage & TextureUsage::Storage)) ici.usage |= VK_IMAGE_USAGE_STORAGE_BIT;
    VmaAllocationCreateInfo aci{};
    aci.usage = VMA_MEMORY_USAGE_AUTO;
    Texture t;
    t.desc = desc;
    t.desc.initialData = nullptr;
    t.desc.debugName = {};
    t.aspect = depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
    if (vmaCreateImage(m_allocator, &ici, &aci, &t.image, &t.allocation, nullptr) != VK_SUCCESS) {
        log::error("Vulkan: failed to create a {}x{} texture", desc.width, desc.height);
        return {};
    }
    VkImageViewCreateInfo vci{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vci.image = t.image;
    vci.viewType = desc.type == TextureType::Cube      ? VK_IMAGE_VIEW_TYPE_CUBE
                   : desc.type == TextureType::Array2D ? VK_IMAGE_VIEW_TYPE_2D_ARRAY
                                                       : VK_IMAGE_VIEW_TYPE_2D;
    vci.format = ici.format;
    vci.subresourceRange = {t.aspect, 0, ici.mipLevels, 0, ici.arrayLayers};
    vkCreateImageView(m_device, &vci, nullptr, &t.view);
    if (desc.initialData) {
        const u64 size = textureDataSize(desc);
        const BufferHandle staging = createBuffer(
            {.size = size, .usage = BufferUsage::CopySrc, .memory = MemoryType::Upload, .initialData = desc.initialData});
        const VkBuffer src = m_buffers.get(staging)->buffer;
        const VkImageLayout finalLayout = any(desc.usage & TextureUsage::Sampled) ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL
                                                                                  : VK_IMAGE_LAYOUT_GENERAL;
        immediate([&](VkCommandBuffer cb) {
            imageBarrier(cb, t.image, t.aspect, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            std::vector<VkBufferImageCopy> regions;
            u64 offset = 0;
            for (u32 layer = 0; layer < desc.layers; ++layer)
                for (u32 mip = 0; mip < desc.mipLevels; ++mip) {
                    VkBufferImageCopy& region = regions.emplace_back();
                    region.bufferOffset = offset;
                    region.imageSubresource = {t.aspect, mip, layer, 1};
                    region.imageExtent = {mipSize(desc.width, mip), mipSize(desc.height, mip), 1};
                    offset += imageLayout(desc.format, region.imageExtent.width, region.imageExtent.height).size();
                }
            vkCmdCopyBufferToImage(cb, src, t.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, static_cast<u32>(regions.size()),
                                   regions.data());
            imageBarrier(cb, t.image, t.aspect, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, finalLayout);
        });
        t.layout = finalLayout;
        Buffer dead = m_buffers.take(staging);
        vmaDestroyBuffer(m_allocator, dead.buffer, dead.allocation);
    }
    return m_textures.add(std::move(t));
}

VkImageView VulkanDevice::attachmentView(Texture& t, u32 mip, u32 layer) {
    AYANA_VERIFY(mip < t.desc.mipLevels && layer < t.desc.layers, "attachment: no such mip level or layer");
    if (t.single()) return t.view;
    if (t.attachmentViews.empty()) t.attachmentViews.resize(usize{t.desc.mipLevels} * t.desc.layers, VK_NULL_HANDLE);
    VkImageView& view = t.attachmentViews[usize{layer} * t.desc.mipLevels + mip];
    if (!view) {
        VkImageViewCreateInfo vci{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vci.image = t.image;
        vci.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vci.format = toVk(t.desc.format);
        vci.subresourceRange = {t.aspect, mip, 1, layer, 1};
        AYANA_VK_CHECK(vkCreateImageView(m_device, &vci, nullptr, &view));
    }
    return view;
}

void VulkanDevice::destroyNow(const Texture& t) {
    if (t.view) vkDestroyImageView(m_device, t.view, nullptr);
    for (const VkImageView view : t.attachmentViews)
        if (view) vkDestroyImageView(m_device, view, nullptr);
    if (t.allocation) vmaDestroyImage(m_allocator, t.image, t.allocation);
}

SamplerHandle VulkanDevice::createSampler(const SamplerDesc& desc) {
    VkSamplerCreateInfo sci{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    sci.magFilter = toVk(desc.magFilter);
    sci.minFilter = toVk(desc.minFilter);
    sci.mipmapMode = desc.mipFilter == Filter::Linear ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
    sci.addressModeU = toVk(desc.addressU);
    sci.addressModeV = toVk(desc.addressV);
    sci.addressModeW = toVk(desc.addressW);
    sci.anisotropyEnable = m_anisotropy && desc.maxAnisotropy > 1 ? VK_TRUE : VK_FALSE;
    sci.maxAnisotropy = static_cast<float>(std::max(1u, desc.maxAnisotropy));
    sci.maxLod = VK_LOD_CLAMP_NONE;
    sci.compareEnable = desc.compareEnable ? VK_TRUE : VK_FALSE;
    sci.compareOp = toVk(desc.compare);
    Sampler s;
    AYANA_VK_CHECK(vkCreateSampler(m_device, &sci, nullptr, &s.sampler));
    return m_samplers.add(std::move(s));
}

ShaderHandle VulkanDevice::createShader(const ShaderDesc& desc) {
    if (desc.format != ShaderCodeFormat::SpirV || desc.code.size() % 4 != 0) {
        log::error("Vulkan: shader '{}' isn't SPIR-V", desc.debugName);
        return {};
    }
    VkShaderModuleCreateInfo ci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    ci.codeSize = desc.code.size();
    ci.pCode = reinterpret_cast<const u32*>(desc.code.data());
    Shader s;
    if (vkCreateShaderModule(m_device, &ci, nullptr, &s.module) != VK_SUCCESS) {
        log::error("Vulkan: shader '{}' failed to load", desc.debugName);
        return {};
    }
    s.entry = std::string(desc.entryPoint);
    s.stage = desc.stage;
    return m_shaders.add(std::move(s));
}

DescriptorSetLayoutHandle VulkanDevice::createDescriptorSetLayout(const DescriptorSetLayoutDesc& desc) {
    std::vector<VkDescriptorSetLayoutBinding> bindings;
    for (const DescriptorBinding& b : desc.bindings)
        if (b.type != DescriptorType::Acceleration || m_info.rayQueries) bindings.push_back({b.binding, toVk(b.type), 1, toVk(b.stages), nullptr});
    VkDescriptorSetLayoutCreateInfo ci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    ci.bindingCount = static_cast<u32>(bindings.size());
    ci.pBindings = bindings.data();
    SetLayout l;
    AYANA_VK_CHECK(vkCreateDescriptorSetLayout(m_device, &ci, nullptr, &l.layout));
    l.bindings.assign(desc.bindings.begin(), desc.bindings.end());
    const auto same = std::ranges::find_if(m_layoutKinds, [&](const std::vector<DescriptorBinding>& k) {
        return std::ranges::equal(k, l.bindings, [](const DescriptorBinding& a, const DescriptorBinding& b) { return a.binding == b.binding && a.type == b.type && a.stages == b.stages; });
    });
    l.kind = static_cast<u32>(same - m_layoutKinds.begin());
    if (same == m_layoutKinds.end()) m_layoutKinds.push_back(l.bindings);
    return m_setLayouts.add(std::move(l));
}

DescriptorSetHandle VulkanDevice::createDescriptorSet(DescriptorSetLayoutHandle layoutHandle) {
    SetLayout* layout = m_setLayouts.get(layoutHandle);
    AYANA_VERIFY(layout, "invalid descriptor set layout");
    DescriptorSet s;
    s.kind = layout->kind;
    for (int attempt = 0; attempt < 2 && !s.set; ++attempt) {
        VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        ai.descriptorPool = m_pools.back();
        ai.descriptorSetCount = 1;
        ai.pSetLayouts = &layout->layout;
        if (vkAllocateDescriptorSets(m_device, &ai, &s.set) == VK_SUCCESS) s.pool = m_pools.back();
        else m_pools.push_back(newDescriptorPool()); // full: start another pool
    }
    if (!s.set) {
        log::error("Vulkan: descriptor set allocation failed");
        return {};
    }
    for (const DescriptorBinding& b : layout->bindings)
        if (b.type == DescriptorType::StorageTexture) s.storageTextures.push_back(b.binding);
    return m_sets.add(std::move(s));
}

void VulkanDevice::updateDescriptorSet(DescriptorSetHandle h, std::span<const DescriptorWrite> writes) {
    DescriptorSet* set = m_sets.get(h);
    AYANA_VERIFY(set, "invalid descriptor set");
    // The set's layout isn't stored on the set: infer each write's type from what it carries.
    std::vector<VkWriteDescriptorSet> vw;
    std::vector<VkDescriptorBufferInfo> buffers(writes.size());
    std::vector<VkDescriptorImageInfo> images(writes.size());
    std::vector<VkWriteDescriptorSetAccelerationStructureKHR> scenes(writes.size());
    vw.reserve(writes.size());
    for (usize i = 0; i < writes.size(); ++i) {
        const DescriptorWrite& w = writes[i];
        VkWriteDescriptorSet x{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        x.dstSet = set->set;
        x.dstBinding = w.binding;
        x.descriptorCount = 1;
        if (w.buffer) {
            const Buffer* b = m_buffers.get(w.buffer);
            if (!b) continue;
            buffers[i] = {b->buffer, w.offset, w.range ? w.range : VK_WHOLE_SIZE};
            x.pBufferInfo = &buffers[i];
            x.descriptorType = any(b->desc.usage & BufferUsage::Storage) ? VK_DESCRIPTOR_TYPE_STORAGE_BUFFER
                                                                         : VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
        } else if (w.texture) {
            Texture* t = m_textures.get(w.texture);
            if (!t) continue;
            const bool storage = std::ranges::find(set->storageTextures, w.binding) != set->storageTextures.end();
            const VkImageView view = w.mip == kAllMips && !storage ? t->view : attachmentView(*t, w.mip == kAllMips ? 0 : w.mip, w.layer);
            images[i] = {VK_NULL_HANDLE, view, storage ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
            x.pImageInfo = &images[i];
            x.descriptorType = storage ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE : VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        } else if (w.sampler) {
            const Sampler* s = m_samplers.get(w.sampler);
            if (!s) continue;
            images[i] = {s->sampler, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED};
            x.pImageInfo = &images[i];
            x.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
        } else if (w.acceleration) {
            const Acceleration* a = m_accelerations.get(w.acceleration);
            if (!a) continue;
            scenes[i] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR, nullptr, 1, &a->structure};
            x.pNext = &scenes[i];
            x.descriptorType = VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;
        } else {
            continue;
        }
        vw.push_back(x);
    }
    vkUpdateDescriptorSets(m_device, static_cast<u32>(vw.size()), vw.data(), 0, nullptr);
}

PipelineHandle VulkanDevice::createGraphicsPipeline(const GraphicsPipelineDesc& desc) {
    Shader* vs = m_shaders.get(desc.vertexShader);
    Shader* fs = m_shaders.get(desc.fragmentShader);
    if (!vs) {
        log::error("Vulkan: pipeline '{}' has no vertex shader", desc.debugName);
        return {};
    }
    Pipeline p;
    std::vector<VkDescriptorSetLayout> setLayouts;
    for (DescriptorSetLayoutHandle h : desc.setLayouts)
        if (SetLayout* l = m_setLayouts.get(h)) {
            setLayouts.push_back(l->layout);
            p.setKinds.push_back(l->kind);
        }
    VkPipelineLayoutCreateInfo lci{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    lci.setLayoutCount = static_cast<u32>(setLayouts.size());
    lci.pSetLayouts = setLayouts.data();
    AYANA_VK_CHECK(vkCreatePipelineLayout(m_device, &lci, nullptr, &p.layout));

    std::vector<VkPipelineShaderStageCreateInfo> stages;
    for (Shader* s : {vs, fs}) {
        if (!s) continue;
        VkPipelineShaderStageCreateInfo si{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
        si.stage = s->stage == ShaderStage::Fragment ? VK_SHADER_STAGE_FRAGMENT_BIT : VK_SHADER_STAGE_VERTEX_BIT;
        si.module = s->module;
        si.pName = s->entry.c_str();
        stages.push_back(si);
    }
    std::vector<VkVertexInputBindingDescription> vbs;
    for (u32 i = 0; i < desc.vertexBuffers.size(); ++i)
        vbs.push_back({i, desc.vertexBuffers[i].stride,
                       desc.vertexBuffers[i].perInstance ? VK_VERTEX_INPUT_RATE_INSTANCE : VK_VERTEX_INPUT_RATE_VERTEX});
    std::vector<VkVertexInputAttributeDescription> attrs;
    for (const VertexAttribute& a : desc.vertexAttributes) attrs.push_back({a.location, a.bufferSlot, toVk(a.format), a.offset});
    VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    vi.vertexBindingDescriptionCount = static_cast<u32>(vbs.size());
    vi.pVertexBindingDescriptions = vbs.data();
    vi.vertexAttributeDescriptionCount = static_cast<u32>(attrs.size());
    vi.pVertexAttributeDescriptions = attrs.data();
    VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    switch (desc.topology) {
    case PrimitiveTopology::TriangleList: ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST; break;
    case PrimitiveTopology::TriangleStrip: ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP; break;
    case PrimitiveTopology::LineList: ia.topology = VK_PRIMITIVE_TOPOLOGY_LINE_LIST; break;
    case PrimitiveTopology::PointList: ia.topology = VK_PRIMITIVE_TOPOLOGY_POINT_LIST; break;
    }
    VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    vp.viewportCount = 1;
    vp.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    rs.polygonMode = desc.wireframe && m_info.wireframe ? VK_POLYGON_MODE_LINE : VK_POLYGON_MODE_FILL;
    rs.cullMode = desc.cullMode == CullMode::None    ? VK_CULL_MODE_NONE
                  : desc.cullMode == CullMode::Front ? VK_CULL_MODE_FRONT_BIT
                                                     : VK_CULL_MODE_BACK_BIT;
    // The negative-height viewport keeps Metal's winding convention.
    rs.frontFace = desc.frontFace == FrontFace::CounterClockwise ? VK_FRONT_FACE_COUNTER_CLOCKWISE : VK_FRONT_FACE_CLOCKWISE;
    rs.lineWidth = 1.0f;
    rs.depthBiasEnable = desc.depth.biasConstant != 0.0f || desc.depth.biasSlope != 0.0f ? VK_TRUE : VK_FALSE;
    rs.depthBiasConstantFactor = desc.depth.biasConstant;
    rs.depthBiasSlopeFactor = desc.depth.biasSlope;
    VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    ms.rasterizationSamples = desc.sampleCount == 4 ? VK_SAMPLE_COUNT_4_BIT : VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    ds.depthTestEnable = desc.depth.testEnable ? VK_TRUE : VK_FALSE;
    ds.depthWriteEnable = desc.depth.writeEnable ? VK_TRUE : VK_FALSE;
    ds.depthCompareOp = toVk(desc.depth.compare);
    std::vector<VkPipelineColorBlendAttachmentState> blends;
    std::vector<VkFormat> colorFormats;
    for (usize i = 0; i < desc.colorFormats.size(); ++i) {
        colorFormats.push_back(toVk(desc.colorFormats[i]));
        VkPipelineColorBlendAttachmentState b{};
        b.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT |
                           VK_COLOR_COMPONENT_A_BIT;
        if (i < desc.blend.size() && desc.blend[i].enable) {
            const BlendState& s = desc.blend[i];
            b.blendEnable = VK_TRUE;
            b.srcColorBlendFactor = toVk(s.srcColor);
            b.dstColorBlendFactor = toVk(s.dstColor);
            b.colorBlendOp = s.colorOp == BlendOp::Add ? VK_BLEND_OP_ADD : VK_BLEND_OP_SUBTRACT;
            b.srcAlphaBlendFactor = toVk(s.srcAlpha);
            b.dstAlphaBlendFactor = toVk(s.dstAlpha);
            b.alphaBlendOp = s.alphaOp == BlendOp::Add ? VK_BLEND_OP_ADD : VK_BLEND_OP_SUBTRACT;
        }
        blends.push_back(b);
    }
    VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    cb.attachmentCount = static_cast<u32>(blends.size());
    cb.pAttachments = blends.data();
    const VkDynamicState dyn[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dy{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dy.dynamicStateCount = 2;
    dy.pDynamicStates = dyn;
    VkPipelineRenderingCreateInfo ri{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
    ri.colorAttachmentCount = static_cast<u32>(colorFormats.size());
    ri.pColorAttachmentFormats = colorFormats.data();
    ri.depthAttachmentFormat = toVk(desc.depthFormat);
    if (desc.depthFormat == Format::D32FloatS8Uint) ri.stencilAttachmentFormat = ri.depthAttachmentFormat;
    VkGraphicsPipelineCreateInfo pci{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    pci.pNext = &ri;
    pci.stageCount = static_cast<u32>(stages.size());
    pci.pStages = stages.data();
    pci.pVertexInputState = &vi;
    pci.pInputAssemblyState = &ia;
    pci.pViewportState = &vp;
    pci.pRasterizationState = &rs;
    pci.pMultisampleState = &ms;
    pci.pDepthStencilState = &ds;
    pci.pColorBlendState = &cb;
    pci.pDynamicState = &dy;
    pci.layout = p.layout;
    if (vkCreateGraphicsPipelines(m_device, m_pipelineCache, 1, &pci, nullptr, &p.pipeline) != VK_SUCCESS) {
        log::error("Vulkan: pipeline '{}' failed", desc.debugName);
        vkDestroyPipelineLayout(m_device, p.layout, nullptr);
        return {};
    }
    return m_pipelines.add(std::move(p));
}

PipelineHandle VulkanDevice::depthResolve(Format to, bool furthest) {
    PipelineHandle& made = m_depthResolve.pipelines[{to, furthest}];
    if (made) return made;
    if (!m_depthResolve.layout) {
        const DescriptorBinding depths{.binding = 0, .type = DescriptorType::SampledTexture, .stages = ShaderStage::Fragment};
        m_depthResolve.layout = createDescriptorSetLayout({.bindings = {&depths, 1}});
    }
    const shaders::ShaderCodes codes = shaders::depth_resolve::codes();
    const ShaderHandle vs = createShader(shaderDesc(*this, codes, ShaderStage::Vertex, "vsResolve", "DepthResolve"));
    const ShaderHandle fs = createShader(shaderDesc(*this, codes, ShaderStage::Fragment, furthest ? "fsFurthest" : "fsFirst", "DepthResolve"));
    made = createGraphicsPipeline({.vertexShader = vs,
                                   .fragmentShader = fs,
                                   .setLayouts = {&m_depthResolve.layout, 1},
                                   .cullMode = CullMode::None,
                                   .depth = {.testEnable = true, .writeEnable = true, .compare = CompareOp::Always},
                                   .depthFormat = to,
                                   .debugName = "DepthResolve"});
    destroy(vs);
    destroy(fs);
    return made;
}

PipelineHandle VulkanDevice::createComputePipeline(const ComputePipelineDesc& desc) {
    const Shader* shader = m_shaders.get(desc.shader);
    if (!shader) {
        log::error("Vulkan: pipeline '{}' has no shader", desc.debugName);
        return {};
    }
    Pipeline p;
    p.point = VK_PIPELINE_BIND_POINT_COMPUTE;
    std::vector<VkDescriptorSetLayout> setLayouts;
    for (DescriptorSetLayoutHandle h : desc.setLayouts)
        if (SetLayout* l = m_setLayouts.get(h)) {
            setLayouts.push_back(l->layout);
            p.setKinds.push_back(l->kind);
        }
    VkPipelineLayoutCreateInfo lci{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    lci.setLayoutCount = static_cast<u32>(setLayouts.size());
    lci.pSetLayouts = setLayouts.data();
    AYANA_VK_CHECK(vkCreatePipelineLayout(m_device, &lci, nullptr, &p.layout));
    VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    ci.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    ci.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
    ci.stage.module = shader->module;
    ci.stage.pName = shader->entry.c_str();
    ci.layout = p.layout;
    if (vkCreateComputePipelines(m_device, m_pipelineCache, 1, &ci, nullptr, &p.pipeline) != VK_SUCCESS) {
        log::error("Vulkan: pipeline '{}' failed", desc.debugName);
        vkDestroyPipelineLayout(m_device, p.layout, nullptr);
        return {};
    }
    return m_pipelines.add(std::move(p));
}

Buffer VulkanDevice::rayMemory(VkDeviceSize size, VkBufferUsageFlags usage, bool written) {
    VkBufferCreateInfo bci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bci.size = std::max<VkDeviceSize>(size, 256);
    bci.usage = usage | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
    VmaAllocationCreateInfo aci{};
    aci.usage = VMA_MEMORY_USAGE_AUTO;
    if (written) aci.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT;
    Buffer b;
    VmaAllocationInfo info{};
    AYANA_VK_CHECK(vmaCreateBufferWithAlignment(m_allocator, &bci, &aci, m_rayAlignment, &b.buffer, &b.allocation, &info));
    b.mapped = info.pMappedData;
    return b;
}

AccelerationHandle VulkanDevice::createAcceleration(const AccelerationDesc& desc) {
    if (!m_info.rayQueries) return {};
    Acceleration a;
    const bool ofInstances = desc.maxInstances > 0;
    u32 most = desc.maxInstances;
    if (ofInstances) {
        a.maxInstances = desc.maxInstances;
        a.instances = rayMemory(u64{desc.maxInstances} * sizeof(VkAccelerationStructureInstanceKHR) * kMaxFramesInFlight,
                                VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR, true);
        a.geometry.geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR;
        a.geometry.geometry.instances = {VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR};
    } else {
        const Buffer* vertices = m_buffers.get(desc.vertices);
        const Buffer* indices = m_buffers.get(desc.indices);
        most = a.triangles = (indices ? desc.indexCount : desc.vertexCount) / 3;
        if (!vertices || a.triangles == 0) {
            log::error("Vulkan: acceleration structure '{}' has no triangles", desc.debugName);
            return {};
        }
        VkAccelerationStructureGeometryTrianglesDataKHR t{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR};
        t.vertexFormat = VK_FORMAT_R32G32B32_SFLOAT;
        t.vertexData.deviceAddress = addressOf(*vertices) + desc.vertexOffset;
        t.vertexStride = desc.vertexStride;
        t.maxVertex = desc.vertexCount - 1;
        t.indexType = VK_INDEX_TYPE_NONE_KHR;
        if (indices) {
            t.indexType = desc.indexType == IndexType::U16 ? VK_INDEX_TYPE_UINT16 : VK_INDEX_TYPE_UINT32;
            t.indexData.deviceAddress = addressOf(*indices) + desc.indexOffset;
        }
        a.geometry.geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR;
        a.geometry.geometry.triangles = t;
        a.geometry.flags = VK_GEOMETRY_OPAQUE_BIT_KHR; // an instance can say otherwise
    }
    const bool again = ofInstances || desc.rebuilt;
    a.flags = again ? VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT_KHR : VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
    VkAccelerationStructureBuildGeometryInfoKHR build{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR};
    build.type = ofInstances ? VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR : VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
    build.flags = a.flags;
    build.geometryCount = 1;
    build.pGeometries = &a.geometry;
    VkAccelerationStructureBuildSizesInfoKHR sizes{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR};
    vkGetAccelerationStructureBuildSizesKHR(m_device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &build, &most, &sizes);
    a.memory = rayMemory(sizes.accelerationStructureSize, VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR);
    a.scratchSize = sizes.buildScratchSize;
    if (again) a.scratch = rayMemory(a.scratchSize, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
    VkAccelerationStructureCreateInfoKHR ci{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR};
    ci.buffer = a.memory.buffer;
    ci.size = sizes.accelerationStructureSize;
    ci.type = build.type;
    AYANA_VK_CHECK(vkCreateAccelerationStructureKHR(m_device, &ci, nullptr, &a.structure));
    VkAccelerationStructureDeviceAddressInfoKHR where{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR};
    where.accelerationStructure = a.structure;
    a.address = vkGetAccelerationStructureDeviceAddressKHR(m_device, &where);
    return m_accelerations.add(std::move(a));
}

void VulkanDevice::destroy(AccelerationHandle h) {
    if (!m_accelerations.get(h)) return;
    const Acceleration a = m_accelerations.take(h);
    defer([this, s = a.structure] { vkDestroyAccelerationStructureKHR(m_device, s, nullptr); });
    for (const Buffer& b : {a.memory, a.scratch, a.instances}) release(b);
}
void VulkanDevice::destroy(BufferHandle h) {
    if (!m_buffers.get(h)) return;
    Buffer b = m_buffers.take(h);
    defer([this, b] { vmaDestroyBuffer(m_allocator, b.buffer, b.allocation); });
}
void VulkanDevice::destroy(TextureHandle h) {
    if (!m_textures.get(h)) return;
    Texture t = m_textures.take(h);
    defer([this, t] { destroyNow(t); });
}
void VulkanDevice::destroy(SamplerHandle h) {
    if (!m_samplers.get(h)) return;
    Sampler s = m_samplers.take(h);
    defer([this, s] { vkDestroySampler(m_device, s.sampler, nullptr); });
}
void VulkanDevice::destroy(ShaderHandle h) {
    if (!m_shaders.get(h)) return;
    Shader s = m_shaders.take(h);
    vkDestroyShaderModule(m_device, s.module, nullptr); // only used at pipeline creation
}
void VulkanDevice::destroy(PipelineHandle h) {
    if (!m_pipelines.get(h)) return;
    Pipeline p = m_pipelines.take(h);
    defer([this, p] {
        vkDestroyPipeline(m_device, p.pipeline, nullptr);
        vkDestroyPipelineLayout(m_device, p.layout, nullptr);
    });
}
void VulkanDevice::destroy(DescriptorSetLayoutHandle h) {
    if (!m_setLayouts.get(h)) return;
    SetLayout l = m_setLayouts.take(h);
    defer([this, l] { vkDestroyDescriptorSetLayout(m_device, l.layout, nullptr); });
}
void VulkanDevice::destroy(DescriptorSetHandle h) {
    if (!m_sets.get(h)) return;
    DescriptorSet s = m_sets.take(h);
    defer([this, s] { vkFreeDescriptorSets(m_device, s.pool, 1, &s.set); });
}

// --- Frames ----------------------------------------------------------------------------------

void VulkanDevice::beginFrame() {
    ++m_frameNumber;
    m_frameIndex = static_cast<u32>(m_frameNumber % kMaxFramesInFlight);
    Frame& f = m_frames[m_frameIndex];
    vkWaitForFences(m_device, 1, &f.fence, VK_TRUE, UINT64_MAX);
    vkResetFences(m_device, 1, &f.fence);
    for (auto& fn : m_deletion[m_frameIndex]) fn(); // this slot's previous frame has finished
    m_deletion[m_frameIndex].clear();
    vkResetCommandPool(m_device, f.pool, 0);
    f.used = 0;
    m_usedLists = 0;
    readTimings(f);
    f.timed = timingsSupported() && (m_timingsOn || m_frameNumber < m_timedUntil) ? m_frameNumber : 0;
}

void VulkanDevice::setTimings(bool on) {
    m_timingsOn = on && timingsSupported();
    if (m_timingsOn) makeTimings();
}

void VulkanDevice::timeNextFrames() {
    m_timedUntil = m_frameNumber + 8;
    if (timingsSupported() && !m_frames[0].queries) makeTimings();
}

void VulkanDevice::makeTimings() {
    for (Frame& f : m_frames) {
        if (f.queries) continue;
        VkQueryPoolCreateInfo ci{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
        ci.queryType = VK_QUERY_TYPE_TIMESTAMP;
        ci.queryCount = kTimedPasses * 2;
        if (vkCreateQueryPool(m_device, &ci, nullptr, &f.queries) != VK_SUCCESS) {
            log::warn("Vulkan: no GPU timings: the query pool couldn't be made");
            f.queries = VK_NULL_HANDLE;
            m_timestampBits = 0;
            m_timingsOn = false;
            return;
        }
    }
}

bool VulkanDevice::timePassStart(VkCommandBuffer cb, std::string_view name) {
    Frame& f = m_frames[m_frameIndex];
    if (f.timed == 0 || f.passes.size() == kTimedPasses) return false;
    vkCmdWriteTimestamp2(cb, VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, f.queries, static_cast<u32>(f.passes.size()) * 2);
    f.passes.emplace_back(name.empty() ? "(unnamed)" : name);
    return true;
}

void VulkanDevice::timePassEnd(VkCommandBuffer cb) {
    Frame& f = m_frames[m_frameIndex];
    vkCmdWriteTimestamp2(cb, VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT, f.queries, static_cast<u32>(f.passes.size()) * 2 - 1);
}

// The GPU has finished the frame that last used this slot.
void VulkanDevice::readTimings(Frame& f) {
    if (f.timed == 0 || f.passes.empty()) return;
    const u32 count = static_cast<u32>(f.passes.size()) * 2;
    std::vector<u64> ticks(count);
    const VkResult r = vkGetQueryPoolResults(m_device, f.queries, 0, count, count * sizeof(u64), ticks.data(), sizeof(u64),
                                             VK_QUERY_RESULT_64_BIT);
    if (r == VK_SUCCESS) { // not ready: a list that was recorded but never submitted
        const u64 mask = m_timestampBits >= 64 ? ~u64{0} : (u64{1} << m_timestampBits) - 1;
        const auto ms = [&](u64 from, u64 to) { return static_cast<f64>((to - from) & mask) * m_timestampPeriod / 1e6; };
        m_gpuTimes.frame = f.timed;
        m_gpuTimes.passes.clear();
        m_gpuTimes.totalMs = 0.0;
        for (usize i = 0; i < f.passes.size(); ++i) {
            m_gpuTimes.passes.push_back({std::move(f.passes[i]), ms(ticks[i * 2], ticks[i * 2 + 1])});
            m_gpuTimes.totalMs = std::max(m_gpuTimes.totalMs, ms(ticks[0], ticks[i * 2 + 1]));
        }
        u64 end = ticks[1];
        for (usize i = 1; i < f.passes.size(); ++i)
            if (ms(ticks[0], ticks[i * 2 + 1]) > ms(ticks[0], end)) end = ticks[i * 2 + 1];
        const bool overlaps = m_lastEnd != 0 && ((m_lastEnd - ticks[0]) & mask) < mask / 2; // the counter begins again at times
        const f64 before = overlaps ? ms(ticks[0], m_lastEnd) : 0.0;
        m_gpuTimes.busyMs = std::max(0.0, m_gpuTimes.totalMs - before);
        if (before < m_gpuTimes.totalMs) m_lastEnd = end;
    }
    f.passes.clear();
}

GpuMemory VulkanDevice::memory() {
    GpuMemory out;
    const auto size = [this](VmaAllocation a) {
        VmaAllocationInfo info{};
        vmaGetAllocationInfo(m_allocator, a, &info);
        return info.size;
    };
    m_buffers.forEach([&](Buffer& b) {
        ++out.buffers;
        out.bufferBytes += size(b.allocation);
    });
    m_textures.forEach([&](Texture& t) {
        if (!t.allocation) return; // the window's images aren't ours
        ++out.textures;
        out.textureBytes += size(t.allocation);
    });
    const VkPhysicalDeviceMemoryProperties* props = nullptr;
    vmaGetMemoryProperties(m_allocator, &props);
    std::array<VmaBudget, VK_MAX_MEMORY_HEAPS> budgets{};
    vmaGetHeapBudgets(m_allocator, budgets.data());
    for (u32 i = 0; i < props->memoryHeapCount; ++i) {
        out.heapBytes += budgets[i].statistics.blockBytes;
        if (props->memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) out.budgetBytes += budgets[i].budget;
    }
    return out;
}

void VulkanDevice::endFrame() {
    // An empty submit signals the frame fence after all of the frame's work (in-order queue).
    vkQueueSubmit(m_queue, 0, nullptr, m_frames[m_frameIndex].fence);
}

CommandList* VulkanDevice::beginCommandList() {
    Frame& f = m_frames[m_frameIndex];
    if (f.used == f.buffers.size()) {
        VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        ai.commandPool = f.pool;
        ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        ai.commandBufferCount = 1;
        VkCommandBuffer cb = VK_NULL_HANDLE;
        vkAllocateCommandBuffers(m_device, &ai, &cb);
        f.buffers.push_back(cb);
    }
    if (m_usedLists == m_lists.size()) m_lists.push_back(std::make_unique<VulkanCommandList>(*this));
    VulkanCommandList* list = m_lists[m_usedLists++].get();
    list->begin(f.buffers[f.used++]);
    if (f.timed != 0 && m_usedLists == 1) // before any pass of the frame
        vkCmdResetQueryPool(list->handle(), f.queries, 0, kTimedPasses * 2);
    return list;
}

void VulkanDevice::submit(CommandList* list, const SubmitDesc& desc) {
    auto* vl = static_cast<VulkanCommandList*>(list);
    auto* swap = static_cast<VulkanSwapchain*>(desc.present);
    if (swap && swap->hasImage()) // the presentation engine wants PRESENT_SRC
        if (Texture* t = texture(swap->currentImage())) vl->transition(*t, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
    vkEndCommandBuffer(vl->handle());
    VkCommandBuffer cb = vl->handle();
    VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    si.commandBufferCount = 1;
    si.pCommandBuffers = &cb;
    const VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
    VkSemaphore wait = m_activeSwapchain ? m_activeSwapchain->takeAcquireSemaphore() : VK_NULL_HANDLE;
    if (wait) {
        si.waitSemaphoreCount = 1;
        si.pWaitSemaphores = &wait;
        si.pWaitDstStageMask = &waitStage;
    }
    VkSemaphore signal = VK_NULL_HANDLE;
    if (swap && swap->hasImage()) {
        signal = swap->renderFinished();
        si.signalSemaphoreCount = 1;
        si.pSignalSemaphores = &signal;
    }
    AYANA_VK_CHECK(vkQueueSubmit(m_queue, 1, &si, VK_NULL_HANDLE));
    if (swap && swap->hasImage()) swap->present(m_queue);
}

std::unique_ptr<Swapchain> VulkanDevice::createSwapchain(const SwapchainDesc& desc) {
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    const platform::NativeSurface& s = desc.surface;
    switch (s.kind) {
#if defined(__APPLE__)
    case platform::SurfaceKind::MetalLayer: {
        VkMetalSurfaceCreateInfoEXT ci{VK_STRUCTURE_TYPE_METAL_SURFACE_CREATE_INFO_EXT};
        ci.pLayer = static_cast<const CAMetalLayer*>(s.handle);
        if (vkCreateMetalSurfaceEXT) vkCreateMetalSurfaceEXT(m_instance, &ci, nullptr, &surface);
        break;
    }
#elif defined(_WIN32)
    case platform::SurfaceKind::Win32Window: {
        VkWin32SurfaceCreateInfoKHR ci{VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR};
        ci.hwnd = static_cast<HWND>(s.handle);
        ci.hinstance = static_cast<HINSTANCE>(s.display);
        if (vkCreateWin32SurfaceKHR) vkCreateWin32SurfaceKHR(m_instance, &ci, nullptr, &surface);
        break;
    }
#else
    case platform::SurfaceKind::XlibWindow: {
        VkXlibSurfaceCreateInfoKHR ci{VK_STRUCTURE_TYPE_XLIB_SURFACE_CREATE_INFO_KHR};
        ci.dpy = static_cast<Display*>(s.display);
        ci.window = static_cast<Window>(reinterpret_cast<uintptr_t>(s.handle));
        auto create = reinterpret_cast<PFN_vkCreateXlibSurfaceKHR>(vkGetInstanceProcAddr(m_instance, "vkCreateXlibSurfaceKHR"));
        if (create) create(m_instance, &ci, nullptr, &surface);
        break;
    }
    case platform::SurfaceKind::WaylandSurface: {
        VkWaylandSurfaceCreateInfoKHR ci{VK_STRUCTURE_TYPE_WAYLAND_SURFACE_CREATE_INFO_KHR};
        ci.display = static_cast<wl_display*>(s.display);
        ci.surface = static_cast<wl_surface*>(s.handle);
        auto create =
            reinterpret_cast<PFN_vkCreateWaylandSurfaceKHR>(vkGetInstanceProcAddr(m_instance, "vkCreateWaylandSurfaceKHR"));
        if (create) create(m_instance, &ci, nullptr, &surface);
        break;
    }
#endif
    default: break;
    }
    if (!surface) {
        log::error("Vulkan: couldn't create a surface for this window");
        return nullptr;
    }
    VkBool32 presentable = VK_FALSE;
    vkGetPhysicalDeviceSurfaceSupportKHR(m_physical, m_queueFamily, surface, &presentable);
    if (!presentable) {
        log::error("Vulkan: the graphics queue can't present to this window");
        vkDestroySurfaceKHR(m_instance, surface, nullptr);
        return nullptr;
    }
    auto swap = std::make_unique<VulkanSwapchain>(*this, surface, desc);
    if (!swap->ok()) return nullptr;
    m_activeSwapchain = swap.get();
    return swap;
}

// --- Swapchain -------------------------------------------------------------------------------

VulkanSwapchain::VulkanSwapchain(VulkanDevice& device, VkSurfaceKHR surface, const SwapchainDesc& desc)
    : m_device(device), m_surface(surface), m_format(desc.format), m_vsync(desc.vsync), m_width(desc.width),
      m_height(desc.height) {
    for (VkSemaphore& s : m_acquired) {
        VkSemaphoreCreateInfo ci{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        vkCreateSemaphore(device.vkDevice(), &ci, nullptr, &s);
    }
    create();
}

VulkanSwapchain::~VulkanSwapchain() {
    vkDeviceWaitIdle(m_device.vkDevice());
    destroySwapchain();
    for (VkSemaphore s : m_acquired) vkDestroySemaphore(m_device.vkDevice(), s, nullptr);
    vkDestroySurfaceKHR(m_device.instance(), m_surface, nullptr);
    m_device.forgetSwapchain(this);
}

void VulkanSwapchain::destroySwapchain() {
    for (TextureHandle h : m_images) {
        if (Texture* t = m_device.texture(h)) vkDestroyImageView(m_device.vkDevice(), t->view, nullptr);
        m_device.removeTexture(h);
    }
    m_images.clear();
    for (VkSemaphore s : m_renderFinished) vkDestroySemaphore(m_device.vkDevice(), s, nullptr);
    m_renderFinished.clear();
    if (m_swapchain) vkDestroySwapchainKHR(m_device.vkDevice(), m_swapchain, nullptr);
    m_swapchain = VK_NULL_HANDLE;
}

void VulkanSwapchain::create() {
    VkSurfaceCapabilitiesKHR caps;
    vkGetPhysicalDeviceSurfaceCapabilitiesKHR(m_device.physicalDevice(), m_surface, &caps);
    VkExtent2D extent{m_width, m_height};
    if (caps.currentExtent.width != UINT32_MAX) extent = caps.currentExtent;
    extent.width = std::clamp(extent.width, caps.minImageExtent.width, caps.maxImageExtent.width);
    extent.height = std::clamp(extent.height, caps.minImageExtent.height, caps.maxImageExtent.height);
    if (extent.width == 0 || extent.height == 0) return; // minimized
    u32 imageCount = std::max(caps.minImageCount + 1, kMaxFramesInFlight);
    if (caps.maxImageCount) imageCount = std::min(imageCount, caps.maxImageCount);
    VkSwapchainCreateInfoKHR ci{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
    ci.surface = m_surface;
    ci.minImageCount = imageCount;
    ci.imageFormat = toVk(m_format);
    ci.imageColorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
    ci.imageExtent = extent;
    ci.imageArrayLayers = 1;
    ci.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT; // screenshots read it back
    ci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    ci.preTransform = caps.currentTransform;
    ci.compositeAlpha = (caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR)
                            ? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR
                            : VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
    ci.presentMode = VK_PRESENT_MODE_FIFO_KHR; // every device has it: vsync
    if (!m_vsync) { // the first the surface offers of immediate (tears) and mailbox (doesn't)
        u32 n = 0;
        vkGetPhysicalDeviceSurfacePresentModesKHR(m_device.physicalDevice(), m_surface, &n, nullptr);
        std::vector<VkPresentModeKHR> modes(n);
        vkGetPhysicalDeviceSurfacePresentModesKHR(m_device.physicalDevice(), m_surface, &n, modes.data());
        for (const VkPresentModeKHR want : {VK_PRESENT_MODE_IMMEDIATE_KHR, VK_PRESENT_MODE_MAILBOX_KHR})
            if (std::find(modes.begin(), modes.end(), want) != modes.end()) {
                ci.presentMode = want;
                break;
            }
    }
    ci.clipped = VK_TRUE;
    if (vkCreateSwapchainKHR(m_device.vkDevice(), &ci, nullptr, &m_swapchain) != VK_SUCCESS) {
        log::error("Vulkan: swapchain creation failed");
        m_swapchain = VK_NULL_HANDLE;
        return;
    }
    m_width = extent.width;
    m_height = extent.height;
    u32 count = 0;
    vkGetSwapchainImagesKHR(m_device.vkDevice(), m_swapchain, &count, nullptr);
    std::vector<VkImage> images(count);
    vkGetSwapchainImagesKHR(m_device.vkDevice(), m_swapchain, &count, images.data());
    for (VkImage img : images) {
        Texture t;
        t.image = img;
        t.desc = {.width = m_width, .height = m_height, .format = m_format,
                  .usage = TextureUsage::RenderTarget | TextureUsage::CopySrc};
        VkImageViewCreateInfo vci{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vci.image = img;
        vci.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vci.format = ci.imageFormat;
        vci.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        vkCreateImageView(m_device.vkDevice(), &vci, nullptr, &t.view);
        m_images.push_back(m_device.addTexture(std::move(t)));
        VkSemaphoreCreateInfo sci{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        VkSemaphore sem = VK_NULL_HANDLE;
        vkCreateSemaphore(m_device.vkDevice(), &sci, nullptr, &sem);
        m_renderFinished.push_back(sem);
    }
    m_dirty = false;
}

void VulkanSwapchain::resize(u32 width, u32 height) {
    if (width == 0 || height == 0 || (width == m_width && height == m_height && m_swapchain)) return;
    m_width = width;
    m_height = height;
    m_dirty = true;
}

TextureHandle VulkanSwapchain::acquireNextImage() {
    m_imageIndex = UINT32_MAX;
    m_device.setActiveSwapchain(this);
    for (int attempt = 0; attempt < 2; ++attempt) {
        if (m_dirty || !m_swapchain) {
            vkDeviceWaitIdle(m_device.vkDevice());
            destroySwapchain();
            create();
            if (!m_swapchain) return {};
        }
        VkSemaphore sem = m_acquired[m_device.frameIndex()];
        u32 index = 0;
        const VkResult r = vkAcquireNextImageKHR(m_device.vkDevice(), m_swapchain, UINT64_MAX, sem, VK_NULL_HANDLE, &index);
        if (r == VK_ERROR_OUT_OF_DATE_KHR) {
            m_dirty = true;
            continue;
        }
        if (r != VK_SUCCESS && r != VK_SUBOPTIMAL_KHR) return {};
        m_imageIndex = index;
        m_pendingAcquire = sem;
        return m_images[index];
    }
    return {};
}

void VulkanSwapchain::present(VkQueue queue) {
    VkSemaphore wait = m_renderFinished[m_imageIndex];
    VkPresentInfoKHR pi{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
    pi.waitSemaphoreCount = 1;
    pi.pWaitSemaphores = &wait;
    pi.swapchainCount = 1;
    pi.pSwapchains = &m_swapchain;
    pi.pImageIndices = &m_imageIndex;
    const VkResult r = vkQueuePresentKHR(queue, &pi);
    if (r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_SUBOPTIMAL_KHR) m_dirty = true;
    m_imageIndex = UINT32_MAX;
}

// --- Command list ----------------------------------------------------------------------------

void VulkanCommandList::begin(VkCommandBuffer cb) {
    m_cb = cb;
    m_pipeline = nullptr;
    m_sets = {};
    m_inPass = false;
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(cb, &bi);
}

void VulkanCommandList::transition(Texture& t, VkImageLayout newLayout) {
    if (t.layout == newLayout) return;
    AYANA_VERIFY(!m_inPass, "image layout transition inside a render pass");
    imageBarrier(m_cb, t.image, t.aspect, t.layout, newLayout, m_inCompute);
    t.layout = newLayout;
}

void VulkanCommandList::memoryBarrier() {
    VkMemoryBarrier2 b{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
    setScope(b, m_inCompute);
    VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    dep.memoryBarrierCount = 1;
    dep.pMemoryBarriers = &b;
    vkCmdPipelineBarrier2(m_cb, &dep);
}

void VulkanCommandList::beginRenderPass(const RenderPassDesc& desc) {
    AYANA_VERIFY(!m_inPass && !m_inCompute, "a pass is already open");
    std::array<VkRenderingAttachmentInfo, kMaxColorAttachments> colors{};
    VkExtent2D extent{0, 0};
    m_passTargets.clear();
    m_depthResolve = {};
    for (usize i = 0; i < desc.colors.size(); ++i) {
        const ColorAttachment& c = desc.colors[i];
        Texture* t = m_device.texture(c.texture);
        if (!t) continue;
        // Loading keeps the content; otherwise the old content can be discarded (unless other levels or layers have some).
        if (c.load != LoadOp::Load && t->single()) t->layout = VK_IMAGE_LAYOUT_UNDEFINED;
        transition(*t, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        VkRenderingAttachmentInfo& a = colors[i];
        a.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
        a.imageView = m_device.attachmentView(*t, c.mip, c.layer);
        a.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        a.loadOp = c.load == LoadOp::Clear  ? VK_ATTACHMENT_LOAD_OP_CLEAR
                   : c.load == LoadOp::Load ? VK_ATTACHMENT_LOAD_OP_LOAD
                                            : VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        a.storeOp = c.store == StoreOp::Store ? VK_ATTACHMENT_STORE_OP_STORE : VK_ATTACHMENT_STORE_OP_DONT_CARE;
        a.clearValue.color = {{c.clear.r, c.clear.g, c.clear.b, c.clear.a}};
        extent = {mipSize(t->desc.width, c.mip), mipSize(t->desc.height, c.mip)};
        m_passTargets.push_back(c.texture);
        if (Texture* to = m_device.texture(c.resolve)) {
            to->layout = VK_IMAGE_LAYOUT_UNDEFINED; // all of it is written
            transition(*to, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
            a.resolveMode = VK_RESOLVE_MODE_AVERAGE_BIT;
            a.resolveImageView = m_device.attachmentView(*to, 0, 0);
            a.resolveImageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            m_passTargets.push_back(c.resolve);
        }
    }
    VkRenderingAttachmentInfo depth{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    Texture* d = m_device.texture(desc.depth.texture);
    if (d) {
        if (desc.depth.load != LoadOp::Load && d->single()) d->layout = VK_IMAGE_LAYOUT_UNDEFINED;
        transition(*d, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);
        depth.imageView = m_device.attachmentView(*d, desc.depth.mip, desc.depth.layer);
        depth.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
        depth.loadOp = desc.depth.load == LoadOp::Clear  ? VK_ATTACHMENT_LOAD_OP_CLEAR
                       : desc.depth.load == LoadOp::Load ? VK_ATTACHMENT_LOAD_OP_LOAD
                                                         : VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        depth.storeOp = desc.depth.store == StoreOp::Store ? VK_ATTACHMENT_STORE_OP_STORE : VK_ATTACHMENT_STORE_OP_DONT_CARE;
        depth.clearValue.depthStencil = {desc.depth.clearDepth, 0};
        if (desc.depth.store == StoreOp::Store) m_passTargets.push_back(desc.depth.texture);
        if (m_device.texture(desc.depth.resolve)) {
            depth.storeOp = VK_ATTACHMENT_STORE_OP_STORE; // until resolveDepth() has read it
            m_depthResolve = {.from = desc.depth.texture, .to = desc.depth.resolve, .furthest = desc.depth.resolveFurthest};
            m_passTargets.push_back(desc.depth.resolve);
        }
        if (extent.width == 0) extent = {mipSize(d->desc.width, desc.depth.mip), mipSize(d->desc.height, desc.depth.mip)};
    }
    VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
    ri.renderArea = {{0, 0}, extent};
    ri.layerCount = 1;
    ri.colorAttachmentCount = static_cast<u32>(desc.colors.size());
    ri.pColorAttachments = colors.data();
    if (d) ri.pDepthAttachment = &depth;
    if (m_device.debugUtils() && !desc.debugName.empty()) pushDebugGroup(desc.debugName);
    m_passTimed = m_device.timePassStart(m_cb, desc.debugName);
    vkCmdBeginRendering(m_cb, &ri);
    m_inPass = true;
    // Defaults matching Metal: the full target as viewport and scissor.
    setViewport({0.0f, 0.0f, static_cast<f32>(extent.width), static_cast<f32>(extent.height), 0.0f, 1.0f});
    setScissor({0, 0, extent.width, extent.height});
    m_passHasDebugGroup = m_device.debugUtils() && !desc.debugName.empty();
}

void VulkanCommandList::endRenderPass() {
    vkCmdEndRendering(m_cb);
    m_inPass = false;
    if (m_depthResolve.to) resolveDepth(m_depthResolve);
    if (m_passTimed) m_device.timePassEnd(m_cb);
    if (m_passHasDebugGroup) popDebugGroup();
    // Attachments that can be sampled are ready for it right away.
    for (TextureHandle h : m_passTargets)
        if (Texture* t = m_device.texture(h); t && any(t->desc.usage & TextureUsage::Sampled))
            transition(*t, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    m_passTargets.clear();
}

// A triangle over the whole picture, rather than Vulkan's own depth resolve (D-388).
void VulkanCommandList::resolveDepth(const DepthResolve& r) {
    const PipelineHandle pipeline = m_device.depthResolve(m_device.texture(r.to)->desc.format, r.furthest);
    const DescriptorSetHandle set = m_device.createDescriptorSet(m_device.depthResolveLayout());
    if (!pipeline || !set) return;
    const DescriptorWrite depths{.binding = 0, .texture = r.from};
    m_device.updateDescriptorSet(set, {&depths, 1});
    Texture *from = m_device.texture(r.from), *to = m_device.texture(r.to);
    transition(*from, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    to->layout = VK_IMAGE_LAYOUT_UNDEFINED; // all of it is written
    transition(*to, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);
    VkRenderingAttachmentInfo depth{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    depth.imageView = m_device.attachmentView(*to, 0, 0);
    depth.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
    depth.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    depth.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
    ri.renderArea = {{0, 0}, {to->desc.width, to->desc.height}};
    ri.layerCount = 1;
    ri.pDepthAttachment = &depth;
    vkCmdBeginRendering(m_cb, &ri);
    setViewport({0.0f, 0.0f, static_cast<f32>(to->desc.width), static_cast<f32>(to->desc.height), 0.0f, 1.0f});
    setScissor({0, 0, to->desc.width, to->desc.height});
    const Pipeline* p = m_device.pipeline(pipeline);
    const VkDescriptorSet bound = m_device.descriptorSet(set)->set;
    vkCmdBindPipeline(m_cb, VK_PIPELINE_BIND_POINT_GRAPHICS, p->pipeline);
    vkCmdBindDescriptorSets(m_cb, VK_PIPELINE_BIND_POINT_GRAPHICS, p->layout, 0, 1, &bound, 0, nullptr);
    vkCmdDraw(m_cb, 3, 1, 0, 0);
    vkCmdEndRendering(m_cb);
    m_device.destroy(set); // once the GPU is done with it
    m_pipeline = nullptr;  // it has to be set again
}

void VulkanCommandList::beginComputePass(std::string_view debugName) {
    AYANA_VERIFY(!m_inPass && !m_inCompute, "a pass is already open");
    m_passHasDebugGroup = m_device.debugUtils() && !debugName.empty();
    if (m_passHasDebugGroup) pushDebugGroup(debugName);
    memoryBarrier(); // what was copied or written before
    m_passTimed = m_device.timePassStart(m_cb, debugName);
    m_inCompute = true;
}

void VulkanCommandList::endComputePass() {
    AYANA_VERIFY(m_inCompute, "no compute pass open");
    if (m_passTimed) m_device.timePassEnd(m_cb);
    m_inCompute = false;
    memoryBarrier();
    if (m_passHasDebugGroup) popDebugGroup();
}

void VulkanCommandList::buildAccelerations(std::span<const AccelerationHandle> triangles) {
    AYANA_VERIFY(!m_inPass && !m_inCompute, "buildAccelerations inside a pass");
    const VkDeviceSize alignment = m_device.rayAlignment();
    const auto part = [&](VkDeviceSize size) { return (size + alignment - 1) / alignment * alignment; };
    std::vector<const Acceleration*> all;
    VkDeviceSize shared = 0; // those built once share memory that goes after this frame, each with its part of it
    for (const AccelerationHandle h : triangles)
        if (const Acceleration* a = m_device.acceleration(h); a && a->triangles > 0) {
            all.push_back(a);
            if (!a->scratch.buffer) shared += part(a->scratchSize);
        }
    if (all.empty()) return;
    Buffer scratch;
    if (shared) {
        scratch = m_device.rayMemory(shared, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
        m_device.release(scratch);
    }
    std::vector<VkAccelerationStructureBuildGeometryInfoKHR> builds;
    std::vector<VkAccelerationStructureBuildRangeInfoKHR> ranges(all.size());
    std::vector<const VkAccelerationStructureBuildRangeInfoKHR*> rangeOf;
    VkDeviceAddress at = shared ? m_device.addressOf(scratch) : 0;
    for (usize i = 0; i < all.size(); ++i) {
        const Acceleration& a = *all[i];
        VkAccelerationStructureBuildGeometryInfoKHR b{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR};
        b.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
        b.flags = a.flags;
        b.dstAccelerationStructure = a.structure;
        b.geometryCount = 1;
        b.pGeometries = &a.geometry;
        if (a.scratch.buffer) b.scratchData.deviceAddress = m_device.addressOf(a.scratch);
        else {
            b.scratchData.deviceAddress = at;
            at += part(a.scratchSize);
        }
        builds.push_back(b);
        ranges[i].primitiveCount = a.triangles;
        rangeOf.push_back(&ranges[i]);
    }
    memoryBarrier();
    vkCmdBuildAccelerationStructuresKHR(m_cb, static_cast<u32>(builds.size()), builds.data(), rangeOf.data());
    memoryBarrier();
}

void VulkanCommandList::buildInstances(AccelerationHandle of, std::span<const AccelerationInstance> instances) {
    AYANA_VERIFY(!m_inPass && !m_inCompute, "buildInstances inside a pass");
    Acceleration* a = m_device.acceleration(of);
    if (!a || a->maxInstances == 0) return;
    const VkDeviceSize offset = u64{m_device.frameIndex()} * a->maxInstances * sizeof(VkAccelerationStructureInstanceKHR);
    u8* out = static_cast<u8*>(a->instances.mapped) + offset;
    u32 count = 0;
    for (const AccelerationInstance& i : instances) {
        const Acceleration* t = m_device.acceleration(i.triangles);
        if (!t || count == a->maxInstances) continue;
        VkAccelerationStructureInstanceKHR d{};
        std::memcpy(&d.transform, i.transform, sizeof d.transform);
        d.instanceCustomIndex = i.id & 0xffffffu;
        d.mask = i.mask;
        d.flags = VK_GEOMETRY_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT_KHR | (i.opaque ? VK_GEOMETRY_INSTANCE_FORCE_OPAQUE_BIT_KHR : VK_GEOMETRY_INSTANCE_FORCE_NO_OPAQUE_BIT_KHR);
        d.accelerationStructureReference = t->address;
        std::memcpy(out + u64{count++} * sizeof d, &d, sizeof d);
    }
    a->geometry.geometry.instances.data.deviceAddress = m_device.addressOf(a->instances) + offset;
    VkAccelerationStructureBuildGeometryInfoKHR b{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR};
    b.type = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR;
    b.flags = a->flags;
    b.dstAccelerationStructure = a->structure;
    b.geometryCount = 1;
    b.pGeometries = &a->geometry;
    b.scratchData.deviceAddress = m_device.addressOf(a->scratch);
    VkAccelerationStructureBuildRangeInfoKHR range{};
    range.primitiveCount = count;
    const VkAccelerationStructureBuildRangeInfoKHR* ranges = &range;
    memoryBarrier();
    vkCmdBuildAccelerationStructuresKHR(m_cb, 1, &b, &ranges);
    memoryBarrier();
}

void VulkanCommandList::dispatch(u32 x, u32 y, u32 z) {
    AYANA_VERIFY(m_inCompute && m_pipeline, "dispatch needs a compute pass and a pipeline");
    flushBindings();
    vkCmdDispatch(m_cb, x, y, z);
}

void VulkanCommandList::drawIndexedIndirect(BufferHandle arguments, u64 offset, u32 count, u32 /*instances*/) {
    Buffer* b = m_device.buffer(arguments);
    AYANA_VERIFY(b, "invalid buffer in drawIndexedIndirect");
    flushBindings();
    constexpr u32 kStride = sizeof(DrawIndexedArguments);
    static_assert(kStride == sizeof(VkDrawIndexedIndirectCommand));
    if (m_device.multiDraw() || count <= 1) vkCmdDrawIndexedIndirect(m_cb, b->buffer, offset, count, kStride);
    else
        for (u32 i = 0; i < count; ++i) vkCmdDrawIndexedIndirect(m_cb, b->buffer, offset + u64{i} * kStride, 1, kStride);
}

void VulkanCommandList::setPipeline(PipelineHandle h) {
    Pipeline* p = m_device.pipeline(h);
    AYANA_VERIFY(p, "invalid pipeline");
    AYANA_VERIFY((p->point == VK_PIPELINE_BIND_POINT_COMPUTE) == m_inCompute, "the pipeline isn't for this kind of pass");
    if (p == m_pipeline) return;
    m_pipeline = p;
    vkCmdBindPipeline(m_cb, p->point, p->pipeline);
    for (BoundSet& s : m_sets) s.dirty = true; // rebind against the new layout
}

void VulkanCommandList::setViewport(const Viewport& v) {
    // Negative height: y up in clip space, like Metal.
    const VkViewport vp{v.x, v.y + v.height, v.width, -v.height, v.minDepth, v.maxDepth};
    vkCmdSetViewport(m_cb, 0, 1, &vp);
}

void VulkanCommandList::setScissor(const Rect& r) {
    const VkRect2D rect{{std::max(0, r.x), std::max(0, r.y)}, {r.width, r.height}};
    vkCmdSetScissor(m_cb, 0, 1, &rect);
}

void VulkanCommandList::setVertexBuffer(u32 slot, BufferHandle h, u64 offset) {
    Buffer* b = m_device.buffer(h);
    if (!b) return;
    vkCmdBindVertexBuffers(m_cb, slot, 1, &b->buffer, &offset);
}

void VulkanCommandList::setIndexBuffer(BufferHandle h, IndexType type, u64 offset) {
    Buffer* b = m_device.buffer(h);
    if (!b) return;
    vkCmdBindIndexBuffer(m_cb, b->buffer, offset, type == IndexType::U16 ? VK_INDEX_TYPE_UINT16 : VK_INDEX_TYPE_UINT32);
}

void VulkanCommandList::bindDescriptorSet(u32 setIndex, DescriptorSetHandle set, std::span<const u32> offsets) {
    AYANA_VERIFY(setIndex < kMaxDescriptorSets, "descriptor set index out of range");
    BoundSet& b = m_sets[setIndex];
    b.set = set;
    b.offsetCount = static_cast<u32>(std::min<usize>(offsets.size(), b.offsets.size()));
    std::copy_n(offsets.begin(), b.offsetCount, b.offsets.begin());
    b.dirty = true;
}

void VulkanCommandList::flushBindings() {
    if (!m_pipeline) return;
    // Only the sets the current pipeline declares (a stale higher set must not be bound).
    for (u32 i = 0; i < m_pipeline->setKinds.size(); ++i) {
        BoundSet& b = m_sets[i];
        if (!b.dirty) continue;
        DescriptorSet* s = m_device.descriptorSet(b.set);
        if (!s || s->kind != m_pipeline->setKinds[i]) continue; // what an earlier pipeline had there: this one doesn't use it, or it would have been set
        vkCmdBindDescriptorSets(m_cb, m_pipeline->point, m_pipeline->layout, i, 1, &s->set, b.offsetCount,
                                b.offsets.data());
        b.dirty = false;
    }
}

void VulkanCommandList::draw(u32 vertexCount, u32 instanceCount, u32 firstVertex, u32 firstInstance) {
    flushBindings();
    vkCmdDraw(m_cb, vertexCount, instanceCount, firstVertex, firstInstance);
}

void VulkanCommandList::drawIndexed(u32 indexCount, u32 instanceCount, u32 firstIndex, i32 vertexOffset, u32 firstInstance) {
    flushBindings();
    vkCmdDrawIndexed(m_cb, indexCount, instanceCount, firstIndex, vertexOffset, firstInstance);
}

void VulkanCommandList::barrier(std::span<const TextureBarrier> textures, std::span<const BufferBarrier> buffers) {
    if (m_inPass) return; // layouts were prepared when the pass began
    for (const TextureBarrier& tb : textures)
        if (Texture* t = m_device.texture(tb.texture)) {
            // Drawing onto what the pass before drew: no new layout, but this one has to wait for that one.
            if (tb.before == tb.after && t->layout == layoutFor(tb.after)) memoryBarrier();
            transition(*t, layoutFor(tb.after));
        }
    if (!buffers.empty()) memoryBarrier();
}

void VulkanCommandList::copyBuffer(BufferHandle src, u64 srcOffset, BufferHandle dst, u64 dstOffset, u64 size) {
    Buffer* s = m_device.buffer(src);
    Buffer* d = m_device.buffer(dst);
    AYANA_VERIFY(s && d, "invalid buffer in copyBuffer");
    AYANA_VERIFY(!m_inPass && !m_inCompute, "copyBuffer inside a pass");
    memoryBarrier();
    const VkBufferCopy region{srcOffset, dstOffset, size};
    vkCmdCopyBuffer(m_cb, s->buffer, d->buffer, 1, &region);
    memoryBarrier();
}

void VulkanCommandList::copyTextureToBuffer(TextureHandle src, BufferHandle dst, u64 dstOffset, u32 mip, u32 layer) {
    Texture* t = m_device.texture(src);
    Buffer* d = m_device.buffer(dst);
    AYANA_VERIFY(t && d, "invalid resource in copyTextureToBuffer");
    AYANA_VERIFY(!m_inPass && !m_inCompute, "copyTextureToBuffer inside a pass");
    AYANA_VERIFY(mip < t->desc.mipLevels && layer < t->desc.layers, "copyTextureToBuffer: no such mip level or layer");
    const VkImageLayout before = t->layout;
    transition(*t, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    VkBufferImageCopy region{};
    region.bufferOffset = dstOffset;
    region.imageSubresource = {t->aspect, mip, layer, 1};
    region.imageExtent = {mipSize(t->desc.width, mip), mipSize(t->desc.height, mip), 1};
    vkCmdCopyImageToBuffer(m_cb, t->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, d->buffer, 1, &region);
    if (before != VK_IMAGE_LAYOUT_UNDEFINED) transition(*t, before);
    memoryBarrier();
}

void VulkanCommandList::copyBufferToTexture(BufferHandle src, u64 srcOffset, u32 bytesPerRow, TextureHandle dst,
                                            const Rect& r, u32 mip, u32 layer) {
    Buffer* s = m_device.buffer(src);
    Texture* t = m_device.texture(dst);
    AYANA_VERIFY(s && t, "invalid resource in copyBufferToTexture");
    AYANA_VERIFY(!m_inPass && !m_inCompute, "copyBufferToTexture inside a pass");
    AYANA_VERIFY(mip < t->desc.mipLevels && layer < t->desc.layers, "copyBufferToTexture: no such mip level or layer");
    transition(*t, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkBufferImageCopy region{};
    region.bufferOffset = srcOffset;
    region.bufferRowLength = bytesPerRow / std::max(1u, formatBytesPerPixel(t->desc.format));
    region.imageSubresource = {t->aspect, mip, layer, 1};
    region.imageOffset = {r.x, r.y, 0};
    region.imageExtent = {r.width, r.height, 1};
    vkCmdCopyBufferToImage(m_cb, s->buffer, t->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
    transition(*t, any(t->desc.usage & TextureUsage::Sampled) ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL
                                                             : VK_IMAGE_LAYOUT_GENERAL);
}

void VulkanCommandList::pushDebugGroup(std::string_view name) {
    if (!m_device.debugUtils() || !vkCmdBeginDebugUtilsLabelEXT) return;
    const std::string label(name);
    VkDebugUtilsLabelEXT l{VK_STRUCTURE_TYPE_DEBUG_UTILS_LABEL_EXT};
    l.pLabelName = label.c_str();
    vkCmdBeginDebugUtilsLabelEXT(m_cb, &l);
}

void VulkanCommandList::popDebugGroup() {
    if (m_device.debugUtils() && vkCmdEndDebugUtilsLabelEXT) vkCmdEndDebugUtilsLabelEXT(m_cb);
}

std::unique_ptr<Device> createVulkanDevice(const DeviceDesc& desc) {
    auto device = std::make_unique<VulkanDevice>();
    if (!device->init(desc)) return nullptr;
    return device;
}

} // namespace
} // namespace ayana::rhi::vulkan

extern "C" void ayana_register_ayana_rhi_vulkan() {
#if defined(__APPLE__)
    constexpr auto surface = ayana::platform::SurfaceKind::MetalLayer; // MoltenVK draws into a CAMetalLayer
#elif defined(_WIN32)
    constexpr auto surface = ayana::platform::SurfaceKind::Win32Window;
#else
    constexpr auto surface = ayana::platform::SurfaceKind::XlibWindow; // the window reports Wayland when it runs there
#endif
    ayana::rhi::registerBackend({"vulkan", ayana::rhi::Backend::Vulkan, surface, ayana::rhi::vulkan::createVulkanDevice});
}
