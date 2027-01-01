// A project's own shaders (TODO 5.3, D-354), compiled by slangc and drawn on sprites and meshes, on every backend.
#include "Reference.h"
#include "ShaderGraph.h"

#include <ayana/assets/AssetDatabase.h>
#include <ayana/render/Camera.h>
#include <ayana/render/Camera2D.h>
#include <ayana/render/MaterialCache.h>
#include <ayana/render/Renderer.h>
#include <ayana/render/Styles.h>
#include <ayana/render/TextureCache.h>
#include <ayana/rhi/Device.h>
#include <ayana/scene/Components.h>
#include <ayana/scene/Scene.h>
#include <ayana/scripting/ShaderCompiler.h>
#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <random>
#include <set>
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

TEST_CASE("tiles are mirrored, turned, taken from a sheet with gaps, drawn larger than a cell and see-through (D-376)") {
    Studio s;
    REQUIRE(s.ok);
    // A sheet with a pixel around and between its two tiles of 2 x 2: the second has a color in each corner.
    const std::array<u8, 4> gap{255, 0, 255, 255}, red{255, 0, 0, 255}, green{0, 255, 0, 255}, blue{0, 0, 255, 255}, white{255, 255, 255, 255};
    std::vector<std::array<u8, 4>> sheet(7 * 4, gap);
    sheet[7 + 4] = red, sheet[7 + 5] = green, sheet[14 + 4] = blue, sheet[14 + 5] = white; // top left, top right, bottom left, bottom right
    s.picture("sheet.tga", 7, 4, sheet);
    scene::Scene scene;
    const scene::EntityId e = scene.create("Map");
    scene.transform(e).position = {-2, -2, 0};
    scene.transform(e).scale = {4, 4, 1}; // one cell, over the middle
    scene::Tilemap map;
    map.tileset = "sheet.tga";
    scene::TileLayer layer;
    layer.tileset = "sheet.tga";
    layer.columns = 2;
    layer.rows = 1;
    layer.tileWidth = layer.tileHeight = 2;
    layer.margin = layer.spacing = 1;
    map.layers.push_back(layer);
    scene.set(e, map);
    using L = scene::TileLayer;
    const auto corners = [&](i32 flags) { // top left, top right, bottom left, bottom right, as letters
        scene.get<scene::Tilemap>(e)->layers[0].set(0, 0, 1 | flags);
        const std::vector<RGB> p = s.flat(scene);
        std::string out;
        for (const auto& [x, y] : {std::pair{24u, 24u}, {40u, 24u}, {24u, 40u}, {40u, 40u}}) {
            const RGB c = s.at(p, x, y);
            out += near(c, 255, 0, 0) ? 'r' : near(c, 0, 255, 0) ? 'g' : near(c, 0, 0, 255) ? 'b' : near(c, 255, 255, 255) ? 'w' : '?';
        }
        return out;
    };
    CHECK(corners(0) == "rgbw");
    CHECK(corners(L::kFlipX) == "grwb");
    CHECK(corners(L::kFlipY) == "bwrg");
    CHECK(corners(L::kFlipX | L::kFlipY) == "wbgr");
    CHECK(corners(L::kTurned) == "rbgw"); // along the diagonal from its top left
    CHECK(corners(L::kTurned | L::kFlipX) == "brwg"); // a quarter turn clockwise
    CHECK(corners(L::kTurned | L::kFlipY) == "gwrb"); // and the other way
    CHECK(corners(L::kTurned | L::kFlipX | L::kFlipY) == "wgbr");

    scene::TileLayer& l = scene.get<scene::Tilemap>(e)->layers[0];
    l.set(0, 0, 1);
    l.opacity = 0.5f;
    const RGB half = s.at(s.flat(scene), 40, 40);
    CHECK((half[0] > 100 && half[0] < 220));
    l.opacity = 1.0f;
    l.tileSize = {1.0f, 0.5f}; // from the cell's bottom
    const std::vector<RGB> p = s.flat(scene);
    CHECK(near(s.at(p, 24, 24), 0, 0, 0));
    CHECK(near(s.at(p, 24, 36), 255, 0, 0));
    CHECK(near(s.at(p, 24, 44), 0, 0, 255));
}

