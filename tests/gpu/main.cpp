// GPU integration tests: they create a real RHI device (no window needed)
// and check rendered pixels. Labelled "gpu" in CTest; CI skips them where
// there is no GPU.
//
// Without a usable device the tests skip themselves. AYANA_REQUIRE_GPU=1
// (set in Linux CI, which has lavapipe) turns that skip into a failure, so a
// broken driver setup can't pass as green.
#define DOCTEST_CONFIG_IMPLEMENT
#include <ayana/core/Backends.h>
#include <ayana/rhi/Device.h>
#include <doctest/doctest.h>

#include <cstdio>
#include <cstdlib>
#include <string_view>

int main(int argc, char** argv) {
    ayana::registerAllBackends();

    const char* require = std::getenv("AYANA_REQUIRE_GPU");
    if (require && std::string_view(require) == "1") {
        const ayana::rhi::BackendInfo* backend = ayana::rhi::findBackend();
        if (!backend) {
            std::fprintf(stderr, "AYANA_REQUIRE_GPU=1 but no RHI backend is available\n");
            return 1;
        }
        auto device = ayana::rhi::createDevice(*backend);
        if (!device) {
            std::fprintf(stderr, "AYANA_REQUIRE_GPU=1 but the device could not be created\n");
            return 1;
        }
        std::printf("GPU tests on: %s\n", device->info().adapterName.c_str());
    }

    doctest::Context ctx(argc, argv);
    return ctx.run();
}
