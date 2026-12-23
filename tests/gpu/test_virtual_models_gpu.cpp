// A project's own models as virtualized geometry (TODO 5.11, D-362), on every backend: they look as the ordinary model
// does, near and far, and their finer levels are read from the disk when they're needed.
#include "../BumpyModel.h"

#include <ayana/assets/AssetDatabase.h>
#include <ayana/assets/VirtualMesh.h>
#include <ayana/core/JobSystem.h>
#include <ayana/render/Camera.h>
#include <ayana/render/MaterialCache.h>
#include <ayana/render/ModelCache.h>
#include <ayana/render/Renderer.h>
#include <ayana/rhi/Device.h>
#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <random>
#include <thread>

using namespace ayana;
using math::vec3;
namespace fs = std::filesystem;

namespace {

using Pixels = std::vector<std::array<int, 3>>;

struct Stage {
    static constexpr u32 kSize = 256;
    fs::path root = fs::temp_directory_path() / ("ayana_virtual_models-" + std::to_string(std::random_device{}()));
    std::unique_ptr<rhi::Device> device;
    render::Renderer renderer;
    assets::AssetDatabase database;
    render::ModelCache models;
    render::MaterialCache materials;
    render::RenderWorld world;
    render::Camera camera;
    bool ok = false;

    Stage() {
        fs::create_directories(root / "Assets");
        const rhi::BackendInfo* backend = rhi::findBackend();
        if (!backend || !(device = rhi::createDevice(*backend)) || !renderer.init(*device, rhi::Format::BGRA8Unorm)) return;
        ok = database.open(root / "Assets");
        database.setCacheFolder(root / "Library" / "Imported");
        models.init(*device, database);
        materials.init(*device, database);
        world.drawGrid = world.drawSky = false;
        world.clearColor = {0, 0, 0};
        world.sun = {math::normalize(vec3{-0.5f, -0.6f, -1.0f}), {1, 1, 1}, 3.0f};
        world.sun.shadows = false;
        world.skyAmbient = world.groundAmbient = {0.25f, 0.25f, 0.25f};
        camera.position = {0, 0, 4};
        camera.lookAt({0, 0, 0});
    }
    ~Stage() {
        if (device) {
            device->waitIdle();
            models.shutdown();
            materials.shutdown();
            renderer.shutdown();
            device->waitIdle();
        }
        std::error_code ec;
        fs::remove_all(root, ec);
    }
    Stage(const Stage&) = delete;
    Stage& operator=(const Stage&) = delete;