TEST_CASE("isometric and hexagonal tiles are where their cells are, the nearer ones in front (D-377)") {
    Studio s;
    REQUIRE(s.ok);
    const std::array<u8, 4> red{255, 0, 0, 255}, green{0, 255, 0, 255};
    s.picture("two.tga", 2, 1, {red, green});
    scene::Scene scene;
    const scene::EntityId e = scene.create("Map");
    for (const scene::TileGridShape shape : {scene::TileGridShape::Isometric, scene::TileGridShape::Hexagonal, scene::TileGridShape::HexagonalFlat}) {
        CAPTURE(static_cast<int>(shape));
        scene::Tilemap map;
        map.tileset = "two.tga";
        map.columns = 2;
        map.rows = 1;
        map.grid = shape;
        const scene::TileGrid grid = map.cells();
        // Around (32, 32), where four blocks of the layer's cells meet, each cell in turn is green, and stands in front of
        // the red ones behind it, and behind those in front.
        for (const scene::Cell c : {scene::Cell{31, 31}, {32, 31}, {31, 32}, {32, 32}, {33, 33}}) {
            CAPTURE(c.x);
            CAPTURE(c.y);
            scene::TileLayer layer;
            layer.fillRect(26, 26, 38, 38, 0);
            layer.set(c.x, c.y, 1);
            layer.tileSize = {1.0f, grid.height * 2.0f}; // twice as tall as a cell
            map.layers = {layer};
            scene.set(e, map);
            const math::vec2 look = grid.center(c.x, c.y) + math::vec2{0.0f, grid.height}; // in the middle of the picture
            scene.transform(e).position = {-look.x * 4.0f, -look.y * 4.0f, 0.0f};
            scene.transform(e).scale = {4.0f, 4.0f, 1.0f}; // a cell is 32 pixels wide
            const std::vector<RGB> p = s.flat(scene);
            const auto at = [&](float up) { return s.at(p, 32 + 12, static_cast<u32>(32.0f - up * grid.height * 32.0f)); }; // right of its middle
            CHECK(near(at(0.25f), 0, 255, 0));  // its top, over what's behind
            CHECK(near(at(-0.35f), 255, 0, 0)); // behind the nearer ones
            CHECK(near(at(0.65f), 255, 0, 0));  // above it
        }
    }
}

TEST_CASE("made textures: a sprite shows what a script drew, each change of it, and nothing once it's removed (D-375)") {
    Studio s;
    REQUIRE(s.ok);
    render::MadePictures pictures;
    render::MadePicture& map = pictures["made:map"];
    map.image = {.width = 2, .height = 1, .rgba = {255, 0, 0, 255, 0, 0, 255, 255}};
    map.version = 1;
    s.textures.setMade(pictures);
    scene::Scene scene;
    scene.get<scene::SpriteRenderer>(sprite(scene, "made:map", "", 0.0f))->pixelsPerUnit = 1.0f; // 2 units wide
    std::vector<RGB> p = s.flat(scene);
    CHECK(near(s.at(p, 28, 32), 255, 0, 0));
    CHECK(near(s.at(p, 36, 32), 0, 0, 255));
    map.image.rgba = {0, 255, 0, 255, 0, 0, 0, 0};
    map.version = 2;
    s.textures.setMade(pictures);
    p = s.flat(scene);
    CHECK(near(s.at(p, 28, 32), 0, 255, 0));
    CHECK(near(s.at(p, 36, 32), 0, 0, 0)); // see-through
    const u32 revision = static_cast<u32>(s.textures.get("made:map")->revision);
    s.textures.setMade(pictures); // the same: not uploaded again
    CHECK(static_cast<u32>(s.textures.get("made:map")->revision) == revision);
    s.textures.setMade({});
    CHECK(s.textures.get("made:map") == nullptr);
    CHECK(near(s.at(s.flat(scene), 28, 32), 0, 0, 0));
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
    s.world.decals.push_back({.box = math::scaling({4, 4, 1}), .color = {0, 0, 0}, .roughness = 1.0f, .glow = {0, 0, 1}}); // D-360
    p = s.deep();
    CHECK(s.at(p, 24, 32)[2] > 200);
    CHECK(near(s.at(p, 40, 32), 0, 0, 0));
    s.world.decals.clear();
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
    game.init(s.database, rhi::shaderTarget(*s.device));
    const auto kept = game.get("one.shader");
    REQUIRE(kept);
    CHECK(kept->draws(render::ShaderUse::Sprite));
    CHECK(kept->draws(render::ShaderUse::Mesh));
    s.write("two.shader", "void surface(inout Surface s) { s.color = float3(0, 1, 0); }\n");
    CHECK_FALSE(game.get("two.shader"));
    CHECK(game.errors("two.shader").find("no shader compiler") != std::string::npos);
    CHECK(scripting::useShaderCompiler());
}

