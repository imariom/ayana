// Pipelines kept on disk for the next start (D-438): Vulkan's; the other backends keep nothing here.
#include <ayana/core/Files.h>
#include <ayana/render/Renderer.h>
#include <ayana/rhi/Device.h>
#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>
#include <format>
#include <fstream>
#include <vector>

using namespace ayana;
namespace fs = std::filesystem;

namespace {
struct Folder {
    fs::path path = fs::temp_directory_path() / std::format("ayana-pipelines-{:x}", static_cast<u64>(std::chrono::steady_clock::now().time_since_epoch().count()));
    ~Folder() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

// Every pipeline of the renderer, on a device of its own. False without one.
bool start(const rhi::BackendInfo& backend, const fs::path& cache) {
    const auto device = rhi::createDevice(backend, {.cacheFolder = cache});
    if (!device) return false;
    render::Renderer renderer;
    CHECK(renderer.init(*device, rhi::Format::BGRA8Unorm));
    device->waitIdle();
    renderer.shutdown();
    return true;
}
} // namespace

TEST_CASE("pipelines are kept for the next start") {
    const rhi::BackendInfo* backend = rhi::findBackend();
    if (!backend) return;
    const Folder folder;
    const fs::path cache = folder.path / "Cache", file = cache / "pipelines-vulkan.bin";
    if (!start(*backend, cache)) return;
    if (backend->backend != rhi::Backend::Vulkan) {
        CHECK_FALSE(fs::exists(cache));
        return;
    }
    REQUIRE(fs::exists(file));
    const std::vector<u8> first = readFile(file).value();
    CHECK(first.size() > 24 + 16); // our header and the driver's: one that draws in software may keep no pipelines in it

    CHECK(start(*backend, cache)); // reads it
    std::vector<u8> second = readFile(file).value();
    CHECK(second.size() < first.size() * 3 / 2); // the same pipelines, not twice

    SUBCASE("one that's cut short is made again") { second.resize(second.size() / 2); }
    SUBCASE("so is a damaged one") { second[second.size() / 2] ^= 0xff; }
    SUBCASE("and one that isn't ours") { second.assign(4096, 'x'); }
    std::ofstream(file, std::ios::binary).write(reinterpret_cast<const char*>(second.data()), static_cast<std::streamsize>(second.size()));
    CHECK(start(*backend, cache));
    const std::vector<u8> again = readFile(file).value();
    CHECK(again != second);
    CHECK(again.size() > first.size() / 2);
    CHECK(std::distance(fs::directory_iterator(cache), fs::directory_iterator()) == 1); // no parts left behind
}
