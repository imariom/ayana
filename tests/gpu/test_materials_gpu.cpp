// Material assets on meshes (TODO 0.9, D-238), from files in a project, on every backend.
#include "Reference.h"
#include "../AnimatedModel.h"
#include "../SkyFile.h"

#include <ayana/scene/Animation3D.h>

#include <ayana/assets/AssetDatabase.h>
#include <ayana/render/Camera.h>
#include <ayana/render/MaterialCache.h>
#include <ayana/render/ModelCache.h>
#include <ayana/render/Renderer.h>
#include <ayana/rhi/Device.h>
#include <ayana/scene/AssetPreloader.h>
#include <ayana/scene/Prefab.h>
#include <ayana/scene/Scene.h>
#include <ayana/scene/SceneFile.h>
#include <doctest/doctest.h>

#include <array>
#include <cmath>
#include <algorithm>
#include <chrono>
#include <random>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <thread>
#include <vector>

using namespace ayana;
namespace fs = std::filesystem;
using reference::RGB;

namespace {

constexpr u32 kW = 96, kH = 96;

// A project folder with one scene view of it: a wall of 2 x 2 facing the camera.
struct Stage {
    // Its own folder: the Metal and Vulkan runs of these tests can run at the same time.
    fs::path root = fs::temp_directory_path() / ("ayana_material_gpu_test-" + std::to_string(std::random_device{}()));
    std::unique_ptr<rhi::Device> device;
    render::Renderer renderer;
    assets::AssetDatabase database;
    render::MaterialCache materials;
    render::RenderWorld world;
    render::Camera camera;
    bool ok = false;

    Stage() {
        fs::remove_all(root);
        fs::create_directories(root);
        const rhi::BackendInfo* backend = rhi::findBackend();
        if (!backend || !(device = rhi::createDevice(*backend)) || !renderer.init(*device, rhi::Format::BGRA8Unorm)) return;
        ok = database.open(root);
        materials.init(*device, database);
        world.drawGrid = world.drawSky = false;
        world.clearColor = {0, 0, 0};
        world.sun.direction = {0, 0, -1};
        world.skyAmbient = world.groundAmbient = {0.2f, 0.2f, 0.2f};
        camera.position = {0, 0, 3};
        camera.lookAt({0, 0, 0});
    }
    ~Stage() {
        if (device) {
            device->waitIdle();
            materials.shutdown();
            renderer.shutdown();
            device->waitIdle();
        }
        fs::remove_all(root);
    }
    Stage(const Stage&) = delete;
    Stage& operator=(const Stage&) = delete;

    // Writes a file and tells the caches, as the editor does.
    void write(const std::string& name, const std::string& bytes) {
        std::ofstream(root / name, std::ios::binary) << bytes;
        materials.onAssetsChanged(database.refresh());
    }
    // 32-bit TGA, rows from the top.
    void picture(const std::string& name, u16 w, u16 h, const std::vector<std::array<u8, 4>>& rgba) {
        std::string out{0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0};
        for (const u16 v : {w, h}) out += {static_cast<char>(v & 255), static_cast<char>(v >> 8)};
        out += {32, 0x28};
        for (const auto& p : rgba) out += {static_cast<char>(p[2]), static_cast<char>(p[1]), static_cast<char>(p[0]), static_cast<char>(p[3])};
        write(name, out);
    }
    void wall(const std::string& material, float z = 0.0f, float turn = 0.0f, math::vec3 size = {2, 2, 0.01f}) {
        world.draws.push_back({.mesh = render::MeshId::Cube,
                               .model = math::trs({0, 0, z}, math::quat::fromEuler({0, turn, 0}), size),
                               .material = {},
                               .gpuMaterial = material.empty() ? nullptr : materials.get(material)});
    }
    std::vector<RGB> draw() {
        rhi::Device& d = *device;
        const auto target = d.createTexture({.width = kW, .height = kH, .format = rhi::Format::BGRA8Unorm, .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::CopySrc});
        const auto readback = d.createBuffer({.size = u64{kW} * kH * 4, .usage = rhi::BufferUsage::CopyDst, .memory = rhi::MemoryType::Readback});
        d.beginFrame();
        rhi::CommandList* cmd = d.beginCommandList();
        renderer.render(*cmd, world, camera, target, kW, kH);
        cmd->copyTextureToBuffer(target, readback, 0);
        d.submit(cmd);
        d.endFrame();
        d.waitIdle();
        const auto* p = static_cast<const u8*>(d.mappedPointer(readback));
        std::vector<RGB> out;
        for (usize i = 0; i < usize{kW} * kH; ++i) out.push_back({p[i * 4 + 2], p[i * 4 + 1], p[i * 4]});
        d.destroy(readback);
        d.destroy(target);
        return out;
    }
};

// The color a quarter of the wall's width to the left or right, above or below its middle.
RGB at(const std::vector<RGB>& p, int sideways, int up) {
    return p[static_cast<usize>(static_cast<int>(kH) / 2 - up * 12) * kW + static_cast<usize>(static_cast<int>(kW) / 2 + sideways * 12)];
}
bool mostly(const RGB& c, usize channel) {
    for (usize k = 0; k < 3; ++k)
        if (k != channel && c[k] * 2 > c[channel]) return false;
    return c[channel] > 60;
}

} // namespace

TEST_CASE("materials: a texture is on the mesh the right way up, repeats, and follows its file") {
    Stage s;
    REQUIRE(s.ok);
    const std::array<u8, 4> red{255, 0, 0, 255}, green{0, 255, 0, 255}, blue{0, 0, 255, 255}, gray{90, 90, 90, 255};
    s.picture("four.tga", 2, 2, {red, green, blue, gray});
    s.write("wall.material", "base_color_texture = four.tga\nroughness = 1\n");
    REQUIRE(s.materials.get("wall.material"));
    CHECK(s.materials.get("four.tga") == nullptr); // not a material
    s.wall("wall.material");
    const auto one = s.draw();
    // Straight over a texel's middle; between them they blend.
    CHECK(mostly(at(one, -1, 1), 0));
    CHECK(mostly(at(one, 1, 1), 1));
    CHECK(mostly(at(one, -1, -1), 2));

    // Edited outside: the next frame has it. Twice as often, so the middle of a quarter is between all four.
    s.write("wall.material", "base_color_texture = four.tga\nroughness = 1\ntiling = 0.5 0.5\n");
    s.world.draws.clear();
    s.wall("wall.material");
    const auto half = s.draw();
    CHECK(half != one);
    // The texture itself changes.
    s.picture("four.tga", 2, 2, {green, green, green, green});
    s.world.draws.clear();
    s.wall("wall.material");
    CHECK(mostly(at(s.draw(), -1, 1), 1));

    // What's being edited shows without being written, and goes away again.
    render::MaterialAsset edited;
    edited.baseColor = {1, 0, 0};
    s.materials.preview("wall.material", &edited);
    s.world.draws.clear();
    s.wall("wall.material");
    CHECK(mostly(at(s.draw(), 1, 1), 0));
    s.materials.preview("wall.material", nullptr);
    CHECK(mostly(at(s.draw(), 1, 1), 1));
}