    // The model twice: "plain" with all its triangles whatever the distance, and "virtual".
    void make(const bumpy::Options& o) {
        for (const char* name : {"plain", "virtual", "levels"}) bumpy::write(root / "Assets", name, o);
        database.refresh();
        import("plain.gltf", {.levels = false});
        import("virtual.gltf", {.clusters = true});
    }
    void import(const std::string& path, const assets::ModelImport& settings) {
        const assets::AssetInfo* a = database.find(path);
        assets::ImportSettings s = a->settings;
        settings.store(s);
        std::ofstream(fs::path(database.absolutePath(path)) += ".meta", std::ios::binary) << assets::metaText(a->guid, s);
        models.onAssetsChanged(database.refresh());
    }
    void place(const std::string& path, vec3 at = {}, vec3 size = vec3(1.0f), vec3 turn = {}) {
        const render::CachedModel* m = models.get(path);
        REQUIRE(m);
        REQUIRE_FALSE(m->failed);
        for (const render::CachedModel::Part& p : m->parts)
            world.draws.push_back({.gpuMesh = &p.mesh, .model = math::trs(at, math::quat::fromEuler(turn), size), .material = p.material, .gpuMaterial = materials.ofModel(path, p.index, m->materials[p.index])});
    }
    Pixels frames(int n) {
        rhi::Device& d = *device;
        const auto target = d.createTexture({.width = kSize, .height = kSize, .format = rhi::Format::BGRA8Unorm, .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::CopySrc});
        const auto back = d.createBuffer({.size = u64{kSize} * kSize * 4, .usage = rhi::BufferUsage::CopyDst, .memory = rhi::MemoryType::Readback});
        for (int f = 0; f < n; ++f) {
            d.beginFrame();
            rhi::CommandList* cmd = d.beginCommandList();
            renderer.render(*cmd, world, camera, target, kSize, kSize);
            if (f == n - 1) cmd->copyTextureToBuffer(target, back, 0);
            d.submit(cmd);
            d.endFrame();
        }
        d.waitIdle();
        const auto* p = static_cast<const u8*>(d.mappedPointer(back));
        Pixels out;
        for (usize i = 0; i < usize{kSize} * kSize; ++i) out.push_back({p[i * 4 + 2], p[i * 4 + 1], p[i * 4]});
        d.destroy(back);
        d.destroy(target);
        return out;
    }
    // Until everything it needs from here is read.
    Pixels settled() {
        frames(2);
        for (int i = 0; i < 5000 && renderer.stats().virtualLoading; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            frames(1);
        }
        CHECK_FALSE(renderer.stats().virtualLoading);
        return frames(4); // and what the GPU counted is back
    }
};

void dump(const std::string& name, const Pixels& p) { // to look at
    const char* dir = std::getenv("AYANA_VG_DUMP");
    if (!dir) return;
    std::FILE* f = std::fopen((std::string(dir) + "/" + name + ".ppm").c_str(), "wb");
    std::fprintf(f, "P6 %u %u 255\n", Stage::kSize, Stage::kSize);
    for (const auto& c : p)
        for (const int v : c) std::fputc(v, f);
    std::fclose(f);
}

struct Difference {
    double mean = 0.0; // of a channel, over the pixels that either draws on
    double far = 0.0;  // the part of them that's more than 40 off
};
Difference apart(const Pixels& a, const Pixels& b) {
    Difference d;
    usize n = 0;
    for (usize i = 0; i < a.size(); ++i) {
        int most = 0, sum = 0;
        for (usize c = 0; c < 3; ++c) {
            sum += std::max(a[i][c], b[i][c]);
            most = std::max(most, std::abs(a[i][c] - b[i][c]));
        }
        if (sum == 0) continue;
        ++n;
        d.mean += most;
        d.far += most > 40 ? 1.0 : 0.0;
    }
    REQUIRE(n > 50);
    d.mean /= static_cast<double>(n);
    d.far /= static_cast<double>(n);
    return d;
}

} // namespace

