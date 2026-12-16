#include <ayana/core/Paths.h>
#include <doctest/doctest.h>

#include <filesystem>

using namespace ayana;
namespace fs = std::filesystem;

TEST_CASE("paths: the executable's folder, and a development build's root") {
    CHECK(fs::exists(executableDir()));
    CHECK(executableDir().is_absolute());
    // The tests run from the build folder, which isn't an installed copy.
    CHECK(installedData().empty());
    CHECK(resourceRoot(AYANA_SOURCE_DIR) == fs::path(AYANA_SOURCE_DIR));
}

TEST_CASE("paths: findTool prefers the configured tool, then looks for it, then gives the name back") {
    const std::string self = (fs::path(AYANA_SOURCE_DIR) / "README.md").string(); // any file that exists
    CHECK(findTool(self, "cmake") == self);
    CHECK(findTool("/not/there/cmake", "ayana-no-such-tool") == "ayana-no-such-tool");
    CHECK(findTool({}, "ayana-no-such-tool") == "ayana-no-such-tool");
#if !defined(_WIN32)
    CHECK(fs::exists(findTool("/not/there/env", "env"))); // /usr/bin/env
#endif
}