// The styles that come with the engine (TODO 5.4, D-355).
TEST_CASE("styles: each of the engine's compiles, on what it says it draws") {
    Studio s;
    REQUIRE(s.ok);
    CHECK(render::styles().size() == 7);
    s.materials.shaders.background = true; // at the same time
    for (const render::Style& style : render::styles()) (void)s.materials.shaders.get(std::string(style.path));
    s.materials.shaders.background = false;
    for (const render::Style& style : render::styles()) {
        const std::string path(style.path);
        CAPTURE(path);
        const auto shader = s.materials.shaders.get(path);
        CHECK(s.materials.shaders.errors(path) == "");
        REQUIRE(shader);
        CHECK(shader->draws(render::ShaderUse::Sprite) == style.sprite);
        CHECK(shader->draws(render::ShaderUse::Mesh) == style.mesh);
        CHECK(style.about.size() > 10);
    }
}

TEST_CASE("styles: on sprites") {
    Studio s;
    REQUIRE(s.ok);
    // A white square of 8 in a clear picture of 16.
    std::vector<std::array<u8, 4>> square(256, {255, 255, 255, 0});
    for (usize y = 4; y < 12; ++y)
        for (usize x = 4; x < 12; ++x) square[y * 16 + x][3] = 255;
    s.picture("square.tga", 16, 16, square);
    s.picture("red.tga", 2, 1, {{255, 0, 0, 255}, {0, 255, 0, 255}});
    const auto draw = [&](const char* texture, const char* style, std::vector<scene::MaterialValue> own) {
        scene::Scene scene;
        const scene::EntityId e = sprite(scene, texture, style, 0.0f);
        if (std::string_view(texture) == "red.tga") scene.get<scene::SpriteRenderer>(e)->pixelsPerUnit = 0.5f;
        if (!own.empty()) scene.set(e, scene::MaterialValues{}).values = std::move(own);
        return s.flat(scene);
    };
    // The square is at 28 to 36.
    std::vector<RGB> p = draw("square.tga", "engine:Outline", {{"line", {1, 0, 0, 1}}, {"width", {2, 0, 0, 0}}});
    CHECK(near(s.at(p, 32, 32), 255, 255, 255));
    CHECK(near(s.at(p, 26, 32), 255, 0, 0));
    CHECK(near(s.at(p, 26, 26), 255, 0, 0)); // the corner too
    CHECK(near(s.at(p, 24, 32), 0, 0, 0));
    p = draw("square.tga", "engine:Outline", {{"line", {1, 0, 0, 1}}, {"width", {2, 0, 0, 0}}, {"corners", {0, 0, 0, 0}}});
    CHECK(near(s.at(p, 26, 32), 255, 0, 0));
    CHECK(near(s.at(p, 26, 26), 0, 0, 0));

    p = draw("square.tga", "engine:Glow", {{"glow", {0, 1, 0, 1}}});
    CHECK(near(s.at(p, 32, 32), 255, 255, 255));
    CHECK(s.at(p, 26, 32)[1] > 60);
    CHECK(s.at(p, 26, 32)[0] < 10);
    CHECK(s.at(p, 26, 32)[1] > s.at(p, 24, 32)[1]); // fades out
    CHECK(near(s.at(p, 12, 32), 0, 0, 0));

    p = draw("square.tga", "engine:Flash", {{"flash", {1, 0, 0, 1}}, {"amount", {1, 0, 0, 0}}});
    CHECK(near(s.at(p, 32, 32), 255, 0, 0));
    CHECK(near(s.at(p, 26, 32), 0, 0, 0)); // only where the picture is
    CHECK(near(s.at(draw("square.tga", "engine:Flash", {}), 32, 32), 255, 255, 255));

    const auto lit = [&](float amount) {
        const std::vector<RGB> q = draw("square.tga", "engine:Dissolve", {{"amount", {amount, 0, 0, 0}}, {"strength", {0, 0, 0, 0}}});
        return std::ranges::count_if(q, [](const RGB& c) { return c[0] > 128; });
    };
    CHECK(lit(0.0f) == 64);
    CHECK(lit(0.5f) > 4);
    CHECK(lit(0.5f) < 60);
    CHECK(lit(1.0f) == 0);

    p = draw("red.tga", "engine:Palette Swap", {{"from1", {1, 0, 0, 1}}, {"to1", {0, 0, 1, 1}}});
    CHECK(near(s.at(p, 20, 32), 0, 0, 255));  // red is blue now
    CHECK(near(s.at(p, 44, 32), 0, 255, 0));  // green isn't touched
}

