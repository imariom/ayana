#pragma once

#include "ayana/core/ShaderCode.h"
#include "ayana/platform/Platform.h"
#include "ayana/rhi/CommandList.h"
#include "ayana/rhi/Types.h"

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace ayana::rhi {

struct SwapchainDesc {
    platform::NativeSurface surface;
    u32 width = 0; // pixels
    u32 height = 0;
    Format format = Format::BGRA8Unorm;
    bool vsync = true;
};

class Swapchain {
public:
    virtual ~Swapchain() = default;
    virtual void resize(u32 width, u32 height) = 0;
    // Waits for the display (no tearing; the frame rate is the screen's) or presents at once (M3-G step 19).
    virtual void setVsync(bool /*on*/) {}
    virtual bool vsync() const { return true; }
    // Returns the next backbuffer, or a null handle if none is available
    // (e.g. minimized window). Call once per frame after Device::beginFrame().
    virtual TextureHandle acquireNextImage() = 0;
    virtual Format format() const = 0;
    virtual u32 width() const = 0;
    virtual u32 height() const = 0;
};

struct DeviceDesc {
    bool enableValidation = false;
    // Where pipelines are kept for the next start (D-438). Empty: nowhere. Vulkan's only: the system keeps Metal's and Direct3D's.
    std::filesystem::path cacheFolder = {};
};

struct DeviceInfo {
    Backend backend = Backend::Metal;
    std::string adapterName;
    ShaderCodeFormat shaderFormat = ShaderCodeFormat::MetalSource; // what createShader() consumes
    bool wireframe = true;        // GraphicsPipelineDesc::wireframe works; else such a pipeline fills its triangles
    bool rayQueries = false;      // AccelerationDesc, and RayQuery in fragment and compute shaders
};

struct SubmitDesc {
    Swapchain* present = nullptr; // present the acquired image after this list
};

// How long the GPU took for one frame's render passes (D-208), by RenderPassDesc::debugName, in recording order.
// Passes can overlap on tile-based GPUs, so they can add up to more than totalMs.
struct GpuPassTime {
    std::string name;
    f64 ms = 0.0;
};
struct GpuFrameTimes {
    u64 frame = 0;      // Device::frameNumber() it was measured in; 0: nothing measured yet
    f64 totalMs = 0.0;  // from the first pass's start to the last one's end
    f64 busyMs = 0.0;   // the same, but from when the frame before was done if that was later: what each frame takes when they overlap
    std::vector<GpuPassTime> passes;
};

// What the device's resources take, as allocated.
struct GpuMemory {
    u64 textureBytes = 0;
    u64 bufferBytes = 0;
    u32 textures = 0;
    u32 buffers = 0;
    u64 heapBytes = 0;   // everything the process has from the GPU's memory, pools and freed-later resources included
    u64 budgetBytes = 0; // what the system suggests staying under; 0 if it doesn't say
};

// The GPU device. All create/destroy calls happen on one thread (the render
// thread). Destruction is deferred until the GPU has finished every frame
// that may still use the resource.
class Device {
public:
    virtual ~Device() = default;

    virtual const DeviceInfo& info() const = 0;

    virtual BufferHandle createBuffer(const BufferDesc& desc) = 0;
    virtual bool supports(Format format) const = 0; // sampling it: every device takes the uncompressed ones
    virtual TextureHandle createTexture(const TextureDesc& desc) = 0;
    virtual SamplerHandle createSampler(const SamplerDesc& desc) = 0;
    virtual ShaderHandle createShader(const ShaderDesc& desc) = 0;
    virtual PipelineHandle createGraphicsPipeline(const GraphicsPipelineDesc& desc) = 0;
    virtual PipelineHandle createComputePipeline(const ComputePipelineDesc& desc) = 0;
    virtual DescriptorSetLayoutHandle createDescriptorSetLayout(const DescriptorSetLayoutDesc& desc) = 0;
    virtual DescriptorSetHandle createDescriptorSet(DescriptorSetLayoutHandle layout) = 0;
    virtual void updateDescriptorSet(DescriptorSetHandle set, std::span<const DescriptorWrite> writes) = 0;

    // Null where there's no DeviceInfo::rayQueries. It's empty until a command list builds it.
    virtual AccelerationHandle createAcceleration(const AccelerationDesc& /*desc*/) { return {}; }

    virtual void destroy(AccelerationHandle /*h*/) {}
    virtual void destroy(BufferHandle h) = 0;
    virtual void destroy(TextureHandle h) = 0;
    virtual void destroy(SamplerHandle h) = 0;
    virtual void destroy(ShaderHandle h) = 0;
    virtual void destroy(PipelineHandle h) = 0;
    virtual void destroy(DescriptorSetLayoutHandle h) = 0;
    virtual void destroy(DescriptorSetHandle h) = 0;

    // Persistently mapped pointer for Upload/Readback buffers, nullptr otherwise.
    virtual void* mappedPointer(BufferHandle h) = 0;
    virtual const TextureDesc* textureDesc(TextureHandle h) const = 0;
    // Backend texture object (MTL::Texture* on Metal), e.g. for ImGui::Image.
    virtual void* nativeTexture(TextureHandle h) const = 0;
    // Backend device object (MTL::Device* on Metal).
    virtual void* nativeDevice() const = 0;

    virtual std::unique_ptr<Swapchain> createSwapchain(const SwapchainDesc& desc) = 0;

    // Frame lifecycle: beginFrame() blocks until a frame slot is free
    // (at most kMaxFramesInFlight frames are in flight), endFrame() marks the
    // end of all submissions for the frame.
    virtual void beginFrame() = 0;
    virtual void endFrame() = 0;
    virtual u32 frameIndex() const = 0; // 0 .. kMaxFramesInFlight-1
    virtual u64 frameNumber() const = 0;

    // Pass timings (the editor's Profiler): off until asked for, from the next frame on. A frame's times arrive once
    // the GPU has finished it, kMaxFramesInFlight frames later. Not every GPU can (a virtual machine's often can't).
    virtual bool timingsSupported() const = 0;
    virtual void setTimings(bool on) = 0;
    virtual void timeNextFrames() = 0; // for a few frames, whatever setTimings() says: for who asks again in each one (D-459)
    virtual const GpuFrameTimes& gpuTimes() const = 0; // the latest frame measured
    virtual GpuMemory memory() = 0;                    // walks the resources: for tools, not every frame of a game

    virtual CommandList* beginCommandList() = 0;
    virtual void submit(CommandList* list, const SubmitDesc& desc = {}) = 0;

    // Blocks until the GPU is idle.
    virtual void waitIdle() = 0;
};

// --- Backend registry ------------------------------------------------------
using DeviceFactory = std::unique_ptr<Device> (*)(const DeviceDesc&);

struct BackendInfo {
    std::string name;
    Backend backend;
    platform::SurfaceKind surface; // the native surface this backend presents to
    DeviceFactory factory;
};

void registerBackend(const BackendInfo& info);
const std::vector<BackendInfo>& registeredBackends();
// Finds a backend by name ("metal", "vulkan", "d3d12"). An empty name uses the AYANA_RHI
// environment variable if set, else the first registered backend.
const BackendInfo* findBackend(std::string_view name = {});

// A shader description for `device` from the embedded per-target code (ayana_add_shaders: shaders::<name>::codes()).
ShaderDesc shaderDesc(const Device& device, const shaders::ShaderCodes& codes, ShaderStage stage, std::string_view entryPoint, std::string_view debugName);
// What a device's shaders are compiled for: slangc's -target, "metal", "spirv" or "dxil".
const char* shaderTarget(const Device& device);
std::unique_ptr<Device> createDevice(const BackendInfo& backend, const DeviceDesc& desc = {});
// The same, but when it can't be made (no driver), another backend that draws to the same kind of window is tried.
std::unique_ptr<Device> createDeviceOrAnother(const BackendInfo& backend, const DeviceDesc& desc = {});

} // namespace ayana::rhi
