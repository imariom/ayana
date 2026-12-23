// A project's own shaders (TODO 5.3, D-354), compiled by slangc and drawn on sprites and meshes, on every backend.
#include "Reference.h"

#include <ayana/assets/AssetDatabase.h>
#include <ayana/render/Camera.h>
#include <ayana/render/Camera2D.h>
#include <ayana/render/MaterialCache.h>
#include <ayana/render/Renderer.h>
#include <ayana/render/TextureCache.h>
#include <ayana/rhi/Device.h>
#include <ayana/scene/Components.h>
#include <ayana/scene/Scene.h>
#include <ayana/scripting/ShaderCompiler.h>
#include <doctest/doctest.h>

#include <array>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <random>
#include <string>
#include <thread>
#include <vector>

using namespace ayana;
namespace fs = std::filesystem;
using reference::RGB;

namespace {

struct Studio {
    fs::path root = fs::temp_directory_path() / ("ayana_custom_shader_test-" + std::to_string(std::random_device{}()));
    std::unique_ptr<rhi::Device> device;
    render::Renderer renderer;
    assets::AssetDatabase database;
    render::TextureCache textures;
    render::MaterialCache materials;
    render::RenderWorld world;
    u32 w = 64, h = 64;
    bool ok = false;

    Studio() {
        fs::create_directories(root / "Assets");
        const rhi::BackendInfo* backend = rhi::findBackend();
        if (!backend || !(device = rhi::createDevice(*backend)) || !renderer.init(*device, rhi::Format::BGRA8Unorm)) return;
        ok = database.open(root / "Assets") && scripting::useShaderCompiler();
        database.setCacheFolder(root / "Imported");
        textures.init(*device, database);
        materials.init(*device, database);
        world.drawGrid = world.drawSky = false;
        world.clearColor = {0, 0, 0};
    }
    ~Studio() {
        if (device) {
            device->waitIdle();
            materials.shutdown();
            textures.shutdown();
            renderer.shutdown();
            device->waitIdle();
        }
        std::error_code ec;
        fs::remove_all(root, ec);
    }
    Studio(const Studio&) = delete;
    Studio& operator=(const Studio&) = delete;

    void write(const std::string& name, const std::string& bytes) {
        std::ofstream(root / "Assets" / name, std::ios::binary) << bytes;
        const auto changes = database.refresh();
        textures.onAssetsChanged(changes);
        materials.onAssetsChanged(changes);
        materials.update();
    }
    // 32-bit TGA, rows from the top.
    void picture(const std::string& name, u16 width, u16 height, const std::vector<std::array<u8, 4>>& rgba) {
        std::string out{0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0};
        for (const u16 v : {width, height}) out += {static_cast<char>(v & 255), static_cast<char>(v >> 8)};
        out += {32, 0x28};
        for (const auto& p : rgba) out += {static_cast<char>(p[2]), static_cast<char>(p[1]), static_cast<char>(p[0]), static_cast<char>(p[3])};
        write(name, out);
    }
    template <typename Record> std::vector<RGB> capture(Record&& record) {
        rhi::Device& d = *device;
        const auto target = d.createTexture({.width = w, .height = h, .format = rhi::Format::BGRA8Unorm, .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::CopySrc});
        const auto readback = d.createBuffer({.size = u64{w} * h * 4, .usage = rhi::BufferUsage::CopyDst, .memory = rhi::MemoryType::Readback});
        d.beginFrame();
        rhi::CommandList* cmd = d.beginCommandList();
        record(*cmd, target);
        cmd->copyTextureToBuffer(target, readback, 0);
        d.submit(cmd);
        d.endFrame();
        d.waitIdle();
        const auto* p = static_cast<const u8*>(d.mappedPointer(readback));
        std::vector<RGB> out;
        for (usize i = 0; i < usize{w} * h; ++i) out.push_back({p[i * 4 + 2], p[i * 4 + 1], p[i * 4]});
        d.destroy(readback);
        d.destroy(target);
        return out;
    }
    // A view 8 units high, so 8 pixels a unit at 64.
    std::vector<RGB> flat(const scene::Scene& s) {
        s.buildRenderWorld(world, &textures, nullptr, nullptr, nullptr, &materials);
        world.drawGrid = false;
        world.clearColor = {0, 0, 0};
        render::Camera2D camera;
        camera.pixelsPerUnit = camera.zoom = 8.0f;
        return capture([&](rhi::CommandList& cmd, rhi::TextureHandle target) { renderer.render2D(cmd, world, camera, target, w, h, 1.0f); });
    }
    std::vector<RGB> deep() {
        render::Camera camera;
        camera.position = {0, 0, 3};
        camera.lookAt({0, 0, 0});
        return capture([&](rhi::CommandList& cmd, rhi::TextureHandle target) { renderer.render(cmd, world, camera, target, w, h); });
    }
    RGB at(const std::vector<RGB>& p, u32 x, u32 y) const { return p[usize{y} * w + x]; }
};

bool near(const RGB& c, int r, int g, int b, int off = 12) {
    return std::abs(int{c[0]} - r) <= off && std::abs(int{c[1]} - g) <= off && std::abs(int{c[2]} - b) <= off;
}

scene::EntityId sprite(scene::Scene& s, const char* texture, const char* material, float x) {
    const scene::EntityId e = s.create("Sprite");
    s.get<scene::Transform>(e)->position = {x, 0, 0};
    auto& r = s.set(e, scene::SpriteRenderer{});
    r.texture = texture;
    r.material = material;
    r.pixelsPerUnit = 8.0f;
    return e;
}

} // namespace

