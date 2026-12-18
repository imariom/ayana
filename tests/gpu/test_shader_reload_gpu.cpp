// Live shader reload (TODO 4.4, D-277), on every backend: code compiled now replaces what the build embedded, and code
// whose pipelines can't be made leaves the old ones.
#include <ayana/core/ShaderCode.h>
#include <ayana/render/Camera.h>
#include <ayana/render/Mesh.h>
#include <ayana/render/Renderer.h>
#include <ayana/rhi/Device.h>
#include <doctest/doctest.h>

#include <array>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <random>
#include <string>
#include <vector>

using namespace ayana;

namespace {

namespace fs = std::filesystem;

struct Picture {
    u32 w = 0, h = 0;
    std::vector<std::array<u8, 4>> p; // BGRA
    const std::array<u8, 4>& at(u32 x, u32 y) const { return p[usize{y} * w + x]; }
    bool magenta(u32 x, u32 y) const { return at(x, y)[0] == 255 && at(x, y)[1] == 0 && at(x, y)[2] == 255; }
};

Picture draw(rhi::Device& d, render::Renderer& renderer, const render::RenderWorld& world, const render::Camera& camera) {
    constexpr u32 w = 64, h = 64;
    const auto target = d.createTexture({.width = w, .height = h, .format = rhi::Format::BGRA8Unorm, .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::CopySrc});
    const auto back = d.createBuffer({.size = u64{w} * h * 4, .usage = rhi::BufferUsage::CopyDst, .memory = rhi::MemoryType::Readback});
    d.beginFrame();
    rhi::CommandList* cmd = d.beginCommandList();
    renderer.render(*cmd, world, camera, target, w, h);
    cmd->copyTextureToBuffer(target, back, 0);
    d.submit(cmd);
    d.endFrame();
    d.waitIdle();
    Picture out{w, h, std::vector<std::array<u8, 4>>(usize{w} * h)};
    std::memcpy(out.p.data(), d.mappedPointer(back), out.p.size() * 4);
    d.destroy(back);
    d.destroy(target);
    return out;
}

std::string readText(const fs::path& path) {
    std::ifstream f(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

// tonemap.slang with its 3D output made magenta, compiled as the editor does (editor/app/ShaderReload.cpp).
std::vector<u8> magentaTonemap(const std::string& target) {
    const fs::path dir = fs::temp_directory_path() / ("ayana_shader_reload_test-" + std::to_string(std::random_device{}()));
    fs::create_directories(dir);
    const fs::path source = fs::path(AYANA_SOURCE_DIR) / "shaders";
    fs::copy_file(source / "common.slang", dir / "common.slang");
    std::string text = readText(source / "tonemap.slang");
    const std::string line = "return float4(linearToSrgb(acesFilm(hdr)), 1.0);";
    const auto at = text.find(line);
    REQUIRE(at != std::string::npos);
    text.replace(at, line.size(), "return float4(1.0, 0.0, 1.0, 1.0);");
    std::ofstream(dir / "tonemap.slang", std::ios::binary) << text;
    const fs::path out = dir / "out.bin";
    const std::string command = std::string("\"") + AYANA_SLANGC + "\" \"" + (dir / "tonemap.slang").string() + "\" -target " + target +
                                (target == "spirv" ? " -fvk-use-entrypoint-name" : "") + " -I \"" + dir.string() + "\" -o \"" + out.string() + "\"";
#if defined(_WIN32)
    const int status = std::system(("\"" + command + "\"").c_str());
#else
    const int status = std::system(command.c_str());
#endif
    REQUIRE(status == 0);
    std::ifstream f(out, std::ios::binary);
    std::vector<u8> code{std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
    f.close();
    std::error_code ec;
    fs::remove_all(dir, ec);
    return code;
}

} // namespace

TEST_CASE("live shader reload: new code replaces the embedded one, and broken code keeps the old (TODO 4.4, D-277)") {
    const rhi::BackendInfo* backend = rhi::findBackend();
    std::unique_ptr<rhi::Device> device = backend ? rhi::createDevice(*backend) : nullptr;
    if (!device) return; // no GPU here
    render::Renderer renderer;
    REQUIRE(renderer.init(*device, rhi::Format::BGRA8Unorm));
    const std::string target = device->info().shaderFormat == rhi::ShaderCodeFormat::SpirV ? "spirv" : "metal";

    render::RenderWorld world;
    world.drawGrid = world.drawSky = false;
    world.clearColor = {0.1f, 0.3f, 0.6f};
    world.draws.push_back({.mesh = render::MeshId::Cube, .model = math::trs({0, 0, 0}, math::quat::fromEuler({0, 0, 0}), {1, 1, 1}), .material = {.baseColor = {0.8f, 0.6f, 0.2f}}, .id = 1});
    render::Camera camera;
    camera.position = {0.0f, 0.0f, 4.0f};
    camera.lookAt({0, 0, 0});

    const Picture before = draw(*device, renderer, world, camera);
    CHECK_FALSE(before.magenta(32, 32));
    CHECK_FALSE(before.magenta(2, 2));

    shaders::replace("tonemap", target, magentaTonemap(target));
    CHECK(renderer.reloadShaders());
    const Picture after = draw(*device, renderer, world, camera);
    CHECK(after.magenta(32, 32));
    CHECK(after.magenta(2, 2));

    // Code no backend takes: the pipelines aren't made, so the magenta ones stay.
    shaders::replace("tonemap", target, {'b', 'a', 'd'});
    CHECK_FALSE(renderer.reloadShaders());
    CHECK(draw(*device, renderer, world, camera).magenta(32, 32));

    // No replacement: the embedded code again, and the picture before.
    shaders::replace("tonemap", target, {});
    CHECK(renderer.reloadShaders());
    const Picture again = draw(*device, renderer, world, camera);
    CHECK(std::memcmp(again.p.data(), before.p.data(), before.p.size() * 4) == 0);

    device->waitIdle();
    renderer.shutdown();
    device->waitIdle();
}
