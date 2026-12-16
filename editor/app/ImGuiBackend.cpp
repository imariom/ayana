// Dear ImGui: SDL3 platform backend + the engine's RHI renderer.

#include "ImGuiBackend.h"

#include "ImGuiRenderer.h"

#include <ayana/core/Log.h>

#include <SDL3/SDL.h>
#include <imgui_impl_sdl3.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <vector>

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
    SdlRhiImGuiBackend(platform::Platform& platform, platform::Window& window, rhi::Device& device, rhi::Format format)
        : m_platform(platform), m_device(device), m_format(format), m_surface(window.nativeSurface().kind) {
        ImGui_ImplSDL3_InitForOther(static_cast<SDL_Window*>(window.nativeWindow()));
        hookWindows();
        platform.setNativeEventHook([this](const void* ev) {
            const auto* e = static_cast<const SDL_Event*>(ev);
            if (m_ignoreRealMouse && isRealMouseEvent(*e)) return;
            if (isEcho(*e)) return;
            ImGui_ImplSDL3_ProcessEvent(e);
        });
    }
    ~SdlRhiImGuiBackend() override {
        m_platform.setNativeEventHook({});
        m_device.waitIdle();
        ImGui::DestroyPlatformWindows(); // while the renderer and the platform can still close them
        m_renderer.shutdown();
        ImGui_ImplSDL3_Shutdown();
        s_self = nullptr;
    }
    void setScale(float scale) override {
        if (scale == m_scale) return;
        m_scale = scale;
        // Panels' windows stay where they are on the screen, and grow with what's in them.
        for (ImGuiViewport* v : ImGui::GetPlatformIO().Viewports) {
            if (!secondaryOf(v)) continue;
            v->PlatformRequestMove = true;
            static_cast<ImGuiViewportP*>(v)->LastPlatformSize = {-1.0f, -1.0f};
        }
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
        scaleMonitors();
        ImGuiIO& io = ImGui::GetIO();
        io.DisplaySize = {io.DisplaySize.x / m_scale, io.DisplaySize.y / m_scale};
        io.DisplayFramebufferScale = {io.DisplayFramebufferScale.x * m_scale, io.DisplayFramebufferScale.y * m_scale};
        // Mouse positions queued since the last frame are in window points (the desktop's, with windows).
        for (ImGuiInputEvent& e : GImGui->InputEventsQueue) {
            if (e.EventId <= m_lastScaledEvent) continue; // kept from a previous frame: already mapped
            m_lastScaledEvent = e.EventId;
            if (e.Type == ImGuiInputEventType_MousePos && e.MousePos.PosX > -FLT_MAX) {
                e.MousePos.PosX /= m_scale;
                e.MousePos.PosY /= m_scale;
            }
        }
        if (m_ignoreRealMouse && (io.ConfigFlags & ImGuiConfigFlags_ViewportsEnable)) tellWindowUnderMouse();
    }
    void prepare(rhi::CommandList& cmd, ImDrawData* drawData) override { m_renderer.prepare(cmd, drawData, ImGui::GetMainViewport()->ID); }
    void render(rhi::CommandList& cmd, ImDrawData* drawData) override { m_renderer.render(cmd, drawData, ImGui::GetMainViewport()->ID); }

    // --- Windows ---

    bool setWindows(bool on) override {
        ImGuiIO& io = ImGui::GetIO();
        on = on && (io.BackendFlags & ImGuiBackendFlags_PlatformHasViewports) && (io.BackendFlags & ImGuiBackendFlags_RendererHasViewports);
        if (on) io.ConfigFlags |= ImGuiConfigFlags_ViewportsEnable;
        else io.ConfigFlags &= ~ImGuiConfigFlags_ViewportsEnable;
        return on;
    }

    void updateWindows() override {
        ImGui::UpdatePlatformWindows(); // also when it's off: it can be switched on between two frames
        if (!(ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_ViewportsEnable)) return;
        followSystem();
        // Above the main window while the editor is in front, and out of the way of other apps when it isn't.
        const bool front = m_platform.focused();
        for (ImGuiViewport* v : ImGui::GetPlatformIO().Viewports)
            if (const Secondary* s = secondaryOf(v)) s->window->setAbove(front);
    }

    void renderWindows(const float (&background)[4], const Drawn& drawn) override {
        if (!(ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_ViewportsEnable)) return;
        for (ImGuiViewport* v : ImGui::GetPlatformIO().Viewports) {
            Secondary* s = secondaryOf(v);
            if (!s || !s->swapchain || (v->Flags & ImGuiViewportFlags_IsMinimized)) continue;
            i32 w = 0, h = 0;
            s->window->sizeInPixels(w, h);
            if (w <= 0 || h <= 0) continue;
            if (static_cast<u32>(w) != s->swapchain->width() || static_cast<u32>(h) != s->swapchain->height())
                s->swapchain->resize(static_cast<u32>(w), static_cast<u32>(h));
            rhi::CommandList* cmd = m_device.beginCommandList();
            m_renderer.prepare(*cmd, v->DrawData, v->ID);
            const rhi::TextureHandle picture = s->swapchain->acquireNextImage();
            if (!picture) {
                m_device.submit(cmd);
                continue;
            }
            const rhi::ColorAttachment color{picture, rhi::LoadOp::Clear, rhi::StoreOp::Store,
                                             {background[0], background[1], background[2], background[3]}};
            cmd->beginRenderPass({.colors = {&color, 1}, .depth = {}, .debugName = "PanelWindow"});
            m_renderer.render(*cmd, v->DrawData, v->ID);
            cmd->endRenderPass();
            if (drawn) drawn(*cmd, *v, picture);
            const rhi::TextureBarrier show[] = {{picture, rhi::ResourceState::RenderTarget, rhi::ResourceState::Present}};
            cmd->barrier(show);
            m_device.submit(cmd, {.present = s->swapchain.get()});
        }
    }

