#include "Scene3D.h"

#include "ayana/core/Log.h"

#include <ayana/shaders/grid.h>
#include <ayana/shaders/mesh_pbr.h>
#include <ayana/shaders/sky.h>

namespace ayana::render {

using namespace math;

namespace {
// Mirrors ObjectData in shaders/common.slang.
struct alignas(16) ObjectInstance {
    mat4 model, normalMatrix;
    vec4 baseColor, material;
};
static_assert(sizeof(ObjectInstance) == 160);
} // namespace

Scene3D::Scene3D(Context& ctx, Sprites& sprites) : m_ctx(ctx), m_sprites(sprites) {
    using rhi::ShaderStage;
    const auto meshVs = ctx.shader(shaders::mesh_pbr::metalCode(), shaders::mesh_pbr::spirvCode(), ShaderStage::Vertex, "vsMain", "mesh_pbr.vs");
    const auto meshFs = ctx.shader(shaders::mesh_pbr::metalCode(), shaders::mesh_pbr::spirvCode(), ShaderStage::Fragment, "fsMain", "mesh_pbr.fs");
    const auto skyVs = ctx.shader(shaders::sky::metalCode(), shaders::sky::spirvCode(), ShaderStage::Vertex, "vsMain", "sky.vs");
    const auto skyFs = ctx.shader(shaders::sky::metalCode(), shaders::sky::spirvCode(), ShaderStage::Fragment, "fsMain", "sky.fs");
    const auto gridVs = ctx.shader(shaders::grid::metalCode(), shaders::grid::spirvCode(), ShaderStage::Vertex, "vsMain", "grid.vs");
    const auto gridFs = ctx.shader(shaders::grid::metalCode(), shaders::grid::spirvCode(), ShaderStage::Fragment, "fsMain", "grid.fs");

    const rhi::DescriptorSetLayoutHandle frameLayouts[] = {ctx.uniformLayout};
    m_sky = ctx.pipeline({.vertexShader = skyVs,
                          .fragmentShader = skyFs,
                          .setLayouts = frameLayouts,
                          .cullMode = rhi::CullMode::None,
                          .depth = {false, false, rhi::CompareOp::Always},
                          .colorFormats = kHdrFormats,
                          .depthFormat = kDepthFormat,
                          .debugName = "Sky"});

    const rhi::VertexAttribute attributes[] = {
        {0, 0, rhi::Format::RGB32Float, offsetof(Vertex, position)},
        {1, 0, rhi::Format::RGB32Float, offsetof(Vertex, normal)},
        {2, 0, rhi::Format::RG32Float, offsetof(Vertex, uv)},
    };
    const rhi::VertexBufferLayout buffers[] = {{sizeof(Vertex), false}};
    const rhi::DescriptorSetLayoutHandle meshLayouts[] = {ctx.ringLayout};
    m_meshes = ctx.pipeline({.vertexShader = meshVs,
                             .fragmentShader = meshFs,
                             .vertexAttributes = attributes,
                             .vertexBuffers = buffers,
                             .setLayouts = meshLayouts,
                             .cullMode = rhi::CullMode::Back,
                             .depth = {true, true, rhi::CompareOp::Greater},
                             .colorFormats = kHdrFormats,
                             .depthFormat = kDepthFormat,
                             .debugName = "MeshPBR"});

    const rhi::BlendState alphaBlend[] = {{.enable = true}};
    m_grid = ctx.pipeline({.vertexShader = gridVs,
                           .fragmentShader = gridFs,
                           .setLayouts = frameLayouts,
                           .cullMode = rhi::CullMode::None,
                           .depth = {true, false, rhi::CompareOp::GreaterEqual},
                           .colorFormats = kHdrFormats,
                           .blend = alphaBlend,
                           .depthFormat = kDepthFormat,
                           .debugName = "Grid"});

    m_frameSet = ctx.uniformSet(sizeof(FrameUniforms));
    m_objects = {.what = "meshes", .stride = sizeof(ObjectInstance), .perFrame = 1024, .maxPerFrame = 1u << 18,
                 .uniformRange = sizeof(FrameUniforms)};
    ctx.createRing(m_objects, m_objects.perFrame);
    m_cube = uploadMesh(ctx.device, makeCube(0.5f), "Cube");
    m_sphere = uploadMesh(ctx.device, makeSphere(0.5f), "Sphere");
}

Scene3D::~Scene3D() {
    destroyMesh(m_ctx.device, m_cube);
    destroyMesh(m_ctx.device, m_sphere);
    m_ctx.destroyRing(m_objects);
    m_ctx.device.destroy(m_frameSet);
}

const GpuMesh* Scene3D::mesh(MeshId id) const {
    switch (id) {
    case MeshId::Cube: return &m_cube;
    case MeshId::Sphere: return &m_sphere;
    default: return nullptr;
    }
}

void Scene3D::add(PassList& passes, const RenderWorld& world, const Camera& camera, const SceneTarget& scene, Bloom& bloom) {
    const auto width = static_cast<float>(scene.width), height = static_cast<float>(scene.height);
    FrameUniforms fu;
    fu.view = camera.view();
    fu.proj = camera.projection(width / height);
    fu.viewProj = fu.proj * fu.view;
    fu.invViewProj = inverse(fu.viewProj);
    fu.cameraPos = vec4(camera.position, 1.0f);
    fu.lightDir = vec4(normalize(world.sun.direction), world.sun.intensity);
    fu.lightColor = vec4(world.sun.color, 1.0f);
    fu.skyColor = vec4(world.skyAmbient, 1.0f);
    fu.groundColor = vec4(world.groundAmbient, 1.0f);
    fu.params = vec4(world.time, width, height, 1.0f);
    const u32 frame = m_ctx.uniforms(fu);

    const bool blooms = world.bloomStrength3D > 0.0f;
    const bool gridAfter = blooms && world.drawGrid;
    passes.add({.name = "SceneHDR",
                .color = {scene.hdr, rhi::LoadOp::Clear, rhi::StoreOp::Store,
                          {world.clearColor.x, world.clearColor.y, world.clearColor.z, 1}},
                .depth = {scene.depth, rhi::LoadOp::Clear, gridAfter ? rhi::StoreOp::Store : rhi::StoreOp::DontCare},
                .width = scene.width,
                .height = scene.height,
                .record = [this, &world, &scene, frame, gridAfter, viewProj = fu.viewProj](rhi::CommandList& cmd) {
        if (world.drawSky) fullscreen(cmd, m_sky, frame);
        drawMeshes(cmd, world, frame);
        if (!world.sprites.empty())
            m_sprites.draw(cmd, world.sprites, world.chunks, {viewProj, m_sprites.in3D, m_ctx.whiteSet, scene.width, scene.height});
        if (world.drawGrid && !gridAfter) fullscreen(cmd, m_grid, frame);
    }});
    if (!blooms) return;

    // Bloom comes before the grid, so editor lines don't glow. The scene still hides them.
    bloom.add(passes, scene, world.bloomStrength3D, world.bloomSpread3D);
    if (gridAfter)
        passes.add({.name = "Overlay3D",
                    .color = {scene.hdr, rhi::LoadOp::Load},
                    .depth = {scene.depth, rhi::LoadOp::Load},
                    .width = scene.width,
                    .height = scene.height,
                    .record = [this, frame](rhi::CommandList& cmd) { fullscreen(cmd, m_grid, frame); }});
}

void Scene3D::fullscreen(rhi::CommandList& cmd, rhi::PipelineHandle pipeline, u32 frame) {
    const u32 offsets[1] = {frame};
    cmd.setPipeline(pipeline);
    cmd.bindDescriptorSet(0, m_frameSet, offsets);
    cmd.draw(3);
    ++m_ctx.stats.drawCalls;
}

void Scene3D::drawMeshes(rhi::CommandList& cmd, const RenderWorld& world, u32 frame) {
    // One entry per object, which its draw finds by its instance number (D-227).
    auto count = static_cast<u32>(world.draws.size());
    if (count == 0) return;
    void* cpu = nullptr;
    const u32 first = m_ctx.allocFrom(m_objects, count, cpu);
    if (count < world.draws.size() && !m_warnedObjects) {
        log::warn("Too many meshes in view: drawing {} of {}", count, world.draws.size());
        m_warnedObjects = true;
    }
    if (count == 0) return;
    const u32 offsets[1] = {frame};
    cmd.setPipeline(m_meshes);
    cmd.bindDescriptorSet(0, m_objects.set, offsets);
    auto* objects = static_cast<ObjectInstance*>(cpu);
    for (u32 i = 0; i < count; ++i) {
        const DrawItem& item = world.draws[i];
        const GpuMesh* gm = item.gpuMesh ? item.gpuMesh : mesh(item.mesh);
        if (!gm) continue;
        objects[i] = {item.model, transpose(inverse(item.model)), vec4(item.material.baseColor, 1.0f),
                      vec4(item.material.metallic, item.material.roughness, 0, 0)};
        cmd.setVertexBuffer(0, gm->vertexBuffer);
        cmd.setIndexBuffer(gm->indexBuffer, gm->indexType);
        cmd.drawIndexed(gm->indexCount, 1, 0, 0, first + i);
        ++m_ctx.stats.drawCalls;
        m_ctx.stats.triangles += gm->indexCount / 3;
    }
}

} // namespace ayana::render
