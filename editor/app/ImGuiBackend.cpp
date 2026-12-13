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

// The events that carry the real pointer, and focus changes (losing focus would release a check's held button).
bool isRealMouseEvent(const SDL_Event& e) {
    switch (e.type) {
    case SDL_EVENT_MOUSE_MOTION:
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
    case SDL_EVENT_MOUSE_WHEEL:
    case SDL_EVENT_WINDOW_MOUSE_ENTER:
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
    case SDL_EVENT_WINDOW_FOCUS_LOST: return true;
    default: return false;
    }
}

bool isMouseInput(ImGuiInputEventType type) {
    return type == ImGuiInputEventType_MousePos || type == ImGuiInputEventType_MouseButton ||
           type == ImGuiInputEventType_MouseWheel || type == ImGuiInputEventType_MouseViewport;
}

class SdlRhiImGuiBackend final : public ImGuiBackend {
public:
    SdlRhiImGuiBackend(platform::Platform& platform, platform::Window& window) : m_platform(platform) {
        ImGui_ImplSDL3_InitForOther(static_cast<SDL_Window*>(window.nativeWindow()));
        platform.setNativeEventHook([this](const void* ev) {
            const auto* e = static_cast<const SDL_Event*>(ev);
            if (m_ignoreRealMouse && isRealMouseEvent(*e)) return;
            ImGui_ImplSDL3_ProcessEvent(e);
        });
    }
    ~SdlRhiImGuiBackend() override {
        m_renderer.shutdown();
        m_platform.setNativeEventHook({});
        ImGui_ImplSDL3_Shutdown();
    }
    bool initRenderer(rhi::Device& device, rhi::Format format) { return m_renderer.init(device, format); }

    void newFrame() override {
        const ImU32 firstBackendEvent = GImGui->InputEventsNextEventId;
        ImGui_ImplSDL3_NewFrame();
        // While the window has focus but not the pointer, the backend queues the global pointer position (and a
        // leave queues "no mouse"): drop those too, or they replace a check's own position every frame.
        if (m_ignoreRealMouse) {
            ImVector<ImGuiInputEvent>& queue = GImGui->InputEventsQueue;
            int kept = 0;
            for (const ImGuiInputEvent& e : queue)
                if (e.EventId < firstBackendEvent || !isMouseInput(e.Type)) queue[kept++] = e; // order kept
            queue.resize(kept);
        }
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
