// Dear ImGui: SDL3 platform backend + the engine's RHI renderer.

#include "ImGuiBackend.h"

#include "ImGuiRenderer.h"

#include <ayana/core/Log.h>

#include <SDL3/SDL.h>
#include <imgui_impl_sdl3.h>
#include <imgui_internal.h>

#include <cfloat>

namespace ayana::editor {

namespace {

class SdlRhiImGuiBackend final : public ImGuiBackend {
public:
    SdlRhiImGuiBackend(platform::Platform& platform, platform::Window& window) : m_platform(platform) {
        ImGui_ImplSDL3_InitForOther(static_cast<SDL_Window*>(window.nativeWindow()));
        platform.setNativeEventHook(
            [](const void* ev) { ImGui_ImplSDL3_ProcessEvent(static_cast<const SDL_Event*>(ev)); });
    }
    ~SdlRhiImGuiBackend() override {
        m_renderer.shutdown();
        m_platform.setNativeEventHook({});
        ImGui_ImplSDL3_Shutdown();
    }
    bool initRenderer(rhi::Device& device, rhi::Format format) { return m_renderer.init(device, format); }

    void newFrame() override {
        ImGui_ImplSDL3_NewFrame();
        ImGuiIO& io = ImGui::GetIO();
        io.DisplaySize = {io.DisplaySize.x / m_scale, io.DisplaySize.y / m_scale};
        io.DisplayFramebufferScale = {io.DisplayFramebufferScale.x * m_scale, io.DisplayFramebufferScale.y * m_scale};
        // Mouse positions queued since the last frame are in window points.
        for (ImGuiInputEvent& e : GImGui->InputEventsQueue) {
            if (e.EventId <= m_lastScaledEvent) continue; // kept from a previous frame: already mapped
            m_lastScaledEvent = e.EventId;
            if (e.Type == ImGuiInputEventType_MousePos && e.MousePos.PosX > -FLT_MAX) {
                e.MousePos.PosX /= m_scale;
                e.MousePos.PosY /= m_scale;
            }
        }
    }
    void prepare(rhi::CommandList& cmd, ImDrawData* drawData) override { m_renderer.prepare(cmd, drawData); }
    void render(rhi::CommandList& cmd, ImDrawData* drawData) override { m_renderer.render(cmd, drawData); }

private:
    platform::Platform& m_platform;
    ImGuiRenderer m_renderer;
    ImU32 m_lastScaledEvent = 0;
};

} // namespace

std::unique_ptr<ImGuiBackend> ImGuiBackend::create(platform::Platform& platform, platform::Window& window,
                                                   rhi::Device& device, rhi::Format colorFormat) {
    auto backend = std::make_unique<SdlRhiImGuiBackend>(platform, window);
    if (!backend->initRenderer(device, colorFormat)) return nullptr;
    return backend;
}

} // namespace ayana::editor