TEST_CASE("materials: plain factors look like the component's own") {
    Stage s;
    REQUIRE(s.ok);
    s.write("plain.material", "base_color = 0.8 0.3 0.1\nroughness = 0.4\nmetallic = 0.2\n");
    s.wall("plain.material");
    const auto asset = s.draw();
    s.world.draws[0].gpuMaterial = nullptr;
    s.world.draws[0].material = {{0.8f, 0.3f, 0.1f}, 0.2f, 0.4f};
    CHECK(s.draw() == asset);
}

TEST_CASE("materials: cutout, transparent and additive show what's behind") {
    Stage s;
    REQUIRE(s.ok);
    s.picture("hole.tga", 2, 1, {{255, 0, 0, 255}, {255, 0, 0, 0}});
    s.write("behind.material", "base_color = 0 0 1\nroughness = 1\n");
    s.write("cutout.material", "base_color_texture = hole.tga\nroughness = 1\nblend = cutout\n");
    s.write("glass.material", "base_color = 1 0 0\nroughness = 1\nblend = transparent\nopacity = 0.5\n");
    s.write("glow.material", "base_color = 0 0 0\nemissive = 0 1 0\nroughness = 1\nblend = additive\n");
    // The nearest first, so that the order they're given in doesn't help.
    const auto view = [&](const char* front) {
        s.world.draws.clear();
        s.wall(front, 0.5f);
        s.wall("behind.material");
        return s.draw();
    };
    const auto holes = view("cutout.material");
    CHECK(mostly(at(holes, -1, 0), 0));
    CHECK(mostly(at(holes, 1, 0), 2));
    const RGB glass = at(view("glass.material"), 0, 0);
    CHECK(glass[0] > 40);
    CHECK(glass[2] > 40);
    CHECK(glass[1] < 40);
    const RGB glow = at(view("glow.material"), 0, 0);
    CHECK(glow[1] > 150);
    CHECK(glow[2] > 40);

    // Two panes: the nearer one counts more, whichever comes first in the list.
    s.write("pane.material", "base_color = 0 1 0\nroughness = 1\nblend = transparent\nopacity = 0.5\n");
    s.world.draws.clear();
    s.wall("glass.material", 0.5f);
    s.wall("pane.material", 0.2f);
    const auto panes = s.draw();
    CHECK(at(panes, 0, 0)[0] > at(panes, 0, 0)[1]);
    std::swap(s.world.draws[0], s.world.draws[1]);
    CHECK(s.draw() == panes);
}

TEST_CASE("materials: see-through meshes and sprites cover each other as they stand, from every side") {
    Stage s;
    REQUIRE(s.ok);
    s.world.sun.intensity = 0.0f;
    s.world.skyAmbient = s.world.groundAmbient = {1, 1, 1};
    const auto glass = [&](const std::string& name, const char* color) {
        s.write(name, std::string("base_color = ") + color + "\nroughness = 1\nblend = transparent\nopacity = 0.5\n");
        REQUIRE(s.materials.get(name));
    };
    glass("red.material", "1 0 0");
    glass("green.material", "0 1 0");
    const std::array<u8, 4> white = {255, 255, 255, 255};
    const rhi::TextureHandle texture = s.device->createTexture({.width = 1, .height = 1, .format = rhi::Format::RGBA8UnormSrgb, .usage = rhi::TextureUsage::Sampled, .initialData = white.data()});
    struct Pane { // half covering
        float z;
        math::vec3 color;
        const char* material; // null: a sprite
    };
    std::vector<Pane> panes = {{-2.0f, {1, 0, 0}, "red.material"}, {-1.0f, {0, 0, 1}, nullptr}, {0.0f, {0, 1, 0}, "green.material"}, {0.5f, {1, 1, 0}, nullptr}, {1.0f, {1, 0, 0}, "red.material"}, {1.5f, {0, 1, 1}, nullptr}};
    const auto build = [&] {
        s.world.draws.clear();
        s.world.sprites.clear();
        for (const Pane& p : panes) {
            if (p.material) s.wall(p.material, p.z, 0.0f, {6, 6, 0.01f});
            // A sprite's order in 2D doesn't count between planes.
            else s.world.sprites.push_back({.texture = texture, .size = {6, 6}, .depth = p.z, .color = math::vec4(p.color, 0.5f), .order = static_cast<i64>(-p.z * 10)});
        }
    };
    const auto middle = [&] { return s.draw()[usize{kH / 2} * kW + kW / 2]; };
    struct View {
        const char* name;
        math::vec3 from;
        bool flat;
    };
    for (const View& v : {View{"in front", {0, 0, 5}, false}, View{"behind", {0, 0, -6}, false}, View{"between them", {0, 0, 0.75f}, false}, View{"behind, orthographic", {0, 0, -6}, true}}) {
        s.camera.position = v.from;
        s.camera.lookAt({0, 0, v.from.z > 1 ? 0.0f : v.from.z > 0 ? -5.0f : 0.0f});
        s.camera.orthoHeight = v.flat ? 4.0f : 0.0f;
        build();
        const RGB seen = middle();
        std::ranges::reverse(panes); // added the other way round
        build();
        CHECK(reference::apart(middle(), seen) <= 1);
        // What it should be: each pane over the ones behind it.
        const float ahead = s.camera.forward().z;
        std::vector<Pane> order;
        std::ranges::copy_if(panes, std::back_inserter(order), [&](const Pane& p) { return (p.z - v.from.z) * ahead > 0.0f; });
        std::ranges::sort(order, [&](const Pane& a, const Pane& b) { return (a.z - b.z) * ahead > 0.0f; });
        math::vec3 color;
        for (const Pane& p : order) {
            const math::vec3 look = p.material ? reference::shade(s.world, {p.color, 0.0f, 1.0f}, {0, 0, p.z - ahead}, {0, 0, p.z}, {0, 0, -ahead}) : p.color;
            color = reference::mix(color, look, 0.5f);
        }
        const RGB want = reference::toScreen(color);
        INFO(v.name << ": " << seen[0] << " " << seen[1] << " " << seen[2] << ", should be " << want[0] << " " << want[1] << " " << want[2]);
        CHECK(order.size() >= 3);
        CHECK(reference::apart(seen, want) <= 2);
    }
    // Two particles in one plane: the later one is over the first, not cut off by it.
    s.camera.position = {0, 0, 5};
    s.camera.lookAt({0, 0, 0});
    s.camera.orthoHeight = 0.0f;
    s.world.draws.clear();
    s.world.sprites = {{.texture = texture, .size = {2, 2}, .color = {1, 0, 0, 1}}, {.texture = texture, .size = {1, 1}, .color = {0, 1, 0, 1}}};
    CHECK(mostly(middle(), 1));
    s.device->destroy(texture);
}

