// 3D rendering (TODO 0.2): what the mesh pass draws, against the same scene worked out here. For each pixel a ray finds the
// surface, and the lighting formula and tone curve give its color, so a change in the shader, the matrices, the depth test
// or a backend shows up. Runs on every backend, so they agree with each other too.
#include "Reference.h"

#include <ayana/render/Camera.h>
#include <ayana/render/LightGrid.h>
#include <ayana/render/LocalShadows.h>
#include <ayana/render/Renderer.h>
#include <ayana/rhi/Device.h>
#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <memory>
#include <optional>
#include <utility>
#include <ranges>
#include <vector>

using namespace ayana;
using math::vec3;
using math::vec4;
using namespace ayana::reference;

namespace {

constexpr u32 kW = 160, kH = 120;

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

using Pixels = std::vector<RGB>;

// The worlds, each drawn into a picture of its own, all in one frame.
std::vector<Pixels> drawAll(Gpu& gpu, const std::vector<const render::RenderWorld*>& worlds, const render::Camera& camera) {
    rhi::Device& d = *gpu.device;
    std::vector<rhi::TextureHandle> targets;
    std::vector<rhi::BufferHandle> readbacks;
    d.beginFrame();
    rhi::CommandList* cmd = d.beginCommandList();
    for (const render::RenderWorld* world : worlds) {
        targets.push_back(d.createTexture({.width = kW,
                                           .height = kH,
                                           .format = rhi::Format::BGRA8Unorm,
                                           .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::CopySrc}));
        readbacks.push_back(d.createBuffer(
            {.size = u64{kW} * kH * 4, .usage = rhi::BufferUsage::CopyDst, .memory = rhi::MemoryType::Readback}));
        gpu.renderer.render(*cmd, *world, camera, targets.back(), kW, kH);
        cmd->copyTextureToBuffer(targets.back(), readbacks.back(), 0);
    }
    d.submit(cmd);
    d.endFrame();
    d.waitIdle();
    std::vector<Pixels> all;
    for (usize k = 0; k < worlds.size(); ++k) {
        const auto* src = static_cast<const u8*>(d.mappedPointer(readbacks[k]));
        Pixels pixels;
        for (usize i = 0; i < usize{kW} * kH; ++i) pixels.push_back({src[i * 4 + 2], src[i * 4 + 1], src[i * 4]});
        all.push_back(std::move(pixels));
        d.destroy(readbacks[k]);
        d.destroy(targets[k]);
    }
    return all;
}

Pixels draw(Gpu& gpu, const render::RenderWorld& world, const render::Camera& camera) { return drawAll(gpu, {&world}, camera).front(); }

// --- The same, worked out ---

struct Hit {
    float t = std::numeric_limits<float>::max();
    usize item = 0;
    int face = -1; // of a cube: 0..5; a sphere: 6
    vec3 position, normal;
};

// Where a ray meets a cube or sphere of size 1, moved by `model`.
std::optional<Hit> meet(const render::DrawItem& item, vec3 from, vec3 dir) {
    const math::mat4 back = math::inverse(item.model);
    const vec3 o = (back * vec4(from, 1.0f)).xyz(), d = (back * vec4(dir, 0.0f)).xyz();
    const std::array<float, 3> ro{o.x, o.y, o.z}, rd{d.x, d.y, d.z};
    Hit hit;
    vec3 n;
    if (item.mesh == render::MeshId::Cube) {
        float enter = -std::numeric_limits<float>::max(), leave = std::numeric_limits<float>::max();
        for (usize a = 0; a < 3; ++a) {
            if (std::abs(rd[a]) < 1e-8f) {
                if (std::abs(ro[a]) > 0.5f) return std::nullopt;
                continue;
            }
            const float side = rd[a] > 0.0f ? -0.5f : 0.5f; // the one it enters through
            const float in = (side - ro[a]) / rd[a], out = (-side - ro[a]) / rd[a];
            if (in > enter) {
                enter = in;
                std::array<float, 3> axis{};
                axis[a] = side * 2.0f;
                n = {axis[0], axis[1], axis[2]};
                hit.face = static_cast<int>(a) * 2 + (side > 0.0f ? 0 : 1);
            }
            leave = std::min(leave, out);
        }
        if (enter > leave || enter <= 0.0f) return std::nullopt;
        hit.t = enter;
    } else {
        const float a = math::dot(d, d), b = math::dot(o, d), c = math::dot(o, o) - 0.25f, disc = b * b - a * c;
        if (disc < 0.0f) return std::nullopt;
        hit.t = (-b - std::sqrt(disc)) / a;
        if (hit.t <= 0.0f) return std::nullopt;
        n = (o + d * hit.t) * 2.0f;
        hit.face = 6;
    }
    hit.position = from + dir * hit.t;
    hit.normal = math::normalize((math::transpose(back) * vec4(n, 0.0f)).xyz());
    return hit;
}

struct Compared {
    usize cubes = 0, spheres = 0, empty = 0; // pixels looked at
    usize shadowed = 0;                      // of those, in shadow
    int worstCube = 0, worstSphere = 0, worstEmpty = 0, worstShadow = 0;
    std::vector<usize> perItem;
};

// Every pixel that isn't at an edge, where the two may round differently.
Compared compare(const Pixels& pixels, const render::RenderWorld& world, const render::Camera& camera) {
    const bool flat = camera.orthoHeight > 0.0f;
    std::vector<std::optional<Hit>> hits;
    std::vector<std::pair<vec3, float>> balls; // around each item: most rays miss most of them, which is quick to tell
    for (const render::DrawItem& d : world.draws) {
        const vec3 x = d.model.cols[0].xyz(), y = d.model.cols[1].xyz(), z = d.model.cols[2].xyz();
        balls.emplace_back(d.model.cols[3].xyz(), 0.5f * (math::length(x) + math::length(y) + math::length(z)));
    }
    for (u32 y = 0; y < kH; ++y)
        for (u32 x = 0; x < kW; ++x) {
            // The way through the pixel, from the camera's own axes, not its matrices.
            const float across = ((static_cast<float>(x) + 0.5f) / kW * 2.0f - 1.0f) * kW / kH, above = 1.0f - (static_cast<float>(y) + 0.5f) / kH * 2.0f;
            const float half = flat ? camera.orthoHeight * 0.5f : std::tan(camera.fovY * 0.5f);
            const vec3 aside = math::rotate(camera.rotation, {across * half, above * half, 0}), ahead = math::rotate(camera.rotation, {0, 0, -1});
            const vec3 from = flat ? camera.position + aside : camera.position, dir = flat ? ahead : math::normalize(ahead + aside);
            std::optional<Hit> nearest;
            for (usize i = 0; i < world.draws.size(); ++i) {
                const vec3 to = balls[i].first - from;
                if (const float along = math::dot(to, dir); math::dot(to, to) - along * along > balls[i].second * balls[i].second) continue;
                if (std::optional<Hit> h = meet(world.draws[i], from, dir); h && (!nearest || h->t < nearest->t)) {
                    h->item = i;
                    nearest = h;
                }
            }
            hits.push_back(nearest);
        }
    const auto same = [](const std::optional<Hit>& a, const std::optional<Hit>& b) {
        return a.has_value() == b.has_value() && (!a || (a->item == b->item && a->face == b->face));
    };
    // Whether something is between a surface and the sun. Near a shadow's edge it's soft, so there it's left out (nullopt).
    const vec3 toSun = math::normalize(world.sun.direction) * -1.0f;
    std::vector<char> dark(hits.size());
    if (world.sun.shadows)
        for (usize i = 0; i < hits.size(); ++i)
            if (hits[i])
                dark[i] = std::ranges::any_of(world.draws, [&](const render::DrawItem& d) { return meet(d, hits[i]->position + hits[i]->normal * 1e-3f, toSun).has_value(); });
    const auto inShadow = [&](u32 x, u32 y) -> std::optional<bool> {
        constexpr u32 kSoft = 4;
        for (u32 v = y - std::min(y, kSoft); v <= std::min(y + kSoft, kH - 1); ++v)
            for (u32 u = x - std::min(x, kSoft); u <= std::min(x + kSoft, kW - 1); ++u)
                if (hits[usize{v} * kW + u] && dark[usize{v} * kW + u] != dark[usize{y} * kW + x]) return std::nullopt;
        return dark[usize{y} * kW + x] != 0;
    };
    Compared c;
    c.perItem.resize(world.draws.size());
    for (u32 y = 1; y + 1 < kH; ++y)
        for (u32 x = 1; x + 1 < kW; ++x) {
            const usize i = usize{y} * kW + x;
            const std::optional<Hit>& h = hits[i];
            if (!same(h, hits[i - 1]) || !same(h, hits[i + 1]) || !same(h, hits[i - kW]) || !same(h, hits[i + kW])) continue;
            if (!h) {
                ++c.empty;
                c.worstEmpty = std::max(c.worstEmpty, apart(pixels[i], toScreen(world.clearColor)));
                continue;
            }
            const std::optional<bool> shadow = world.sun.shadows ? inShadow(x, y) : false;
            if (!shadow) continue;
            const float sun = *shadow ? 1.0f - world.sun.shadowStrength : 1.0f;
            const vec3 seen = shade(world, world.draws[h->item].material, flat ? h->position - math::rotate(camera.rotation, {0, 0, -1}) : camera.position, h->position, h->normal, 1.0f, sun);
            const int off = apart(pixels[i], toScreen(flat ? seen : throughFog(world, camera.position, h->position, seen)));
            if (*shadow && math::dot(h->normal, toSun) > 0.0f) { // the side away from the sun is dark anyway
                ++c.shadowed;
                c.worstShadow = std::max(c.worstShadow, off);
            }
            ++c.perItem[h->item];
            ++(h->face == 6 ? c.spheres : c.cubes);
            int& worst = h->face == 6 ? c.worstSphere : c.worstCube;
            worst = std::max(worst, off);
        }
    return c;
}

render::RenderWorld emptyWorld() {
    render::RenderWorld w;
    w.drawGrid = w.drawSky = false;
    w.clearColor = {0.02f, 0.05f, 0.2f};
    return w;
}

render::DrawItem item(render::MeshId mesh, vec3 at, vec3 turn, vec3 size, render::Material material) {
    return {.mesh = mesh, .gpuMesh = nullptr, .model = math::trs(at, math::quat::fromEuler(turn), size), .material = material};
}

render::Camera cameraAt(vec3 from, vec3 to) {
    render::Camera c;
    c.position = from;
    c.lookAt(to);
    return c;
}

} // namespace