TEST_CASE("virtual models: one looks as the ordinary model does, with its textures, near and far") {
    Stage s;
    REQUIRE(s.ok);
    s.make({});
    REQUIRE(s.models.get("virtual.gltf")->virtualTriangles == bumpy::triangles(512));
    CHECK(s.models.get("virtual.gltf")->triangles <= 20'000);
    u32 before = ~0u;
    for (const float away : {1.8f, 4.0f, 16.0f}) {
        s.camera.position = {0, 0.3f, away};
        s.camera.lookAt({0, 0, 0});
        CAPTURE(away);
        Pixels seen[3];
        for (int k = 0; k < 3; ++k) {
            const std::string name = k == 0 ? "plain" : k == 1 ? "levels" : "virtual";
            s.world.draws.clear();
            s.place(name + ".gltf", {}, vec3(1.0f), {0.2f, 0.4f, 0});
            seen[k] = s.settled();
            dump(name + std::to_string(static_cast<int>(away)), seen[k]);
        }
        const Difference d = apart(seen[0], seen[2]), usual = apart(seen[0], seen[1]);
        const u32 triangles = s.renderer.stats().virtualTriangles;
        MESSAGE("at " << away << ": " << triangles << " triangles, " << d.mean << " apart on average, " << d.far * 100.0 << " % of the pixels far off; ordinary levels of detail " << usual.mean << " and " << usual.far * 100.0 << " %");
        // Far away the full model is hundreds of triangles to a pixel, so a noisy picture itself: no further from it than the usual levels are.
        CHECK(d.mean < std::max(4.0, usual.mean * 1.2));
        CHECK(d.far < std::max(0.01, usual.far * 1.2));
        CHECK(triangles > 0);
        CHECK(triangles < before);
        before = triangles;
    }
    CHECK(before < bumpy::triangles(512) / 20);
}

TEST_CASE("virtual models: turned inside out, seen from both sides, colored, rich and plain, as the ordinary ones") {
    const struct {
        const char* what;
        bumpy::Options options;
        vec3 size{1.0f};
    } cases[] = {{"mirrored", {}, {-1, 1, 1}},
                 {"both sides", {.material = R"(,"doubleSided":true)"}},
                 {"colored", {.textured = false, .colored = true}},
                 {"colored and textured", {.colored = true}},
                 {"coated", {.material = R"(,"extensions":{"KHR_materials_clearcoat":{"clearcoatFactor":1}})"}},
                 {"plain", {.textured = false}}};
    for (const auto& c : cases) {
        INFO(std::string(c.what));
        Stage s;
        REQUIRE(s.ok);
        bumpy::Options o = c.options;
        o.around = 256;
        s.make(o);
        Pixels seen[2];
        for (int k = 0; k < 2; ++k) {
            s.world.draws.clear();
            s.place(k ? "virtual.gltf" : "plain.gltf", {}, c.size, {0.2f, 0.4f, 0});
            seen[k] = s.settled();
            dump(std::string(c.what) + (k ? " virtual" : " plain"), seen[k]);
        }
        const Difference d = apart(seen[0], seen[1]);
        MESSAGE(std::string(c.what) << ": " << d.mean << " apart on average, " << d.far * 100.0 << " % of the pixels far off");
        CHECK(s.renderer.stats().virtualTriangles > 0);
        CHECK(d.mean < 6.0);
        CHECK(d.far < 0.03);
    }
}

TEST_CASE("virtual models: the levels are read as they're needed, and let go of when they aren't") {
    Stage s;
    REQUIRE(s.ok);
    s.make({});
    const auto from = [&](float away) {
        s.camera.position = {0, 0, away};
        s.camera.lookAt({0, 0, 0});
    };
    s.place("virtual.gltf");
    from(80.0f);
    s.settled();
    const u64 far = s.renderer.stats().virtualBytes;
    from(1.6f);
    s.settled();
    const u64 near = s.renderer.stats().virtualBytes;
    MESSAGE("far " << far / 1024 << " KB, near " << near / 1024 << " KB");
    CHECK(far > 0);
    CHECK(far * 5 < near);
    from(80.0f);
    s.frames(320);
    CHECK(s.renderer.stats().virtualBytes < near / 4);
    from(1.6f); // and back
    s.settled();
    CHECK(s.renderer.stats().virtualBytes == near);

    // Another look at the same time: both are drawn, from the same geometry.
    render::GpuMaterial red = *s.world.draws.front().gpuMaterial;
    red.asset.baseColor = {1, 0, 0};
    red.baseColor = {};
    from(5.0f);
    s.settled();
    const u32 one = s.renderer.stats().virtualTriangles;
    s.world.draws.front().model = math::translation({-1.1f, 0, 0});
    s.place("virtual.gltf", {1.1f, 0, 0});
    s.world.draws.back().gpuMaterial = &red;
    const Pixels two = s.settled();
    CHECK(s.renderer.stats().virtualTriangles > one * 3 / 2);
    CHECK(s.renderer.stats().virtualBytes == near);
    const auto& c = two[usize{Stage::kSize} * (Stage::kSize / 2) + Stage::kSize * 3 / 4];
    CHECK(c[0] > c[1] * 2);

    // Not drawn for a while: none of it stays.
    s.world.draws.clear();
    s.frames(620);
    CHECK(s.renderer.stats().virtualBytes == 0);
}

TEST_CASE("virtual models: a damaged file leaves it simple, and it's still there") {
    Stage s;
    REQUIRE(s.ok);
    s.make({});
    const auto model = s.models.get("virtual.gltf");
    REQUIRE(model);
    const fs::path file = model->parts.front().mesh.clusters->file;
    REQUIRE(fs::exists(file));
    { // the finest levels are at the end
        std::fstream f(file, std::ios::binary | std::ios::in | std::ios::out);
        f.seekp(static_cast<std::streamoff>(fs::file_size(file) - 100));
        f << std::string(50, 'x');
    }
    s.camera.position = {0, 0, 1.6f};
    s.camera.lookAt({0, 0, 0});
    s.place("virtual.gltf");
    const Pixels p = s.settled();
    CHECK(p[usize{Stage::kSize} * (Stage::kSize / 2) + Stage::kSize / 2] != std::array<int, 3>{0, 0, 0});
    CHECK(s.renderer.stats().virtualTriangles > 0);
}

TEST_CASE("virtual models: turning it on imports the model in the background, with the old one there until it's done") {
    Stage s;
    REQUIRE(s.ok);
    JobSystem jobs(2);
    bumpy::write(s.root / "Assets", "ball", {.around = 256});
    s.database.refresh();
    s.models.preload("ball.gltf", jobs); // from here on it has the workers
    const u64 first = s.models.get("ball.gltf")->revision;
    CHECK(s.models.get("ball.gltf")->virtualTriangles == 0);
    s.import("ball.gltf", {.clusters = true});
    CHECK(s.models.loading("ball.gltf"));
    CHECK(s.models.get("ball.gltf")->revision == first); // still the old one
    CHECK_FALSE(s.models.get("ball.gltf")->failed);
    for (int i = 0; i < 20000 && s.models.loading("ball.gltf"); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        s.models.update();
    }
    CHECK(s.models.get("ball.gltf")->revision != first);
    CHECK(s.models.get("ball.gltf")->virtualTriangles == bumpy::triangles(256));
    s.import("ball.gltf", {}); // and off again
    CHECK(s.models.get("ball.gltf")->virtualTriangles == 0);
    s.models.shutdown(); // before the workers go
}

TEST_CASE("virtual models: cost" * doctest::skip()) { // on the reference Mac, in Release: --no-skip
    Stage s;
    REQUIRE(s.ok);
    s.make({.around = 1024});
    s.world.sun.shadows = true;
    s.world.skyAmbient = {0.4f, 0.4f, 0.4f};
    s.camera.position = {0, 5, 12};
    s.camera.lookAt({0, 0, -8});
    rhi::Device& d = *s.device;
    const auto target = d.createTexture({.width = 1920, .height = 1080, .format = rhi::Format::BGRA8Unorm, .usage = rhi::TextureUsage::RenderTarget});
    d.setTimings(true);
    for (const bool cliffs : {false, true}) // a hundred of them in a field; then large ones, as cliffs, with the view between them
        for (const std::string name : {"plain.gltf", "levels.gltf", "virtual.gltf"}) {
            s.world.draws.clear();
            const float size = cliffs ? 12.0f : 1.0f, apart = size * 2.6f;
            for (int z = 0; z < 10; ++z)
                for (int x = 0; x < 10; ++x) s.place(name, {(static_cast<float>(x) - 4.5f) * apart, 0, (static_cast<float>(-z) + (cliffs ? 2.0f : 0.0f)) * apart}, vec3(size));
            std::vector<double> ms;
            std::map<std::string, double> passes;
            for (int f = 0; f < 260; ++f) {
                d.beginFrame();
                rhi::CommandList* cmd = d.beginCommandList();
                s.renderer.render(*cmd, s.world, s.camera, target, 1920, 1080);
                d.submit(cmd);
                d.endFrame();
                if (f <= 140) continue;
                ms.push_back(d.gpuTimes().totalMs);
                for (const rhi::GpuPassTime& p : d.gpuTimes().passes) passes[p.name] += p.ms / 119.0;
            }
            std::ranges::sort(ms);
            std::string each;
            for (const auto& [pass, t] : passes) each += ", " + pass + " " + std::to_string(t).substr(0, 5);
            MESSAGE(std::string(cliffs ? "a hundred cliffs, " : "a hundred, ") << name << " of " << bumpy::triangles(1024) << " triangles: GPU " << ms[ms.size() / 2] << " ms, " << s.renderer.stats().triangles
                                                                 << " triangles drawn, " << s.renderer.stats().virtualBytes / 1024 / 1024 << " MB of clusters" << each);
        }
    d.waitIdle();
    d.destroy(target);
}