TEST_CASE("materials: a double-sided one shows its back, lit as a surface facing the light") {
    Stage s;
    REQUIRE(s.ok);
    s.write("one.material", "base_color = 1 0 0\nroughness = 1\n");
    s.write("two.material", "base_color = 1 0 0\nroughness = 1\ndouble_sided = true\n");
    // From inside a box, only backs are in view.
    s.wall("one.material", 0, 0, {8, 8, 8});
    CHECK(at(s.draw(), 0, 0) == RGB{0, 0, 0});
    s.world.draws.clear();
    s.wall("two.material", 0, 0, {8, 8, 8});
    const RGB inside = at(s.draw(), 0, 0);
    CHECK(mostly(inside, 0));
    s.world.draws.clear();
    s.wall("two.material"); // the same from the front
    const RGB front = at(s.draw(), 0, 0);
    CHECK(std::abs(front[0] - inside[0]) <= 6);
}

TEST_CASE("materials: a normal map leans the surface, the right way on a mirrored mesh too") {
    Stage s;
    REQUIRE(s.ok);
    s.picture("flat.tga", 1, 1, {{128, 128, 255, 255}});
    s.picture("right.tga", 1, 1, {{218, 128, 218, 255}}); // 45 degrees toward the picture's right
    s.picture("up.tga", 1, 1, {{128, 218, 218, 255}});    // and toward its top
    const auto lit = [&](const char* map, math::vec3 sun, float x = 2.0f) {
        s.write("bumps.material", std::string("roughness = 1\nbase_color = 1 1 1\nnormal_texture = ") + map + "\n");
        s.world.sun.direction = sun;
        s.world.draws.clear();
        s.wall("bumps.material", 0, 0, {x, 2, 0.01f});
        return at(s.draw(), 0, 0)[0];
    };
    const math::vec3 fromRight{-1, 0, -1}, fromLeft{1, 0, -1}, fromAbove{0, -1, -1}, fromBelow{0, 1, -1};
    CHECK(std::abs(lit("flat.tga", fromRight) - lit("flat.tga", fromLeft)) <= 1);
    CHECK(lit("right.tga", fromRight) > lit("right.tga", fromLeft) + 40);
    CHECK(lit("up.tga", fromAbove) > lit("up.tga", fromBelow) + 40);
    // A negative scale mirrors the picture, so its right is the left now.
    CHECK(lit("right.tga", fromLeft, -2.0f) > lit("right.tga", fromRight, -2.0f) + 40);
    CHECK(lit("up.tga", fromAbove, -2.0f) > lit("up.tga", fromBelow, -2.0f) + 40);
}

TEST_CASE("materials: a mirrored mesh shows its outside, as bright as the mesh itself") {
    Stage s;
    REQUIRE(s.ok);
    s.write("two.material", "base_color = 0.8 0.8 0.8\ndouble_sided = true\n");
    for (const char* material : {"", "two.material"}) {
        s.world.draws.clear();
        s.wall(material, 0, 0.5f);
        const RGB usual = at(s.draw(), 0, 0);
        s.world.draws.clear();
        s.wall(material, 0, 0.5f, {-2, 2, 0.01f});
        CHECK(at(s.draw(), 0, 0) == usual);
    }
}

TEST_CASE("materials: the holes of a cutout are holes in its shadow, and glass casts none") {
    Stage s;
    REQUIRE(s.ok);
    const std::array<u8, 4> solid{255, 255, 255, 255}, hole{255, 255, 255, 0};
    s.picture("half.tga", 2, 1, {solid, hole}); // its left half is there
    s.write("leaf.material", "base_color_texture = half.tga\nblend = cutout\nroughness = 1\n");
    s.write("glass.material", "blend = transparent\nopacity = 0\nroughness = 1\n");
    s.world.sun.shadows = true;
    s.world.sun.direction = math::normalize(math::vec3{0, -0.02f, -1});
    const auto lit = [&](const char* front) { // a wall behind, seen through and beside what's in front of it
        s.world.draws.clear();
        s.wall("", -1.0f, 0, {6, 6, 0.1f});
        s.wall(front, 0.5f, 0, {1, 1, 0.01f});
        // The sun shines along the view, so the shadow is behind the front: look from the side.
        s.camera.position = {2.2f, 0, 2.0f};
        s.camera.lookAt({0, 0, -0.95f});
        const math::mat4 view = s.camera.projection(1.0f) * s.camera.view();
        const std::vector<RGB> p = s.draw();
        const auto onWall = [&](float x) {
            const math::vec4 c = view * math::vec4(x, 0, -0.95f, 1);
            return p[static_cast<usize>((0.5f - c.y / c.w * 0.5f) * kH) * kW + static_cast<usize>((c.x / c.w * 0.5f + 0.5f) * kW)][0];
        };
        return std::array{onWall(-0.25f), onWall(0.25f), onWall(-1.2f)};
    };
    s.world.skyAmbient = s.world.groundAmbient = {0.05f, 0.05f, 0.05f};
    const auto leaf = lit("leaf.material"), glass = lit("glass.material");
    INFO("leaf ", leaf[0], " ", leaf[1], " ", leaf[2], ", glass ", glass[0], " ", glass[1], " ", glass[2]);
    CHECK(leaf[0] * 2 < leaf[2]);
    CHECK(std::abs(leaf[1] - leaf[2]) < 25);
    CHECK(std::abs(glass[0] - glass[2]) < 25);
}

