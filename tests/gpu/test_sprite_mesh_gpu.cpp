// Sprite mesh deformation (TODO 4.24, D-299), on every backend: a sprite with a mesh is drawn as its triangles, bent
// where they are and textured where they rest, among quads before and after it in the same pass.
#include <ayana/render/Renderer.h>
#include <ayana/rhi/Device.h>
#include <doctest/doctest.h>

#include <array>
#include <memory>
#include <vector>

using namespace ayana;

namespace {

struct Gpu {
    std::unique_ptr<rhi::Device> device;
    render::Renderer renderer;
    bool ok = false;
    Gpu() {
        const rhi::BackendInfo* backend = rhi::findBackend();
        if (!backend) return;
        device = rhi::createDevice(*backend);
        ok = device && renderer.init(*device, rhi::Format::BGRA8Unorm);
    }
    ~Gpu() {
        if (!device) return;
        device->waitIdle();
        renderer.shutdown();
        device->waitIdle();
    }
    Gpu(const Gpu&) = delete;
    Gpu& operator=(const Gpu&) = delete;
};

std::vector<u8> draw(Gpu& gpu, const render::RenderWorld& world, const render::Camera2D& camera, u32 w, u32 h) {
    rhi::Device& d = *gpu.device;
    const auto target = d.createTexture({.width = w, .height = h, .format = rhi::Format::BGRA8Unorm, .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::CopySrc});
    const auto back = d.createBuffer({.size = u64{w} * h * 4, .usage = rhi::BufferUsage::CopyDst, .memory = rhi::MemoryType::Readback});
    d.beginFrame();
    rhi::CommandList* cmd = d.beginCommandList();
    gpu.renderer.render2D(*cmd, world, camera, target, w, h, 1.0f);
    cmd->copyTextureToBuffer(target, back, 0);
    d.submit(cmd);
    d.endFrame();
    d.waitIdle();
    const auto* src = static_cast<const u8*>(d.mappedPointer(back));
    std::vector<u8> out(src, src + usize{w} * h * 4);
    d.destroy(back);
    d.destroy(target);
    return out;
}

} // namespace

TEST_CASE("sprite mesh: drawn as its triangles, bent where they are and textured where they rest") {
    Gpu gpu;
    REQUIRE(gpu.ok);
    rhi::Device& d = *gpu.device;
    // Two texels: red on the left, green on the right.
    const std::array<u8, 8> texels{255, 0, 0, 255, 0, 255, 0, 255};
    const rhi::TextureHandle tex = d.createTexture({.width = 2, .height = 1, .format = rhi::Format::RGBA8Unorm, .usage = rhi::TextureUsage::Sampled,
                                                    .initialData = texels.data()});
    // 160 x 80 pixels, 10 a unit: the view spans x -8 to 8 and y -4 to 4, on blue.
    render::Camera2D cam;
    cam.pixelPerfect = false;
    cam.zoom = 10.0f;
    render::RenderWorld world;
    world.drawGrid = false;
    world.clearColor = {0.0f, 0.0f, 1.0f};
    // A square picture bent into a slanted shape: its bottom from -6 to -2, its top from -4 to 0.
    auto mesh = std::make_shared<render::SpriteMesh>();
    const math::vec2 a{-6, -3}, b{-2, -3}, c{0, 3}, e{-4, 3};
    const math::vec2 ua{0, 1}, ub{1, 1}, uc{1, 0}, ue{0, 0};
    mesh->corners = {a, b, c, a, c, e};
    mesh->uvs = {ua, ub, uc, ua, uc, ue};
    mesh->turns.assign(6, 0.0f);
    render::SpriteDraw quadBefore; // a red quad, drawn before it
    quadBefore.texture = tex;
    quadBefore.center = {3.0f, 2.0f};
    quadBefore.uvRect = {0.0f, 0.0f, 0.5f, 1.0f};
    quadBefore.order = -1;
    render::SpriteDraw bent;
    bent.texture = tex;
    bent.mesh = mesh;
    bent.center = {-3.0f, 0.0f};
    bent.size = {6.0f, 6.0f};
    render::SpriteDraw quadAfter; // and a green one after it: its records come after the mesh's six
    quadAfter.texture = tex;
    quadAfter.center = {5.0f, -2.0f};
    quadAfter.uvRect = {0.5f, 0.0f, 1.0f, 1.0f};
    quadAfter.order = 1;
    world.sprites = {quadAfter, bent, quadBefore};
    const std::vector<u8> px = draw(gpu, world, cam, 160, 80);
    const auto at = [&](float x, float y) {
        const usize i = (static_cast<usize>((4.0f - y) * 10.0f) * 160 + static_cast<usize>((x + 8.0f) * 10.0f)) * 4;
        return std::array<int, 3>{px[i + 2], px[i + 1], px[i]};
    };
    const std::array<int, 3> red{255, 0, 0}, green{0, 255, 0}, blue{0, 0, 255};
    CHECK(at(-4.5f, -2.0f) == red);   // the left of its bottom
    CHECK(at(-2.5f, -2.0f) == green); // the right of its bottom
    CHECK(at(-1.0f, 2.0f) == green);  // the right of its top, past where a square would end
    CHECK(at(-6.5f, -2.0f) == blue);  // left of it
    CHECK(at(-5.0f, 2.5f) == blue);   // where a square would be, but the slant isn't
    CHECK(at(3.0f, 2.0f) == red);     // the quads, before and after
    CHECK(at(5.0f, -2.0f) == green);
    d.destroy(tex);
}
