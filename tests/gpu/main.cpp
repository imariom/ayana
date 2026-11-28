// GPU integration tests: they create a real RHI device (no window needed)
// and check rendered pixels. Labelled "gpu" in CTest; CI skips them.
#define DOCTEST_CONFIG_IMPLEMENT
#include <ayana/core/Backends.h>
#include <doctest/doctest.h>

int main(int argc, char** argv) {
    ayana::registerAllBackends();
    doctest::Context ctx(argc, argv);
    return ctx.run();
}
