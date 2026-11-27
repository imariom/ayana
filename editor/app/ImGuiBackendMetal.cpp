// Dear ImGui backends for SDL3 (platform) + Metal (renderer, metal-cpp API).

#include "ImGuiBackend.h"

#include <ayana/core/Log.h>

#include <Metal/Metal.hpp>
#include <SDL3/SDL.h>
#include <imgui_impl_metal.h>
#include <imgui_impl_sdl3.h>

namespace ayana::editor {

namespace {

class MetalImGuiBackend final : public ImGuiBackend {
public:
    MetalImGuiBackend(platform::Platform& platform, platform::Window& window, rhi::Device& device)
        : m_platform(platform) {
        ImGui_ImplSDL3_InitForMetal(static_cast<SDL_Window*>(window.nativeWindow()));
        ImGui_ImplMetal_Init(static_cast<MTL::Device*>(device.nativeDevice()));
        platform.setNativeEventHook(
            [](const void* ev) { ImGui_ImplSDL3_ProcessEvent(static_cast<const SDL_Event*>(ev)); });
    }

    ~MetalImGuiBackend() override {
        m_platform.setNativeEventHook({});
        ImGui_ImplMetal_Shutdown();
        ImGui_ImplSDL3_Shutdown();
    }

    void newFrame() override { ImGui_ImplSDL3_NewFrame(); }

    void render(rhi::CommandList& cmd, ImDrawData* drawData) override {
        const rhi::NativeCommandList n = cmd.native();
        if (!n.encoder || !n.passDescriptor) {
            log::error("ImGui: render() needs an open render pass");
            return;
        }
        ImGui_ImplMetal_NewFrame(static_cast<MTL::RenderPassDescriptor*>(n.passDescriptor));
        ImGui_ImplMetal_RenderDrawData(drawData, static_cast<MTL::CommandBuffer*>(n.commandBuffer),
                                       static_cast<MTL::RenderCommandEncoder*>(n.encoder));
    }

private:
    platform::Platform& m_platform;
};

} // namespace

std::unique_ptr<ImGuiBackend> ImGuiBackend::create(platform::Platform& platform, platform::Window& window,
                                                   rhi::Device& device) {
    if (device.info().backend != rhi::Backend::Metal) {
        log::error("ImGui: no editor UI backend for RHI '{}'", rhi::toString(device.info().backend));
        return nullptr;
    }
    return std::make_unique<MetalImGuiBackend>(platform, window, device);
}

} // namespace ayana::editor