TEST_CASE("render 3D: a lit scene has the colors its lights and materials give") {
    Gpu gpu;
    REQUIRE(gpu.ok);
    render::RenderWorld world = emptyWorld();
    using render::MeshId;
    // A floor, a turned box, a ball turned and stretched into an egg (its normals need the inverse transpose), and a metal one.
    world.draws.push_back(item(MeshId::Cube, {0, -1.0f, 0}, {}, {8, 0.2f, 8}, {{0.5f, 0.5f, 0.45f}, 0.0f, 0.9f}));
    world.draws.push_back(item(MeshId::Cube, {-1.6f, 0, 0}, {0.3f, 0.6f, 0.2f}, {0.7f, 1.6f, 1.2f}, {{0.8f, 0.15f, 0.1f}, 0.0f, 0.4f}));
    world.draws.push_back(item(MeshId::Sphere, {0.2f, 0, 0.3f}, {0.2f, 0, 0.5f}, {0.9f, 1.7f, 1.3f}, {{0.1f, 0.3f, 0.8f}, 0.0f, 0.6f}));
    world.draws.push_back(item(MeshId::Sphere, {1.9f, 0, -0.4f}, {}, {1.5f, 1.5f, 1.5f}, {{0.9f, 0.7f, 0.3f}, 1.0f, 0.5f}));
    const render::Camera camera = cameraAt({0.4f, 1.6f, 4.5f}, {0.1f, -0.1f, 0});
    const Compared c = compare(draw(gpu, world, camera), world, camera);
    INFO("cubes ", c.cubes, " off by ", c.worstCube, ", spheres ", c.spheres, " off by ", c.worstSphere, ", empty ", c.empty, " off by ", c.worstEmpty);
    for (const usize pixels : c.perItem) CHECK(pixels > 200); // all of them are in the picture
    CHECK(c.empty > 200);
    CHECK(c.worstCube <= 2);
    CHECK(c.worstEmpty <= 1);
    CHECK(c.worstSphere <= 6); // made of flat triangles
}

TEST_CASE("render 3D: a rolled camera and an orthographic one see what they should") {
    Gpu gpu;
    REQUIRE(gpu.ok);
    render::RenderWorld world = emptyWorld();
    using render::MeshId;
    world.draws.push_back(item(MeshId::Cube, {0, -1.0f, 0}, {}, {8, 0.2f, 8}, {{0.5f, 0.5f, 0.45f}, 0.0f, 0.9f}));
    world.draws.push_back(item(MeshId::Cube, {-1.2f, 0, 0}, {0.3f, 0.6f, 0.2f}, {0.7f, 1.6f, 1.2f}, {{0.8f, 0.15f, 0.1f}, 0.0f, 0.4f}));
    world.draws.push_back(item(MeshId::Sphere, {1.2f, 0, -0.4f}, {}, {1.5f, 1.5f, 1.5f}, {{0.9f, 0.7f, 0.3f}, 1.0f, 0.5f}));
    render::Camera rolled = cameraAt({0.4f, 1.6f, 4.5f}, {0.1f, -0.1f, 0});
    rolled.rotation = rolled.rotation * math::quat::fromAxisAngle({0, 0, 1}, 0.6f);
    render::Camera flat = cameraAt({2.0f, 2.5f, 4.0f}, {0, -0.2f, 0});
    flat.orthoHeight = 4.0f;
    render::Camera both = flat;
    both.rotation = both.rotation * math::quat::fromAxisAngle({0, 0, 1}, -0.9f);
    for (const render::Camera& camera : {rolled, flat, both}) {
        const Compared c = compare(draw(gpu, world, camera), world, camera);
        INFO("cubes ", c.cubes, " off by ", c.worstCube, ", spheres ", c.spheres, " off by ", c.worstSphere, ", empty ", c.empty, " off by ", c.worstEmpty);
        for (const usize pixels : c.perItem) CHECK(pixels > 200);
        CHECK(c.worstCube <= 2);
        CHECK(c.worstEmpty <= 1);
        CHECK(c.worstSphere <= 6);
    }
}