TEST_CASE("styles: on meshes, over the object's own look") {
    Studio s;
    REQUIRE(s.ok);
    s.world.sun.direction = math::normalize(math::vec3{-1, 0, -1});
    s.world.sun.intensity = 3.0f;
    s.world.skyAmbient = s.world.groundAmbient = {0, 0, 0};
    const auto draw = [&](render::MeshId mesh, const char* style, std::vector<render::MaterialSetting> own) {
        s.world.draws.clear();
        s.world.draws.push_back({.mesh = mesh, .model = math::mat4{}, .material = {{0.0f, 0.8f, 0.0f}, 0.0f, 0.9f}, .gpuMaterial = s.materials.get(style)});
        s.world.draws.back().values = std::make_shared<const std::vector<render::MaterialSetting>>(std::move(own));
        return s.deep();
    };
    const auto row = [&](const std::vector<RGB>& p, auto&& is) {
        int n = 0;
        for (u32 x = 0; x < s.w; ++x) n += is(s.at(p, x, 32));
        return n;
    };
    const auto red = [](const RGB& c) { return c[0] > 150 && c[1] < 60; };
    std::vector<RGB> p = draw(render::MeshId::Sphere, "engine:Outline", {{"line", {1, 0, 0, 1}, {}}, {"width", {3, 0, 0, 0}, {}}});
    CHECK(s.at(p, 32, 32)[1] > 60); // its own green, lit
    CHECK(s.at(p, 32, 32)[0] < 40);
    CHECK(row(p, red) >= 4);        // three pixels on each side, less what lies between two
    CHECK(row(p, red) <= 7);
    CHECK(row(draw(render::MeshId::Cube, "engine:Outline", {{"line", {1, 0, 0, 1}, {}}, {"width", {3, 0, 0, 0}, {}}}), red) >= 4);

    // Three shades, and nothing between them.
    p = draw(render::MeshId::Sphere, "engine:Toon", {{"rim_strength", {0, 0, 0, 0}, {}}, {"shine", {0, 0, 0, 0}, {}}, {"line_width", {0, 0, 0, 0}, {}}});
    std::set<int> shades;
    for (u32 x = 0; x < s.w; ++x) shades.insert(s.at(p, x, 32)[1] / 4);
    CHECK(shades.size() >= 3);
    CHECK(shades.size() <= 6);

    const std::vector<RGB> plain = draw(render::MeshId::Sphere, "engine:Rim Light", {{"strength", {0, 0, 0, 0}, {}}});
    p = draw(render::MeshId::Sphere, "engine:Rim Light", {{"rim", {1, 0, 0, 1}, {}}, {"strength", {4, 0, 0, 0}, {}}});
    CHECK(s.at(p, 32, 32)[0] < s.at(plain, 32, 32)[0] + 12);
    CHECK(row(p, [](const RGB& c) { return c[0] > 100; }) > row(plain, [](const RGB& c) { return c[0] > 100; }) + 1);

    CHECK(row(draw(render::MeshId::Sphere, "engine:Dissolve", {{"amount", {1, 0, 0, 0}, {}}}), [](const RGB& c) { return c[1] > 20; }) == 0); // no Blend Mode to set
    // With the passes that come before the picture, and enough of them to look for hidden ones.
    s.world.post.temporal = true;
    s.world.post.occlusion = 1.0f;
    (void)draw(render::MeshId::Sphere, "engine:Outline", {});
    s.world.occlusion = true;
    for (int i = 0; i < 40; ++i) s.world.draws.push_back(s.world.draws.front());
    CHECK(s.at(s.deep(), 32, 32)[1] > 60);
}

