// HD-2D's lit sprites (TODO 4.1, D-280), on every backend: a sprite in 3D that takes the light, is cut out where it's
// see-through, casts a shadow of its shape, and turns to the camera.
#include <ayana/render/Camera.h>
#include <ayana/render/Renderer.h>
#include <ayana/rhi/Device.h>
#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <memory>
#include <vector>

using namespace ayana;
using math::vec3;

namespace {

struct Picture {
    u32 w = 0, h = 0;
    std::vector<std::array<u8, 4>> p; // BGRA
    int bright(u32 x, u32 y) const {
        const auto& c = p[usize{y} * w + x];
        return int{c[0]} + int{c[1]} + int{c[2]};
    }
};

struct Stage {
    std::unique_ptr<rhi::Device> device;
    render::Renderer renderer;
    render::RenderWorld world;
    render::Camera camera;
    rhi::TextureHandle half; // 4 x 4: the left half white, the right half see-through
    bool ok = false;

    Stage() {
        const rhi::BackendInfo* backend = rhi::findBackend();
        ok = backend && (device = rhi::createDevice(*backend)) && renderer.init(*device, rhi::Format::BGRA8Unorm);
        if (!ok) return;
        std::array<u8, 64> px{};
        for (u32 y = 0; y < 4; ++y)
            for (u32 x = 0; x < 2; ++x) std::memset(&px[(y * 4 + x) * 4], 255, 4);
        half = device->createTexture({.width = 4, .height = 4, .format = rhi::Format::RGBA8UnormSrgb, .usage = rhi::TextureUsage::Sampled, .initialData = px.data()});
        world.drawGrid = world.drawSky = false;
        world.clearColor = {0.0f, 0.0f, 0.0f};
        world.skyAmbient = world.groundAmbient = {0.02f, 0.02f, 0.02f};
    }
    ~Stage() {
        if (!device) return;
        device->waitIdle();
        if (half) device->destroy(half);
        renderer.shutdown();
        device->waitIdle();
    }
    Stage(const Stage&) = delete;
    Stage& operator=(const Stage&) = delete;

    // A 2 x 2 lit sprite standing on the floor at the origin, facing +z.
    render::DrawItem sprite(bool faceCamera = false) const {
        render::DrawItem d;
        d.mesh = render::MeshId::Quad;
        d.model = math::translation({0, 1, 0}) * math::scaling({2, 2, 1});
        d.sprite = half;
        d.faceCamera = faceCamera;
        d.id = 1;
        return d;
    }
    void floor() {
        world.draws.push_back({.mesh = render::MeshId::Cube, .model = math::translation({0, -0.1f, 0}) * math::scaling({12, 0.2f, 12}),
                               .material = {.baseColor = {0.8f, 0.8f, 0.8f}, .roughness = 1.0f}, .id = 2});
    }

