#pragma once

#include <ayana/platform/Platform.h>
#include <ayana/rhi/Device.h>

#include <imgui.h>

#include <memory>

namespace ayana::editor {

// Glue between Dear ImGui and the engine: SDL3 for input / windowing
// (imgui_impl_sdl3) and ImGuiRenderer for drawing through the RHI, so the
// editor UI works on every RHI backend.
class ImGuiBackend {
public:
    virtual ~ImGuiBackend() = default;
    // Texture uploads and vertex data; call before the UI render pass.
    virtual void prepare(rhi::CommandList& cmd, ImDrawData* drawData) = 0;
    // Records ImGui draw data into the open render pass of `cmd`.
    virtual void render(rhi::CommandList& cmd, ImDrawData* drawData) = 0;
    virtual void newFrame() = 0;

    static std::unique_ptr<ImGuiBackend> create(platform::Platform& platform, platform::Window& window,
                                                rhi::Device& device, rhi::Format colorFormat);
};

} // namespace ayana::editor