// TODO 9.9, D-457. A wall behind, and light from the left: what's at -0.8 throws its shadow on the wall at 0.2.
TEST_CASE("custom shaders: a mesh's shadow has the shape and the holes that its shader gives it") {
    Studio s;
    REQUIRE(s.ok);
    s.w = s.h = 128;
    s.world.skyAmbient = s.world.groundAmbient = {0.05f, 0.05f, 0.05f};
    s.write("bend.shader", "//@ mesh\n//@ float up = 0\n//@ float gone = 0\n//@ float sway = 0\n"
                           "void vertex(inout Vertex v) { v.position.y += settings.up + settings.sway * time(); }\n"
                           "void surface(inout Surface s) { if (settings.gone > 0.5) s.alpha = 0.0; }\n");
    s.write("still.shader", "//@ mesh\n//@ float up = 0\nvoid vertex(inout Vertex v) { v.position.y += settings.up; }\nvoid surface(inout Surface s) {}\n");
    s.write("bend.material", "shader = bend.shader\nblend = cutout\n");
    s.write("still.material", "shader = still.shader\n");
    render::Camera camera;
    camera.position = {0, 0, 3};
    camera.lookAt({0, 0, 0});
    const auto wall = [&](const std::vector<RGB>& p, float x, float y) { // how bright it is there
        const math::vec4 c = camera.projection(1.0f) * camera.view() * math::vec4(x, y, -1.0f, 1.0f);
        return int{s.at(p, static_cast<u32>((c.x / c.w * 0.5f + 0.5f) * 128.0f), static_cast<u32>((0.5f - c.y / c.w * 0.5f) * 128.0f))[1]};
    };
    const auto picture = [&](const char* material, std::vector<render::MaterialSetting> own) {
        s.world.draws.clear();
        s.world.draws.push_back({.mesh = render::MeshId::Cube, .model = math::translation({0, 0, -1.5f}) * math::scaling({8, 8, 1}), .material = {{0.5f, 0.5f, 0.5f}, 0.0f, 1.0f}});
        s.world.draws.push_back({.mesh = render::MeshId::Cube, .model = math::translation({-0.8f, 0, 0}) * math::scaling({0.4f, 0.4f, 0.4f}), .gpuMaterial = s.materials.get(material)});
        s.world.draws.back().values = std::make_shared<const std::vector<render::MaterialSetting>>(std::move(own));
        return s.deep();
    };
    for (const bool lamp : {false, true}) {
        CAPTURE(lamp);
        s.world.lights.clear();
        s.world.sun.intensity = lamp ? 0.0f : 3.0f;
        s.world.sun.direction = math::normalize(math::vec3{1, 0, -1});
        s.world.sun.shadows = true;
        if (lamp) {
            render::LocalLight l;
            l.id = 3;
            l.position = {-2.8f, 0, 2.0f};
            l.range = 12.0f;
            l.color = {30, 30, 30};
            l.shadows = true;
            s.world.lights.push_back(l);
        }
        for (const char* material : {"bend.material", "still.material"}) {
            CAPTURE(material);
            const std::vector<RGB> plain = picture(material, {});
            CHECK(wall(plain, 0.2f, 0.0f) < wall(plain, 0.2f, -0.8f) / 2);
            const float up = lamp ? 0.6f : 0.7f, at = lamp ? 0.9f : 0.7f; // a lamp's shadow is larger, and further off
            const std::vector<RGB> bent = picture(material, {{"up", {up, 0, 0, 0}, {}}});
            CHECK(wall(bent, 0.2f, 0.0f) > wall(plain, 0.2f, 0.0f) * 2);
            CHECK(wall(bent, 0.2f, at) < wall(plain, 0.2f, at) / 2);
        }
        const std::vector<RGB> gone = picture("bend.material", {{"gone", {1, 0, 0, 0}, {}}});
        CHECK(wall(gone, 0.2f, 0.0f) > wall(gone, 0.2f, -0.8f) * 3 / 4);
        // What moves by the time has its lamp's map drawn again when time goes by, and only then.
        s.world.time = 0.0f;
        const std::vector<RGB> before = picture("bend.material", {{"sway", {0.6f, 0, 0, 0}, {}}});
        s.world.time = 1.0f;
        const std::vector<RGB> after = picture("bend.material", {{"sway", {0.6f, 0, 0, 0}, {}}});
        CHECK(wall(after, 0.2f, 0.0f) > wall(before, 0.2f, 0.0f) * 2);
        if (lamp) {
            CHECK(s.renderer.stats().lampMaps > 0);
            (void)picture("bend.material", {{"sway", {0.6f, 0, 0, 0}, {}}});
            CHECK(s.renderer.stats().lampMaps == 0);
            (void)picture("still.material", {});
            s.world.time = 2.0f;
            (void)picture("still.material", {});
            CHECK(s.renderer.stats().lampMaps == 0);
        }
    }
}