TEST_CASE("render 3D: what's nearer covers what's behind, whatever the order") {
    Gpu gpu;
    REQUIRE(gpu.ok);
    render::RenderWorld world = emptyWorld();
    using render::MeshId;
    world.draws.push_back(item(MeshId::Cube, {0, 0, 0}, {}, {2, 2, 1}, {{0.8f, 0.1f, 0.1f}, 0.0f, 0.8f}));
    world.draws.push_back(item(MeshId::Cube, {0.4f, 0.2f, 0.3f}, {0, 0.7f, 0}, {1, 1, 1.4f}, {{0.1f, 0.8f, 0.1f}, 0.0f, 0.8f})); // through it
    world.draws.push_back(item(MeshId::Cube, {-1.5f, -0.5f, -3}, {}, {6, 3, 1}, {{0.1f, 0.1f, 0.8f}, 0.0f, 0.8f}));
    const render::Camera camera = cameraAt({0.8f, 0.9f, 4}, {0, 0, 0});
    const Pixels forward = draw(gpu, world, camera);
    const Compared c = compare(forward, world, camera);
    INFO("off by ", c.worstCube);
    for (const usize pixels : c.perItem) CHECK(pixels > 200);
    CHECK(c.worstCube <= 2);
    std::ranges::reverse(world.draws);
    CHECK(draw(gpu, world, camera) == forward);
}

TEST_CASE("render 3D: the sky fills what meshes leave, and sprites go in front and behind them") {
    Gpu gpu;
    REQUIRE(gpu.ok);
    render::RenderWorld world = emptyWorld();
    world.draws.push_back(item(render::MeshId::Cube, {0, 0, 0}, {}, {1, 1, 1}, {{0.8f, 0.1f, 0.1f}, 0.0f, 0.8f}));
    const render::Camera camera = cameraAt({0, 0, 3}, {0, 0, 0});
    const Pixels bare = draw(gpu, world, camera);
    world.drawSky = true;
    const Pixels sky = draw(gpu, world, camera);
    const auto at = [](const Pixels& p, u32 x, u32 y) { return p[usize{y} * kW + x]; };
    CHECK(at(sky, kW / 2, kH / 2) == at(bare, kW / 2, kH / 2)); // the cube
    CHECK(apart(at(sky, 5, 5), at(bare, 5, 5)) > 20);
    CHECK(at(sky, 5, 5)[2] > at(sky, 5, kH - 5)[2]); // bluer above than below
    world.drawSky = false;
    const std::array<u8, 4> white = {255, 255, 255, 255};
    const rhi::TextureHandle texture = gpu.device->createTexture(
        {.width = 1, .height = 1, .format = rhi::Format::RGBA8UnormSrgb, .usage = rhi::TextureUsage::Sampled, .initialData = white.data()});
    world.sprites.push_back({.texture = texture, .center = {0, 0}, .size = {3, 0.3f}, .depth = -1.0f});
    const Pixels behind = draw(gpu, world, camera);
    CHECK(at(behind, kW / 2, kH / 2) == at(bare, kW / 2, kH / 2));
    CHECK(at(behind, kW / 2 + 32, kH / 2) != at(bare, kW / 2 + 32, kH / 2)); // it sticks out beside the cube
    world.sprites[0].depth = 1.0f;
    CHECK(at(draw(gpu, world, camera), kW / 2, kH / 2) != at(bare, kW / 2, kH / 2));
    gpu.device->destroy(texture);
}

TEST_CASE("render 3D: ten thousand meshes, each with its own place and material") {
    Gpu gpu;
    REQUIRE(gpu.ok);
    const render::Camera camera = cameraAt({0, 0, 9}, {0, 0, 0});
    const auto box = [](i32 n, float z) { // 100 side by side, each in a color of its own
        const auto x = static_cast<float>(n % 10), y = static_cast<float>(n / 10);
        return item(render::MeshId::Cube, {x - 4.5f, y - 4.5f, z}, {}, {0.95f, 0.95f, 0.5f}, {{0.1f + x * 0.09f, 0.1f + y * 0.09f, 0.5f}, 0.0f, 0.7f});
    };
    render::RenderWorld front = emptyWorld(), many = emptyWorld();
    for (i32 n = 0; n < 100; ++n) front.draws.push_back(box(n, 0.0f));
    // The rest are behind those, in other colors, so a mix-up shows. The ones in front are spread over the whole list.
    for (i32 n = 0; n < 10000; ++n) many.draws.push_back(n % 100 == 0 ? front.draws[static_cast<usize>(n / 100)] : box((n * 37) % 100, -1.0f - static_cast<float>(n % 90)));
    // Two views in a frame, as in the editor: the buffer grows for the second, and the first still draws from the old one.
    const std::vector<Pixels> views = drawAll(gpu, {&front, &many}, camera);
    // All boxes: one draw for them, and one for the picture.
    CHECK(gpu.renderer.stats().meshes + gpu.renderer.stats().meshesOutside == 10000);
    CHECK(gpu.renderer.stats().meshes > 9000);
    CHECK(gpu.renderer.stats().drawCalls <= 4);
    const Compared small = compare(views[0], front, camera);
    CHECK(small.cubes > 5000);
    CHECK(small.worstCube <= 2);
    // With all of them, the same pixels show the boxes in front.
    usize same = 0, different = 0;
    const Pixels empty = draw(gpu, emptyWorld(), camera);
    for (usize i = 0; i < views[0].size(); ++i)
        if (views[0][i] != empty[i]) ++(views[0][i] == views[1][i] ? same : different);
    INFO("same ", same, ", different ", different);
    CHECK(same > 5000);
    CHECK(different == 0);
    // And the frames after that, each with its own part of the buffer.
    for (int frame = 0; frame < 4; ++frame) CHECK(draw(gpu, many, camera) == views[1]);
}

