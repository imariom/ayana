#include "Scene3D.h"

#include "ayana/core/Log.h"
#include "ayana/core/Profile.h"

#include <ayana/shaders/grid.h>
#include <ayana/shaders/mesh_pbr.h>
#include <ayana/shaders/sky.h>

#include <algorithm>
#include <functional>
#include <optional>
#include <tuple>

namespace ayana::render {

using namespace math;

namespace {
// Mirrors ObjectData in shaders/common.slang.
struct alignas(16) ObjectInstance {
    mat4 model, normalMatrix;
    vec4 baseColor, material, emissive, uvScale;
};
static_assert(sizeof(ObjectInstance) == 192);

bool mirrored(const mat4& m) { return dot(cross(m.cols[0].xyz(), m.cols[1].xyz()), m.cols[2].xyz()) < 0.0f; }

ObjectInstance objectOf(const DrawItem& item) {
    const float side = mirrored(item.model) ? 1.0f : 0.0f;
    ObjectInstance o{item.model, transpose(inverse(item.model)), vec4(item.material.baseColor, 1.0f),
                     vec4(item.material.metallic, item.material.roughness, 0, side), {}, vec4(1, 1, 0, 0)};
    if (!item.gpuMaterial) return o;
    const MaterialAsset& m = item.gpuMaterial->asset;
    o.baseColor = vec4(m.baseColor * item.tint, m.blend == MaterialBlend::Opaque ? 1.0f : m.opacity);
    o.material = vec4(m.metallic, m.roughness, m.normalStrength, side);
    o.emissive = vec4(m.emissive * m.emissiveStrength, m.cutoff);
    o.uvScale = vec4(m.tiling.x, m.tiling.y, m.occlusionStrength, 0);
    return o;
}
} // namespace

Scene3D::Scene3D(Context& ctx, Sprites& sprites) : m_ctx(ctx), m_sprites(sprites) {
    using rhi::ShaderStage;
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

    using rhi::DescriptorType;
    const rhi::DescriptorBinding maps[] = {{0, DescriptorType::SampledTexture, ShaderStage::Fragment},
                                           {1, DescriptorType::SampledTexture, ShaderStage::Fragment},
                                           {2, DescriptorType::SampledTexture, ShaderStage::Fragment},
                                           {3, DescriptorType::SampledTexture, ShaderStage::Fragment},
                                           {4, DescriptorType::SampledTexture, ShaderStage::Fragment},
                                           {5, DescriptorType::Sampler, ShaderStage::Fragment}};
    m_mapsLayout = ctx.device.createDescriptorSetLayout({maps});
    m_mapSampler = ctx.device.createSampler({.maxAnisotropy = 8}); // repeats, between mip levels too
    const std::array<u8, 4> flat = {128, 128, 255, 255};
    m_flat = ctx.device.createTexture({.width = 1,
                                       .height = 1,
                                       .format = rhi::Format::RGBA8Unorm,
                                       .usage = rhi::TextureUsage::Sampled,
                                       .initialData = flat.data(),
                                       .debugName = "FlatNormal"});
    pipelineFor({}); // what most meshes use; the others when they're first drawn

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
    for (const auto& [key, set] : m_textureSets) m_ctx.device.destroy(set);
    m_ctx.device.destroy(m_flat);
    m_ctx.device.destroy(m_mapSampler);
    m_ctx.device.destroy(m_mapsLayout);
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
    fu.cameraPos = vec4(camera.position, camera.orthoHeight > 0.0f ? 1.0f : 0.0f);
    fu.lightDir = vec4(normalize(world.sun.direction), world.sun.intensity);
    fu.lightColor = vec4(world.sun.color, 1.0f);
    fu.skyColor = vec4(world.skyAmbient, 1.0f);
    fu.groundColor = vec4(world.groundAmbient, 1.0f);
    fu.params = vec4(world.time, width, height, 1.0f);
    const u32 frame = m_ctx.uniforms(fu);
    sortMeshes(world, camera, Frustum(fu.viewProj));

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
        // One entry per object, which its draw finds by its instance number (D-227).
        auto count = static_cast<u32>(m_solid.size() + m_blended.size());
        void* cpu = nullptr;
        const u32 first = count > 0 ? m_ctx.allocFrom(m_objects, count, cpu) : 0;
        if (count < m_solid.size() + m_blended.size() && !m_warnedObjects) {
            log::warn("Too many meshes in view: drawing {} of {}", count, m_solid.size() + m_blended.size());
            m_warnedObjects = true;
        }
        const u32 solid = std::min(count, static_cast<u32>(m_solid.size()));
        auto* objects = static_cast<ObjectInstance*>(cpu);
        for (u32 i = 0; i < count; ++i) objects[i] = objectOf(*(i < solid ? m_solid[i] : m_blended[i - solid]).item);
        drawMeshes(cmd, std::span(m_solid).first(solid), first, frame);
        if (!world.sprites.empty())
            m_sprites.draw(cmd, world.sprites, world.chunks, {viewProj, m_sprites.in3D, m_ctx.whiteSet, scene.width, scene.height});
        drawMeshes(cmd, std::span(m_blended).first(count - solid), first + solid, frame); // over everything solid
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

Scene3D::PipelineKey Scene3D::keyOf(const DrawItem& item, const GpuMesh& mesh) {
    PipelineKey key{.mirrored = mirrored(item.model)};
    if (!item.gpuMaterial) return key;
    const GpuMaterial& m = *item.gpuMaterial;
    key.blend = m.asset.blend;
    key.doubleSided = m.asset.doubleSided;
    key.normalMapped = m.normal && has(mesh.streams(), VertexStreams::Tangents); // without tangents it can't be read
    key.textured = key.normalMapped || m.baseColor || m.metallicRoughness || m.emissive || m.occlusion || key.blend == MaterialBlend::Cutout;
    return key;
}

rhi::PipelineHandle Scene3D::pipelineFor(PipelineKey key) {
    const auto [it, isNew] = m_meshes.try_emplace(key.value());
    if (!isNew) return it->second;
    AYANA_PROFILE_SCOPE_IN(Render, "Make a pipeline");
    const auto shader = [&](rhi::ShaderStage stage, std::string_view entry) {
        return m_ctx.shader(shaders::mesh_pbr::metalCode(), shaders::mesh_pbr::spirvCode(), stage, entry, entry);
    };
    const bool cutout = key.blend == MaterialBlend::Cutout;
    const VertexInput input = vertexInput(key.streams());
    const rhi::DescriptorSetLayoutHandle layouts[] = {m_ctx.ringLayout, m_mapsLayout};
    const rhi::BlendState mixed[] = {{.enable = true}};
    const rhi::BlendState added[] = {{.enable = true,
                                      .srcColor = rhi::BlendFactor::SrcAlpha,
                                      .dstColor = rhi::BlendFactor::One,
                                      .srcAlpha = rhi::BlendFactor::Zero,
                                      .dstAlpha = rhi::BlendFactor::One}};
    rhi::GraphicsPipelineDesc desc{
        .vertexShader = shader(rhi::ShaderStage::Vertex, key.normalMapped ? "vsMapped" : "vsMain"),
        .fragmentShader = shader(rhi::ShaderStage::Fragment, key.normalMapped ? (cutout ? "fsMappedCutout" : "fsMapped")
                                                             : key.textured   ? (cutout ? "fsTexturedCutout" : "fsTextured")
                                                                              : "fsMain"),
        .vertexAttributes = input.attributes,
        .vertexBuffers = input.buffers,
        .setLayouts = std::span(layouts).first(key.textured ? 2 : 1),
        .cullMode = key.doubleSided ? rhi::CullMode::None : key.mirrored ? rhi::CullMode::Front : rhi::CullMode::Back,
        .depth = {true, !key.blended(), rhi::CompareOp::Greater},
        .colorFormats = kHdrFormats,
        .depthFormat = kDepthFormat,
        .debugName = "MeshPBR"};
    if (key.blend == MaterialBlend::Transparent) desc.blend = mixed;
    if (key.blend == MaterialBlend::Additive) desc.blend = added;
    return it->second = m_ctx.pipeline(desc);
}

u32 Scene3D::texturesOf(const GpuMaterial& m) {
    const auto [known, isNew] = m_materialSets.try_emplace(&m);
    if (!isNew) return known->second;
    const auto or_ = [](rhi::TextureHandle t, rhi::TextureHandle other) { return t ? t : other; };
    const TextureSetKey key{or_(m.baseColor, m_ctx.white), or_(m.metallicRoughness, m_ctx.white), or_(m.normal, m_flat),
                            or_(m.emissive, m_ctx.white), or_(m.occlusion, m_ctx.white)};
    const auto [at, isNewSet] = m_textureSetAt.try_emplace(key, static_cast<u32>(m_textureSets.size()));
    known->second = at->second;
    if (!isNewSet) return at->second;
    const rhi::DescriptorSetHandle set = m_ctx.device.createDescriptorSet(m_mapsLayout);
    const rhi::DescriptorWrite writes[] = {{.binding = 0, .texture = key[0]},
                                           {.binding = 1, .texture = key[1]},
                                           {.binding = 2, .texture = key[2]},
                                           {.binding = 3, .texture = key[3]},
                                           {.binding = 4, .texture = key[4]},
                                           {.binding = 5, .sampler = m_mapSampler}};
    m_ctx.device.updateDescriptorSet(set, writes);
    m_textureSets.emplace_back(key, set);
    return at->second;
}

void Scene3D::releaseStaleTextureSets() {
    const usize before = m_textureSets.size();
    std::erase_if(m_textureSets, [&](const auto& entry) { // a reloaded texture's
        if (std::ranges::all_of(entry.first, [&](rhi::TextureHandle t) { return m_ctx.device.textureDesc(t) != nullptr; })) return false;
        m_ctx.device.destroy(entry.second);
        return true;
    });
    if (m_textureSets.size() == before) return;
    m_textureSetAt.clear();
    for (usize i = 0; i < m_textureSets.size(); ++i) m_textureSetAt.emplace(m_textureSets[i].first, static_cast<u32>(i));
}

void Scene3D::sortMeshes(const RenderWorld& world, const Camera& camera, const Frustum& view) {
    AYANA_PROFILE_SCOPE_IN(Render, "Sort the meshes");
    m_solid.clear();
    m_blended.clear();
    m_materialSets.clear();
    releaseStaleTextureSets();
    for (const DrawItem& item : world.draws) {
        const GpuMesh* gm = item.gpuMesh ? item.gpuMesh : mesh(item.mesh);
        if (!gm) continue;
        if (!view.sees(item.model, gm->boundsMin, gm->boundsMax)) {
            ++m_ctx.stats.meshesOutside;
            continue;
        }
        Drawn d{&item, gm, keyOf(item, *gm)};
        if (d.key.textured) d.textures = texturesOf(*item.gpuMaterial);
        const vec3 away = item.model.cols[3].xyz() - camera.position;
        d.distance = camera.orthoHeight > 0.0f ? dot(away, camera.forward()) : length(away);
        (d.key.blended() ? m_blended : m_solid).push_back(d);
    }
    // Solid ones with their likes, which are then drawn together; blended ones from the furthest to the nearest, so they mix right.
    std::ranges::stable_sort(m_solid, {}, [](const Drawn& d) { return std::tuple(d.key.value(), d.textures, d.mesh->vertexBuffer.index); });
    std::ranges::stable_sort(m_blended, std::greater{}, &Drawn::distance);
}

void Scene3D::drawMeshes(rhi::CommandList& cmd, std::span<const Drawn> meshes, u32 firstObject, u32 frame) {
    const u32 offsets[1] = {frame};
    std::optional<u32> bound, textures;
    for (usize i = 0; i < meshes.size();) {
        const Drawn& d = meshes[i];
        usize end = i + 1;
        while (end < meshes.size() && meshes[end].alike(d)) ++end;
        const auto count = static_cast<u32>(end - i);
        if (bound != d.key.value()) {
            bound = d.key.value();
            textures.reset();
            cmd.setPipeline(pipelineFor(d.key));
            cmd.bindDescriptorSet(0, m_objects.set, offsets);
        }
        if (d.key.textured && textures != d.textures) {
            textures = d.textures;
            cmd.bindDescriptorSet(1, m_textureSets[d.textures].second);
        }
        bindVertices(cmd, *d.mesh, d.key.streams());
        cmd.setIndexBuffer(d.mesh->indexBuffer, d.mesh->indexType);
        cmd.drawIndexed(d.mesh->indexCount, count, 0, 0, firstObject + static_cast<u32>(i)); // each finds its own data by its number
        ++m_ctx.stats.drawCalls;
        m_ctx.stats.meshes += count;
        m_ctx.stats.triangles += d.mesh->indexCount / 3 * count;
        i = end;
    }
}

} // namespace ayana::render