TEST_CASE("custom shaders: the pass before the picture finds a mesh where its shader puts it") {
    Studio s;
    REQUIRE(s.ok);
    s.world.skyAmbient = s.world.groundAmbient = {0.3f, 0.3f, 0.3f};
    s.w = s.h = 192;
    s.world.sun.intensity = 0.0f;
    s.world.post.occlusion = 3.0f;
    s.world.post.occlusionRadius = 1.0f;
    s.write("away.shader", "//@ mesh\nvoid vertex(inout Vertex v) { v.position.y += 50.0; }\nvoid surface(inout Surface s) {}\n");
    s.write("away.material", "shader = away.shader\n");
    s.write("gone.shader", "//@ mesh\n//@ cutout\nvoid surface(inout Surface s) { s.alpha = 0.0; }\n");
    s.write("gone.material", "shader = gone.shader\n");
    const auto darkest = [&](const char* material) {
        s.world.draws.clear();
        s.world.draws.push_back({.mesh = render::MeshId::Cube, .model = math::translation({0, 0, -0.5f}) * math::scaling({8, 8, 1}), .material = {{0.8f, 0.8f, 0.8f}, 0.0f, 1.0f}});
        if (material) s.world.draws.push_back({.mesh = render::MeshId::Cube, .model = math::translation({0, 0, 0.2f}) * math::scaling({0.5f, 0.5f, 0.4f}), .gpuMaterial = *material ? s.materials.get(material) : nullptr});
        std::vector<RGB> p;
        for (int i = 0; i < 3; ++i) p = s.deep();
        int least = 255;
        for (u32 x = 36; x < 156; ++x) least = std::min(least, int{s.at(p, x, 96)[1]});
        return least;
    };
    const int alone = darkest(nullptr);
    CHECK(darkest("") < alone - 10); // one that's there darkens the wall about it
    CHECK(darkest("away.material") >= alone - 2);
    CHECK(darkest("gone.material") >= alone - 2);
}