TEST_CASE("render 3D: bloom makes what's brighter than white glow, and nothing else") {
    Gpu gpu;
    REQUIRE(gpu.ok);
    render::RenderWorld world = emptyWorld();
    world.clearColor = {0.0f, 0.0f, 0.0f};
    world.draws.push_back(item(render::MeshId::Cube, {0, 0, 0}, {0.2f, 0.5f, 0}, {1.2f, 1.2f, 1.2f}, {{0.8f, 0.5f, 0.3f}, 0.0f, 0.9f}));
    const render::Camera camera = cameraAt({0, 0.8f, 4}, {0, 0, 0});
    const auto at = [](const Pixels& p, u32 x, u32 y) { return p[usize{y} * kW + x]; };

    // Plain light: the same picture, and with the grid too, which bloom moves to a pass of its own. The cube still hides it.
    for (const bool grid : {false, true}) {
        world.drawGrid = grid;
        world.bloomStrength3D = 0.0f;
        const Pixels without = draw(gpu, world, camera);
        world.bloomStrength3D = 1.0f;
        CHECK(draw(gpu, world, camera) == without);
    }
    world.drawGrid = false;

    // A sprite four times as bright as white, above the cube: its surroundings light up, less further away.
    const std::array<u8, 4> white = {255, 255, 255, 255};
    const rhi::TextureHandle texture = gpu.device->createTexture(
        {.width = 1, .height = 1, .format = rhi::Format::RGBA8UnormSrgb, .usage = rhi::TextureUsage::Sampled, .initialData = white.data()});
    world.sprites.push_back({.texture = texture, .center = {1.4f, 0.9f}, .size = {0.3f, 0.3f}, .depth = 0.0f, .color = {4, 4, 4, 1}});
    world.bloomStrength3D = 0.0f;
    const Pixels dull = draw(gpu, world, camera);
    world.bloomStrength3D = 1.0f;
    const Pixels glow = draw(gpu, world, camera);
    u32 sx = 0, sy = 0, n = 0; // where the sprite is
    for (u32 y = 0; y < kH; ++y)
        for (u32 x = 0; x < kW; ++x)
            if (const RGB c = at(dull, x, y); c[0] > 240 && c[1] > 240 && c[2] > 240) sx += x, sy += y, ++n;
    REQUIRE(n > 20);
    sx /= n, sy /= n;
    CHECK(at(dull, sx + 10, sy) == RGB{0, 0, 0});
    CHECK(at(glow, sx + 10, sy)[0] > 20);
    CHECK(at(glow, sx + 10, sy)[0] > at(glow, sx + 30, sy)[0]);
    gpu.device->destroy(texture);
}

TEST_CASE("render 3D: what's outside the view isn't drawn, and nothing that shows is left out") {
    Gpu gpu;
    REQUIRE(gpu.ok);
    render::RenderWorld all = emptyWorld();
    using render::MeshId;
    // Turned and stretched boxes and eggs in a ball around the camera, some across the edges of what it sees.
    u32 seed = 7;
    const auto next = [&] { return static_cast<float>((seed = seed * 1664525 + 1013904223) >> 16) / 65535.0f * 2.0f - 1.0f; };
    for (int i = 0; i < 600; ++i) {
        const vec3 at{next() * 14.0f, next() * 14.0f, next() * 14.0f};
        if (math::length(at) < 2.5f) continue;
        all.draws.push_back(item(i % 3 ? MeshId::Cube : MeshId::Sphere, at, {next() * 3.0f, next() * 3.0f, next() * 3.0f},
                                 {0.3f + std::abs(next()) * 3.0f, 0.3f, 0.3f + std::abs(next()) * 1.5f},
                                 {{0.5f + next() * 0.4f, 0.5f + next() * 0.4f, 0.5f + next() * 0.4f}, 0.0f, 0.8f}));
    }
    render::Camera camera = cameraAt({0, 0, 0}, {0.3f, 0.1f, -1});
    camera.rotation = camera.rotation * math::quat::fromAxisAngle({0, 0, 1}, 0.4f);
    render::Camera flat = camera;
    flat.orthoHeight = 7.0f;
    for (const render::Camera& c : {camera, flat}) {
        const Compared seen = compare(draw(gpu, all, c), all, c); // each pixel against the ray that's worked out for it
        const render::RenderStats stats = gpu.renderer.stats();
        INFO("drawn ", stats.meshes, ", outside ", stats.meshesOutside, ", draws ", stats.drawCalls);
        CHECK(stats.meshes + stats.meshesOutside == all.draws.size());
        CHECK(stats.meshesOutside > all.draws.size() / 2);
        CHECK(stats.drawCalls <= 6); // boxes, eggs, the largest of both beforehand (D-269), and the picture
        CHECK(seen.worstCube <= 3);
        CHECK(seen.worstEmpty <= 1); // a box left out by mistake would be empty here
        usize showing = 0;
        for (const usize pixels : seen.perItem) showing += pixels > 0;
        CHECK(showing > 20);
        CHECK(showing <= stats.meshes);
    }
}

namespace {
render::RenderWorld shadowWorld() {
    render::RenderWorld w = emptyWorld();
    using render::MeshId;
    w.draws.push_back(item(MeshId::Cube, {0, -1.1f, 0}, {}, {60, 0.2f, 60}, {{0.6f, 0.6f, 0.55f}, 0.0f, 0.9f}));
    w.draws.push_back(item(MeshId::Cube, {-1.4f, 0, 0.2f}, {0, 0.5f, 0}, {1, 2, 1}, {{0.8f, 0.2f, 0.1f}, 0.0f, 0.6f}));
    w.draws.push_back(item(MeshId::Cube, {1.3f, 0.9f, -0.4f}, {0, 0.2f, 0}, {1.6f, 0.2f, 1.6f}, {{0.2f, 0.5f, 0.8f}, 0.0f, 0.6f})); // in the air
    w.draws.push_back(item(MeshId::Cube, {1.2f, -0.7f, -0.6f}, {}, {0.6f, 0.6f, 0.6f}, {{0.3f, 0.7f, 0.3f}, 0.0f, 0.6f}));      // under it
    w.draws.push_back(item(MeshId::Cube, {6, 14, -8}, {}, {3, 3, 3}, {{0.5f, 0.5f, 0.5f}, 0.0f, 0.6f})); // high up, out of view: its shadow isn't
    w.sun = {.direction = math::normalize(vec3{-0.5f, -1.0f, 0.4f}), .color = {1, 0.95f, 0.9f}, .intensity = 3.0f, .shadows = true};
    return w;
}
} // namespace