TEST_CASE("custom shaders: a sprite is drawn by its material's shader, with settings, own values, a margin and a texture") {
    Studio s;
    REQUIRE(s.ok);
    s.picture("white.tga", 8, 8, std::vector<std::array<u8, 4>>(64, {255, 255, 255, 255}));
    s.picture("half.tga", 2, 1, {{255, 0, 0, 255}, {0, 0, 255, 255}});
    s.write("paint.shader", "//@ sprite\n//@ color paint = 1 0 0\n//@ float cut = 0 0 1\n//@ texture other\n//@ margin 4\n"
                            "void surface(inout Surface s) {\n"
                            "    s.color = settings.paint;\n"
                            "    if (s.uv.x < settings.cut) s.alpha = 0.0;\n"
                            "    if (image(s.uv).a == 0.0) { s.color = read(other, float2(0.75, 0.5)).rgb; s.alpha = 1.0; }\n}\n");
    s.write("paint.material", "shader = paint.shader\nset.paint = 0 1 0\nset.other = half.tga\n");
    scene::Scene scene;
    sprite(scene, "white.tga", "paint.material", -2.0f);
    const scene::EntityId own = sprite(scene, "white.tga", "paint.material", 2.0f);
    scene.set(own, scene::MaterialValues{}).values = {{"paint", {1, 1, 0, 1}}, {"cut", {0.5f, 0, 0, 0}}};
    std::vector<RGB> p = s.flat(scene);
    CHECK(near(s.at(p, 16, 32), 0, 255, 0));   // the material's green
    CHECK(near(s.at(p, 50, 32), 255, 255, 0)); // its own yellow, in the right half
    CHECK(near(s.at(p, 45, 32), 0, 0, 0));     // and the left is cut away
    CHECK(near(s.at(p, 10, 32), 0, 0, 255));   // the margin, from the other texture
    CHECK(near(s.at(p, 4, 32), 0, 0, 0));      // which ends after 4 pixels

    // Saved with a mistake: it keeps drawing as it did, and says where the mistake is. Then mended.
    s.write("paint.shader", "//@ sprite\nvoid surface(inout Surface s) {\n    s.colour = 1.0;\n}\n");
    p = s.flat(scene);
    CHECK(near(s.at(p, 16, 32), 0, 255, 0));
    CHECK(s.materials.shaders.errors("paint.shader").starts_with("paint.shader:3:7: "));
    s.write("paint.shader", "//@ sprite\nvoid surface(inout Surface s) { s.color = float3(0, 0, 1); }\n");
    for (int i = 0; i < 80 && !near(s.at(p = s.flat(scene), 16, 32), 0, 0, 255); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(25));
        s.materials.update();
    }
    CHECK(near(s.at(p, 16, 32), 0, 0, 255));
    CHECK(s.materials.shaders.errors("paint.shader").empty());

    // Without its shader it's an ordinary sprite.
    fs::remove(s.root / "Assets" / "paint.shader");
    s.write("other.txt", "");
    CHECK(near(s.at(s.flat(scene), 16, 32), 255, 255, 255));
}