TEST_CASE("styles: a see-through mesh has its outline around it, and not through it") {
    Studio s;
    REQUIRE(s.ok);
    s.world.sun.intensity = 0.0f;
    s.world.skyAmbient = s.world.groundAmbient = {1, 1, 1};
    for (const char* blend : {"transparent", "additive"})
        for (const char* more : {"", "double_sided = true\n"}) {
            CAPTURE(blend);
            CAPTURE(more);
            s.write("glass.material", std::string("shader = engine:Outline\nbase_color = 0 0 0\nopacity = 0.3\nset.line = 1 0 0\nset.width = 3\nblend = ") + blend + "\n" + more);
            s.world.draws.clear();
            s.world.draws.push_back({.mesh = render::MeshId::Quad, .model = math::translation({0, 0, -2}) * math::scaling({9, 9, 1}), .material = {{0.0f, 0.0f, 0.9f}, 0.0f, 1.0f}});
            s.world.draws.push_back({.mesh = render::MeshId::Sphere, .gpuMaterial = s.materials.get("glass.material")});
            const std::vector<RGB> p = s.deep();
            int line = 0;
            for (u32 x = 0; x < s.w; ++x) line += s.at(p, x, 32)[0] > 150 && s.at(p, x, 32)[2] < 90;
            CHECK(line >= 4);
            CHECK(line <= 7);
            CHECK(s.at(p, 32, 32)[0] < 60);  // no line in the middle
            CHECK(s.at(p, 32, 32)[2] > 90);  // but the wall behind
        }
}

TEST_CASE("styles: cost" * doctest::skip()) {
    Studio s;
    REQUIRE(s.ok);
    s.w = 1920;
    s.h = 1080;
    s.picture("white.tga", 32, 32, std::vector<std::array<u8, 4>>(1024, {255, 255, 255, 255}));
    s.world.sun.intensity = 3.0f;
    const auto best = [&](auto&& draw) {
        s.device->setTimings(true);
        double least = 1e9;
        for (int i = 0; i < 30; ++i) {
            draw();
            double sum = 0.0;
            for (const auto& t : s.device->gpuTimes().passes) sum += t.ms;
            if (i >= 8 && sum > 0.0) least = std::min(least, sum); // the times come a few frames late
        }
        return least;
    };
    for (const char* style : {"", "engine:Outline", "engine:Glow", "engine:Dissolve", "engine:Flash", "engine:Palette Swap"}) {
        scene::Scene scene;
        for (int i = 0; i < 500; ++i) sprite(scene, "white.tga", style, static_cast<float>(i % 200) - 100.0f);
        std::printf("500 sprites, %s: %.3f ms\n", style, best([&] { (void)s.flat(scene); }));
    }
    for (const char* style : {"", "engine:Outline", "engine:Dissolve", "engine:Flash", "engine:Toon", "engine:Rim Light"}) {
        s.world.draws.clear();
        for (int i = 0; i < 400; ++i)
            s.world.draws.push_back({.mesh = render::MeshId::Sphere, .model = math::translation({static_cast<float>(i % 20) * 0.2f - 2.0f, static_cast<float>(i / 20) * 0.1f - 1.0f, 0.0f}) * math::scaling({0.2f, 0.2f, 0.2f}), .gpuMaterial = *style ? s.materials.get(style) : nullptr});
        std::printf("400 spheres, %s: %.3f ms\n", style, best([&] { (void)s.deep(); }));
    }
}