    Picture draw(u32 w = 128, u32 h = 128) {
        rhi::Device& d = *device;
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
    // Where a point in the world is in the picture.
    std::array<u32, 2> at(vec3 p, u32 w = 128, u32 h = 128) const {
        const math::vec4 c = camera.projection(static_cast<float>(w) / static_cast<float>(h)) * camera.view() * math::vec4(p, 1.0f);
        const float x = (c.x / c.w * 0.5f + 0.5f) * static_cast<float>(w), y = (0.5f - c.y / c.w * 0.5f) * static_cast<float>(h);
        return {static_cast<u32>(std::clamp(x, 0.0f, static_cast<float>(w - 1))), static_cast<u32>(std::clamp(y, 0.0f, static_cast<float>(h - 1)))};
    }
};

} // namespace

TEST_CASE("lit sprites take the light and are cut out where they're see-through (TODO 4.1, D-280)") {
    Stage s;
    REQUIRE(s.ok);
    s.camera.position = {0, 1, 6};
    s.camera.lookAt({0, 1, 0});
    s.world.draws.push_back(s.sprite());
    s.world.sun = {.direction = math::normalize(vec3{0, -0.3f, -1.0f}), .color = {1, 1, 1}, .intensity = 3.0f};
    const auto left = s.at({-0.5f, 1, 0}), right = s.at({0.5f, 1, 0});
    Picture lit = s.draw();
    CHECK(lit.bright(left[0], left[1]) > 300); // the white half, in the sun
    CHECK(lit.bright(right[0], right[1]) < 15); // cut out: the black behind it
    s.world.sun.intensity = 0.0f;
    const Picture dark = s.draw();
    CHECK(dark.bright(left[0], left[1]) < lit.bright(left[0], left[1]) / 3); // it takes the light: without the sun, only the faint light from around
}

TEST_CASE("lit sprites cast a shadow of their shape (TODO 4.1, D-280)") {
    Stage s;
    REQUIRE(s.ok);
    s.floor();
    s.world.sun = {.direction = math::normalize(vec3{0, -1, -1}), .color = {1, 1, 1}, .intensity = 3.0f, .shadows = true};
    s.camera.position = {0, 9, 0.5f}; // from above, a little in front
    s.camera.lookAt({0, 0, -1});
    const Picture bare = s.draw();
    s.world.draws.push_back(s.sprite());
    const Picture shaded = s.draw();
    // The sun comes from +z and above, so the shadow falls behind the sprite (-z): of its solid left half only.
    const auto solid = s.at({-0.5f, 0, -1.0f}), clear = s.at({0.5f, 0, -1.0f});
    CHECK(shaded.bright(solid[0], solid[1]) < bare.bright(solid[0], solid[1]) / 2);
    CHECK(shaded.bright(clear[0], clear[1]) > bare.bright(clear[0], clear[1]) * 9 / 10);
}

TEST_CASE("a sprite facing the camera turns to it, upright (TODO 4.1, D-280)") {
    Stage s;
    REQUIRE(s.ok);
    s.world.sun = {.direction = math::normalize(vec3{0, -0.3f, -1.0f}), .color = {1, 1, 1}, .intensity = 3.0f};
    s.world.skyAmbient = s.world.groundAmbient = {1, 1, 1}; // seen from any side, it's lit
    s.world.draws.push_back(s.sprite(true));
    // From the side (+x): a sprite that didn't turn would be edge-on, a line; this one shows its white half.
    s.camera.position = {6, 1, 0};
    s.camera.lookAt({0, 1, 0});
    const Picture side = s.draw();
    int wide = 0;
    for (u32 x = 0; x < side.w; ++x) wide += side.bright(x, 64) > 100;
    CHECK(wide > 12); // half of 2 units at 6 away, 128 pixels for 60 degrees: about 20
    // Upright: its top edge stays level when the camera looks down at it.
    s.camera.position = {6, 4, 0};
    s.camera.lookAt({0, 1, 0});
    const Picture above = s.draw();
    const auto top = s.at({0, 2, 0.5f}), bottom = s.at({0, 0, 0.5f});
    CHECK(above.bright(top[0], top[1] + 2) + above.bright(bottom[0], bottom[1] - 2) > 300); // its white half spans top to bottom
}

TEST_CASE("depth of field blurs what's out of focus and keeps what's in it sharp (TODO 4.1, D-281)") {
    Stage s;
    REQUIRE(s.ok);
    s.world.sun = {.direction = math::normalize(vec3{0, -0.3f, -1.0f}), .color = {1, 1, 1}, .intensity = 3.0f};
    s.camera.position = {0, 0, 6};
    s.camera.lookAt({0, 0, 0});
    // In focus, 6 away: a white box on the left. Out of it, 40 away: thin white bars with gaps between them.
    s.world.draws.push_back({.mesh = render::MeshId::Cube, .model = math::translation({-1.5f, 0, 0}), .material = {.baseColor = {1, 1, 1}, .roughness = 1}, .id = 1});
    for (int k = 0; k < 24; ++k)
        s.world.draws.push_back({.mesh = render::MeshId::Cube, .model = math::translation({2.0f + static_cast<float>(k) * 1.2f, 0, -34}) * math::scaling({0.6f, 8, 0.6f}),
                                 .material = {.baseColor = {1, 1, 1}, .roughness = 1}, .id = static_cast<u64>(10 + k)});
    // How much the far bars change from pixel to pixel along a row, and how sharp the near box's edge is.
    const auto busy = [](const Picture& p, u32 y) {
        int sum = 0;
        for (u32 x = 80; x < 127; ++x) sum += std::abs(p.bright(x + 1, y) - p.bright(x, y));
        return sum;
    };
    const auto edge = s.at({-1.0f, 0, 0.5f});
    const auto edgeJump = [&](const Picture& p) { return std::abs(p.bright(edge[0] - 2, edge[1]) - p.bright(edge[0] + 2, edge[1])); };
    const Picture sharp = s.draw();
    s.world.post.blur = 1.5f;
    s.world.post.focusDistance = 6.0f;
    s.world.post.focusRange = 2.0f;
    const Picture focused = s.draw();
    CHECK(busy(focused, 64) < busy(sharp, 64) / 2);  // the far bars run together
    CHECK(edgeJump(focused) > edgeJump(sharp) * 8 / 10); // the near box's edge stays
}

TEST_CASE("lit sprites: a normal map fits a picture that shares its texture (TODO 9.10, D-458)") {
    Stage s;
    REQUIRE(s.ok);
    s.camera.position = {0, 1, 6};
    s.camera.lookAt({0, 1, 0});
    s.world.sun = {.direction = math::normalize(vec3{-1.0f, 0, -0.4f}), .color = {1, 1, 1}, .intensity = 3.0f}; // from the right
    // The picture's left half leans right, toward the sun, and its right half left.
    const std::array<u8, 8> leans = {245, 128, 180, 255, 10, 128, 180, 255};
    const auto normals = s.device->createTexture({.width = 2, .height = 1, .format = rhi::Format::RGBA8Unorm, .usage = rhi::TextureUsage::Sampled, .initialData = leans.data()});
    render::DrawItem d = s.sprite();
    d.spriteNormal = normals;
    d.uvRect = d.normalRegion = {0.0f, 0.5f, 0.5f, 1.0f}; // in the white half of its texture
    s.world.draws.push_back(d);
    const auto left = s.at({-0.5f, 1, 0}), right = s.at({0.5f, 1, 0});
    Picture p = s.draw();
    MESSAGE("toward the sun ", p.bright(left[0], left[1]), ", away from it ", p.bright(right[0], right[1]));
    CHECK(p.bright(left[0], left[1]) > p.bright(right[0], right[1]) + 150);
    // A frame of it: its right half only.
    s.world.draws.back().uvRect = {0.25f, 0.5f, 0.5f, 1.0f};
    p = s.draw();
    CHECK(std::abs(p.bright(left[0], left[1]) - p.bright(right[0], right[1])) < 20);
    CHECK(p.bright(left[0], left[1]) < 300);
    s.device->waitIdle();
    s.device->destroy(normals);
}
