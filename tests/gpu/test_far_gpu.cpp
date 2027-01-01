// What's far away (TODO 9.15): forests and crowds of the samples' own models, where each is a few pixels high.
#include "Room.h"

#include <ayana/render/ModelCache.h>
#include <ayana/scene/Animation3D.h>
#include <doctest/doctest.h>

#include <chrono>
#include <cmath>
#include <filesystem>

using namespace ayana;
using math::vec3;
using test::Room;

namespace {

double since(std::chrono::steady_clock::time_point start) { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count(); }

// Copies of a sample's model on a plain, evenly spread between two distances in front of the camera.
struct Plain {
    std::filesystem::path dir = std::filesystem::temp_directory_path() / "ayana_far";
    assets::AssetDatabase db;
    render::ModelCache models;
    scene::Scene scene;
    scene::AnimatorSystem3D animators;
    Room r;
    explicit Plain(const char* model) {
        if (!r.ok) return;
        std::filesystem::remove_all(dir);
        std::filesystem::create_directories(dir);
        std::filesystem::copy_file(std::filesystem::path(AYANA_SOURCE_DIR) / "samples" / model, dir / "it.glb");
        db.open(dir);
        models.init(*r.device, db);
        animators.setAssets(&db);
        r.camera.farPlane = 2000.0f;
        r.camera.position = {0, 12, 0};
        r.camera.lookAt({0, 0, -200});
    }
    ~Plain() {
        if (!r.ok) return;
        r.device->waitIdle();
        models.shutdown();
        std::filesystem::remove_all(dir);
    }
    void spread(int count, float from, float to, const char* clip = nullptr) {
        for (int i = 0; i < count; ++i) {
            const float a = std::fmod(static_cast<float>(i) * 0.61803f, 1.0f), b = (static_cast<float>(i) + 0.5f) / static_cast<float>(count);
            const float away = std::sqrt(from * from + b * (to * to - from * from)), turn = (a - 0.5f) * 1.5f; // as many everywhere
            const scene::EntityId e = scene.create("It");
            scene::MeshRenderer m;
            m.model = "it.glb";
            scene.set(e, m);
            if (clip) scene.set<scene::Animator3D>(e, {.clip = clip, .speed = 0.8f + 0.4f * a});
            scene.transform(e).position = {std::sin(turn) * away, 0, -std::cos(turn) * away};
            scene.transform(e).rotation = math::quat::fromAxisAngle({0, 1, 0}, static_cast<float>(i) * 2.4f);
        }
    }
    void gather(bool shadows) {
        scene.buildRenderWorld(r.world, nullptr, &models);
        r.world.drawSky = r.world.drawGrid = false;
        r.world.environment.fogDensity = 0.0f;
        r.world.skyAmbient = r.world.groundAmbient = {0.4f, 0.4f, 0.4f};
        r.world.sun.intensity = 3.0f;
        r.world.sun.direction = {0.4f, -0.8f, -0.4f};
        r.world.sun.shadows = shadows;
        render::DrawItem& floor = r.box({0, -0.5f, -700}, {3000, 1, 2000});
        floor.material.baseColor = {0.2f, 0.3f, 0.1f};
    }
    void measure(const std::string& what) {
        double gpu = 0.0;
        r.run(3, 2560, 1440); // what's made once is made
        const auto start = std::chrono::steady_clock::now();
        r.run(60, 2560, 1440, &gpu);
        const render::RenderStats& s = r.renderer.stats();
        std::printf("%-44s GPU %6.2f ms, frame %6.2f ms, %u meshes (+%u in shadows), %u hidden, %.2f M triangles, %u draws:%s\n", what.c_str(), gpu, since(start) / 60, s.meshes, s.shadowMeshes, s.meshesHidden,
                    static_cast<double>(s.triangles) / 1e6, s.drawCalls, r.parts.c_str());
    }
    // The same places, each a picture of two triangles: the least that it could cost.
    void flat(rhi::TextureHandle picture, float height) {
        for (render::DrawItem& d : r.world.draws) {
            if (d.mesh == render::MeshId::Cube) continue;
            const vec3 at = d.model.cols[3].xyz();
            render::DrawItem f;
            f.mesh = render::MeshId::Quad;
            f.model = math::translation(at + vec3{0, height * 0.5f, 0}) * math::scaling(vec3{height, height, height});
            f.sprite = picture;
            f.pixelated = false;
            f.faceCamera = true;
            f.castsShadow = d.castsShadow;
            d = f;
        }
    }
};
rhi::TextureHandle disc(rhi::Device& d) { // about as much of it see-through as around a tree
    std::vector<u8> p(64 * 64 * 4);
    for (int y = 0; y < 64; ++y)
        for (int x = 0; x < 64; ++x) {
            u8* c = &p[static_cast<usize>(y * 64 + x) * 4];
            c[0] = 200, c[1] = 120, c[2] = 40, c[3] = (x - 32) * (x - 32) + (y - 32) * (y - 32) < 900 ? 255 : 0;
        }
    return d.createTexture({.width = 64, .height = 64, .format = rhi::Format::RGBA8UnormSrgb, .usage = rhi::TextureUsage::Sampled, .initialData = p.data()});
}

} // namespace

