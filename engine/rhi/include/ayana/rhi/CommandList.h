#pragma once

#include "ayana/rhi/Types.h"

namespace ayana::rhi {

// Native objects of a command list, for interop with backend-specific code
// such as the Dear ImGui renderer. Meaning depends on the backend; on Metal:
// commandBuffer = MTL::CommandBuffer*, encoder = MTL::RenderCommandEncoder*
// (while a render pass is open), passDescriptor = MTL::RenderPassDescriptor*.
struct NativeCommandList {
    void* commandBuffer = nullptr;
    void* encoder = nullptr;
    void* passDescriptor = nullptr;
};

// Records GPU work. Obtained from Device::beginCommandList() and handed back
// with Device::submit(). Valid for one frame.
class CommandList {
public:
    virtual ~CommandList() = default;

    virtual void beginRenderPass(const RenderPassDesc& desc) = 0;
    virtual void endRenderPass() = 0;

    // Compute shaders run between these, not inside a render pass. What one dispatch writes, the next one in the pass sees only after a
    // barrier() between them; what the pass wrote, everything after it sees. Textures it writes have to be in ShaderWrite before.
    virtual void beginComputePass(std::string_view debugName) = 0;
    virtual void endComputePass() = 0;
    virtual void dispatch(u32 groupsX, u32 groupsY = 1, u32 groupsZ = 1) = 0;

    // Outside passes. Those of triangles, from what their buffers hold by then; then the one of instances. What's traced after sees them.
    virtual void buildAccelerations(std::span<const AccelerationHandle> /*triangles*/) {}
    virtual void buildInstances(AccelerationHandle /*of*/, std::span<const AccelerationInstance> /*instances*/) {}

    virtual void setPipeline(PipelineHandle pipeline) = 0; // of the kind of pass that's open
    virtual void setViewport(const Viewport& vp) = 0;
    virtual void setScissor(const Rect& rect) = 0;
    virtual void setVertexBuffer(u32 slot, BufferHandle buffer, u64 offset = 0) = 0;
    virtual void setIndexBuffer(BufferHandle buffer, IndexType type, u64 offset = 0) = 0;
    // dynamicOffsets: one per UniformBufferDynamic binding in the set, in binding order.
    virtual void bindDescriptorSet(u32 setIndex, DescriptorSetHandle set,
                                   std::span<const u32> dynamicOffsets = {}) = 0;

    virtual void draw(u32 vertexCount, u32 instanceCount = 1, u32 firstVertex = 0, u32 firstInstance = 0) = 0;
    virtual void drawIndexed(u32 indexCount, u32 instanceCount = 1, u32 firstIndex = 0, i32 vertexOffset = 0,
                             u32 firstInstance = 0) = 0;

    // `count` DrawIndexedArguments, one after the other from `offset`, as if each were a drawIndexed(). The buffer needs BufferUsage::Indirect.
    // `instances`: no draw has an instance number (firstInstance + instanceCount) above it. Only the GPU knows them, and Direct3D has to.
    virtual void drawIndexedIndirect(BufferHandle arguments, u64 offset = 0, u32 count = 1, u32 instances = 1u << 16) = 0;

    virtual void barrier(std::span<const TextureBarrier> textures, std::span<const BufferBarrier> buffers = {}) = 0;

    virtual void copyBuffer(BufferHandle src, u64 srcOffset, BufferHandle dst, u64 dstOffset, u64 size) = 0;
    // Copies a mip level of a layer of `src` into `dst`, rows tightly packed (the level's width * bytesPerPixel).
    virtual void copyTextureToBuffer(TextureHandle src, BufferHandle dst, u64 dstOffset, u32 mip = 0, u32 layer = 0) = 0;
    // Uploads `region` of a mip level of a layer of `dst` from `src` (rows `bytesPerRow` apart, starting at `srcOffset`).
    // Outside render passes. The texture needs TextureUsage::CopyDst.
    virtual void copyBufferToTexture(BufferHandle src, u64 srcOffset, u32 bytesPerRow, TextureHandle dst,
                                     const Rect& region, u32 mip = 0, u32 layer = 0) = 0;

    virtual void pushDebugGroup(std::string_view name) = 0;
    virtual void popDebugGroup() = 0;

    virtual NativeCommandList native() const = 0;
};

} // namespace ayana::rhi