TEST_CASE("materials: a missing texture leaves the rest of the material") {
    Stage s;
    REQUIRE(s.ok);
    s.write("lost.material", "base_color = 0 1 0\nroughness = 1\nbase_color_texture = gone.tga\n");
    s.wall("lost.material");
    CHECK(mostly(at(s.draw(), 0, 0), 1));
}

TEST_CASE("materials: a scene's meshes use them, and preloading brings their textures") {
    Stage s;
    REQUIRE(s.ok);
    s.picture("blue.tga", 2, 2, std::vector<std::array<u8, 4>>(4, {0, 0, 255, 255}));
    s.write("blue.material", "base_color_texture = blue.tga\nroughness = 1\n");
    scene::Scene scene;
    const scene::EntityId wall = scene.create("Wall");
    scene::MeshRenderer mesh;
    mesh.material.baseColor = {1, 0, 0}; // the file wins
    mesh.materialAsset = "blue.material";
    scene.set(wall, mesh);
    std::string error;
    REQUIRE(scene::saveSceneFile(scene, s.root / "wall.scene", &error));
    s.materials.onAssetsChanged(s.database.refresh());

    JobSystem jobs(2);
    scene::AssetPreloader preloader;
    preloader.init(s.database, jobs, nullptr, nullptr, &s.materials);
    REQUIRE_MESSAGE(preloader.start("wall.scene", error), error);
    for (int i = 0; i < 2000 && preloader.progress("wall.scene") < 1.0f; ++i) {
        preloader.update();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK(preloader.progress("wall.scene") == 1.0f);

    scene.buildRenderWorld(s.world, nullptr, nullptr, nullptr, nullptr, &s.materials);
    s.world.drawGrid = s.world.drawSky = false;
    s.world.sun = {{0, 0, -1}, {1, 1, 1}, 3.0f};
    REQUIRE(s.world.draws.size() == 1);
    REQUIRE(s.world.draws[0].gpuMaterial);
    CHECK(s.world.draws[0].gpuMaterial->baseColor);
    CHECK(mostly(at(s.draw(), 0, 0), 2));
}

TEST_CASE("materials: every map together gives the color worked out for it") {
    Stage s;
    REQUIRE(s.ok);
    // Sixteen surfaces on one wall: each a patch of 2 x 2 texels, so its middle isn't mixed with its neighbors.
    using Texel = std::array<u8, 4>;
    struct Surface {
        Texel color, metalRough, normal, glow, occlusion;
    };
    const auto byte = [](usize v) { return static_cast<u8>(v % 256); };
    std::array<Surface, 16> surfaces;
    for (usize i = 0; i < surfaces.size(); ++i) {
        const std::array<math::vec3, 4> lean{math::vec3{0, 0, 1}, {0.5f, 0, 0.86f}, {0, -0.4f, 0.9f}, {-0.3f, 0.5f, 0.8f}};
        const math::vec3 n = math::normalize(lean[i % 4]) * 0.5f + math::vec3{0.5f, 0.5f, 0.5f};
        const auto part = [](float v) { return static_cast<u8>(std::lround(v * 255.0f)); };
        surfaces[i] = {.color = {byte(60 + i * 47), byte(90 + i * 91), byte(30 + i * 29), 255},
                       .metalRough = {0, byte(70 + i * 12), byte(i / 4 * 85), 255},
                       .normal = {part(n.x), part(n.y), part(n.z), 255},
                       .glow = {i % 5 == 0 ? u8{120} : u8{0}, 0, i % 3 == 0 ? u8{90} : u8{0}, 255},
                       .occlusion = {byte(255 - i * 16), 255, 255, 255}};
    }
    const auto picture = [&](const char* name, Texel Surface::*map) {
        std::vector<Texel> texels;
        for (usize y = 0; y < 8; ++y)
            for (usize x = 0; x < 8; ++x) texels.push_back(surfaces[y / 2 * 4 + x / 2].*map);
        s.picture(name, 8, 8, texels);
    };
    picture("color.tga", &Surface::color);
    picture("mr.tga", &Surface::metalRough);
    picture("normal.tga", &Surface::normal);
    picture("glow.tga", &Surface::glow);
    picture("occlusion.tga", &Surface::occlusion);
    s.write("all.material", "base_color = 0.9 0.8 1\nbase_color_texture = color.tga\nmetallic = 0.8\nroughness = 0.9\nmetallic_roughness_texture = mr.tga\n"
                            "normal_texture = normal.tga\nocclusion_texture = occlusion.tga\nocclusion_strength = 0.75\n"
                            "emissive = 1 1 1\nemissive_strength = 2\nemissive_texture = glow.tga\n");
    s.world.sun = {math::normalize(math::vec3{-0.4f, -0.5f, -1.0f}), {1, 0.9f, 0.8f}, 2.0f};
    s.world.skyAmbient = {0.5f, 0.6f, 0.8f};
    s.world.groundAmbient = {0.3f, 0.2f, 0.1f};
    s.wall("all.material");
    const std::vector<RGB> pixels = s.draw();

    const math::mat4 view = s.camera.projection(1.0f) * s.camera.view();
    const auto part = [](u8 v) { return static_cast<float>(v) / 255.0f; };
    const auto light = [&](u8 v) { return part(v) <= 0.04045f ? part(v) / 12.92f : std::pow((part(v) + 0.055f) / 1.055f, 2.4f); };
    for (usize i = 0; i < surfaces.size(); ++i) {
        const Surface& u = surfaces[i];
        const math::vec3 p{-0.75f + 0.5f * static_cast<float>(i % 4), 0.75f - 0.5f * static_cast<float>(i / 4), 0.005f};
        const render::Material m{{light(u.color[0]) * 0.9f, light(u.color[1]) * 0.8f, light(u.color[2])}, part(u.metalRough[2]) * 0.8f, part(u.metalRough[1]) * 0.9f};
        // The wall faces +z with the picture's right along +x and its top along +y: its space is the map's.
        const math::vec3 n = math::normalize(math::vec3{part(u.normal[0]), part(u.normal[1]), part(u.normal[2])} * 2.0f - math::vec3{1, 1, 1});
        const float open = 1.0f + 0.75f * (part(u.occlusion[0]) - 1.0f);
        const math::vec3 c = reference::shade(s.world, m, s.camera.position, p, n, open) + math::vec3{light(u.glow[0]), light(u.glow[1]), light(u.glow[2])} * 2.0f;
        const math::vec4 clip = view * math::vec4(p, 1.0f);
        const auto x = static_cast<usize>((clip.x / clip.w * 0.5f + 0.5f) * kW), y = static_cast<usize>((0.5f - clip.y / clip.w * 0.5f) * kH);
        const RGB want = reference::toScreen(c), got = pixels[y * kW + x];
        INFO("surface ", i, ": drawn ", got[0], " ", got[1], " ", got[2], ", worked out ", want[0], " ", want[1], " ", want[2]);
        CHECK(reference::apart(want, got) <= 4); // the highlight moves a little across a pixel
    }
}

TEST_CASE("materials: a fine pattern far away is an even gray, not noise") {
    Stage s;
    REQUIRE(s.ok);
    std::vector<std::array<u8, 4>> checks;
    for (int i = 0; i < 64 * 64; ++i) checks.push_back((i + i / 64) % 2 ? std::array<u8, 4>{255, 255, 255, 255} : std::array<u8, 4>{0, 0, 0, 255});
    s.picture("checks.tga", 64, 64, checks);
    s.write("checks.material", "base_color_texture = checks.tga\nroughness = 1\ntiling = 7.3 7.3\n");
    s.wall("checks.material");
    const std::vector<RGB> pixels = s.draw();
    int lo = 255, hi = 0;
    for (usize y = 36; y < 60; ++y)
        for (usize x = 36; x < 60; ++x) {
            lo = std::min(lo, pixels[y * kW + x][0]);
            hi = std::max(hi, pixels[y * kW + x][0]);
        }
    INFO("from ", lo, " to ", hi);
    CHECK(hi - lo <= 6);
    CHECK(lo > 60);
}

namespace {

std::string base64(const std::string& bytes) {
    static constexpr std::string_view kDigits = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    for (usize i = 0; i < bytes.size(); i += 3) {
        u32 v = 0;
        for (usize k = 0; k < 3; ++k) v = v << 8 | (i + k < bytes.size() ? static_cast<u8>(bytes[i + k]) : 0u);
        for (usize k = 0; k < 4; ++k) out += i + k > bytes.size() ? '=' : kDigits[v >> (18 - 6 * k) & 63];
    }
    return out;
}

std::string tga(std::array<u8, 4> rgba) {
    std::string out{0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 1, 0, 32, 0x28};
    for (const usize c : {2u, 1u, 0u, 3u}) out += static_cast<char>(rgba[c]);
    return out;
}

// A wall of 2 x 2 facing +z whose color texture is image 0: `image` is its JSON. The wall's data, then `packed`, is the buffer.
std::string wallModel(const std::string& image, const std::string& material = {}, const std::string& packed = {}) {
    const float positions[] = {-1, -1, 0, 1, -1, 0, 1, 1, 0, -1, 1, 0}, uvs[] = {0, 1, 1, 1, 1, 0, 0, 0};
    const u16 indices[] = {0, 1, 2, 0, 2, 3};
    std::string data(reinterpret_cast<const char*>(positions), sizeof(positions));
    data.append(reinterpret_cast<const char*>(uvs), sizeof(uvs)).append(reinterpret_cast<const char*>(indices), sizeof(indices));
    const auto n = [](usize v) { return std::to_string(v); };
    return R"({"asset":{"version":"2.0"},"scenes":[{"nodes":[0]}],"nodes":[{"mesh":0}],
        "meshes":[{"primitives":[{"attributes":{"POSITION":0,"TEXCOORD_0":1},"indices":2,"material":0}]}],
        "materials":[{"pbrMetallicRoughness":{"metallicFactor":0,"baseColorTexture":{"index":0}})" + material + R"(}],
        "textures":[{"source":0}],"images":[)" + image + R"(],
        "accessors":[{"bufferView":0,"componentType":5126,"count":4,"type":"VEC3","min":[-1,-1,0],"max":[1,1,0]},
                     {"bufferView":1,"componentType":5126,"count":4,"type":"VEC2"},{"bufferView":2,"componentType":5123,"count":6,"type":"SCALAR"}],
        "bufferViews":[{"buffer":0,"byteLength":48},{"buffer":0,"byteOffset":48,"byteLength":32},{"buffer":0,"byteOffset":80,"byteLength":12},
                       {"buffer":0,"byteOffset":92,"byteLength":)" + n(std::max<usize>(1, packed.size())) + R"(}],
        "buffers":[{"byteLength":)" + n(data.size() + std::max<usize>(1, packed.size())) + R"(,"uri":"data:application/octet-stream;base64,)" +
           base64(data + (packed.empty() ? std::string(1, '\0') : packed)) + R"("}]})";
}