TEST_CASE("far away: what forests and crowds cost" * doctest::skip()) {
    struct Case {
        const char *name, *model, *clip;
        float height, from, to;
        int count;
    };
    const Case cases[] = {
        {"maples", "LostGate/Assets/Models/tree_maple_orange.glb", nullptr, 6, 100, 900, 2000},
        {"maples", "LostGate/Assets/Models/tree_maple_orange.glb", nullptr, 6, 100, 900, 10000},
        {"pines", "LostGate/Assets/Models/pine_tall.glb", nullptr, 6, 100, 900, 10000},
        {"walkers", "MarketDay/Assets/Models/person1.glb", "Walk", 1.8f, 40, 200, 1000},
        {"walkers", "MarketDay/Assets/Models/person1.glb", "Walk", 1.8f, 40, 200, 4000},
    };
    for (const Case& c : cases) {
        Plain p(c.model);
        REQUIRE(p.r.ok);
        p.gather(false);
        p.measure("nothing");
        p.r.world.draws.clear();
        p.spread(c.count, c.from, c.to, c.clip);
        double pose = 0.0, gather = 0.0;
        for (int i = 0; i < 20; ++i) {
            auto start = std::chrono::steady_clock::now();
            p.animators.update(p.scene, 1.0f / 60.0f);
            pose += since(start) / 20;
            start = std::chrono::steady_clock::now();
            p.gather(false);
            gather += since(start) / 20;
        }
        std::printf("== %d %s, %g to %g away: posed in %.2f ms, gathered in %.2f ms\n", c.count, c.name, static_cast<double>(c.from), static_cast<double>(c.to), pose, gather);
        const rhi::TextureHandle picture = disc(*p.r.device);
        for (const bool shadows : {false, true}) {
            const std::string more = shadows ? " with shadows" : "";
            p.gather(shadows);
            p.measure("as they are" + more);
            p.r.world.farPictures = 64.0f;
            p.measure("as real pictures" + more);
            std::printf("%u pictures\n", p.r.renderer.stats().farPictures);
            p.r.world.farPictures = 0.0f;
            p.flat(picture, c.height);
            p.measure("as pictures" + more);
        }
        p.r.device->waitIdle();
        p.r.device->destroy(picture);
    }
}

TEST_CASE("far away: a picture looks like the model it stands for") {
    for (const char* model : {"LostGate/Assets/Models/tree_maple_orange.glb", "LostGate/Assets/Models/pine_tall.glb"}) {
        Plain p(model);
        REQUIRE(p.r.ok);
        p.r.world.antiAlias = true;
        p.r.camera.position = {0, 5, 0};
        p.r.camera.lookAt({0, 2, -60});
        p.spread(24, 75, 95);
        p.gather(false);
        const test::Picture as = p.r.run(2, 640, 360);
        CHECK(p.r.renderer.stats().farPictures == 0); // off unless asked for
        p.r.world.farPictures = 64.0f;
        const test::Picture far = p.r.run(3, 640, 360);
        CHECK(p.r.renderer.stats().farPictures == 24);
        CHECK(p.r.renderer.stats().triangles < 100);
        // In squares of 8 pixels, as what's seen of a tree there is a few of them.
        double off = 0.0, worst = 0.0;
        int squares = 0;
        for (u32 y = 0; y + 8 <= as.h; y += 8)
            for (u32 x = 0; x + 8 <= as.w; x += 8) {
                vec3 a{}, b{};
                for (u32 k = 0; k < 64; ++k) {
                    const usize i = (y + k / 8) * as.w + x + k % 8;
                    a += vec3{static_cast<float>(as.p[i][2]), static_cast<float>(as.p[i][1]), static_cast<float>(as.p[i][0])} / 64.0f;
                    b += vec3{static_cast<float>(far.p[i][2]), static_cast<float>(far.p[i][1]), static_cast<float>(far.p[i][0])} / 64.0f;
                }
                const double d = static_cast<double>(math::length(a - b));
                if (d < 0.5) continue; // the ground between them
                off += d;
                worst = std::max(worst, d);
                ++squares;
            }
        MESSAGE(model << ": off by " << off / std::max(squares, 1) << " of 255 on average where they stand, " << worst << " at most");
        CHECK(off / std::max(squares, 1) < 12.0);
    }
}

