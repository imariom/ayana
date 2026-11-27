// ayana-player: standalone runtime without the editor.

#include <ayana/core/Backends.h>
#include <ayana/core/Log.h>
#include <ayana/core/Types.h>
#include <ayana/platform/Platform.h>

#include <vector>

using namespace ayana;

int main(int, char**) {
    registerAllBackends();
    log::info("Ayana Player {}", versionString());

    auto platform = platform::createPlatform();
    if (!platform) return 1;

    platform::WindowDesc desc;
    desc.title = "Ayana Player";
    desc.width = 1280;
    desc.height = 720;
    auto window = platform->createWindow(desc);
    if (!window) return 1;

    std::vector<platform::Event> events;
    bool running = true;
    while (running) {
        events.clear();
        running = platform->pollEvents(events);
        for (const auto& e : events)
            if (e.type == platform::EventType::WindowCloseRequested) running = false;
    }
    return 0;
}