struct ModelStage : Stage {
    render::ModelCache models;
    scene::Scene scene;
    scene::EntityId object;

    ModelStage() {
        if (ok) models.init(*device, database);
        object = scene.create("Wall");
    }
    ~ModelStage() { if (device) device->waitIdle(), models.shutdown(); }

    void file(const std::string& name, const std::string& bytes) {
        fs::create_directories((root / name).parent_path());
        std::ofstream(root / name, std::ios::binary) << bytes;
        const auto changes = database.refresh();
        models.onAssetsChanged(changes);
        materials.onAssetsChanged(changes);
    }
    std::vector<RGB> show(const std::string& model, math::vec3 tint = {1, 1, 1}) {
        scene::MeshRenderer mesh;
        mesh.model = model;
        mesh.material.baseColor = tint;
        scene.set(object, mesh);
        scene.buildRenderWorld(world, nullptr, &models, nullptr, nullptr, &materials);
        world.drawGrid = world.drawSky = false;
        world.sun = {{0, 0, -1}, {1, 1, 1}, 3.0f};
        return draw();
    }
};

} // namespace

TEST_CASE("models: their own textures show, from a file beside them or from inside them") {
    ModelStage s;
    REQUIRE(s.ok);
    s.file("Textures/the red.tga", tga({255, 0, 0, 255}));
    s.file("Models/beside.gltf", wallModel(R"({"uri":"../Textures/the%20red.tga"})"));
    CHECK(mostly(at(s.show("Models/beside.gltf"), 0, 0), 0));

    s.file("Models/inline.gltf", wallModel(R"({"uri":"data:image/png;base64,)" + base64(tga({0, 255, 0, 255})) + R"("})"));
    CHECK(mostly(at(s.show("Models/inline.gltf"), 0, 0), 1));

    const std::string blue = tga({0, 0, 255, 255});
    s.file("Models/packed.gltf", wallModel(R"({"bufferView":3,"mimeType":"image/png"})", {}, blue));
    CHECK(mostly(at(s.show("Models/packed.gltf"), 0, 0), 2));

    // One file can hold several maps, as exporters like to pack occlusion with metal and roughness.
    s.file("Models/orm.gltf", wallModel(R"({"uri":"../Textures/the%20red.tga"})", R"(,"occlusionTexture":{"index":0,"strength":0.25})"));
    s.show("Models/orm.gltf");
    REQUIRE(s.world.draws.front().gpuMaterial);
    CHECK(s.world.draws.front().gpuMaterial->occlusion);
    CHECK(s.world.draws.front().gpuMaterial->asset.occlusionStrength == 0.25f);

    // The files change: so does the picture, whether the image is inside or beside.
    s.file("Models/packed.gltf", wallModel(R"({"bufferView":3,"mimeType":"image/png"})", {}, tga({0, 250, 0, 255})));
    CHECK(mostly(at(s.show("Models/packed.gltf"), 0, 0), 1));
    s.file("Textures/the red.tga", tga({0, 0, 250, 255}));
    CHECK(mostly(at(s.show("Models/beside.gltf"), 0, 0), 2));
}