TEST_CASE("far away: pictures take a copy's color, and are blended over time as all else is") {
    Plain p("LostGate/Assets/Models/pine_tall.glb");
    REQUIRE(p.r.ok);
    p.r.camera.position = {0, 3, 0};
    p.r.camera.lookAt({0, 3, -60});
    p.spread(1, 60, 60);
    p.gather(false);
    render::GpuMaterial green; // as the model's own, which a copy gives another color
    green.asset.baseColor = {0.5f, 0.5f, 0.5f};
    green.asset.roughness = 1.0f;
    const auto middle = [&](bool far, vec3 tint, bool smooth, vec3 glow) {
        for (render::DrawItem& d : p.r.world.draws) {
            if (d.parts == 0) continue;
            green.asset.emissive = glow;
            d.gpuMaterial = &green;
            d.tint = tint;
        }
        p.r.world.farPictures = far ? 64.0f : 0.0f;
        p.r.world.post.temporal = smooth;
        p.r.world.post.occlusion = smooth ? 1.0f : 0.0f;
        const test::Picture a = p.r.run(smooth ? 20 : 3, 320, 180);
        CHECK(p.r.renderer.stats().farPictures == (far ? 1 : 0));
        vec3 sum{};
        for (int y = -3; y <= 3; ++y)
            for (int x = -1; x <= 1; ++x) sum += a.at(0.5f + static_cast<float>(x) / 320.0f, 0.5f + static_cast<float>(y) / 180.0f) / 21.0f;
        return sum;
    };
    p.scene.transform(p.scene.roots().front()).position = {0, 0, -60};
    p.gather(false);
    for (const bool smooth : {false, true}) {
        CAPTURE(smooth);
        for (const vec3 tint : {vec3{1, 1, 1}, vec3{1, 0.1f, 0.1f}}) {
            const vec3 as = middle(false, tint, smooth, {}), far = middle(true, tint, smooth, {});
            CAPTURE(as.x);
            CAPTURE(far.x);
            CHECK(math::length(as - far) < 25.0f);
        }
        const vec3 as = middle(false, {1, 1, 1}, smooth, {0, 0, 4}), far = middle(true, {1, 1, 1}, smooth, {0, 0, 4});
        CHECK(far.z > far.x + 30);
        CHECK(math::length(as - far) < 30.0f);
    }
}

TEST_CASE("far away: the change to a picture is no more than what moving a little changes") {
    const auto between = [](const test::Picture& a, const test::Picture& b) { // the average of what differs, in squares of 4 pixels where anything does
        double off = 0.0;
        int squares = 0;
        for (u32 y = 0; y + 4 <= a.h; y += 4)
            for (u32 x = 0; x + 4 <= a.w; x += 4) {
                vec3 d{};
                for (u32 k = 0; k < 16; ++k) {
                    const usize i = (y + k / 4) * a.w + x + k % 4;
                    for (int c = 0; c < 3; ++c) d[c] += (static_cast<float>(a.p[i][static_cast<usize>(c)]) - static_cast<float>(b.p[i][static_cast<usize>(c)])) / 16.0f;
                }
                if (math::length(d) < 1.0f) continue;
                off += static_cast<double>(math::length(d));
                ++squares;
            }
        return off / std::max(squares, 1);
    };
    for (const char* model : {"LostGate/Assets/Models/tree_maple_orange.glb", "LostGate/Assets/Models/pine_tall.glb"}) {
        Plain p(model);
        REQUIRE(p.r.ok);
        p.r.world.antiAlias = true;
        p.spread(24, 60, 75);
        p.gather(false);
        const auto from = [&](float turn, float pixels) { // round the middle of them, as far away in each
            p.r.camera.position = {std::sin(turn) * 70, 5, std::cos(turn) * 70 - 70};
            p.r.camera.lookAt({0, 2, -70});
            p.r.world.farPictures = pixels;
            return p.r.run(pixels > 0.0f ? 3 : 2, 640, 360);
        };
        double swap = 0.0, turning = 0.0, pictures = 0.0;
        for (int i = 0; i < 6; ++i) {
            const float a = static_cast<float>(i) * 0.37f, step = 0.005f; // less than a pixel, for most of them
            const test::Picture mesh = from(a, 0), card = from(a, 64);
            swap += between(mesh, card) / 6;
            turning += between(mesh, from(a + step, 0)) / 6;
            pictures += between(card, from(a + step, 64)) / 6;
        }
        MESSAGE(std::string(model) << ": " << swap << " from model to picture; a small step changes the models by " << turning << " and the pictures by " << pictures);
        CHECK(swap < turning);
        CHECK(pictures < turning * 1.2);
    }
}