TEST_CASE("render 3D: the sun's shadows fall where something is in its way") {
    Gpu gpu;
    REQUIRE(gpu.ok);
    render::RenderWorld world = shadowWorld();
    const render::Camera camera = cameraAt({0.6f, 2.2f, 5.5f}, {0.1f, -0.4f, 0});
    render::Camera above = cameraAt({0.5f, 9.0f, 3.0f}, {0.2f, -1.0f, 0}); // higher than the first cascade is deep
    render::Camera flat = cameraAt({3.0f, 5.0f, 6.0f}, {0, -0.4f, 0});
    flat.orthoHeight = 6.0f;
    for (const u32 cascades : {1u, 3u, 4u})
        for (const render::Camera& c : {camera, above, flat}) {
            world.sun.cascades = cascades;
            world.sun.shadowStrength = cascades == 4 ? 0.6f : 1.0f;
            const Compared got = compare(draw(gpu, world, c), world, c);
            INFO(cascades, " cascades: ", got.shadowed, " in shadow, off by ", got.worstShadow, "; of all ", got.cubes, ", off by ", got.worstCube);
            CHECK(got.shadowed > 300);
            CHECK(got.cubes > 8000);
            CHECK(got.worstShadow <= 3);
            CHECK(got.worstCube <= 3); // and nothing lit has a shadow on it
            CHECK(gpu.renderer.stats().shadowMeshes >= 4);
        }
    // Without it, they're gone.
    world.sun.shadows = false;
    CHECK(compare(draw(gpu, world, camera), world, camera).worstCube <= 2);
    // Past the distance there are none: the same picture as without.
    const Pixels without = draw(gpu, world, camera);
    world.sun.shadows = true;
    world.sun.shadowDistance = 1.5f;
    CHECK(draw(gpu, world, camera) == without);
}

TEST_CASE("render 3D: shadows keep still while the camera moves") {
    Gpu gpu;
    REQUIRE(gpu.ok);
    render::RenderWorld world = shadowWorld();
    world.sun.cascades = 1;
    // Straight down, without perspective: moving by whole pixels moves the picture by as many, shadows and their edges too.
    render::Camera camera;
    camera.orthoHeight = 6.0f;
    camera.position = {0, 12, 0};
    camera.rotation = math::quat::fromAxisAngle({1, 0, 0}, -math::kHalfPi);
    const float pixel = camera.orthoHeight / static_cast<float>(kH);
    const Pixels still = draw(gpu, world, camera);
    for (const u32 step : {1u, 2u, 3u, 7u}) {
        render::Camera moved = camera;
        moved.position.x += pixel * static_cast<float>(step);
        const Pixels now = draw(gpu, world, moved);
        int worst = 0;
        usize worse = 0;
        for (u32 y = 0; y < kH; ++y)
            for (u32 x = 0; x + step < kW; ++x) {
                const int off = apart(now[usize{y} * kW + x], still[usize{y} * kW + x + step]);
                worst = std::max(worst, off);
                worse += off > 4;
            }
        INFO("moved ", step, ": off by ", worst, ", ", worse, " pixels");
        CHECK(worse <= 12); // where a box's own edge rounds the other way
    }
}

TEST_CASE("render 3D: 64 point and spot lights shine as worked out, near and far") {
    Gpu gpu;
    REQUIRE(gpu.ok);
    render::RenderWorld world = emptyWorld();
    world.sun.intensity = 0.2f;
    world.skyAmbient = world.groundAmbient = {0.02f, 0.02f, 0.03f};
    using render::MeshId;
    world.draws.push_back(item(MeshId::Cube, {0, -0.1f, -14}, {}, {40, 0.2f, 44}, {{0.7f, 0.7f, 0.7f}, 0.0f, 0.5f}));
    for (int i = 0; i < 12; ++i)
        world.draws.push_back(item(i % 2 ? MeshId::Cube : MeshId::Sphere, {-5.0f + static_cast<float>(i % 4) * 3.3f, 0.6f, 2.0f - static_cast<float>(i / 4) * 6.0f},
                                   {0, static_cast<float>(i), 0}, {1.2f, 1.2f, 1.2f}, {{0.6f, 0.5f, 0.4f}, i % 3 == 0 ? 0.8f : 0.0f, 0.5f}));
    for (int i = 0; i < 64; ++i) {
        const float x = -10.5f + static_cast<float>(i % 8) * 3.0f, z = 4.0f - static_cast<float>(i / 8) * 4.5f;
        render::LocalLight l{.position = {x, 1.0f + static_cast<float>(i % 3) * 0.8f, z},
                             .range = 2.0f + static_cast<float>(i % 5),
                             .color = vec3{i % 2 ? 1.0f : 0.2f, i % 3 ? 0.7f : 0.1f, i % 5 ? 0.3f : 1.0f} * 4.0f};
        if (i % 4 == 0) {
            l.direction = math::normalize(vec3{0.2f, -1.0f, -0.3f});
            l.cosOuter = std::cos(0.6f);
            l.cosInner = std::cos(0.3f);
        }
        world.lights.push_back(l);
    }
    render::Camera flat = cameraAt({4, 9, 10}, {0, 0, -5});
    flat.orthoHeight = 14.0f;
    for (const render::Camera& camera : {cameraAt({0, 3.0f, 8.0f}, {0, 0.4f, -2}), cameraAt({-3, 0.8f, 0.5f}, {-3, 0.6f, -10}), flat}) {
        const Compared c = compare(draw(gpu, world, camera), world, camera);
        INFO(gpu.renderer.stats().lights, " lights; cubes ", c.cubes, " off by ", c.worstCube, ", spheres ", c.spheres, " off by ", c.worstSphere);
        CHECK(gpu.renderer.stats().lights > 20);
        CHECK(c.cubes > 5000);
        CHECK(c.worstCube <= 3); // a light missing from a part of the view would be far off
        CHECK(c.worstSphere <= 12); // made of flat triangles, close to the lights
    }
}

TEST_CASE("render 3D: with more lights than a view takes, the nearest ones shine") {
    Gpu gpu;
    REQUIRE(gpu.ok);
    render::RenderWorld world = emptyWorld();
    world.draws.push_back(item(render::MeshId::Cube, {0, -0.1f, 0}, {}, {20, 0.2f, 20}, {{0.7f, 0.7f, 0.7f}, 0.0f, 0.9f}));
    world.sun.intensity = 0.0f;
    for (int i = 0; i < 400; ++i) // the far ones first
        world.lights.push_back({.position = {static_cast<float>(i % 20) - 10.0f, 0.5f, -60.0f + static_cast<float>(i / 20)}, .range = 1.0f, .color = {1, 0, 0}});
    world.lights.push_back({.position = {0, 1, 0}, .range = 4.0f, .color = {0, 6, 0}});
    const Pixels p = draw(gpu, world, cameraAt({0, 3, 6}, {0, 0, 0}));
    CHECK(gpu.renderer.stats().lights == render::LightGrid::kMaxLights);
    const RGB middle = p[usize{kH / 2} * kW + kW / 2];
    CHECK(middle[1] > middle[0] + 40);
}