TEST_CASE("custom shaders: a mesh is drawn, lit, moved and cut out by its material's shader") {
    Studio s;
    REQUIRE(s.ok);
    s.world.sun.direction = {0, 0, -1};
    s.world.sun.intensity = 3.0f;
    s.world.skyAmbient = s.world.groundAmbient = {0, 0, 0};
    s.write("mesh.shader", "//@ mesh\n//@ float up = 0\n//@ toggle bands = off\n"
                           "void vertex(inout Vertex v) { v.position.y += settings.up; }\n"
                           "float3 light(Light l) { return settings.bands ? float3(0.0, 0.2, 0.0) : float3(0.2, 0.0, 0.0); }\n"
                           "void surface(inout Surface s) { if (s.uv.x > 0.5) s.alpha = 0.0; }\n");
    s.write("a.material", "shader = mesh.shader\nblend = cutout\n");
    const auto wall = [&](std::vector<render::MaterialSetting> own) {
        s.world.draws.clear();
        s.world.draws.push_back({.mesh = render::MeshId::Quad, .model = math::scaling({2, 2, 1}), .gpuMaterial = s.materials.get("a.material")});
        if (!own.empty()) s.world.draws.back().values = std::make_shared<const std::vector<render::MaterialSetting>>(std::move(own));
    };
    wall({});
    std::vector<RGB> p = s.deep();
    const RGB left = s.at(p, 24, 32);
    CHECK(left[0] > 60);
    CHECK(left[1] < 10);
    CHECK(near(s.at(p, 40, 32), 0, 0, 0)); // cut away
    wall({{"bands", {1, 0, 0, 0}, {}}, {"up", {1, 0, 0, 0}, {}}});
    p = s.deep();
    CHECK(s.at(p, 24, 24)[1] > 60);
    CHECK(s.at(p, 24, 24)[0] < 10);
    CHECK(near(s.at(p, 24, 40), 0, 0, 0)); // it's one unit higher now
    // Smoothing over time has a pass before this one, which draws it the engine's way.
    s.world.post.temporal = true;
    s.world.post.occlusion = 1.0f;
    CHECK(s.at(s.deep(), 24, 24)[1] > 60);
}

TEST_CASE("custom shaders: compiled code is kept, and used where there's no compiler, as in a game") {
    Studio s;
    REQUIRE(s.ok);
    s.write("one.shader", "void surface(inout Surface s) { s.color = float3(1, 0, 0); }\n");
    REQUIRE(s.materials.shaders.get("one.shader"));
    render::setShaderCompiler({});
    render::ShaderCache game;
    game.init(s.database, s.device->info().shaderFormat == rhi::ShaderCodeFormat::SpirV ? "spirv" : "metal");
    const auto kept = game.get("one.shader");
    REQUIRE(kept);
    CHECK(kept->draws(render::ShaderUse::Sprite));
    CHECK(kept->draws(render::ShaderUse::Mesh));
    s.write("two.shader", "void surface(inout Surface s) { s.color = float3(0, 1, 0); }\n");
    CHECK_FALSE(game.get("two.shader"));
    CHECK(game.errors("two.shader").find("no shader compiler") != std::string::npos);
    CHECK(scripting::useShaderCompiler());
}

// What a shader costs: 2000 sprites over a 1080p view, the engine's way and with a shader that does the same.
TEST_CASE("custom shaders: cost" * doctest::skip()) {
    Studio s;
    REQUIRE(s.ok);
    s.w = 1920;
    s.h = 1080;
    s.picture("white.tga", 8, 8, std::vector<std::array<u8, 4>>(64, {255, 255, 255, 255}));
    s.write("same.shader", "void surface(inout Surface s) {}\n");
    s.write("same.material", "shader = same.shader\n");
    for (const bool custom : {false, true}) {
        scene::Scene scene;
        for (int i = 0; i < 2000; ++i) sprite(scene, "white.tga", custom ? "same.material" : "", static_cast<float>(i % 200) - 100.0f);
        s.device->setTimings(true);
        double best = 1e9;
        for (int i = 0; i < 30; ++i) {
            (void)s.flat(scene);
            double sum = 0.0;
            for (const auto& t : s.device->gpuTimes().passes) sum += t.ms;
            if (sum > 0.0) best = std::min(best, sum);
        }
        std::printf("%s: %.3f ms\n", custom ? "a project's shader" : "the engine's", best);
    }
}
