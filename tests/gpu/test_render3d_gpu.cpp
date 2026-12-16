// 3D rendering (TODO 0.2): what the mesh pass draws, against the same scene worked out here. For each pixel a ray finds the
// surface, and the lighting formula and tone curve give its color, so a change in the shader, the matrices, the depth test
// or a backend shows up. Runs on every backend, so they agree with each other too.
#include <ayana/render/Camera.h>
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
#include <vector>

using namespace ayana;
using math::vec3;
using math::vec4;

namespace {

constexpr u32 kW = 160, kH = 120;
using RGB = std::array<int, 3>;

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

float sat(float v) { return std::clamp(v, 0.0f, 1.0f); }
vec3 mix(vec3 a, vec3 b, float t) { return a + (b - a) * t; }
vec3 times(vec3 a, vec3 b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
vec3 fresnel(float cosTheta, vec3 f0) { return f0 + (vec3{1, 1, 1} - f0) * std::pow(sat(1.0f - cosTheta), 5.0f); }

// mesh_pbr.slang: GGX specular and Lambert diffuse from the sun, and light from the sky above and the ground below.
vec3 shade(const render::RenderWorld& world, const render::Material& m, vec3 eye, vec3 p, vec3 n) {
    const vec3 v = math::normalize(eye - p), l = math::normalize(world.sun.direction * -1.0f), h = math::normalize(v + l);
    const float rough = std::clamp(m.roughness, 0.04f, 1.0f);
    const float nl = sat(math::dot(n, l)), nv = std::max(math::dot(n, v), 1e-4f), nh = sat(math::dot(n, h)), hv = sat(math::dot(h, v));
    const vec3 f0 = mix({0.04f, 0.04f, 0.04f}, m.baseColor, m.metallic), f = fresnel(hv, f0);
    const float a2 = std::pow(rough, 4.0f), dd = nh * nh * (a2 - 1.0f) + 1.0f, dist = a2 / (math::kPi * dd * dd);
    const float k = (rough + 1.0f) * (rough + 1.0f) / 8.0f;
    const float geo = nv / (nv * (1.0f - k) + k) * (nl / (nl * (1.0f - k) + k));
    const vec3 spec = f * (dist * geo / std::max(4.0f * nv * nl, 1e-4f));
    const vec3 diffuse = times(vec3{1, 1, 1} - f, m.baseColor) * ((1.0f - m.metallic) / math::kPi);
    const vec3 direct = times(diffuse + spec, world.sun.color) * (world.sun.intensity * nl);
    const vec3 around = mix(world.groundAmbient, world.skyAmbient, n.y * 0.5f + 0.5f), fa = fresnel(nv, f0);
    const vec3 r = n * (2.0f * math::dot(n, v)) - v;
    const vec3 ambient = times(times(around, m.baseColor), vec3{1, 1, 1} - fa) * (1.0f - m.metallic);
    const vec3 mirrored = times(mix(world.groundAmbient, world.skyAmbient, r.y * 0.5f + 0.5f), fa) * (1.0f - rough * 0.7f);
    return direct + ambient + mirrored;
}

// tonemap.slang: the ACES curve, then sRGB.
RGB toScreen(vec3 c) {
    const auto one = [](float x) {
        const float y = sat((x * (2.51f * x + 0.03f)) / (x * (2.43f * x + 0.59f) + 0.14f));
        const float s = y <= 0.0031308f ? y * 12.92f : 1.055f * std::pow(y, 1.0f / 2.4f) - 0.055f;
        return static_cast<int>(std::lround(s * 255.0f));
    };
    return {one(c.x), one(c.y), one(c.z)};
}

int apart(const RGB& a, const RGB& b) { return std::max({std::abs(a[0] - b[0]), std::abs(a[1] - b[1]), std::abs(a[2] - b[2])}); }

struct Compared {
    usize cubes = 0, spheres = 0, empty = 0; // pixels looked at
    int worstCube = 0, worstSphere = 0, worstEmpty = 0;
    std::vector<usize> perItem;
};

// Every pixel that isn't at an edge, where the two may round differently.
Compared compare(const Pixels& pixels, const render::RenderWorld& world, const render::Camera& camera) {
    const math::mat4 unproject = math::inverse(camera.projection(static_cast<float>(kW) / static_cast<float>(kH)) * camera.view());
    std::vector<std::optional<Hit>> hits;
    for (u32 y = 0; y < kH; ++y)
        for (u32 x = 0; x < kW; ++x) {
            const vec4 far4 = unproject * vec4((static_cast<float>(x) + 0.5f) / kW * 2.0f - 1.0f, 1.0f - (static_cast<float>(y) + 0.5f) / kH * 2.0f, 0.5f, 1.0f);
            const vec3 dir = math::normalize(far4.xyz() / far4.w - camera.position);
            std::optional<Hit> nearest;
            for (usize i = 0; i < world.draws.size(); ++i)
                if (std::optional<Hit> h = meet(world.draws[i], camera.position, dir); h && (!nearest || h->t < nearest->t)) {
                    h->item = i;
                    nearest = h;
                }
            hits.push_back(nearest);
        }
    const auto same = [](const std::optional<Hit>& a, const std::optional<Hit>& b) {
        return a.has_value() == b.has_value() && (!a || (a->item == b->item && a->face == b->face));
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
            const int off = apart(pixels[i], toScreen(shade(world, world.draws[h->item].material, camera.position, h->position, h->normal)));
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
    CHECK(gpu.renderer.stats().drawCalls >= 10000);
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
