#pragma once

#include <ayana/platform/Platform.h>
#include <ayana/rhi/Device.h>

#include <imgui.h>

#include <memory>

namespace ayana::editor {

// Glue between Dear ImGui and the engine's platform/RHI backends. Each RHI
// backend gets its own implementation (ImGuiBackendMetal.cpp today). Moving
// to a renderer built purely on the RHI is an M2 task (docs/ROADMAP.md).
class ImGuiBackend {
public:
    virtual ~ImGuiBackend() = default;
    // Records ImGui draw data into the open render pass of `cmd`.
    virtual void render(rhi::CommandList& cmd, ImDrawData* drawData) = 0;
    virtual void newFrame() = 0;

    static std::unique_ptr<ImGuiBackend> create(platform::Platform& platform, platform::Window& window,
                                                rhi::Device& device);
};

} // namespace ayana::editor