TEST_CASE("models: the object's tint, holes and a missing texture") {
    ModelStage s;
    REQUIRE(s.ok);
    s.file("white.tga", tga({255, 255, 255, 60}));
    s.file("solid.gltf", wallModel(R"({"uri":"white.tga"})"));
    CHECK(mostly(at(s.show("solid.gltf", {1, 0, 0}), 0, 0), 0)); // and alpha means nothing in an opaque material
    s.file("holes.gltf", wallModel(R"({"uri":"white.tga"})", R"(,"alphaMode":"MASK")"));
    const RGB hole = at(s.show("holes.gltf"), 0, 0);
    CHECK(hole[0] + hole[1] + hole[2] < 10);
    s.file("kept.gltf", wallModel(R"({"uri":"white.tga"})", R"(,"alphaMode":"MASK","alphaCutoff":0.1)"));
    CHECK(at(s.show("kept.gltf"), 0, 0)[0] > 100);
    s.file("lost.gltf", wallModel(R"({"uri":"nowhere.tga"})"));
    CHECK(at(s.show("lost.gltf"), 0, 0)[0] > 100); // the color alone
}

TEST_CASE("models: preloading one brings its textures too") {
    ModelStage s;
    REQUIRE(s.ok);
    s.file("red.tga", tga({255, 0, 0, 255}));
    s.file("wall.gltf", wallModel(R"({"uri":"red.tga"})"));
    JobSystem jobs(2);
    scene::AssetPreloader preloader;
    preloader.init(s.database, jobs, nullptr, &s.models, &s.materials);
    std::string error;
    REQUIRE_MESSAGE(preloader.start("wall.gltf", error), error);
    CHECK(preloader.progress("wall.gltf") == 0.0f);
    for (int i = 0; i < 2000 && preloader.progress("wall.gltf") < 1.0f; ++i) {
        preloader.update();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK(preloader.progress("wall.gltf") == 1.0f);
    fs::remove(s.root / "red.tga"); // what shows now was loaded already
    CHECK(mostly(at(s.show("wall.gltf"), 0, 0), 0));
}

TEST_CASE("models: a prefab of one's parts looks like the model, and a part can move") {
    ModelStage s;
    REQUIRE(s.ok);
    s.file("red.tga", tga({255, 0, 0, 255}));
    std::string text = wallModel(R"({"uri":"red.tga"})"); // two small walls: left and right
    const std::string nodes = R"("nodes":[{"mesh":0}])";
    text.replace(text.find(nodes), nodes.size(),
                 R"("nodes":[{"children":[1,2],"name":"Pair"},{"mesh":0,"name":"Left","translation":[-0.5,0,0],"scale":[0.4,0.4,1]},
                    {"mesh":0,"name":"Right","translation":[0.5,0,0],"scale":[0.4,0.4,1]}])");
    s.file("pair.gltf", text);
    const std::vector<RGB> whole = s.show("pair.gltf");
    CHECK(mostly(at(whole, -1, 0), 0));
    CHECK(mostly(at(whole, 1, 0), 0));

    const auto data = assets::importModel(s.root / "pair.gltf", {}, {}, nullptr, assets::ModelForm::Parts);
    REQUIRE(data);
    const scene::Scene prefab = scene::modelPrefab(*data, "pair.gltf", "Pair");
    REQUIRE(prefab.roots().size() == 1);
    REQUIRE(prefab.all().size() == 3); // the model's own root is the prefab's
    const auto drawn = [&](const scene::Scene& scene) {
        scene.buildRenderWorld(s.world, nullptr, &s.models, nullptr, nullptr, &s.materials);
        s.world.drawGrid = s.world.drawSky = false;
        s.world.sun = {{0, 0, -1}, {1, 1, 1}, 3.0f};
        return s.draw();
    };
    CHECK(drawn(prefab) == whole);

    scene::Scene placed;
    scene::instantiatePrefab(placed, prefab, "pair.prefab", scene::kNoEntity);
    for (const scene::EntityId e : placed.all())
        if (placed.name(e) == "Left") placed.transform(e).position.x = 20.0f;
    const std::vector<RGB> moved = drawn(placed);
    CHECK(at(moved, -1, 0)[0] < 10);
    CHECK(mostly(at(moved, 1, 0), 0));
    CHECK(s.models.get("pair.gltf", "Nobody") == nullptr);
}

