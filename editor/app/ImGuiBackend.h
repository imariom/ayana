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
    // Interface scale (Preferences > Appearance): ImGui lays out a display
    // 1/scale the window's size in points and draws it `scale` times larger,
    // so every size grows and text stays sharp. Mouse input is mapped to match.
    void setScale(float scale) { m_scale = scale; }
    float scale() const { return m_scale; }
    // Scripted checks drive ImGui's mouse themselves: with this on, the real pointer (its events, the position the
    // backend polls while the window has focus, focus changes) never reaches ImGui, so a hand on the mouse can't
    // move a scripted drag or click (D-160).
    void setIgnoreRealMouse(bool ignore) { m_ignoreRealMouse = ignore; }

    static std::unique_ptr<ImGuiBackend> create(platform::Platform& platform, platform::Window& window,
                                                rhi::Device& device, rhi::Format colorFormat);

protected:
    float m_scale = 1.0f;
    bool m_ignoreRealMouse = false;
};

} // namespace ayana::editor
