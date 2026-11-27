#pragma once

#include "ayana/render/Camera.h"
#include "ayana/render/Mesh.h"
#include "ayana/render/RenderWorld.h"
#include "ayana/rhi/Device.h"

namespace ayana::render {

struct RenderStats {
    u32 drawCalls = 0;
    u32 triangles = 0;
};

// Simple forward renderer:
//   HDR pass (RGBA16F + D32F, reverse-Z): sky -> opaque meshes -> grid
//   tonemap pass: ACES + sRGB encode into the caller's target
class Renderer {
public:
    // outputFormat: format of the textures passed to render() (UNORM, non-sRGB).
    bool init(rhi::Device& device, rhi::Format outputFormat);
    void shutdown();

    // Records the frame into `cmd`. `target` must be `width` x `height` pixels.
    void render(rhi::CommandList& cmd, const RenderWorld& world, const Camera& camera, rhi::TextureHandle target,
                u32 width, u32 height);

    const RenderStats& stats() const { return m_stats; }

private:
    struct UniformAlloc {
        u32 offset = 0;
        void* cpu = nullptr;
    };
    UniformAlloc allocUniform(usize size);
    void ensureTargets(u32 width, u32 height);
    rhi::ShaderHandle loadShader(std::span<const u8> msl, rhi::ShaderStage stage, std::string_view entry,
                                 std::string_view name);
    const GpuMesh* mesh(MeshId id) const;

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
    rhi::DescriptorSetHandle m_tonemapSet;
    rhi::SamplerHandle m_linearClamp;

    std::vector<rhi::ShaderHandle> m_shaders;
    rhi::PipelineHandle m_skyPipeline;
    rhi::PipelineHandle m_meshPipeline;
    rhi::PipelineHandle m_gridPipeline;
    rhi::PipelineHandle m_tonemapPipeline;

    rhi::TextureHandle m_hdr;
    rhi::TextureHandle m_depth;
    u32 m_width = 0, m_height = 0;

    GpuMesh m_cube;
    GpuMesh m_sphere;
    RenderStats m_stats;
};

} // namespace ayana::render