TEST_CASE("render 3D: anti-aliasing smooths edges, and changes nothing else") {
    Gpu gpu;
    REQUIRE(gpu.ok);
    // A white box, turned, before black: without anti-aliasing every pixel is one or the other.
    render::RenderWorld world = emptyWorld();
    world.clearColor = {0, 0, 0};
    world.sun = {.direction = {0, 0, -1}, .color = {1, 1, 1}, .intensity = 3.0f};
    world.draws.push_back(item(render::MeshId::Cube, {0, 0, 0}, {0, 0, 0.3f}, {1.6f, 1.6f, 0.01f}, {{1, 1, 1}, 0.0f, 1.0f}));
    const render::Camera camera = cameraAt({0, 0, 3}, {0, 0, 0});
    const Pixels hard = draw(gpu, world, camera);
    world.antiAlias = true;
    const Pixels soft = draw(gpu, world, camera);
    const int white = hard[usize{kH / 2} * kW + kW / 2][0];
    const auto between = [&](const Pixels& p) { return std::ranges::count_if(p, [&](const RGB& c) { return c[0] > 8 && c[0] < white - 8; }); };
    CHECK(between(hard) == 0);
    CHECK(between(soft) > 100);
    usize changed = 0;
    for (u32 y = 1; y + 1 < kH; ++y)
        for (u32 x = 1; x + 1 < kW; ++x) {
            const usize i = usize{y} * kW + x;
            bool edge = false;
            for (const usize n : {i - 1, i + 1, i - kW, i + kW}) edge |= apart(hard[n], hard[i]) > 20;
            if (!edge) changed += apart(soft[i], hard[i]) > 1;
        }
    CHECK(changed == 0);

    // With everything else that a view can have: the grid, which the scene hides, the sky, bloom, sprites, shadows; then off again.
    render::RenderWorld full = shadowWorld();
    full.drawGrid = full.drawSky = true;
    full.bloomStrength3D = 0.4f;
    full.lights.push_back({.position = {0, 0.5f, 1.5f}, .range = 3.0f, .color = {2, 1, 0.3f}});
    const render::Camera view = cameraAt({0.6f, 2.2f, 5.5f}, {0.1f, -0.4f, 0});
    const Pixels plain = draw(gpu, full, view);
    full.antiAlias = true;
    const Pixels smooth = draw(gpu, full, view);
    usize off = 0;
    for (usize i = 0; i < plain.size(); ++i) off += apart(plain[i], smooth[i]) > 24;
    INFO(off, " of ", plain.size(), " pixels look different");
    CHECK(off > 50);
    CHECK(off < plain.size() / 12); // edges only
    full.antiAlias = false;
    CHECK(draw(gpu, full, view) == plain);
}

TEST_CASE("render 3D: debug lines are as wide near and far, and hide behind things unless they're on top") {
    Gpu gpu;
    REQUIRE(gpu.ok);
    const render::Camera camera = cameraAt({0, 0, 4}, {0, 0, 0});
    for (const bool antiAlias : {false, true}) {
        render::RenderWorld world = emptyWorld();
        world.clearColor = {0, 0, 0};
        world.antiAlias = antiAlias;
        world.draws.push_back(item(render::MeshId::Cube, {0, 0, 0}, {}, {1, 1, 1}, {{0, 0, 0}, 0.0f, 1.0f}));
        world.sun.intensity = 0.0f;
        world.skyAmbient = world.groundAmbient = {0, 0, 0};
        world.lines.push_back({{-10, 0.25f, -1}, {10, 0.25f, -1}, {1, 0, 0, 1}, 3.0f, false});  // behind the box
        world.lines.push_back({{-10, -0.25f, -1}, {10, -0.25f, -1}, {0, 1, 0, 1}, 3.0f, true}); // through it
        world.lines.push_back({{1.2f, -0.6f, 3.8f}, {1.2f, -0.6f, -60.0f}, {0, 0, 1, 1}, 3.0f, false}); // from near the camera to far off
        world.lines.push_back({{0, -0.3f, 9}, {0, -0.3f, 5}, {1, 1, 1, 1}, 3.0f, true}); // behind the camera: nowhere
        const Pixels p = draw(gpu, world, camera);
        const auto tall = [&](u32 x, usize channel, u32 from, u32 to) { // how many pixels of a column have the color
            usize n = 0;
            for (u32 y = from; y < to; ++y) n += p[usize{y} * kW + x][channel] > 100 && p[usize{y} * kW + x][(channel + 1) % 3] < 60;
            return n;
        };
        CHECK(tall(20, 0, 0, kH / 2) == 3);
        CHECK(tall(kW / 2, 0, 0, kH / 2) == 0);
        CHECK(tall(20, 1, kH / 2, kH) == 3);
        CHECK(tall(kW / 2, 1, kH / 2, kH) == 3);
        usize blue = 0;
        for (const RGB& c : p) blue += c[2] > 100 && c[0] < 60;
        CHECK(blue > 60); // it's there, cut off where it passes the camera
        CHECK(std::ranges::none_of(p, [](const RGB& c) { return c[0] > 100 && c[1] > 100 && c[2] > 100; }));
    }
}

TEST_CASE("render 3D: fog hides what's far away, more where it lies low, and glows towards the sun") {
    Gpu gpu;
    REQUIRE(gpu.ok);
    render::RenderWorld world = emptyWorld();
    using render::MeshId;
    world.draws.push_back(item(MeshId::Cube, {0, -0.6f, -20}, {}, {40, 0.2f, 60}, {{0.3f, 0.5f, 0.2f}, 0.0f, 0.9f}));
    for (int i = 0; i < 5; ++i) world.draws.push_back(item(MeshId::Cube, {static_cast<float>(i) * 3.0f - 6.0f, 2.0f, -3.0f - 7.0f * static_cast<float>(i)}, {0, 0.4f, 0}, {1.6f, 5.0f, 1.6f}, {{0.7f, 0.2f, 0.1f}, 0.0f, 0.8f}));
    world.sun.direction = {-0.3f, -0.5f, 1.0f}; // from ahead
    const render::Camera camera = cameraAt({0, 2.0f, 6}, {0, 1.5f, 0});
    render::Environment& e = world.environment;
    e.fogColor = {0.5f, 0.55f, 0.6f};
    const Pixels clear = draw(gpu, world, camera);
    for (const auto& [density, start, falloff, glow] : {std::array{0.04f, 0.0f, 0.0f, 0.0f}, std::array{0.05f, 8.0f, 0.0f, 0.0f}, std::array{0.08f, 0.0f, 0.5f, 0.0f}, std::array{0.06f, 3.0f, 0.3f, 1.0f}}) {
        e.fogDensity = density;
        e.fogStart = start;
        e.fogFalloff = falloff;
        e.fogFloor = 0.5f;
        e.sunGlow = glow;
        const Pixels foggy = draw(gpu, world, camera);
        const Compared c = compare(foggy, world, camera);
        INFO("density ", density, " start ", start, " falloff ", falloff, ": ", c.cubes, " off by ", c.worstCube);
        for (const usize pixels : c.perItem) CHECK(pixels > 15);
        CHECK(c.worstCube <= 2);
        CHECK(foggy != clear);
    }
}

