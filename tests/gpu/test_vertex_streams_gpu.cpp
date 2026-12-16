// The streams of a mesh (TODO 0.8, D-237), read by a shader on every backend.
#include <ayana/render/Mesh.h>
#include <ayana/rhi/Device.h>
#include <ayana/shaders/vertex_streams.h>
#include <doctest/doctest.h>

#include <array>
#include <cmath>
#include <vector>

using namespace ayana;
using render::VertexStreams;

TEST_CASE("vertex streams: a shader reads each one that a mesh has") {
    const rhi::BackendInfo* backend = rhi::findBackend();
    REQUIRE(backend);
    const auto device = rhi::createDevice(*backend);
    REQUIRE(device);
    rhi::Device& d = *device;

    // One triangle over the whole target, the same values at each corner.
    std::vector<render::Vertex> vertices;
    for (const math::vec3 p : {math::vec3{-1, -1, 0.25f}, {3, -1, 0.25f}, {-1, 3, 0.25f}}) vertices.push_back({p, {0.1f, 0.2f, 0.3f}, {0.4f, 0.6f}});
    const std::vector<u32> indices = {0, 1, 2};
    const std::vector<math::vec4> tangents(3, {0.5f, 0.6f, 0.7f, 0.8f});
    const std::vector<assets::SkinVertex> skin(3, {{100, 300, 500, 900}, {6554, 13107, 19661, 26213}});
    render::GpuMesh mesh = render::uploadMesh(d, vertices, indices, "streams", tangents, skin);
    const VertexStreams all = VertexStreams::Tangents | VertexStreams::Skin;
    CHECK(mesh.streams() == all);
    render::GpuMesh plain = render::uploadMesh(d, vertices, indices, "plain");
    CHECK(plain.streams() == VertexStreams::None);
    CHECK(render::vertexInput(VertexStreams::Skin).buffers.size() == 2); // the ones that aren't there take no slot

    using rhi::ShaderStage;
    const auto vs = d.createShader(rhi::shaderDesc(d, shaders::vertex_streams::metalCode(), shaders::vertex_streams::spirvCode(), ShaderStage::Vertex, "vsMain", "streams.vs"));
    const auto fs = d.createShader(rhi::shaderDesc(d, shaders::vertex_streams::metalCode(), shaders::vertex_streams::spirvCode(), ShaderStage::Fragment, "fsMain", "streams.fs"));
    const render::VertexInput input = render::vertexInput(all);
    const rhi::Format formats[] = {rhi::Format::RGBA8Unorm};
    const auto pipeline = d.createGraphicsPipeline({.vertexShader = vs,
                                                    .fragmentShader = fs,
                                                    .vertexAttributes = input.attributes,
                                                    .vertexBuffers = input.buffers,
                                                    .cullMode = rhi::CullMode::None,
                                                    .colorFormats = formats,
                                                    .debugName = "streams"});
    REQUIRE(pipeline);
    const auto target = d.createTexture({.width = 6, .height = 1, .format = rhi::Format::RGBA8Unorm, .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::CopySrc});
    const auto readback = d.createBuffer({.size = 24, .usage = rhi::BufferUsage::CopyDst, .memory = rhi::MemoryType::Readback});
    d.beginFrame();
    rhi::CommandList* cmd = d.beginCommandList();
    const rhi::TextureBarrier toTarget[] = {{target, rhi::ResourceState::Undefined, rhi::ResourceState::RenderTarget}};
    cmd->barrier(toTarget);
    const rhi::ColorAttachment color{target, rhi::LoadOp::Clear};
    cmd->beginRenderPass({.colors = {&color, 1}, .depth = {}, .debugName = "streams"});
    cmd->setPipeline(pipeline);
    render::bindVertices(*cmd, mesh, all);
    cmd->setIndexBuffer(mesh.indexBuffer, mesh.indexType);
    cmd->drawIndexed(mesh.indexCount);
    cmd->endRenderPass();
    cmd->copyTextureToBuffer(target, readback, 0);
    d.submit(cmd);
    d.endFrame();
    d.waitIdle();

    const std::array<std::array<float, 4>, 6> want = {{{0.25f, 0, 0, 1}, {0.1f, 0.2f, 0.3f, 1}, {0.4f, 0.6f, 0, 1}, {0.5f, 0.6f, 0.7f, 0.8f}, {0.1f, 0.3f, 0.5f, 0.9f}, {0.1f, 0.2f, 0.3f, 0.4f}}};
    const auto* got = static_cast<const u8*>(d.mappedPointer(readback));
    for (usize column = 0; column < 6; ++column)
        for (usize c = 0; c < 4; ++c) {
            INFO("stream ", column, ", component ", c);
            CHECK(std::abs(static_cast<float>(got[column * 4 + c]) - want[column][c] * 255.0f) <= 1.0f);
        }
    d.destroy(readback);
    d.destroy(target);
    d.destroy(pipeline);
    d.destroy(vs);
    d.destroy(fs);
    render::destroyMesh(d, mesh);
    render::destroyMesh(d, plain);
    CHECK_FALSE(mesh.tangentBuffer);
}
