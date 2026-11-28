#pragma once

#include <ayana/rhi/Device.h>

#include <imgui.h>

#include <unordered_map>
#include <vector>

namespace ayana::editor {

// Draws Dear ImGui with the engine's RHI (any backend), replacing the per-API
// ImGui renderers. Supports ImGui's dynamic textures (the font atlas grows as
// new font sizes are used). ImTextureID values are RHI texture handles: use
// textureId() to show an engine texture in ImGui::Image / AddImage.
class ImGuiRenderer {
public:
    bool init(rhi::Device& device, rhi::Format colorFormat);
    void shutdown();

    // Creates / updates / destroys ImGui's textures and uploads the vertices.
    // Call before the render pass that draws the UI.
    void prepare(rhi::CommandList& cmd, ImDrawData* drawData);
    // Records the draw lists into the open render pass.
    void render(rhi::CommandList& cmd, ImDrawData* drawData);

    static ImTextureID textureId(rhi::TextureHandle texture);
    static rhi::TextureHandle textureHandle(ImTextureID id);

private:
    struct FrameBuffers {
        rhi::BufferHandle vertices, indices;
        u64 vertexCapacity = 0, indexCapacity = 0;
    };
    rhi::DescriptorSetHandle textureSet(rhi::TextureHandle texture);
    void updateTexture(rhi::CommandList& cmd, ImTextureData& tex);
    void destroyTexture(ImTextureData& tex);

    rhi::Device* m_device = nullptr;
    rhi::ShaderHandle m_vs, m_fs;
    rhi::PipelineHandle m_pipeline;
    rhi::DescriptorSetLayoutHandle m_frameLayout, m_textureLayout;
    rhi::DescriptorSetHandle m_frameSet;
    rhi::BufferHandle m_uniforms; // one ImGuiFrame slot per frame in flight
    rhi::SamplerHandle m_sampler;
    FrameBuffers m_frames[rhi::kMaxFramesInFlight];
    struct CachedSet {
        rhi::DescriptorSetHandle set;
        u64 lastUsed = 0;
    };
    std::unordered_map<u64, CachedSet> m_sets; // texture handle -> its descriptor set
    bool m_prepared = false;
};

} // namespace ayana::editor