TEST_CASE("render 3D: the sky has the colors and clouds it's given, and what stands before the sun casts rays") {
    Gpu gpu;
    REQUIRE(gpu.ok);
    render::RenderWorld world = emptyWorld();
    world.drawSky = true;
    world.sun.intensity = 0.0f;
    render::Environment& e = world.environment;
    const render::Camera up = cameraAt({0, 0, 0}, {0.0f, 1.0f, -0.01f});
    e.skyTop = {0.5f, 0.1f, 0.3f};
    const Pixels plain = draw(gpu, world, up);
    CHECK(apart(plain[usize{kH / 2} * kW + kW / 2], toScreen(e.skyTop)) <= 2);
    e.clouds = 0.6f;
    const Pixels cloudy = draw(gpu, world, up);
    CHECK(std::ranges::count_if(std::views::iota(usize{0}, cloudy.size()), [&](usize i) { return apart(cloudy[i], plain[i]) > 20; }) > 2000);
    world.time = 30.0f;
    CHECK(draw(gpu, world, up) != cloudy); // they drift
    e.clouds = 0.0f;
    world.sun.intensity = 3.0f;
    world.sun.direction = {0, 0, 1};
    world.draws.push_back(item(render::MeshId::Cube, {-0.35f, 0, -3}, {}, {0.6f, 1.2f, 0.2f}, {{0.02f, 0.02f, 0.02f}, 0.0f, 1.0f})); // beside the sun
    const render::Camera ahead = cameraAt({0, 0, 0}, {0, 0, -1}), back = cameraAt({0, 0, 0}, {0, 0, 1});
    const Pixels without = draw(gpu, world, ahead), behind = draw(gpu, world, back);
    e.sunShafts = 1.0f;
    const Pixels with = draw(gpu, world, ahead);
    const usize nearSun = usize{kH / 2} * kW + kW / 2 - 8, farSide = usize{kH / 2} * kW + kW / 2 - 30; // both on the dark cube
    INFO("near the sun ", without[nearSun][0], " -> ", with[nearSun][0], ", further ", without[farSide][0], " -> ", with[farSide][0]);
    CHECK(with[nearSun][0] > without[nearSun][0] + 8); // light spills over it
    CHECK(with[nearSun][0] - without[nearSun][0] > with[farSide][0] - without[farSide][0]);
    CHECK(draw(gpu, world, back) == behind); // the sun is behind the camera
}

TEST_CASE("render 3D: point and spot lights don't shine through things, and their maps are drawn only when something changes") {
    Gpu gpu;
    REQUIRE(gpu.ok);
    using render::MeshId;
    render::RenderWorld world = emptyWorld();
    world.sun.intensity = 0.0f;
    world.skyAmbient = world.groundAmbient = {0.02f, 0.02f, 0.02f};
    // A room of floor and walls, with boxes between them and the light on every side of it.
    const render::Material gray{{0.6f, 0.6f, 0.6f}, 0.0f, 1.0f};
    for (const auto& [at, size] : {std::pair{vec3{0, -2, 0}, vec3{8, 0.2f, 8}}, {vec3{0, 4, 0}, vec3{8, 0.2f, 8}}, {vec3{-4, 1, 0}, vec3{0.2f, 6, 8}}, {vec3{4, 1, 0}, vec3{0.2f, 6, 8}}, {vec3{0, 1, -4}, vec3{8, 6, 0.2f}}})
        world.draws.push_back(item(MeshId::Cube, at, {}, size, gray));
    for (const vec3 at : {vec3{1.4f, 1.2f, 0.3f}, vec3{-1.5f, 0.6f, -0.2f}, vec3{0.2f, -0.6f, -0.3f}, vec3{-0.3f, 2.5f, 0.1f}, vec3{0.4f, 1.3f, -1.6f}}) world.draws.push_back(item(MeshId::Cube, at, {0.2f, 0.5f, 0.1f}, {0.7f, 0.7f, 0.7f}, {{0.7f, 0.3f, 0.2f}, 0.0f, 1.0f}));
    render::LocalLight lamp{.position = {0.1f, 1.0f, 0.2f}, .range = 12.0f, .color = {9, 9, 9}, .shadows = true, .id = 7};
    world.lights.push_back(lamp);
    const render::Camera camera = cameraAt({0.6f, 1.6f, 7.4f}, {0, 0.9f, 0});

    // What's lit, worked out: whether something is between a surface and the light. Not right at a shadow's edge, where it's soft.
    const auto judge = [&](const Pixels& pixels) {
        const render::LocalLight& l = world.lights[0];
        usize dark = 0, bright = 0, wrong = 0;
        std::vector<int> state(usize{kW} * kH, -1); // 1: lit, 0: in shadow
        std::vector<RGB> want(state.size());
        for (u32 y = 0; y < kH; ++y)
            for (u32 x = 0; x < kW; ++x) {
                const render::ViewRay ray = camera.ray({(static_cast<float>(x) + 0.5f) / kW * 2 - 1, 1 - (static_cast<float>(y) + 0.5f) / kH * 2}, static_cast<float>(kW) / kH);
                std::optional<Hit> h;
                for (usize i = 0; i < world.draws.size(); ++i)
                    if (std::optional<Hit> m = meet(world.draws[i], camera.position, ray.direction); m && (!h || m->t < h->t)) { h = m; h->item = i; }
                if (!h) continue;
                const vec3 to = l.position - h->position;
                const float away = math::length(to);
                const bool blocked = std::ranges::any_of(world.draws, [&](const render::DrawItem& d) {
                    if (!d.castsShadow) return false;
                    const std::optional<Hit> m = meet(d, h->position + h->normal * 2e-3f, to / away);
                    return m && m->t < away - l.shadowStart;
                });
                const float cone = l.cosOuter > -1.5f ? math::dot(to / -away, l.direction) : 1.0f;
                render::RenderWorld lit = world;
                if (blocked || math::dot(h->normal, to) <= 0.0f || cone < l.cosOuter) lit.lights.clear();
                state[usize{y} * kW + x] = lit.lights.empty() ? 0 : 1;
                want[usize{y} * kW + x] = toScreen(shade(lit, world.draws[h->item].material, camera.position, h->position, h->normal));
            }
        for (u32 y = 3; y + 3 < kH; ++y)
            for (u32 x = 3; x + 3 < kW; ++x) {
                const usize i = usize{y} * kW + x;
                bool edge = state[i] < 0;
                for (u32 v = y - 3; v <= y + 3 && !edge; ++v)
                    for (u32 u = x - 3; u <= x + 3; ++u) edge |= state[usize{v} * kW + u] != state[i] || apart(want[usize{v} * kW + u], want[i]) > 60;
                if (edge) continue;
                ++(state[i] ? bright : dark);
                wrong += apart(pixels[i], want[i]) > 6;
            }
        return std::array{dark, bright, wrong};
    };
    const Pixels first = draw(gpu, world, camera);
    CHECK(gpu.renderer.stats().lampMaps == render::LocalShadows::kMaps); // a new texture: all of it
    const auto [dark, bright, wrong] = judge(first);
    INFO("point light: " << dark << " dark, " << bright << " bright, " << wrong << " wrong");
    CHECK(dark > 700);
    CHECK(bright > 1500);
    CHECK(wrong < 12);

    CHECK(draw(gpu, world, camera) == first);
    CHECK(gpu.renderer.stats().lampMaps == 0); // nothing moved
    world.draws[5].model = math::trs({1.4f, 1.6f, 0.3f}, math::quat::fromEuler({0.2f, 0.5f, 0.1f}), {0.7f, 0.7f, 0.7f});
    const Pixels moved = draw(gpu, world, camera);
    CHECK(gpu.renderer.stats().lampMaps >= 1);
    CHECK(gpu.renderer.stats().lampMaps <= 3); // only the sides that see it
    CHECK(judge(moved)[2] < 12);

    // A box that casts none, and the lamp's own shade around the light.
    world.draws[6].castsShadow = false;
    CHECK(judge(draw(gpu, world, camera))[2] < 12);
    world.draws[6].castsShadow = true;
    world.draws.push_back(item(MeshId::Cube, lamp.position, {}, {0.1f, 0.1f, 0.1f}, {{0, 0, 0}, 0.0f, 1.0f}));
    CHECK(judge(draw(gpu, world, camera))[2] < 12);
    world.draws.pop_back();

    // A spot, with one map.
    world.lights[0].direction = math::normalize(vec3{0.3f, -1.0f, -0.4f});
    world.lights[0].cosOuter = std::cos(math::radians(50.0f));
    world.lights[0].cosInner = std::cos(math::radians(49.9f));
    const auto [spotDark, spotBright, spotWrong] = judge(draw(gpu, world, camera));
    INFO("spot: " << spotDark << " dark, " << spotBright << " bright, " << spotWrong << " wrong");
    CHECK(gpu.renderer.stats().lampMaps == 1);
    CHECK(spotBright > 300);
    CHECK(spotWrong < 12);
    world.lights[0].cosOuter = -2.0f;
    world.lights[0].shadows = false;
    CHECK(judge(draw(gpu, world, camera))[2] > 500); // through everything again
}

