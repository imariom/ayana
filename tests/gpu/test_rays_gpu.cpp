// Rays through the hardware's acceleration structures (D-385), where the device has them.
#include <ayana/math/Math.h>
#include <ayana/rhi/Device.h>
#include <ayana/shaders/rays.h>
#include <doctest/doctest.h>

#include <array>
#include <cstring>
#include <memory>
#include <vector>

using namespace ayana;
using math::vec4;
using rhi::BufferUsage;
using rhi::DescriptorType;
using rhi::MemoryType;
using rhi::ShaderStage;

TEST_CASE("rays: a shader finds the nearest triangle, its instance, and sees through what isn't opaque") {
    const rhi::BackendInfo* backend = rhi::findBackend();
    const std::unique_ptr<rhi::Device> device = backend ? rhi::createDevice(*backend) : nullptr;
    if (!device) return;
    rhi::Device& d = *device;
    if (!d.info().rayQueries) {
        MESSAGE("no ray queries on " << d.info().adapterName);
        CHECK_FALSE(d.createAcceleration({.maxInstances = 4}));
        return;
    }
    // Two triangles that make a square from -1 to 1 at z = 0, with indices, 20 bytes a vertex; and the same without.
    const float corners[4][5] = {{-1, -1, 0, 9, 9}, {1, -1, 0, 9, 9}, {1, 1, 0, 9, 9}, {-1, 1, 0, 9, 9}};
    const u16 indices[6] = {0, 1, 2, 0, 2, 3};
    float soup[6][3];
    for (int i = 0; i < 6; ++i) std::memcpy(soup[i], corners[indices[i]], sizeof soup[i]);
    const auto vertices = d.createBuffer({.size = sizeof corners, .usage = BufferUsage::Vertex | BufferUsage::Rays, .initialData = corners});
    const auto order = d.createBuffer({.size = sizeof indices, .usage = BufferUsage::Index | BufferUsage::Rays, .initialData = indices});
    const auto loose = d.createBuffer({.size = sizeof soup, .usage = BufferUsage::Storage | BufferUsage::Rays, .initialData = soup});
    const auto square = d.createAcceleration({.vertices = vertices, .vertexStride = 20, .vertexCount = 4, .indices = order, .indexType = rhi::IndexType::U16, .indexCount = 6, .debugName = "square"});
    const auto again = d.createAcceleration({.vertices = loose, .vertexStride = 12, .vertexCount = 6, .rebuilt = true, .debugName = "soup"});
    const auto scene = d.createAcceleration({.maxInstances = 8, .debugName = "scene"});
    REQUIRE((square && again && scene));

    const std::array<std::array<vec4, 2>, 5> rays{{
        {vec4(0.5f, -0.5f, 5, 0), vec4(0, 0, -1, 0)},  // the first square, its first triangle
        {vec4(-0.5f, 0.5f, 5, 0), vec4(0, 0, -1, 0)},  // its other triangle
        {vec4(10.5f, -0.9f, 5, 0), vec4(0, 0, -1, 0)}, // the see-through one, where it's there (twice as large)
        {vec4(11.8f, -1.6f, 5, 0), vec4(0, 0, -1, 0)}, // and where it isn't: what's behind it
        {vec4(50, 0, 5, 0), vec4(0, 0, -1, 0)},        // nothing
    }};
    const auto from = d.createBuffer({.size = sizeof rays, .usage = BufferUsage::Storage, .memory = MemoryType::Upload, .initialData = rays.data()});
    const auto hits = d.createBuffer({.size = rays.size() * 16, .usage = BufferUsage::Storage | BufferUsage::CopySrc});
    const auto back = d.createBuffer({.size = rays.size() * 16, .usage = BufferUsage::CopyDst, .memory = MemoryType::Readback});
    const rhi::DescriptorBinding bindings[] = {{0, DescriptorType::Acceleration, ShaderStage::Compute}, {1, DescriptorType::StorageBuffer, ShaderStage::Compute}, {2, DescriptorType::StorageBuffer, ShaderStage::Compute}};
    const auto layout = d.createDescriptorSetLayout({bindings});
    const auto set = d.createDescriptorSet(layout);
    const rhi::DescriptorWrite writes[] = {{.binding = 0, .acceleration = scene}, {.binding = 1, .buffer = from}, {.binding = 2, .buffer = hits}};
    d.updateDescriptorSet(set, writes);
    const auto shader = d.createShader(rhi::shaderDesc(d, shaders::rays::metalCode(), shaders::rays::spirvCode(), ShaderStage::Compute, "csTrace", "rays"));
    const auto pipeline = d.createComputePipeline({.shader = shader, .setLayouts = {&layout, 1}, .debugName = "rays"});
    REQUIRE(pipeline);

    const auto trace = [&](std::span<const rhi::AccelerationInstance> instances, bool build) {
        d.beginFrame();
        rhi::CommandList* cmd = d.beginCommandList();
        const rhi::AccelerationHandle both[] = {square, again};
        cmd->buildAccelerations(build ? std::span<const rhi::AccelerationHandle>(both) : std::span<const rhi::AccelerationHandle>(both).subspan(1));
        cmd->buildInstances(scene, instances);
        cmd->beginComputePass("rays");
        cmd->setPipeline(pipeline);
        cmd->bindDescriptorSet(0, set);
        cmd->dispatch(static_cast<u32>(rays.size()));
        cmd->endComputePass();
        cmd->copyBuffer(hits, 0, back, 0, rays.size() * 16);
        d.submit(cmd);
        d.endFrame();
        d.waitIdle();
        std::array<vec4, 5> out;
        std::memcpy(out.data(), d.mappedPointer(back), sizeof out);
        return out;
    };
    std::vector<rhi::AccelerationInstance> all = {
        {.triangles = square, .id = 7},
        {.triangles = again, .transform = {2, 0, 0, 10, 0, 2, 0, 0, 0, 0, 1, 1}, .id = 8, .opaque = false},
        {.triangles = square, .transform = {3, 0, 0, 10, 0, 3, 0, 0, 0, 0, 1, -4}, .id = 9},
    };
    auto out = trace(all, true);
    CHECK(out[0].x == 7);
    CHECK(out[0].y == 0);
    CHECK(out[0].z == doctest::Approx(5));
    CHECK(out[1].x == 7);
    CHECK(out[1].y == 1);
    CHECK(out[2].x == 8);
    CHECK(out[2].z == doctest::Approx(4));
    CHECK(out[3].x == 9);
    CHECK(out[3].z == doctest::Approx(9));
    CHECK(out[4].x == -1);

    // Another frame: the first has moved nearer, the rest is gone.
    all.resize(1);
    all[0].transform[11] = 2;
    all[0].id = 1;
    out = trace(all, false);
    CHECK(out[0].x == 1);
    CHECK(out[0].z == doctest::Approx(3));
    CHECK(out[2].x == -1);
    CHECK(trace({}, false)[0].x == -1); // an empty one is fine

    for (const auto h : {square, again, scene}) d.destroy(h);
    for (const auto b : {vertices, order, loose, from, hits, back}) d.destroy(b);
    d.waitIdle();
}