// Shadows in a shader's own shape (D-457): 400 spheres in the sun's maps.
TEST_CASE("custom shaders: cost of shadows" * doctest::skip()) {
    Studio s;
    REQUIRE(s.ok);
    s.w = 1920;
    s.h = 1080;
    s.world.sun.intensity = 3.0f;
    s.world.sun.shadows = true;
    s.write("plain.shader", "//@ mesh\nvoid surface(inout Surface s) {}\n");
    s.write("bent.shader", "//@ mesh\nvoid vertex(inout Vertex v) { v.position.x += sin(v.position.y * 4.0) * 0.1; }\nvoid surface(inout Surface s) {}\n");
    s.write("holes.shader", "//@ mesh\n//@ cutout\nvoid surface(inout Surface s) { if (clouds(s.uv * 8.0) < 0.5) s.alpha = 0.0; }\n");
    for (const char* name : {"plain", "bent", "holes"}) s.write(std::string(name) + ".material", std::string("shader = ") + name + ".shader\n");
    for (const char* name : {"plain", "bent", "holes"}) {
        s.world.draws.clear();
        for (int i = 0; i < 400; ++i)
            s.world.draws.push_back({.mesh = render::MeshId::Sphere, .model = math::translation({static_cast<float>(i % 20) * 0.2f - 2.0f, static_cast<float>(i / 20) * 0.1f - 1.0f, 0.0f}) * math::scaling({0.2f, 0.2f, 0.2f}), .gpuMaterial = s.materials.get(std::string(name) + ".material")});
        s.device->setTimings(true);
        double shadows = 1e9, all = 1e9;
        for (int i = 0; i < 40; ++i) {
            (void)s.deep();
            double in = 0.0, sum = 0.0;
            for (const auto& t : s.device->gpuTimes().passes) {
                sum += t.ms;
                if (std::string_view(t.name) == "SunShadow") in += t.ms;
            }
            if (i >= 8 && sum > 0.0) shadows = std::min(shadows, in), all = std::min(all, sum);
        }
        std::printf("400 spheres, %s: shadows %.3f ms of %.3f\n", name, shadows, all);
    }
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
            if (i >= 8 && sum > 0.0) best = std::min(best, sum); // the times come a few frames late
        }
        std::printf("%s: %.3f ms\n", custom ? "a project's shader" : "the engine's", best);
    }
}

TEST_CASE("custom shaders: a material graph draws what it says, on a sprite and a mesh, with its settings") { // TODO 6.1, D-374
    Studio s;
    REQUIRE(s.ok);
    s.picture("white.tga", 8, 8, std::vector<std::array<u8, 4>>(64, {255, 255, 255, 255}));
    editor::ShaderGraph g;
    const int surface = g.add("surface", {}), paint = g.add("color", {}), blue = g.add("fixedcolor", {}), uv = g.add("uv", {}), x = g.add("split", {});
    const int right = g.add("step", {}), choose = g.add("choose", {}), black = g.add("fixedcolor", {}), corners = g.add("corners", {}), up = g.add("join3", {});
    g.find(paint)->name = "paint";
    g.find(paint)->value = {0.5f, 0, 0, 0};
    g.find(blue)->value = {0, 0, 0.5f, 0};
    g.find(black)->value = {};
    g.find(up)->inputs[1] = {1, 1, 1, 1}; // one unit up
    for (const editor::ShaderGraph::Link l : {editor::ShaderGraph::Link{uv, 0, x, 0}, {x, 0, right, 0}, {right, 0, choose, 0}, {blue, 0, choose, 1}, {paint, 0, choose, 2}, {black, 0, surface, 0}, {choose, 0, surface, 2}, {up, 0, corners, 0}})
        REQUIRE(g.connect(l));
    std::vector<editor::ShaderGraphProblem> problems;
    s.write("graph.shader", editor::writeShaderGraph(g, problems));
    CHECK(problems.empty());
    s.write("a.material", "shader = graph.shader\n");
    s.write("b.material", "shader = graph.shader\nset.paint = 0 1 0\n");
    scene::Scene scene;
    sprite(scene, "white.tga", "a.material", -2.0f);
    sprite(scene, "white.tga", "b.material", 2.0f);
    const std::vector<RGB> p = s.flat(scene);
    CHECK(s.materials.shaders.errors("graph.shader").empty());
    CHECK(near(s.at(p, 14, 24), 128, 0, 0)); // colors as they're picked, and all of it 8 pixels higher
    CHECK(near(s.at(p, 18, 24), 0, 0, 128));
    CHECK(near(s.at(p, 46, 24), 0, 255, 0)); // the other material's
    CHECK(near(s.at(p, 14, 32), 0, 0, 0));
    s.world.clear();
    s.world.clearColor = {0, 0, 0};
    s.world.draws.push_back({.mesh = render::MeshId::Quad, .gpuMaterial = s.materials.get("b.material")});
    const std::vector<RGB> q = s.deep();
    CHECK(s.at(q, 28, 6)[1] > 150);
    CHECK(s.at(q, 36, 6)[2] > 60);
    CHECK(near(s.at(q, 28, 32), 0, 0, 0));
}