TEST_CASE("models: colors in the mesh show, blended across its faces, with and without a texture") {
    ModelStage s;
    REQUIRE(s.ok);
    s.file("white.tga", tga({255, 255, 255, 255}));
    // The wall's left corners red, its right ones blue: as bytes with alpha, and as floats without.
    const std::array<u8, 16> bytes{255, 0, 0, 255, 0, 0, 255, 255, 0, 0, 255, 255, 255, 0, 0, 255};
    const std::array<float, 12> floats{1, 0, 0, 0, 0, 1, 0, 0, 1, 1, 0, 0};
    const auto model = [&](bool asFloats, bool textured) {
        const std::string packed = asFloats ? std::string(reinterpret_cast<const char*>(floats.data()), sizeof(floats)) : std::string(reinterpret_cast<const char*>(bytes.data()), sizeof(bytes));
        std::string text = wallModel(R"({"uri":"white.tga"})", {}, packed);
        const auto replace = [&](const std::string& from, const std::string& to) { text.replace(text.find(from), from.size(), to); };
        replace(R"("TEXCOORD_0":1})", R"("TEXCOORD_0":1,"COLOR_0":3})");
        replace(R"("count":6,"type":"SCALAR"}])", R"("count":6,"type":"SCALAR"},{"bufferView":3,"count":4,)" +
                                                      std::string(asFloats ? R"("componentType":5126,"type":"VEC3"}])" : R"("componentType":5121,"normalized":true,"type":"VEC4"}])"));
        if (!textured) replace(R"(,"baseColorTexture":{"index":0})", "");
        return text;
    };
    for (const bool asFloats : {false, true})
        for (const bool textured : {false, true}) {
            INFO("floats ", asFloats, ", textured ", textured);
            s.file("painted.gltf", model(asFloats, textured));
            const std::vector<RGB> p = s.show("painted.gltf");
            const RGB left = at(p, -1, 0), middle = at(p, 0, 0), right = at(p, 1, 0);
            CHECK(left[0] > left[2] + 30);
            CHECK(right[2] > right[0] + 30);
            CHECK(std::abs(middle[0] - middle[2]) < 25);
            CHECK(middle[1] < 60);
            CHECK(mostly(at(s.show("painted.gltf", {1, 0, 0}), -1, 0), 0)); // the tint multiplies them
        }
}

TEST_CASE("sky pictures: they're the sky, turn, and light what's in front of them") {
    Stage s;
    REQUIRE(s.ok);
    s.world.drawSky = true;
    s.world.sun.intensity = 0.0f;
    render::Environment& e = s.world.environment;
    const auto seen = [&] { return s.draw()[usize{kH / 2} * kW + kW / 2]; };
    const auto look = [&](math::vec3 to) { s.camera.position = {}; s.camera.lookAt(to); };
    // Red ahead, green to the right, blue above, gray elsewhere.
    s.write("sides.hdr", hdrFile(256, [](math::vec3 d) { return d.z < -0.8f ? math::vec3{0.8f, 0.1f, 0.1f} : d.x > 0.8f ? math::vec3{0.1f, 0.8f, 0.1f} : d.y > 0.8f ? math::vec3{0.1f, 0.1f, 0.8f} : math::vec3{0.3f, 0.3f, 0.3f}; }));
    e.picture = s.materials.skies.get("sides.hdr");
    REQUIRE(e.picture);
    CHECK(s.materials.skies.get("sides.hdr") == e.picture);
    look({0, 0, -1});
    CHECK(reference::apart(seen(), reference::toScreen({0.8f, 0.1f, 0.1f})) <= 3);
    e.pictureStrength = 0.5f;
    CHECK(reference::apart(seen(), reference::toScreen({0.4f, 0.05f, 0.05f})) <= 3);
    e.pictureStrength = 1.0f;
    look({1, 0, 0});
    CHECK(mostly(seen(), 1));
    look({0, 1, -0.01f});
    CHECK(mostly(seen(), 2));
    look({0, 0, -1});
    e.pictureTurn = math::kHalfPi; // a quarter to the left: what was to the right is ahead
    CHECK(mostly(seen(), 1));
    // A mirror facing the camera, which looks ahead: it shows what's behind the camera, then, turned half way, the red.
    s.world.draws.push_back({.mesh = render::MeshId::Cube, .model = math::translation({0, 0, -3}), .material = {{1, 1, 1}, 1.0f, 0.0f}});
    e.pictureTurn = 0.0f;
    const RGB behind = seen();
    CHECK(reference::apart(behind, reference::toScreen({0.3f, 0.3f, 0.3f})) <= 4);
    e.pictureTurn = math::kPi;
    CHECK(mostly(seen(), 0));
    // An even sky: what gives back all light looks as bright as the sky itself, whatever its roughness, so it can't be told from it.
    s.write("even.hdr", hdrFile(64, [](math::vec3) { return math::vec3{0.5f, 0.5f, 0.5f}; }));
    e.picture = s.materials.skies.get("even.hdr");
    REQUIRE(e.picture);
    const RGB sky = reference::toScreen({0.5f, 0.5f, 0.5f});
    for (const float metallic : {0.0f, 1.0f})
        for (const float rough : {0.0f, 0.3f, 1.0f}) {
            s.world.draws[0].material = {{1, 1, 1}, metallic, rough};
            INFO("metallic ", metallic, " roughness ", rough, ": ", seen()[0], " for ", sky[0]);
            CHECK(reference::apart(seen(), sky) <= 3);
        }
    e.pictureLight = 0.0f;
    CHECK(seen()[0] < 5);
    CHECK_FALSE(s.materials.skies.get("missing.hdr"));
}

