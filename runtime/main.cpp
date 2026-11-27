// ayana-player: standalone runtime without the editor.

#include <ayana/core/Backends.h>
#include <ayana/core/Log.h>
#include <ayana/core/Types.h>
#include <ayana/platform/Platform.h>
#include <ayana/rhi/Device.h>

#include <vector>

using namespace ayana;

int main(int, char**) {
    registerAllBackends();
    log::info("Ayana Player {}", versionString());

    auto platform = platform::createPlatform();
    const rhi::BackendInfo* backend = rhi::findBackend();
    if (!platform || !backend) return 1;

    platform::WindowDesc desc;
    desc.title = "Ayana Player";
    desc.width = 1280;
    desc.height = 720;
    desc.surface = backend->surface;
    auto window = platform->createWindow(desc);
    if (!window) return 1;

    auto device = rhi::createDevice(*backend);
    i32 pw = 0, ph = 0;
    window->sizeInPixels(pw, ph);
    auto swapchain = device->createSwapchain(
        {window->nativeSurface(), static_cast<u32>(pw), static_cast<u32>(ph), rhi::Format::BGRA8Unorm, true});
    if (!swapchain) return 1;

    std::vector<platform::Event> events;
    bool running = true;
    while (running) {
        events.clear();
        running = platform->pollEvents(events);
        for (const auto& e : events)
            if (e.type == platform::EventType::WindowCloseRequested) running = false;

        window->sizeInPixels(pw, ph);
        swapchain->resize(static_cast<u32>(pw), static_cast<u32>(ph));

        device->beginFrame();
        if (rhi::TextureHandle backbuffer = swapchain->acquireNextImage()) {
            rhi::CommandList* cmd = device->beginCommandList();
            const rhi::ColorAttachment color{backbuffer, rhi::LoadOp::Clear, rhi::StoreOp::Store,
                                             {0.05f, 0.05f, 0.07f, 1.0f}};
            cmd->beginRenderPass({.colors = {&color, 1}, .depth = {}, .debugName = "Clear"});
            cmd->endRenderPass();
            device->submit(cmd, {.present = swapchain.get()});
        }
        device->endFrame();
    }
    device->waitIdle();
    return 0;
}
