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

    // Creates / updates / destroys ImGui's textures and uploads the vertices of one of its windows (`window`: the
    // viewport's id). Call before the render pass that draws it.
    void prepare(rhi::CommandList& cmd, ImDrawData* drawData, ImGuiID window);
    // Records the draw lists into the open render pass.
    void render(rhi::CommandList& cmd, ImDrawData* drawData, ImGuiID window);
    // A window is gone: its buffers go too.
    void forget(ImGuiID window);

    static ImTextureID textureId(rhi::TextureHandle texture);
    static rhi::TextureHandle textureHandle(ImTextureID id);

    // What's under the open menus, blurred (D-315): an image with this id, its uv the place in the window (0 to 1), shows it.
    // The first draw list with one starts the menus; every list before it is under them. Draw a plain color first: with
    // nothing under it (a menu in a window of its own) the image is left out.
    static constexpr ImTextureID kFrosted = ~ImTextureID{0} - 1;

private:
    struct FrameBuffers {
        rhi::BufferHandle vertices, indices;
        u64 vertexCapacity = 0, indexCapacity = 0;
    };
    // What drawing a window takes; each has its own, as they're all drawn in the same frame.
    struct View {
        FrameBuffers frames[rhi::kMaxFramesInFlight];
        rhi::BufferHandle uniforms; // one ImGuiFrame slot per frame in flight
        rhi::DescriptorSetHandle set;
        bool prepared = false;
        // The frosted picture: a quarter of the window's pixels each way, and one to blur through.
        rhi::TextureHandle frost[2];
        u32 frostWidth = 0, frostHeight = 0;
        rhi::BufferHandle blurUniforms;
        rhi::DescriptorSetHandle blurSet;
        bool frosted = false; // it was made for this frame
    };
    View& view(ImGuiID window);
    void destroy(View& view);
    void drawLists(rhi::CommandList& cmd, const View& view, ImDrawData* drawData, int lists, float width, float height);
    void drawFrost(rhi::CommandList& cmd, View& view, ImDrawData* drawData, int lists);
    rhi::DescriptorSetHandle textureSet(rhi::TextureHandle texture);
    void updateTexture(rhi::CommandList& cmd, ImTextureData& tex);
    void destroyTexture(ImTextureData& tex);

    rhi::Device* m_device = nullptr;
    rhi::ShaderHandle m_vs, m_fs;
    rhi::PipelineHandle m_pipeline;
    rhi::ShaderHandle m_blurVs, m_blurFs;
    rhi::PipelineHandle m_blurPipeline;
    rhi::Format m_format{};
    rhi::DescriptorSetLayoutHandle m_frameLayout, m_textureLayout;
    rhi::SamplerHandle m_sampler;
    std::unordered_map<ImGuiID, View> m_views;
    struct CachedSet {
        rhi::DescriptorSetHandle set;
        u64 lastUsed = 0;
    };
    std::unordered_map<u64, CachedSet> m_sets; // texture handle -> its descriptor set
};

} // namespace ayana::editor
