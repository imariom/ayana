// The engine's .NET host (D-056): start the runtime, connect C# to the C ABI, call C# and have it call back.

#include <ayana/core/Log.h>
#include <ayana/dotnet/DotNetHost.h>
#include <ayana/scene/Scene.h>
#include <ayana/scripting/CApi.h>
#include <doctest/doctest.h>

#include <memory>
#include <string>
#include <vector>

using namespace ayana;

namespace {
using PingFn = int (*)(AyanaEntity);
}

TEST_CASE(".NET: start, connect, call C# and back") {
    auto ring = std::make_shared<LogRingBuffer>(64);
    Logger::get().addSink(ring);

    dotnet::Host host;
    std::string error;
    REQUIRE_MESSAGE(host.start(AYANA_MANAGED_DIR, error), error);
    CHECK(host.started());

    scene::registerReflection();
    scene::Scene scene{"Test"};
    const scene::EntityId crate = scene.create("Crate");
    scene.transform(crate).position = {1.0f, 2.0f, 0.0f};
    scripting::api::Context ctx;
    ctx.scene = &scene;
    REQUIRE_MESSAGE(host.connect(scripting::cApi(), scripting::toC(ctx), error), error);

    auto ping = reinterpret_cast<PingFn>(host.function("Ayana.Runtime.Host, Ayana.Runtime", "Ping", error));
    REQUIRE_MESSAGE(ping, error);
    CHECK(ping(crate.bits()) == static_cast<int>(std::string("Crate (C#)").size()));
    CHECK(scene.name(crate) == "Crate (C#)"); // C# renamed it through the API

    // An engine error inside C# becomes a ScriptException there, caught and reported as a warning.
    scene.destroy(crate);
    CHECK(ping(crate.bits()) == -1);

    std::vector<LogEntry> got;
    ring->copySince(0, got);
    Logger::get().removeSink(ring.get());
    bool hello = false, warned = false;
    for (const LogEntry& e : got) {
        hello |= e.message.find("Hello from C#: Crate (C#)") != std::string::npos;
        warned |= e.level == LogLevel::Warn && e.message.find("ScriptException: the entity was destroyed") != std::string::npos;
    }
    CHECK(hello);
    CHECK(warned);

    // A second host in the same process reuses the running runtime; a missing method is an error, not a crash.
    dotnet::Host again;
    CHECK(again.start(AYANA_MANAGED_DIR, error));
    CHECK_FALSE(again.function("Ayana.Runtime.Host, Ayana.Runtime", "NoSuchMethod", error));
    CHECK(error.find("NoSuchMethod") != std::string::npos);
}