namespace {
// What the picture of a plain color should be, as worked out here: shaders/tonemap.slang.
RGB graded(vec3 c, const render::PostProcess& look, float adapted = 0.0f) {
    const auto luma = [](vec3 v) { return 0.2126f * v.x + 0.7152f * v.y + 0.0722f * v.z; };
    vec3 balance{1.0f + 0.35f * look.temperature + 0.12f * look.tint, 1.0f - 0.2f * look.tint, 1.0f - 0.35f * look.temperature + 0.12f * look.tint};
    balance = balance / luma(balance);
    for (int i = 0; i < 3; ++i) c[i] = 0.18f * std::pow(c[i] * balance[i] * look.filter[i] * std::exp2(look.exposure + adapted) / 0.18f, look.contrast);
    const float gray = luma(c);
    RGB out;
    for (int i = 0; i < 3; ++i) {
        const float x = std::max(gray + (c[i] - gray) * look.saturation, 0.0f);
        const float y = std::clamp((x * (2.51f * x + 0.03f)) / (x * (2.43f * x + 0.59f) + 0.14f), 0.0f, 1.0f);
        out[static_cast<usize>(i)] = static_cast<u8>(std::lround((y <= 0.0031308f ? y * 12.92f : 1.055f * std::pow(y, 1.0f / 2.4f) - 0.055f) * 255.0f));
    }
    return out;
}
} // namespace

TEST_CASE("post processing: exposure, contrast, saturation, white balance and filter, against worked-out colors") {
    Gpu gpu;
    REQUIRE(gpu.ok);
    render::RenderWorld world = emptyWorld(); // nothing but the background
    const render::Camera camera = cameraAt({0, 0, 3}, {0, 0, 0});
    const auto shows = [&](const render::PostProcess& look, vec3 c, float adapted = 0.0f) {
        world.post = look;
        world.clearColor = c;
        const RGB seen = draw(gpu, world, camera)[usize{kH} / 2 * kW + kW / 2], want = graded(c, look, adapted);
        int off = 0;
        for (usize i = 0; i < 3; ++i) off = std::max(off, std::abs(int{seen[i]} - int{want[i]}));
        INFO("seen ", int{seen[0]}, " ", int{seen[1]}, " ", int{seen[2]}, ", wanted ", int{want[0]}, " ", int{want[1]}, " ", int{want[2]});
        CHECK(off <= 2);
    };
    for (const vec3 c : {vec3{0.18f, 0.18f, 0.18f}, vec3{0.6f, 0.2f, 0.05f}, vec3{0.01f, 0.05f, 0.3f}, vec3{3.0f, 2.0f, 1.0f}})
        for (const render::PostProcess& look : {render::PostProcess{}, render::PostProcess{.exposure = 1.0f}, render::PostProcess{.exposure = -2.0f}, render::PostProcess{.contrast = 1.5f},
                                                render::PostProcess{.saturation = 0.0f}, render::PostProcess{.saturation = 1.8f}, render::PostProcess{.temperature = 0.7f, .tint = -0.4f},
                                                render::PostProcess{.exposure = 0.5f, .contrast = 0.8f, .saturation = 1.2f, .temperature = -0.5f, .filter = {1.0f, 0.5f, 0.2f}}})
            shows(look, c);
    CHECK(!render::PostProcess{}.grades());

    // Eyes: a gray picture is brought to middle gray, at most by so many stops; and not all at once.
    world.time = 10.0f;
    shows({.autoExposure = true, .autoRange = 5.0f}, {0.02f, 0.02f, 0.02f}, std::log2(0.18f / 0.02f)); // the first look is used to it
    world.time = 13.0f;
    shows({.autoExposure = true, .autoRange = 1.0f}, {0.02f, 0.02f, 0.02f}, 1.0f);
    const render::PostProcess slow{.exposure = 0.5f, .autoExposure = true, .autoRange = 5.0f, .autoSpeed = 2.0f};
    float used = 0.0f;
    world.time = 20.0f;
    shows(slow, {0.18f, 0.18f, 0.18f}, 0.0f);
    for (int i = 0; i < 12; ++i) {
        world.time += 0.1f;
        used += (-2.0f - used) * (1.0f - std::exp(-0.2f));
        CAPTURE(i);
        shows(slow, {0.72f, 0.72f, 0.72f}, used);
    }
}