private:
    // A window that ImGui opened: what's needed to draw into it.
    struct Secondary {
        std::unique_ptr<platform::Window> window;
        std::unique_ptr<rhi::Swapchain> swapchain; // goes before the window
        int asked = -10;                           // the frame ImGui last moved or resized it in
    };
    static Secondary* secondaryOf(ImGuiViewport* v) { return static_cast<Secondary*>(v->RendererUserData); }

    // The system reports every move and resize, also those ImGui asked for, a frame later. ImGui takes a report for the user's
    // doing and drops its own next step, which left the end of a drag out. So those are kept from it...
    static bool isEcho(const SDL_Event& e) {
        if (e.type != SDL_EVENT_WINDOW_MOVED && e.type != SDL_EVENT_WINDOW_RESIZED) return false;
        ImGuiViewport* v = ImGui::FindViewportByPlatformHandle(reinterpret_cast<void*>(static_cast<intptr_t>(e.window.windowID)));
        const Secondary* s = v ? secondaryOf(v) : nullptr;
        return s && ImGui::GetFrameCount() - s->asked <= kSettle;
    }
    // ... and once it has settled, a window that the system put somewhere else is followed there.
    void followSystem() {
        for (ImGuiViewport* v : ImGui::GetPlatformIO().Viewports) {
            const Secondary* s = secondaryOf(v);
            if (!s || !v->PlatformWindowCreated || ImGui::GetFrameCount() - s->asked != kSettle + 1) continue;
            const ImGuiPlatformIO& p = ImGui::GetPlatformIO();
            const ImVec2 pos = p.Platform_GetWindowPos(v), size = p.Platform_GetWindowSize(v);
            const auto apart = [](ImVec2 a, ImVec2 b) { return std::abs(a.x - b.x) > 1.5f || std::abs(a.y - b.y) > 1.5f; };
            v->PlatformRequestMove |= apart(pos, v->Pos);
            v->PlatformRequestResize |= apart(size, v->Size);
        }
    }
    static constexpr int kSettle = 3; // frames

    // A check's mouse: the last opened window that it's in, as that's on top, else the main one. ImGui asks the system
    // otherwise, which only knows the real one.
    static void tellWindowUnderMouse() {
        ImGuiIO& io = ImGui::GetIO();
        ImVec2 at = io.MousePos;
        for (const ImGuiInputEvent& e : GImGui->InputEventsQueue)
            if (e.Type == ImGuiInputEventType_MousePos) at = {e.MousePos.PosX, e.MousePos.PosY};
        ImGuiID id = ImGui::GetMainViewport()->ID;
        for (const ImGuiViewport* v : ImGui::GetPlatformIO().Viewports)
            if (v->RendererUserData && !(v->Flags & ImGuiViewportFlags_NoInputs) && ImRect(v->Pos, {v->Pos.x + v->Size.x, v->Pos.y + v->Size.y}).Contains(at))
                id = v->ID;
        io.BackendFlags |= ImGuiBackendFlags_HasMouseHoveredViewport;
        io.AddMouseViewportEvent(id);
    }

    void openWindow(ImGuiViewport* v) {
        auto* s = new Secondary;
        v->RendererUserData = s;
        s->window = m_platform.adoptWindow(SDL_GetWindowFromID(static_cast<SDL_WindowID>(reinterpret_cast<intptr_t>(v->PlatformHandle))), m_surface);
        if (!s->window) return;
        i32 w = 0, h = 0;
        s->window->sizeInPixels(w, h);
        // Only the main window waits for the display: each one that did would cost the others a refresh.
        s->swapchain = m_device.createSwapchain({s->window->nativeSurface(), static_cast<u32>(std::max(w, 1)),
                                                 static_cast<u32>(std::max(h, 1)), m_format, false});
        if (!s->swapchain) log::error("A panel's window can't be drawn into");
    }

    void closeWindow(ImGuiViewport* v) {
        Secondary* s = secondaryOf(v);
        if (!s) return; // the main one
        m_device.waitIdle();
        s->swapchain.reset();
        m_renderer.forget(v->ID);
        delete s;
        v->RendererUserData = nullptr;
    }

    // ImGui's coordinates are the desktop's divided by the interface scale, so what it asks of the SDL backend, and what
    // that answers, is converted on the way. The functions ImGui calls are plain ones: there's one backend at a time.
    void hookWindows() {
        s_self = this;
        ImGuiPlatformIO& p = ImGui::GetPlatformIO();
        m_sdl = p;
        if (!p.Platform_CreateWindow) return;
        ImGui::GetIO().BackendFlags |= ImGuiBackendFlags_RendererHasViewports;
        p.Platform_CreateWindow = [](ImGuiViewport* v) {
            const ImVec2 pos = v->Pos, size = v->Size;
            v->Pos = toDesktop(pos);
            v->Size = toDesktop(size);
            s_self->m_sdl.Platform_CreateWindow(v);
            v->Pos = pos;
            v->Size = size;
        };
        p.Platform_SetWindowPos = [](ImGuiViewport* v, ImVec2 pos) {
            if (Secondary* s = secondaryOf(v)) s->asked = ImGui::GetFrameCount();
            s_self->m_sdl.Platform_SetWindowPos(v, toDesktop(pos));
        };
        p.Platform_SetWindowSize = [](ImGuiViewport* v, ImVec2 size) {
            if (Secondary* s = secondaryOf(v)) s->asked = ImGui::GetFrameCount();
            s_self->m_sdl.Platform_SetWindowSize(v, toDesktop(size));
        };
        p.Platform_GetWindowPos = [](ImGuiViewport* v) { return fromDesktop(s_self->m_sdl.Platform_GetWindowPos(v)); };
        p.Platform_GetWindowSize = [](ImGuiViewport* v) { return fromDesktop(s_self->m_sdl.Platform_GetWindowSize(v)); };
        p.Platform_GetWindowFramebufferScale = [](ImGuiViewport* v) { return toDesktop(s_self->m_sdl.Platform_GetWindowFramebufferScale(v)); };
        p.Renderer_CreateWindow = [](ImGuiViewport* v) { s_self->openWindow(v); };
        p.Renderer_DestroyWindow = [](ImGuiViewport* v) { s_self->closeWindow(v); };
    }
    static ImVec2 toDesktop(ImVec2 v) { return {v.x * s_self->m_scale, v.y * s_self->m_scale}; }
    static ImVec2 fromDesktop(ImVec2 v) { return {v.x / s_self->m_scale, v.y / s_self->m_scale}; }

    // The SDL backend fills in the monitors when they change; what ImGui gets is scaled like everything else.
    void scaleMonitors() {
        ImVector<ImGuiPlatformMonitor>& now = ImGui::GetPlatformIO().Monitors;
        const auto same = [](const ImGuiPlatformMonitor& a, const ImGuiPlatformMonitor& b) {
            return a.MainPos.x == b.MainPos.x && a.MainPos.y == b.MainPos.y && a.MainSize.x == b.MainSize.x && a.MainSize.y == b.MainSize.y &&
                   a.WorkPos.x == b.WorkPos.x && a.WorkPos.y == b.WorkPos.y && a.WorkSize.x == b.WorkSize.x && a.WorkSize.y == b.WorkSize.y;
        };
        if (!std::equal(now.begin(), now.end(), m_scaledMonitors.begin(), m_scaledMonitors.end(), same))
            m_monitors.assign(now.begin(), now.end()); // filled in again
        else if (m_monitorScale == m_scale) return;
        m_monitorScale = m_scale;
        m_scaledMonitors = m_monitors;
        for (ImGuiPlatformMonitor& m : m_scaledMonitors)
            for (ImVec2* v : {&m.MainPos, &m.MainSize, &m.WorkPos, &m.WorkSize}) *v = fromDesktop(*v);
        now.resize(static_cast<int>(m_scaledMonitors.size()));
        std::copy(m_scaledMonitors.begin(), m_scaledMonitors.end(), now.begin());
    }

    static inline SdlRhiImGuiBackend* s_self = nullptr;
    platform::Platform& m_platform;
    rhi::Device& m_device;
    rhi::Format m_format;
    platform::SurfaceKind m_surface;
    ImGuiRenderer m_renderer;
    ImGuiPlatformIO m_sdl; // the SDL backend's functions
    std::vector<ImGuiPlatformMonitor> m_monitors, m_scaledMonitors;
    float m_monitorScale = 0.0f;
    ImU32 m_lastScaledEvent = 0;
};

} // namespace

std::unique_ptr<ImGuiBackend> ImGuiBackend::create(platform::Platform& platform, platform::Window& window,
                                                   rhi::Device& device, rhi::Format colorFormat) {
    auto backend = std::make_unique<SdlRhiImGuiBackend>(platform, window, device, colorFormat);
    if (!backend->initRenderer(device, colorFormat)) return nullptr;
    return backend;
}

} // namespace ayana::editor