TEST_CASE("animated models: posed on the GPU they look like the same mesh posed by hand, and so do their shadows") {
    Stage s;
    REQUIRE(s.ok);
    writeAnimatedModel(s.root / "column.gltf");
    s.database.refresh();
    render::ModelCache models;
    models.init(*s.device, s.database);
    const auto data = assets::importModel(s.root / "column.gltf", {}, {}, nullptr, assets::ModelForm::Animated);
    REQUIRE(data);
    const scene::Rig rig = scene::Rig::of(assets::ModelData(*data));
    scene::Pose pose = scene::restPose(rig);
    scene::sampleClip(*rig.clip("Bend"), 0.7f, pose);
    const scene::Skinning skin = scene::skinning(rig, scene::nodePlaces(rig, pose));

    s.camera.position = {1.5f, 3.0f, 6.0f};
    s.camera.lookAt({-0.5f, 1.4f, 0});
    s.world.sun.direction = {-0.5f, -1.0f, -0.4f};
    s.world.sun.shadows = true;
    s.world.lights.push_back({.position = {2, 3, 2}, .range = 12, .color = {6, 6, 9}, .shadows = true, .id = 3});
    s.world.draws.push_back({.mesh = render::MeshId::Cube, .model = math::trs({0, -0.1f, 0}, {}, {12, 0.2f, 12}), .material = {{0.6f, 0.6f, 0.6f}, 0.0f, 1.0f}});

    // By hand: each vertex where its joints take it, in a plain mesh.
    const assets::ModelMesh& m = data->meshes[0];
    std::vector<render::Vertex> moved;
    for (usize i = 0; i < m.vertices.size(); ++i) {
        math::vec3 at, n;
        for (usize k = 0; k < 4; ++k) {
            const float w = static_cast<float>(m.skin[i].weights[k]) / 65535.0f;
            at += math::transformPoint(skin.joints[m.skin[i].joints[k]], m.vertices[i].position) * w;
            n += math::transformDir(skin.joints[m.skin[i].joints[k]], m.vertices[i].normal) * w;
        }
        moved.push_back({at, math::normalize(n), m.vertices[i].uv});
    }
    render::GpuMesh still = render::uploadMesh(*s.device, moved, m.indices, "by hand");
    const render::Material red{{0.8f, 0.3f, 0.2f}, 0.0f, 0.8f};
    s.world.draws.push_back({.gpuMesh = &still, .model = math::translation({0.3f, 0, 0}), .material = red});
    const std::vector<RGB> want = s.draw();

    const render::CachedModel* model = models.animated("column.gltf");
    REQUIRE(model);
    REQUIRE(model->parts.size() == 1);
    CHECK(model->clips == std::vector<std::string>{"Bend", "Slide", "Step", "Turn"});
    s.world.joints.assign(3, math::mat4::identity()); // someone else's first
    s.world.joints.insert(s.world.joints.end(), skin.joints.begin(), skin.joints.end());
    render::DrawItem& item = s.world.draws.back();
    item.gpuMesh = &model->parts[0].mesh;
    item.firstJoint = 3;
    item.jointCount = 4;
    item.boxMin = skin.boxMin;
    item.boxMax = skin.boxMax;
    const std::vector<RGB> got = s.draw();
    usize differ = 0, shown = 0;
    for (usize i = 0; i < want.size(); ++i) {
        differ += reference::apart(got[i], want[i]) > 2;
        shown += got[i][0] > got[i][2] + 40; // the column's red
    }
    INFO(differ << " pixels differ, " << shown << " are the column's");
    CHECK(shown > 300);
    CHECK(differ <= 3);
    // Its textures and colors don't matter to the pose: with a material too (its tangents come along, or not).
    s.write("red.material", "base_color = 0.8 0.3 0.2\nroughness = 0.8\nblend = cutout\n");
    item.gpuMaterial = s.materials.get("red.material");
    const std::vector<RGB> cut = s.draw();
    differ = 0;
    for (usize i = 0; i < want.size(); ++i) differ += reference::apart(cut[i], want[i]) > 2;
    CHECK(differ <= 3);
    s.device->waitIdle();
    render::destroyMesh(*s.device, still);
    models.shutdown();
}

TEST_CASE("detail levels: further away fewer triangles, and no change that shows") {
    Stage s;
    REQUIRE(s.ok);
    // A finely made ball with bumps.
    const render::MeshData ball = render::makeSphere(1.0f, 96, 48);
    assets::ModelMesh m;
    for (const render::Vertex& v : ball.vertices) {
        const float bump = 1.0f + 0.03f * std::sin(v.position.x * 9.0f) * std::sin(v.position.y * 7.0f);
        m.vertices.push_back({v.position * bump, v.normal, {}});
    }
    m.indices.assign(ball.indices.begin(), ball.indices.end());
    assets::makeLevels(m);
    REQUIRE(m.levels.size() >= 3);
    std::vector<render::Vertex> vertices;
    for (const assets::ModelVertex& v : m.vertices) vertices.push_back({v.position, v.normal, v.uv});
    render::GpuMesh mesh = render::uploadMesh(*s.device, vertices, m.indices, "ball", {}, {}, {}, m.levels);
    CHECK(mesh.indexCount == m.indices.size());
    s.world.sun.direction = math::normalize(math::vec3{-0.5f, -0.5f, -1.0f});
    s.world.antiAlias = true;
    s.world.sun.shadows = true; // it's on itself: from the same level, or it would be spotted
    s.world.draws = {{.gpuMesh = &mesh, .model = math::mat4::identity(), .material = {}}};
    u32 before = 0xffffffffu, fewest = 0;
    for (float away = 2.0f; away < 40.0f; away *= 1.25f) {
        CAPTURE(away);
        s.camera.position = {0, 0, away};
        s.world.detailPixels = 0.0f;
        const std::vector<RGB> whole = s.draw();
        const u32 all = s.renderer.stats().triangles;
        s.world.detailPixels = render::RenderWorld{}.detailPixels;
        const std::vector<RGB> simpler = s.draw();
        fewest = s.renderer.stats().triangles;
        CHECK(fewest <= all);
        CHECK(fewest <= before);
        before = fewest;
        double sum = 0, light = 0;
        usize lit = 0, jumps = 0;
        for (usize i = 0; i < whole.size(); ++i) {
            const int d = std::abs(int{whole[i][1]} - int{simpler[i][1]});
            sum += d;
            jumps += d > 60;
            lit += whole[i][1] > 8;
            light += whole[i][1];
        }
        // Inside, hardly a change. Its edge, as long as a circle's of that many pixels, may move by a quarter of a pixel: half of what's allowed. Further
        // away more and more of the ball is edge, and how much of each pixel there is covered is up to the GPU's four samples.
        const double edge = 2.0 * std::sqrt(3.14159 * static_cast<double>(lit)), mean = light / static_cast<double>(lit);
        CHECK(sum < static_cast<double>(lit) * 3.0 + edge * 0.25 * mean);
        CHECK(jumps * 12 <= lit + 24);                // at its edge, a pixel's worth
    }
    CHECK(fewest * 8 < m.indices.size() / 3 * 2);
    // In a flat view it's the height of the view that counts, not how far the camera is.
    s.camera.orthoHeight = 2.2f;
    (void)s.draw();
    const u32 close = s.renderer.stats().triangles;
    s.camera.orthoHeight = 60.0f;
    (void)s.draw();
    CHECK(s.renderer.stats().triangles * 2 < close);
    s.device->waitIdle();
    render::destroyMesh(*s.device, mesh);
}
