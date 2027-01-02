#include "Scene3D.h"

#include "ayana/core/JobSystem.h"
#include "ayana/core/Log.h"
#include "ayana/core/Profile.h"
#include "ayana/render/ClothMesh.h"
#include "ayana/render/SkyCache.h"

#include <ayana/shaders/grid.h>
#include <ayana/shaders/line.h>
#include <ayana/shaders/mesh_motion.h>
#include <ayana/shaders/mesh_pbr.h>
#include <ayana/shaders/mesh_rich.h>
#include <ayana/shaders/mesh_pbr_rays.h>
#include <ayana/shaders/mesh_rich_rays.h>
#include <ayana/shaders/mesh_shadow.h>
#include <ayana/shaders/sky.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <limits>
#include <optional>

namespace ayana::render {

using namespace math;

namespace {
// Mirrors LocalLight in shaders/mesh_pbr.slang.
struct alignas(16) LightInstance {
    vec4 position, color, direction, shadow, more;
};
// Mirrors Line in shaders/line.slang.
struct alignas(16) LineInstance {
    vec4 a, b, color;
};
constexpr u32 kFarLights = 32;    // lights out of the view that rays see at work, at most
constexpr u32 kTracedLights = 96; // and in all: rays ask every one of them
static_assert(LightGrid::kTilesX == 16 && LightGrid::kTilesY == 9 && LightGrid::kSlices == 24, "as in mesh_pbr.slang");

bool casts(const DrawItem& item) { // what's see-through doesn't
    return item.castsShadow && (!item.gpuMaterial || item.gpuMaterial->asset.blend == MaterialBlend::Opaque || item.gpuMaterial->asset.blend == MaterialBlend::Cutout);
}

bool mirrored(const mat4& m) { return dot(cross(m.cols[0].xyz(), m.cols[1].xyz()), m.cols[2].xyz()) < 0.0f; }

// Whether the project's shader gives it another shape or holes (D-457): then its shadow and the early pass are drawn with it too.
bool reshaped(const DrawItem& item, MaterialBlend blend) { return item.gpuMaterial->shader->asset.vertex || blend == MaterialBlend::Cutout; }

ObjectInstance objectOf(const DrawItem& item, bool shadow, u32 firstJoint, const ObjectBefore& before) {
    const float side = mirrored(item.model) ? 1.0f : 0.0f;
    ObjectInstance o{item.model, shadow ? mat4{} : transpose(inverse(item.model)), // a shadow has no use for normals
                     vec4(item.material.baseColor, 1.0f),
                     vec4(item.material.metallic, item.material.roughness, 0, side), {}, vec4(1, 1, 0, 0)};
    if (item.firstJoint >= 0) o.joints[0] = firstJoint + static_cast<u32>(item.firstJoint);
    // A part of the texture (a lit sprite's frame, D-280): uv * size + where it starts.
    o.joints[2] = std::bit_cast<u32>(item.uvRect.x);
    o.joints[3] = std::bit_cast<u32>(item.uvRect.y);
    const vec2 part{item.uvRect.z - item.uvRect.x, item.uvRect.w - item.uvRect.y};
    float plain = item.decals && item.firstJoint < 0 ? 0.0f : -1.0f; // whether it takes decals (D-360)
    if (const u32 own = std::min(item.decalCount, kMostOwnDecals); item.decals && item.firstJoint >= 0 && own > 0 && item.firstDecal + own <= Decals::kMaxDecals)
        plain = -16.0f - static_cast<float>(item.firstDecal * 128 + own * 2 + (side > 0.0f ? 1 : 0)); // its own (D-460): exact, far below 2^24
    o.uvScale = vec4(part.x, part.y, 0, plain);
    o.joints[1] = before.joints;
    o.before = before.model;
    if (!item.gpuMaterial) return o;
    if (item.gpuMaterial->bare) return o.emissive.w = item.gpuMaterial->asset.cutoff, o;
    if (item.spriteNormal) o.coat = vec4(item.normalRegion.x, item.normalRegion.y, item.normalRegion.z - item.normalRegion.x, item.normalRegion.w - item.normalRegion.y);
    const MaterialAsset& m = item.gpuMaterial->asset;
    o.baseColor = vec4(m.baseColor * item.tint, m.blend == MaterialBlend::Opaque ? 1.0f : m.opacity);
    o.material = vec4(m.metallic, m.roughness, m.normalStrength, side);
    o.emissive = vec4(m.emissive * m.emissiveStrength, m.cutoff);
    o.uvScale = vec4(m.tiling.x * part.x, m.tiling.y * part.y, m.occlusionStrength, m.blend == MaterialBlend::Additive ? 1.0f : plain);
    if (!item.spriteNormal) o.coat = m.rich() ? vec4(m.clearCoat, m.coatRoughness, m.lightThrough, m.throughDepth) : vec4{};
    o.sheen = vec4(m.sheen, m.sheenRoughness);
    o.through = vec4(m.throughColor, m.rainDrops);
    if (item.foam.x > 0.0f) { // water with foam: it gives off no light, so that's where the shader finds it
        o.uvScale.w = -3.0f;
        o.emissive = vec4(item.foam.x, item.foam.y, 0.0f, m.cutoff);
    }
    return o;
}
} // namespace

Scene3D::Scene3D(Context& ctx, Sprites& sprites) : m_ctx(ctx), m_sprites(sprites), m_custom(ctx.device), m_screen(ctx), m_reflections(ctx), m_mist(ctx), m_decals(ctx), m_tracks(ctx), m_rays(ctx), m_occlusion(ctx), m_lamplight(ctx), m_particles3D(ctx, m_lamplight.layout()), m_virtual(ctx), m_gi(ctx), m_fluid(ctx), m_hair(ctx, m_lamplight.layout()), m_foliage(ctx), m_weather(ctx) {
    using rhi::ShaderStage;
    const auto skyVs = ctx.shader(shaders::sky::codes(), ShaderStage::Vertex, "vsMain", "sky.vs");
    const auto skyFs = ctx.shader(shaders::sky::codes(), ShaderStage::Fragment, "fsMain", "sky.fs");
    const auto gridVs = ctx.shader(shaders::grid::codes(), ShaderStage::Vertex, "vsMain", "grid.vs");
    const auto gridFs = ctx.shader(shaders::grid::codes(), ShaderStage::Fragment, "fsMain", "grid.fs");

    const rhi::DescriptorSetLayoutHandle frameLayouts[] = {ctx.uniformLayout};
    const rhi::DescriptorSetLayoutHandle skyLayouts[] = {ctx.uniformLayout, ctx.textureLayout, ctx.textureLayout};
    for (const u32 samples : {1u, 4u})
        m_sky[samples / 4] = ctx.pipeline({.vertexShader = skyVs,
                          .fragmentShader = skyFs,
                          .setLayouts = skyLayouts,
                          .cullMode = rhi::CullMode::None,
                          .depth = {false, false, rhi::CompareOp::Always},
                          .colorFormats = kHdrFormats,
                          .depthFormat = kDepthFormat,
                          .sampleCount = samples,
                          .debugName = "Sky"});

    using rhi::DescriptorType;
    const rhi::DescriptorBinding maps[] = {{0, DescriptorType::SampledTexture, ShaderStage::Fragment},
                                           {1, DescriptorType::SampledTexture, ShaderStage::Fragment},
                                           {2, DescriptorType::SampledTexture, ShaderStage::Fragment},
                                           {3, DescriptorType::SampledTexture, ShaderStage::Fragment},
                                           {4, DescriptorType::SampledTexture, ShaderStage::Fragment},
                                           {5, DescriptorType::Sampler, ShaderStage::Fragment}};
    m_mapsLayout = ctx.device.createDescriptorSetLayout({maps});
    std::vector<rhi::DescriptorBinding> withCustom(std::begin(maps), std::end(maps));
    std::ranges::copy(Context::customBindings(), std::back_inserter(withCustom));
    m_customLayout = ctx.device.createDescriptorSetLayout({withCustom});
    m_mapSampler = ctx.device.createSampler({.maxAnisotropy = 8}); // repeats, between mip levels too
    const rhi::DescriptorBinding view[] = {{0, DescriptorType::SampledTexture, ShaderStage::Fragment},
                                           {1, DescriptorType::Sampler, ShaderStage::Fragment},
                                           {2, DescriptorType::StorageBuffer, ShaderStage::Fragment},
                                           {3, DescriptorType::StorageBuffer, ShaderStage::Fragment},
                                           {4, DescriptorType::SampledTexture, ShaderStage::Fragment},
                                           {5, DescriptorType::Sampler, ShaderStage::Fragment},
                                           {6, DescriptorType::SampledTexture, ShaderStage::Fragment},
                                           {7, DescriptorType::StorageBuffer, ShaderStage::Fragment},
                                           {8, DescriptorType::SampledTexture, ShaderStage::Fragment},
                                           {9, DescriptorType::StorageBuffer, ShaderStage::Fragment},
                                           {10, DescriptorType::StorageBuffer, ShaderStage::Fragment},
                                           {11, DescriptorType::SampledTexture, ShaderStage::Fragment},
                                           {12, DescriptorType::SampledTexture, ShaderStage::Fragment},
                                           {13, DescriptorType::SampledTexture, ShaderStage::Fragment},
                                           {14, DescriptorType::Sampler, ShaderStage::Fragment},
                                           {15, DescriptorType::SampledTexture, ShaderStage::Fragment},
                                           {16, DescriptorType::StorageBuffer, ShaderStage::Fragment},
                                           {17, DescriptorType::StorageBuffer, ShaderStage::Fragment},
                                           {18, DescriptorType::SampledTexture, ShaderStage::Fragment},
                                           {19, DescriptorType::SampledTexture, ShaderStage::Fragment},
                                           {20, DescriptorType::Acceleration, ShaderStage::Fragment}, // four only for RAYS (D-385)
                                           {21, DescriptorType::StorageBuffer, ShaderStage::Fragment},
                                           {22, DescriptorType::StorageBuffer, ShaderStage::Fragment},
                                           {23, DescriptorType::SampledTexture, ShaderStage::Fragment},
                                           {24, DescriptorType::SampledTexture, ShaderStage::Fragment}}; // D-445
    m_viewLayout = ctx.device.createDescriptorSetLayout({view});
    m_virtual.setLayouts(m_mapsLayout, m_viewLayout);
    m_foliage.setLayouts(m_mapsLayout, m_viewLayout);
    m_lights = {.what = "lights", .stride = sizeof(LightInstance), .perFrame = 64, .maxPerFrame = 1u << 14};
    m_lightCells = {.what = "light cells", .stride = sizeof(u32), .perFrame = 1u << 14, .maxPerFrame = 1u << 22};
    m_shadowViews = {.what = "shadow maps", .stride = sizeof(mat4), .perFrame = LocalShadows::kMaps * 4, .maxPerFrame = 1u << 12};
    ctx.createRing(m_shadowViews, m_shadowViews.perFrame);
    ctx.createRing(m_lights, m_lights.perFrame);
    ctx.createRing(m_lightCells, m_lightCells.perFrame);
    const auto clampTo = rhi::AddressMode::ClampToEdge;
    m_shadowSampler = ctx.device.createSampler({.mipFilter = rhi::Filter::Nearest, .addressU = clampTo, .addressV = clampTo,
                                                .addressW = clampTo, .compareEnable = true, .compare = rhi::CompareOp::GreaterEqual});
    m_noShadow = makeShadowMap(1, 1);
    m_skySampler = ctx.device.createSampler({.addressU = clampTo, .addressV = clampTo, .addressW = clampTo}); // between mip levels too
    const std::array<u16, 24> black{};
    m_noSky = ctx.device.createTexture({.type = rhi::TextureType::Cube, .layers = 6, .format = rhi::Format::RGBA16Float, .usage = rhi::TextureUsage::Sampled,
                                        .initialData = black.data(), .debugName = "NoSky"});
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

    const auto lineVs = ctx.shader(shaders::line::codes(), ShaderStage::Vertex, "vsMain", "line.vs");
    const auto lineFs = ctx.shader(shaders::line::codes(), ShaderStage::Fragment, "fsMain", "line.fs");
    for (const bool onTop : {false, true})
        (onTop ? m_lineOnTop : m_line) = ctx.pipeline({.vertexShader = lineVs,
                                                       .fragmentShader = lineFs,
                                                       .setLayouts = {&ctx.ringLayout, 1},
                                                       .cullMode = rhi::CullMode::None,
                                                       .depth = {!onTop, false, onTop ? rhi::CompareOp::Always : rhi::CompareOp::GreaterEqual},
                                                       .colorFormats = kHdrFormats,
                                                       .blend = alphaBlend,
                                                       .depthFormat = kDepthFormat,
                                                       .debugName = "Lines"});
    m_lines = {.what = "lines", .stride = sizeof(LineInstance), .perFrame = 1024, .maxPerFrame = 1u << 18, .uniformRange = sizeof(FrameUniforms)};
    ctx.createRing(m_lines, m_lines.perFrame);

    m_frameSet = ctx.uniformSet(sizeof(FrameUniforms));
    m_objects = {.what = "meshes", .stride = sizeof(ObjectInstance), .perFrame = 1024, .maxPerFrame = 1u << 18,
                 .uniformRange = sizeof(FrameUniforms)};
    ctx.createRing(m_objects, m_objects.perFrame);
    const rhi::DescriptorBinding posing[] = {{0, DescriptorType::StorageBuffer, ShaderStage::Vertex}};
    m_jointLayout = ctx.device.createDescriptorSetLayout({posing});
    m_far = std::make_unique<FarPictures>(ctx, m_mapsLayout, m_jointLayout, m_mapSampler);
    m_joints = {.what = "joints", .stride = sizeof(mat4), .perFrame = 1024, .maxPerFrame = 1u << 17};
    ctx.createRing(m_joints, m_joints.perFrame);
    for (const auto& [id, name] : kShapes) m_shapes[static_cast<usize>(id)] = uploadMesh(ctx.device, shapeOf(id), name);
    using rhi::Filter, rhi::AddressMode;
    m_spritePixelated = ctx.device.createSampler({.minFilter = Filter::Nearest, .magFilter = Filter::Nearest, .mipFilter = Filter::Nearest,
                                                  .addressU = AddressMode::ClampToEdge, .addressV = AddressMode::ClampToEdge, .addressW = AddressMode::ClampToEdge});
    m_spriteSmooth = ctx.device.createSampler({.addressU = AddressMode::ClampToEdge, .addressV = AddressMode::ClampToEdge, .addressW = AddressMode::ClampToEdge});
}

Scene3D::~Scene3D() {
    m_far.reset();
    for (const auto& [id, name] : kShapes) destroyMesh(m_ctx.device, m_shapes[static_cast<usize>(id)]);
    m_ctx.device.destroy(m_spritePixelated);
    m_ctx.device.destroy(m_spriteSmooth);
    for (const auto& [key, set] : m_textureSets) m_ctx.device.destroy(set);
    destroyShadowMap(m_shadowMap);
    destroyShadowMap(m_noShadow);
    destroyShadowMap(m_localMaps);
    m_ctx.device.destroy(m_shadowSampler);
    if (m_skySet) m_ctx.device.destroy(m_skySet);
    if (m_mistSet) m_ctx.device.destroy(m_mistSet);
    if (m_airSet) m_ctx.device.destroy(m_airSet);
    m_ctx.device.destroy(m_noSky);
    m_ctx.device.destroy(m_skySampler);
    m_ctx.device.destroy(m_viewLayout);
    m_ctx.device.destroy(m_flat);
    m_ctx.device.destroy(m_mapSampler);
    m_ctx.device.destroy(m_mapsLayout);
    m_ctx.device.destroy(m_customLayout);
    for (auto& [id, m] : m_clothMeshes) dropClothMesh(m);
    for (auto& [key, m] : m_shapeMeshes) destroyMesh(m_ctx.device, m.mesh);
    sweepMorphMeshes(true);
    m_ctx.destroyRing(m_objects);
    m_ctx.destroyRing(m_joints);
    if (m_jointSet) m_ctx.device.destroy(m_jointSet);
    m_ctx.device.destroy(m_jointLayout);
    m_ctx.destroyRing(m_shadowViews);
    m_ctx.destroyRing(m_lights);
    m_ctx.destroyRing(m_lightCells);
    m_ctx.destroyRing(m_lines);
    m_ctx.device.destroy(m_frameSet);
}

const GpuMesh* Scene3D::mesh(MeshId id) {
    if (id == MeshId::Rock) return m_virtual.rock();
    const auto i = static_cast<usize>(id);
    return i < m_shapes.size() && m_shapes[i].vertexBuffer ? &m_shapes[i] : nullptr;
}

void Scene3D::dropClothMesh(ClothBuffers& m) {
    rhi::Device& d = m_ctx.device;
    for (const ClothBuffers::Look& l : m.looks)
        if (l.indices) d.destroy(l.indices);
    for (const rhi::BufferHandle b : m.vertices)
        if (b) d.destroy(b);
    m = {};
}

Scene3D::ClothBuffers* Scene3D::clothMesh(const ClothDraw& c) {
    const ClothMesh* mesh = c.mesh.get();
    if (mesh ? mesh->indices.empty() || c.points.size() != mesh->rest.size() : c.columns < 2 || c.rows < 2 || c.points.size() != usize{c.columns} * c.rows) return nullptr;
    rhi::Device& d = m_ctx.device;
    ClothBuffers& m = m_clothMeshes[c.id];
    const usize vertices = mesh ? mesh->corners.size() : c.points.size();
    if (m.looks.empty() || (mesh ? m.revision != mesh->revision : m.revision != 0 || m.columns != c.columns || m.rows != c.rows)) { // new, torn, or another grid
        dropClothMesh(m);
        m.columns = c.columns;
        m.rows = c.rows;
        m.revision = mesh ? mesh->revision : 0;
        for (rhi::BufferHandle& b : m.vertices)
            b = d.createBuffer({.size = vertices * sizeof(Vertex), .usage = rhi::BufferUsage::Vertex | tracedUsage(d), .memory = rhi::MemoryType::Upload, .debugName = "ClothVertices"});
        const auto add = [&](std::span<const u32> indices) {
            ClothBuffers::Look& l = m.looks.emplace_back();
            l.indices = d.createBuffer({.size = indices.size_bytes(), .usage = rhi::BufferUsage::Index | tracedUsage(d), .memory = rhi::MemoryType::GpuOnly, .initialData = indices.data(), .debugName = "ClothIndices"});
            for (usize i = 0; i < l.frames.size(); ++i) {
                GpuMesh& f = l.frames[i];
                f.vertexBuffer = m.vertices[i];
                f.vertexCount = static_cast<u32>(vertices);
                f.moving = true;
                f.indexBuffer = l.indices;
                f.indexCount = static_cast<u32>(indices.size());
                f.indexType = rhi::IndexType::U32;
            }
        };
        if (mesh) {
            for (const ClothMesh::Look& l : mesh->looks) add(std::span(mesh->indices).subspan(l.first, l.count));
        } else {
            std::vector<u32> indices;
            for (u32 j = 0; j + 1 < c.rows; ++j)
                for (u32 i = 0; i + 1 < c.columns; ++i) {
                    const u32 a = j * c.columns + i, b = a + 1, e = a + c.columns, f = e + 1;
                    indices.insert(indices.end(), {a, e, b, b, e, f});
                }
            add(indices);
        }
    }
    for (usize i = 0; i < m.looks.size(); ++i) {
        GpuMaterial& look = m.looks[i].material;
        look = i < c.looks.size() && c.looks[i] ? *c.looks[i] : GpuMaterial{};
        look.asset.doubleSided = true;
        if (i < c.looks.size() && c.looks[i]) continue;
        look.asset.baseColor = c.material.baseColor;
        look.asset.metallic = c.material.metallic;
        look.asset.roughness = c.material.roughness;
        look.asset.blend = c.opacity < 1.0f ? MaterialBlend::Transparent : MaterialBlend::Opaque; // water (D-294)
        look.asset.opacity = std::clamp(c.opacity, 0.0f, 1.0f);
    }
    if (m.written != d.frameNumber()) { // once a frame, however many views
        m.written = d.frameNumber();
        auto* out = static_cast<Vertex*>(d.mappedPointer(m.vertices[d.frameIndex()]));
        if (!out) return nullptr;
        vec3 low{1e30f}, high{-1e30f};
        if (mesh) { // normals from the triangles around, as large as they are
            m.normals.assign(mesh->smooths, vec3{});
            for (usize i = 0; i + 2 < mesh->indices.size(); i += 3) {
                const ClothMesh::Corner &a = mesh->corners[mesh->indices[i]], &b = mesh->corners[mesh->indices[i + 1]], &e = mesh->corners[mesh->indices[i + 2]];
                const vec3 n = math::cross(c.points[b.point] - c.points[a.point], c.points[e.point] - c.points[a.point]);
                for (const u32 k : {a.smooth, b.smooth, e.smooth}) m.normals[k] += n;
            }
            for (usize i = 0; i < vertices; ++i) {
                const ClothMesh::Corner& at = mesh->corners[i];
                const vec3 p = c.points[at.point], n = m.normals[at.smooth];
                const float length = math::length(n);
                out[i] = {p, length > 1e-12f ? n / length : vec3{0, 0, 1}, at.uv};
                low = math::min(low, p);
                high = math::max(high, p);
            }
        } else {
            const bool foams = c.foamAt.size() == c.points.size();
            const auto at = [&](i64 i, i64 j) {
                i = std::clamp<i64>(i, 0, c.columns - 1);
                j = std::clamp<i64>(j, 0, c.rows - 1);
                return c.points[static_cast<usize>(j * c.columns + i)];
            };
            for (u32 j = 0; j < c.rows; ++j)
                for (u32 i = 0; i < c.columns; ++i) {
                    const vec3 p = at(i, j);
                    // Its normal from the points around it: down the rows crossed with across the columns faces +Z at rest.
                    const vec3 across = at(i + 1, j) - at(i64{i} - 1, j), down = at(i, j + 1) - at(i, i64{j} - 1);
                    const vec3 n = math::cross(down, across);
                    const float length = math::length(n);
                    out[j * c.columns + i] = {p, length > 1e-8f ? n / length : vec3{0, 0, 1},
                                              foams ? c.foamAt[usize{j} * c.columns + i] : vec2{static_cast<float>(i) / static_cast<float>(c.columns - 1), static_cast<float>(j) / static_cast<float>(c.rows - 1)}};
                    low = math::min(low, p);
                    high = math::max(high, p);
                }
        }
        for (ClothBuffers::Look& l : m.looks) {
            l.frames[d.frameIndex()].boundsMin = low;
            l.frames[d.frameIndex()].boundsMax = high;
        }
    }
    return &m;
}

void Scene3D::sweepMorphMeshes(bool all) {
    for (auto it = m_morphMeshes.begin(); it != m_morphMeshes.end();) {
        if (!all && m_ctx.device.frameNumber() - it->second.used < 120) {
            ++it;
            continue;
        }
        for (const rhi::BufferHandle b : it->second.buffers)
            if (b) m_ctx.device.destroy(b);
        it = m_morphMeshes.erase(it);
    }
}

Scene3D::MorphMesh* Scene3D::morphMesh(const DrawItem& item, std::span<const float> shapes) {
    rhi::Device& d = m_ctx.device;
    MorphMesh& m = m_morphMeshes[{item.id, item.morph.get()}];
    m.from = item.morph;
    m.used = d.frameNumber();
    if (m.written != m.used && (m.written == ~0ull || !std::ranges::equal(m.shapes, shapes))) { // once a frame, however many views
        const u32 next = m.written == ~0ull ? 0 : (m.latest + 1) % static_cast<u32>(m.buffers.size());
        rhi::BufferHandle& buffer = m.buffers[next];
        const bool isNew = !buffer;
        const usize bytes = m.from->vertices.size() * sizeof(Vertex);
        if (isNew) buffer = d.createBuffer({.size = bytes, .usage = rhi::BufferUsage::Vertex | tracedUsage(d), .memory = rhi::MemoryType::Upload, .debugName = "MorphVertices"});
        auto* out = buffer ? static_cast<Vertex*>(d.mappedPointer(buffer)) : nullptr;
        if (!out) return nullptr;
        m_morphWrites.push_back({&m, out, isNew});
        m.shapes.assign(shapes.begin(), shapes.end());
        m.latest = next;
        m.written = m.used;
    }
    return &m;
}

void Scene3D::showMorphs(const RenderWorld& world) {
    std::vector<std::pair<DrawItem*, MorphMesh*>> changed;
    m_morphWrites.clear();
    for (DrawItem& d : m_resolved)
        if (d.morph && d.gpuMesh && d.id != 0 && usize{d.firstShape} + d.shapeCount <= world.shapes.size())
            if (MorphMesh* m = morphMesh(d, std::span(world.shapes).subspan(d.firstShape, d.shapeCount))) changed.emplace_back(&d, m);
    sharedWorkers().parallelFor(static_cast<u32>(m_morphWrites.size()), 2, [&](u32 begin, u32 end) { // a crowd's faces
        for (u32 i = begin; i < end; ++i) {
            const MorphWrite& w = m_morphWrites[i];
            if (w.whole) std::memcpy(w.out, w.mesh->from->vertices.data(), w.mesh->from->vertices.size() * sizeof(Vertex));
            w.mesh->from->write(w.mesh->shapes, w.out, w.mesh->low, w.mesh->high);
        }
    });
    for (const auto& [d, m] : changed) {
        m->shown = *d->gpuMesh;
        m->shown.vertexBuffer = m->buffers[m->latest];
        m->shown.boundsMin = m->low;
        m->shown.boundsMax = m->high;
        m->shown.moving = true;
        d->gpuMesh = &m->shown;
    }
}

void Scene3D::resolveDraws(const RenderWorld& world, const Camera& camera) {
    m_draws = world.draws;
    if (!m_morphMeshes.empty()) sweepMorphMeshes(false);
    if (std::ranges::any_of(world.draws, [](const DrawItem& d) { return d.morph != nullptr; })) {
        m_resolved.assign(world.draws.begin(), world.draws.end());
        showMorphs(world);
        m_draws = m_resolved;
    }
    // Cloths (D-292): meshes of their own, drawn as any other; those gone since let go of theirs.
    for (auto it = m_clothMeshes.begin(); it != m_clothMeshes.end();) {
        if (std::ranges::any_of(world.cloths, [&](const ClothDraw& c) { return c.id == it->first; })) {
            ++it;
            continue;
        }
        dropClothMesh(it->second);
        it = m_clothMeshes.erase(it);
    }
    // Meshes made while the game runs (D-293): uploaded the first time they're seen.
    if (std::ranges::any_of(world.draws, [](const DrawItem& d) { return d.shape && !d.gpuMesh; })) {
        if (m_draws.data() != m_resolved.data()) m_resolved.assign(world.draws.begin(), world.draws.end());
        const u64 now = m_ctx.device.frameNumber();
        for (DrawItem& d : m_resolved) {
            if (!d.shape || d.gpuMesh) continue;
            auto [it, isNew] = m_shapeMeshes.try_emplace(d.shapeKey);
            if (isNew || it->second.revision != d.shapeRevision) {
                if (!isNew) destroyMesh(m_ctx.device, it->second.mesh);
                it->second.mesh = uploadMesh(m_ctx.device, *d.shape, "Shape");
                it->second.revision = d.shapeRevision;
            }
            it->second.used = now;
            d.gpuMesh = &it->second.mesh;
        }
        m_draws = m_resolved;
    }
    for (auto it = m_shapeMeshes.begin(); it != m_shapeMeshes.end();) {
        if (m_ctx.device.frameNumber() - it->second.used < 120) {
            ++it;
            continue;
        }
        destroyMesh(m_ctx.device, it->second.mesh); // once the frames that drew it are done
        it = m_shapeMeshes.erase(it);
    }
    if (!world.cloths.empty()) {
        if (m_draws.data() != m_resolved.data()) m_resolved.assign(world.draws.begin(), world.draws.end());
        for (const ClothDraw& c : world.cloths)
            if (ClothBuffers* made = clothMesh(c))
                for (usize i = 0; i < made->looks.size(); ++i) {
                    DrawItem d;
                    d.gpuMesh = &made->looks[i].frames[m_ctx.device.frameIndex()];
                    d.material = c.material;
                    d.gpuMaterial = &made->looks[i].material;
                    d.castsShadow = c.castsShadow;
                    d.id = c.id ^ (u64{i} << 54);
                    d.thin = true;
                    d.decals = false;
                    if (c.foamAt.size() == c.points.size()) d.foam = {c.foam, c.foamWidth};
                    m_resolved.push_back(d);
                }
        m_draws = m_resolved;
    }
    if (std::ranges::none_of(m_draws, [](const DrawItem& d) { return d.sprite.valid(); })) return;
    const auto id = [](rhi::TextureHandle t) { return u64{t.index} << 32 | t.generation; };
    // Materials whose textures are gone (a reloaded image) go first, so no draw is given one.
    std::erase_if(m_spriteMaterials, [&](const auto& entry) {
        const GpuMaterial& m = entry.second;
        return !m_ctx.device.textureDesc(m.baseColor) || (m.normal && !m_ctx.device.textureDesc(m.normal));
    });
    // Upright toward the camera: turned about +y so that the quad's front (+z) points back along the view.
    vec3 back = -camera.forward();
    back.y = 0.0f;
    const quat toCamera = quat::fromEuler({0.0f, length(back) > 1e-4f ? std::atan2(back.x, back.z) : 0.0f, 0.0f});
    if (m_draws.data() != m_resolved.data()) m_resolved.assign(world.draws.begin(), world.draws.end());
    for (DrawItem& d : m_resolved) {
        if (!d.sprite) continue;
        if (d.faceCamera)
            for (int c = 0; c < 3; ++c) d.model.cols[c] = vec4(rotate(toCamera, d.model.cols[c].xyz()), 0.0f);
        auto [it, isNew] = m_spriteMaterials.try_emplace(std::tuple{id(d.sprite), id(d.spriteNormal), d.pixelated});
        GpuMaterial& m = it->second;
        if (isNew) { // cut out where it's see-through, both sides, no shine: a picture standing in the light
            m.asset.blend = MaterialBlend::Cutout;
            m.asset.cutoff = 0.5f;
            m.asset.doubleSided = true;
            m.asset.baseColor = {1.0f, 1.0f, 1.0f};
            m.asset.metallic = 0.0f;
            m.asset.roughness = 1.0f;
            m.baseColor = d.sprite;
            m.normal = d.spriteNormal;
            m.sampling = d.pixelated ? GpuMaterial::Sampling::SpritePixelated : GpuMaterial::Sampling::SpriteSmooth;
        }
        d.mesh = MeshId::Quad;
        d.gpuMesh = nullptr;
        d.gpuMaterial = &m;
    }
    m_draws = m_resolved;
}

void Scene3D::add(PassList& passes, const RenderWorld& world, const Camera& camera, const SceneTarget& scene, const SceneTarget& full, Bloom& bloom, Shafts& shafts) {
    m_traced = traces(world) && !m_capture;
    m_wet = world.weather.wet > 0.0f;
    resolveDraws(world, camera);
    const auto width = static_cast<float>(scene.width), height = static_cast<float>(scene.height);
    FrameUniforms fu;
    fu.view = camera.view();
    fu.proj = camera.projection(width / height);
    const bool upscales = &scene != &full;
    const float up = static_cast<float>(full.height) / height;
    m_temporal = temporal(world) && !m_capture;
    fu.steady = fu.proj * fu.view;
    const bool history = m_temporal && m_screen.hasHistory(full.width, full.height, upscales);
    // Motion blur (D-450): half of what each thing moved since the last picture, times how much of that time the shutter was open. None when it was
    // long ago, when no time went by, or when the picture was cut to another place.
    const bool blurs = world.post.motionBlur > 0.0f && !m_capture;
    m_moves = m_temporal || blurs;
    const bool known = m_moves && m_movedFrame != 0 && m_ctx.device.frameNumber() <= m_movedFrame + 4;
    const vec3 forward = camera.forward();
    const float passed = world.time - m_movedTime;
    m_passed = known && passed > 0.0f && passed < 0.25f ? passed : 0.0f;
    const bool cut = dot(forward, m_movedForward) < 0.85f || length(camera.position - m_movedFrom) > std::max(3.0f, 300.0f * passed);
    fu.blur = vec4(blurs && known && !cut && passed > 1e-5f && passed < 0.25f ? 0.5f * std::min(world.post.motionBlur / 48.0f / passed, 8.0f) : 0.0f, static_cast<float>(Screen::blurTile(full.height)), static_cast<float>(full.width), static_cast<float>(full.height));
    fu.before = history || (known && blurs) ? m_viewProjBefore : fu.steady;
    if (m_moves) {
        m_viewProjBefore = fu.steady;
        m_movedFrame = m_ctx.device.frameNumber();
        m_movedForward = forward;
        m_movedFrom = camera.position;
        m_movedTime = world.time;
    } else if (!m_capture) {
        m_movedFrame = 0;
    }
    fu.post = vec4(m_capture ? 0.0f : world.post.occlusion, world.post.occlusionRadius, history ? 1.0f : 0.0f, upscales ? -std::log2(up) : 0.0f); // as sharp textures as at full size
    fu.focus = vec4(world.post.focusDistance, world.post.focusRange, world.post.blur * static_cast<float>(full.height) / 100.0f, world.post.sharpness); // D-281
    math::vec2 jitter{};
    if (m_temporal) { // each frame from another place in the pixel: Halton's, which fill it evenly
        const auto halton = [](u32 i, u32 base) {
            float f = 1.0f, r = 0.0f;
            for (; i > 0; i /= base) r += static_cast<float>(i % base) * (f /= static_cast<float>(base));
            return r;
        };
        m_jitter = m_jitter % static_cast<u32>(std::lround(8.0f * up * up)) + 1; // the smaller, the more places there are to fill
        jitter = {halton(m_jitter, 2) - 0.5f, halton(m_jitter, 3) - 0.5f};
        fu.proj = math::translation({jitter.x * 2.0f / width, jitter.y * 2.0f / height, 0.0f}) * fu.proj;
    } else if (!m_capture) {
        m_screen.forgetHistory();
        m_jitter = 0; // the same pictures each time it starts
    }
    fu.viewProj = fu.proj * fu.view;
    fu.invViewProj = inverse(fu.viewProj);
    fu.cameraPos = vec4(camera.position, camera.orthoHeight > 0.0f ? 1.0f : 0.0f);
    fu.lightDir = vec4(normalize(world.sun.direction), world.sun.intensity);
    fu.lightColor = vec4(world.sun.color, 1.0f);
    fu.skyColor = vec4(world.shading == Shading::Wireframe ? world.wireColor : world.skyAmbient, static_cast<float>(world.shading));
    fu.groundColor = vec4(world.groundAmbient, 1.0f);
    fu.params = vec4(world.time, width, height, 1.0f);
    const Environment& e = world.environment;
    fu.skyTop = vec4(e.skyTop, e.clouds);
    fu.skyHorizon = vec4(e.skyHorizon, e.cloudSpeed);
    fu.skyBelow = vec4(e.skyGround, 0.0f);
    fu.cloudColor = vec4(e.cloudColor, 0.0f);
    fu.fogColor = vec4(e.fogColor, e.fogDensity);
    fu.fog = vec4(e.fogStart, e.fogFloor, e.fogFalloff, e.sunGlow);
    const rhi::TextureHandle sky = e.picture ? e.picture->texture : m_noSky;
    fu.picture = vec4(e.picture ? 1.0f : 0.0f, e.picture ? static_cast<float>(e.picture->mips - 1) : 0.0f, e.pictureStrength, e.pictureLight);
    fu.turn = vec4(std::cos(e.pictureTurn), std::sin(e.pictureTurn), jitter.x, -jitter.y);
    if (e.picture)
        for (usize i = 0; i < 9; ++i) fu.around[i] = vec4(e.picture->around[i], 0.0f);
    if (sky != m_skySetFor) {
        if (m_skySet) m_ctx.device.destroy(m_skySet);
        m_skySet = m_ctx.textureSet(sky, m_skySampler);
        m_skySetFor = sky;
    }
    writeJoints(world);
    m_materialSets.clear(); // the shadows' lists and the view's use the same sets
    m_blocks.clear();
    releaseStaleTextureSets();
    m_custom.sweep();
    m_detail = {camera.position, world.detailPixels * (camera.orthoHeight > 0.0f ? camera.orthoHeight : 2.0f * std::tan(camera.fovY * 0.5f)) / height, camera.orthoHeight > 0.0f,
                world.farPictures * (camera.orthoHeight > 0.0f ? camera.orthoHeight : 2.0f * std::tan(camera.fovY * 0.5f)) / height,
                std::min(1.0f, FarPictures::kLargestPosed / std::max(world.farPictures, 1.0f))};
    if (!m_capture) m_foliage.begin(world); // D-368
    if (!m_capture) m_hair.simulate(passes, world); // D-295: once a frame, before anything draws it, its shadows too
    fu.shadow = {};
    m_open = world.weather.any() && world.shading == Shading::Lit;
    fu.weather = {0.0f, 0.0f, world.weather.stars, 0.0f};
    if (world.sun.shadows && world.sun.intensity > 0.0f && world.sun.shadowStrength > 0.0f) addShadows(passes, world, camera, width / height, fu);
    m_falls = &world.weather;
    if (m_open) addAbove(passes, camera, fu); // D-369
    m_tracks.upload(passes, {&world.weather.tracks, m_open && world.weather.tracks.pixels ? 1u : 0u});
    ShadowMap& shadows = fu.shadow.x > 0.0f || m_open ? m_shadowMap : m_noShadow;
    {
        if (m_noShadowReady) passes.keep(m_noShadow.texture, rhi::ResourceState::ShaderRead);
        else // once: it's made without content
            passes.add({.name = "NoShadow", .color = {}, .depth = {.texture = m_noShadow.texture, .store = rhi::StoreOp::Store}, .width = 1, .height = 1,
                        .record = [](rhi::CommandList&) {}});
        m_noShadowReady = true;
    }
    addLights(world, camera, width / height, fu);
    if (m_traced) {
        m_tracedItems.clear();
        for (const DrawItem& item : m_draws)
            if (const GpuMesh* gm = item.gpuMesh ? item.gpuMesh : mesh(item.mesh)) m_tracedItems.push_back({&item, gm});
        m_rays.prepare(passes, m_tracedItems, camera.position, m_joints.buffer, u64{m_joints.perFrame} * m_joints.stride * rhi::kMaxFramesInFlight, m_firstJoint);
        fu.rays.x = std::clamp(world.post.tracedReflections, 0.0f, 1.0f);
        fu.rays.z = 2.0f * std::tan(camera.fovY * 0.5f) / height;
        fu.rays.w = m_temporal ? 2.0f : 4.0f; // rays for each pixel of a rough surface: fewer where frames are blended
    }
    m_decals.prepare(passes, fu, world, camera, width / height); // D-360
    if (m_lamps) addLocalShadows(passes, world);
    const rhi::TextureHandle lampMaps = m_lamps ? m_localMaps.texture : m_noShadow.texture;
    const bool opens = world.post.occlusion > 0.0f && !m_capture;
    const float mirrors = m_traced ? world.post.reflections : std::max(world.post.reflections, world.post.tracedReflections); // in place of the rays that the device hasn't
    const bool reflects = mirrors > 0.0f && !m_capture && world.shading == Shading::Lit; // of what's on the screen (D-358)
    const bool focuses = world.post.blur > 0.0f && !m_capture; // depth of field (D-281): it needs the early pass's depth too
    const bool bounces = !m_capture && std::ranges::any_of(world.particles3D, [](const ParticleDraw3D& p) { return p.collide; }); // and particles (D-287)
    const bool foams = !m_capture && world.shading == Shading::Lit && std::ranges::any_of(world.cloths, [](const ClothDraw& c) { return c.foam > 0.0f; }); // water finds its shores in it (D-443)
    const bool early = opens || m_moves || focuses || bounces || reflects || foams;
    // Last frame's early depth is good for particles if it was drawn at this size (prepare() makes a new one otherwise).
    const bool depthBefore = m_earlyBefore && m_earlyWidth == scene.width && m_earlyHeight == scene.height;
    if (early) m_screen.prepare(scene.width, scene.height, full.width, full.height, upscales, opens, m_temporal, focuses, blurs);
    if (!m_capture) m_screen.prepareBefore(full.width, full.height, reflects);
    const bool pictured = reflects && m_screen.hasBefore();
    fu.reflect = vec4(0.0f, reflects ? mirrors : 0.0f, pictured ? 1.0f : 0.0f, world.environment.fogOnEffects && world.shading == Shading::Lit ? 1.0f : 0.0f);
    fu.reflectBefore = m_reflectBefore;
    if (reflects) m_reflectBefore = fu.steady;
    if (pictured) passes.keep(m_screen.before(), rhi::ResourceState::ShaderRead);
    m_reflections.fill(fu, world);
    m_mist.fill(fu, world, camera, !m_capture); // light in the fog (D-359)
    const rhi::TextureHandle mist = m_mist.on() ? m_mist.picture() : m_ctx.white;
    if (mist != m_mistSetFor) {
        if (m_mistSet) m_ctx.device.destroy(m_mistSet);
        m_mistSet = m_ctx.textureSet(mist, m_ctx.linearClamp);
        if (m_airSet) m_ctx.device.destroy(m_airSet);
        m_airSet = m_ctx.device.createDescriptorSet(m_sprites.airLayout());
        const rhi::DescriptorWrite air[] = {m_ctx.uniformWrite(0, sizeof(FrameUniforms)), {.binding = 1, .texture = mist}, {.binding = 2, .sampler = m_ctx.linearClamp}};
        m_ctx.device.updateDescriptorSet(m_airSet, air);
        m_mistSetFor = mist;
    }
    m_gi.update(passes, world, m_draws, fu); // global illumination's probes (D-290), before the view set: it may make them again
    const rhi::DescriptorSetHandle set = viewSet(shadows, sky, lampMaps, opens ? m_screen.occlusion() : m_ctx.white, reflects || foams ? m_screen.depth() : m_ctx.white, pictured ? m_screen.before() : m_ctx.white); // once the buffers have the size they need
    const rhi::DescriptorSetHandle lampSet = m_lampSet = m_lamplight.set({shadows.texture, lampMaps, m_shadowSampler, &m_lights, &m_lightCells, &m_shadowViews});
    const u32 frame = m_ctx.uniforms(fu);
    if (m_mist.on()) m_mist.add(passes, {shadows.texture, lampMaps, m_shadowSampler, &m_lights, &m_lightCells, &m_shadowViews}, frame);
    // GPU particles (D-287): moved on before anything is drawn, so last frame's depth is still there to bounce off.
    if (!m_capture) {
        m_particles3D.forgetOthers(world);
        m_particles3D.simulate(passes, world, depthBefore ? m_screen.depth() : rhi::TextureHandle{}, scene.width, scene.height, m_particleViewProj, frame);
        m_fluid.simulate(passes, world); // D-294: once a frame, before anything draws them
        m_earlyBefore = early;
        m_earlyWidth = scene.width;
        m_earlyHeight = scene.height;
        m_particleViewProj = fu.viewProj;
    }
    FrameUniforms other = fu; // for what's see-through, which the occlusion of what's behind it has nothing to do with
    other.post.x = 0.0f;
    const u32 blendedFrame = opens ? m_ctx.uniforms(other) : frame;
    other.viewProj = fu.steady; // and for what comes after the smoothing: it holds still
    other.invViewProj = inverse(fu.steady);
    other.params.y = static_cast<float>(full.width);
    other.params.z = static_cast<float>(full.height);
    const u32 steadyFrame = m_temporal ? m_ctx.uniforms(other) : frame;
    sortMeshes(world, camera, Frustum(fu.viewProj), scene.hdrSamples.valid());
    const bool plants = !m_capture && m_foliage.any();
    if (plants)
        m_foliage.cull(passes, world, 0, {.frustum = Frustum(fu.viewProj), .eye = camera.position, .flat = camera.orthoHeight > 0.0f, .pixel = m_detail.pixel,
                                       .pictures = world.shading == Shading::Lit ? m_far.get() : nullptr, .far = m_detail.far, .fresh = !history});
    if (!m_capture) m_far->make(passes); // those that were asked for
    m_virtual.begin(passes);
    if (!m_virtualDraws.empty()) { // which of their clusters to draw (D-289, D-362)
        std::vector<VirtualGeometry::Instance> instances;
        const bool flat = camera.orthoHeight > 0.0f;
        const VirtualGeometry::View view{.frustum = Frustum(fu.viewProj), .eye = camera.position, .flat = flat,
                                         .pixelsPerError = flat ? height / camera.orthoHeight : height / (2.0f * std::tan(camera.fovY * 0.5f)), .allowed = world.detailPixels};
        for (usize i = 0; i < m_virtualDraws.size();) { // each mesh's with one look together, whatever level they'd be drawn at as ordinary ones
            const Drawn& first = m_virtualDraws[i];
            const PipelineKey& k = first.key;
            instances.clear();
            for (; i < m_virtualDraws.size() && m_virtualDraws[i].mesh == first.mesh && m_virtualDraws[i].textures == first.textures && m_virtualDraws[i].key.value() == k.value(); ++i)
                instances.push_back({m_virtualDraws[i].item->model, objectOf(*m_virtualDraws[i].item, false, m_firstJoint, beforeOf(*m_virtualDraws[i].item))});
            m_virtual.select(passes, *first.mesh,
                             {.textured = k.textured, .normalMapped = k.normalMapped, .colored = k.colored, .doubleSided = k.doubleSided, .mirrored = k.mirrored, .rich = k.rich, .samples = k.samples, .wire = k.wire, .rays = k.rays && !k.wire},
                             k.textured ? m_textureSets[first.textures].second : rhi::DescriptorSetHandle{}, instances, view);
        }
        const VirtualGeometry::Drawn drawn = m_virtual.drawn();
        m_ctx.stats.meshes += static_cast<u32>(m_virtualDraws.size());
        m_ctx.stats.triangles += drawn.triangles;
        m_ctx.stats.virtualClusters = drawn.clusters;
        m_ctx.stats.virtualTriangles = drawn.triangles;
    }
    m_ctx.stats.virtualBuilding = m_virtual.building();
    m_ctx.stats.virtualLoading = m_virtual.loading();
    m_ctx.stats.virtualBytes = m_virtual.bytes();
    if (!m_capture) {
        m_view = m_viewsFrame == m_ctx.device.frameNumber() ? m_view + 1 : 0;
        m_viewsFrame = m_ctx.device.frameNumber();
        const Occlusion::Hidden hidden = m_occlusion.hidden(m_view);
        m_ctx.stats.meshesHidden = hidden.meshes;
        m_ctx.stats.trianglesHidden = hidden.triangles;
    }
    m_culled = world.occlusion && !m_capture && findOccluders(camera, scene.hdrSamples.valid());
    if (m_culled) addOcclusion(passes, fu.viewProj, scene, frame);

    if (early) {
        passes.add({.name = "Early",
                    .color = {.texture = m_screen.motion(), .clear = {0, 0, 0, 0}},
                    .depth = {.texture = m_screen.depth(), .store = rhi::StoreOp::Store},
                    .width = scene.width,
                    .height = scene.height,
                    .record = [this, frame, plants](rhi::CommandList& cmd) {
            if (plants) drawPlants(cmd, 0, Foliage::Into::Early, frame, {});
            if (!m_virtualDraws.empty()) { // as ordinary meshes, at their usual levels
                u32 v = 0;
                const u32 firstVirtual = writeObjects(m_virtualDraws, v);
                drawMeshes(cmd, std::span(m_virtualDraws).first(v), firstVirtual, frame, {}, false, true);
            }
            if (m_culled) return drawMeshes(cmd, m_solid, 0, frame, {}, true, true);
            u32 n = 0;
            const u32 first = writeObjects(m_solid, n);
            drawMeshes(cmd, std::span(m_solid).first(n), first, frame, {}, false, true);
        }});
        // Particles that bounce read this depth next frame (D-287): it's left read, so they can say so.
        if (bounces)
            passes.add({.name = "ParticlesDepth", .reads = {m_screen.depth()}, .color = {}, .depth = {}, .compute = true, .record = [](rhi::CommandList&) {}});
        if (opens) m_screen.addOcclusion(passes, frame);
    }

    const bool blooms = world.bloomStrength3D > 0.0f && !m_capture;
    const bool samples = scene.hdrSamples.valid();
    const bool shines = !m_capture && world.environment.sunShafts > 0.0f && world.drawSky;
    const bool grid = world.drawGrid && !m_capture;
    const bool gridAfter = (blooms || samples || shines || m_temporal || reflects) && grid; // the grid smooths its own lines
    const bool after = gridAfter || (!world.lines.empty() && !m_capture);          // what's drawn onto the finished scene, and hidden by it
    const bool keepDepth = after || !world.fluids.empty();         // the fluids' surface is hidden by it too (D-294)
    std::vector<rhi::TextureHandle> reads{shadows.texture, lampMaps};
    if (reflects || foams) reads.push_back(m_screen.depth());
    for (const rhi::TextureHandle t : m_tracks.textures()) reads.push_back(t);
    passes.add({.name = "SceneHDR",
                .reads = std::move(reads), // the occlusion is ready for it already
                .color = {.texture = samples ? scene.hdrSamples : scene.hdr,
                          .store = samples ? rhi::StoreOp::DontCare : rhi::StoreOp::Store,
                          .clear = {world.clearColor.x, world.clearColor.y, world.clearColor.z, 1},
                          .resolve = samples ? scene.hdr : rhi::TextureHandle{}},
                .depth = {.texture = samples ? scene.depthSamples : scene.depth,
                          .store = keepDepth && !samples ? rhi::StoreOp::Store : rhi::StoreOp::DontCare,
                          .resolve = keepDepth && samples ? scene.depth : rhi::TextureHandle{}},
                .width = scene.width,
                .height = scene.height,
                .record = [this, &world, &camera, &scene, frame, blendedFrame, plants, grid, gridAfter, samples, viewProj = fu.viewProj, set, skySet = m_skySet, mistSet = m_mistSet, lampSet](rhi::CommandList& cmd) {
        if (world.drawSky) fullscreen(cmd, m_sky[samples], frame, skySet, mistSet);
        // Each list is written right before it's drawn: writing can move the objects to a larger buffer.
        u32 solid = 0;
        if (m_culled) { // they were written for the shader that looked at them
            drawMeshes(cmd, m_solid, 0, frame, set, true);
        } else {
            const u32 firstSolid = writeObjects(m_solid, solid);
            drawMeshes(cmd, std::span(m_solid).first(solid), firstSolid, frame, set);
        }
        m_virtual.draw(cmd, frame, set);
        if (plants) drawPlants(cmd, 0, samples ? Foliage::Into::Samples : Foliage::Into::Scene, frame, set, world.shading == Shading::Wireframe);
        if (!m_capture) m_hair.draw(cmd, world, frame, mistSet, lampSet, samples); // D-295
        drawBlended(cmd, world, camera, {viewProj, samples ? m_sprites.in3DSamples : m_sprites.in3D, m_ctx.whiteSet, scene.width, scene.height, true, false,
                    world.environment.fogOnEffects && world.environment.fogDensity > 0.0f && world.shading == Shading::Lit ? m_airSet : rhi::DescriptorSetHandle{}, blendedFrame}, blendedFrame, set,
                    samples);
        if (m_open && !m_capture) m_weather.draw(cmd, world.weather, frame, m_frameSet, m_shadowMap.texture, samples); // D-369
        if (grid && !gridAfter) fullscreen(cmd, m_grid, frame);
    }});
    if (!world.fluids.empty() && !m_capture) m_fluid.draw(passes, world, scene, frame); // D-294: over the scene, before it's smoothed
    // Before what spreads light, or that would flicker. What comes after is drawn at full size.
    if (upscales) m_screen.addUpscale(passes, scene, full, frame, after);
    else if (m_temporal) m_screen.addTemporal(passes, scene, frame);
    if (reflects) m_screen.keepBefore(passes, full, frame); // what the next picture's surfaces mirror (D-358)
    if (focuses) m_screen.addDepthOfField(passes, full, frame); // and bloom spreads the blurred light
    if (fu.blur.x > 0.0f) m_screen.addMotionBlur(passes, full, frame);
    if (shines) shafts.add(passes, full, world, camera);
    // Bloom comes before the grid, so editor lines don't glow. The scene still hides them.
    if (blooms) bloom.add(passes, full, world.bloomStrength3D, world.bloomSpread3D);
    if (after)
        passes.add({.name = "Overlay3D",
                    .color = {full.hdr, rhi::LoadOp::Load},
                    .depth = {full.depth, rhi::LoadOp::Load},
                    .width = full.width,
                    .height = full.height,
                    .record = [this, &world, steadyFrame, gridAfter](rhi::CommandList& cmd) {
                        if (gridAfter) fullscreen(cmd, m_grid, steadyFrame);
                        drawLines(cmd, world.lines, steadyFrame);
                    }});
}

void Scene3D::drawPlants(rhi::CommandList& cmd, u32 slot, Foliage::Into into, u32 frame, rhi::DescriptorSetHandle view, bool wire) {
    m_foliage.draw(cmd, slot, into, frame, m_objects.set, view, wire, [this](const GpuMaterial& m) { return m_textureSets[texturesOf(m)].second; });
}

void Scene3D::updateReflections(rhi::CommandList& cmd, const RenderWorld& world, const Camera& camera, Bloom& bloom, Shafts& shafts) {
    if (world.shading != Shading::Lit) return;
    const std::span<const Reflections::Shot> shots = m_reflections.plan(world, camera);
    m_capture = true;
    for (const Reflections::Shot& shot : shots) {
        PassList passes;
        add(passes, world, shot.camera, m_reflections.target(), m_reflections.target(), bloom, shafts);
        m_reflections.store(passes, shot);
        passes.run(cmd);
    }
    m_capture = false;
}

bool Scene3D::traces(const RenderWorld& world) const { return world.post.tracedReflections > 0.0f && world.shading == Shading::Lit && m_rays.available(); }

bool Scene3D::temporal(const RenderWorld& world) const { return world.post.smooths() || (world.antiAlias && traces(world)); }

void Scene3D::finish(const RenderWorld& world) {
    if (m_moves) rememberObjects(world);
    else m_before.clear();
}

ObjectBefore Scene3D::beforeOf(const DrawItem& item) const {
    ObjectBefore now{item.model, item.firstJoint >= 0 ? m_firstJoint + static_cast<u32>(item.firstJoint) : 0};
    if (!m_moves || item.id == 0) return now;
    const auto it = m_before.find(item.id);
    if (it == m_before.end()) return now;
    now.model = it->second.model;
    if (item.firstJoint >= 0 && it->second.firstJoint >= 0) now.joints = m_firstJointBefore + static_cast<u32>(it->second.firstJoint);
    return now;
}

// Once this view is recorded: the next one's last.
void Scene3D::rememberObjects(const RenderWorld& world) {
    m_before.clear();
    for (const DrawItem& item : m_draws)
        if (item.id != 0) m_before.insert_or_assign(item.id, Before{item.model, item.firstJoint});
    m_jointsBefore = world.joints;
}

void Scene3D::writeJoints(const RenderWorld& world) {
    m_firstJoint = m_firstJointBefore = 0;
    const usize past = m_moves ? m_jointsBefore.size() : 0;
    auto count = static_cast<u32>(world.joints.size() + past);
    if (count == 0) return;
    void* cpu = nullptr;
    m_firstJoint = m_ctx.allocFrom(m_joints, count, cpu);
    if (count < world.joints.size() + past && !std::exchange(m_warnedJoints, true)) log::warn("Too many posed meshes in view: {} of {} joints", count, world.joints.size());
    const usize own = std::min<usize>(count, world.joints.size());
    std::memcpy(cpu, world.joints.data(), own * sizeof(mat4));
    if (past) std::memcpy(static_cast<mat4*>(cpu) + own, m_jointsBefore.data(), (count - own) * sizeof(mat4));
    m_firstJointBefore = m_firstJoint + static_cast<u32>(own);
    if (m_jointSetFor == m_joints.buffer) return;
    if (m_jointSet) m_ctx.device.destroy(m_jointSet);
    m_jointSetFor = m_joints.buffer;
    m_jointSet = m_ctx.device.createDescriptorSet(m_jointLayout);
    const rhi::DescriptorWrite writes[] = {{.binding = 0, .buffer = m_joints.buffer, .range = u64{m_joints.perFrame} * m_joints.stride * rhi::kMaxFramesInFlight}};
    m_ctx.device.updateDescriptorSet(m_jointSet, writes);
}

void Scene3D::drawBlended(rhi::CommandList& cmd, const RenderWorld& world, const Camera& camera, const Sprites::View& sprites, u32 frame, rhi::DescriptorSetHandle view,
                          bool samples) {
    const SpritePlanes planes(camera);
    m_sprites3D.clear();
    for (const SpriteDraw& s : world.sprites)
        if (!s.only2D) m_sprites3D.push_back(s); // lit ones are meshes here (D-280)
    std::ranges::stable_sort(m_sprites3D, [&](const SpriteDraw& a, const SpriteDraw& b) {
        if (a.depth != b.depth) return planes.away(a.depth) > planes.away(b.depth);
        return a.order != b.order ? a.order < b.order : a.sortY < b.sortY;
    });
    // The meshes, as they come between the planes: before each plane, those behind it that haven't had their turn. That's right even
    // where it isn't their order by distance, as one behind the plane is hidden by one before it, not the other way round.
    std::vector<Drawn> waiting;
    waiting.swap(m_blended);
    struct Step {
        usize meshes, sprites; // the meshes up to here are drawn, then the sprites up to there
    };
    std::vector<Step> steps;
    const auto middle = [](const Drawn& d) { const Box b = boxOf(*d.item, *d.mesh); return transformPoint(d.item->model, (b.min + b.max) * 0.5f); };
    for (usize i = 0, end = 0; i < m_sprites3D.size(); i = end) {
        const float depth = m_sprites3D[i].depth;
        while (end < m_sprites3D.size() && m_sprites3D[end].depth == depth) ++end;
        std::erase_if(waiting, [&](const Drawn& d) {
            if (!planes.behind(middle(d), depth)) return false;
            m_blended.push_back(d);
            return true;
        });
        if (steps.empty() || steps.back().meshes != m_blended.size()) steps.push_back({m_blended.size(), end});
        else steps.back().sprites = end; // planes with no mesh in between go together
    }
    m_blended.insert(m_blended.end(), waiting.begin(), waiting.end());
    steps.push_back({m_blended.size(), m_sprites3D.size()});

    u32 count = 0;
    const u32 first = writeObjects(m_blended, count);
    // Particle emitters (D-287) go among the see-through meshes by how far they are: before a mesh, those further than it.
    std::vector<std::pair<float, const ParticleDraw3D*>> emitters;
    if (!m_capture)
        for (const ParticleDraw3D& p : world.particles3D) emitters.push_back({length(p.model.cols[3].xyz() - camera.position), &p});
    std::ranges::sort(emitters, std::greater<>{}, &std::pair<float, const ParticleDraw3D*>::first);
    usize emitter = 0;
    const auto emittersBeyond = [&](float away) {
        for (; emitter < emitters.size() && emitters[emitter].first > away; ++emitter) m_particles3D.draw(cmd, *emitters[emitter].second, frame, m_mistSet, m_lampSet, samples);
    };
    const auto awayOf = [&](usize i) { return length(middle(m_blended[i]) - camera.position); };
    const auto drawRange = [&](usize from, usize to) { // the meshes, with the emitters between them
        for (usize k = from; k < to;) {
            emittersBeyond(awayOf(k));
            usize j = k + 1;
            while (j < to && (emitter >= emitters.size() || awayOf(j) >= emitters[emitter].first)) ++j;
            drawMeshes(cmd, std::span(m_blended).subspan(k, j - k), first + static_cast<u32>(k), frame, view);
            k = j;
        }
    };
    usize mesh = 0, sprite = 0;
    for (const Step& step : steps) {
        const usize upTo = std::min<usize>(step.meshes, count);
        if (upTo > mesh) drawRange(mesh, upTo);
        if (step.sprites > sprite) m_sprites.draw(cmd, std::span(m_sprites3D).subspan(sprite, step.sprites - sprite), world.chunks, sprites);
        mesh = std::max(mesh, upTo);
        sprite = step.sprites;
    }
    emittersBeyond(-1.0f); // the nearest, after everything
}

void Scene3D::drawLines(rhi::CommandList& cmd, std::span<const LineDraw> lines, u32 frame) {
    const u32 offsets[1] = {frame};
    for (const bool onTop : {false, true}) {
        auto count = static_cast<u32>(std::ranges::count(lines, onTop, &LineDraw::onTop));
        if (count == 0) continue;
        void* cpu = nullptr;
        const u32 first = m_ctx.allocFrom(m_lines, count, cpu);
        auto* out = static_cast<LineInstance*>(cpu);
        u32 written = 0;
        for (const LineDraw& l : lines)
            if (l.onTop == onTop && written < count) out[written++] = {vec4(l.a, l.width), vec4(l.b, 0), l.color};
        cmd.setPipeline(onTop ? m_lineOnTop : m_line);
        cmd.bindDescriptorSet(0, m_lines.set, offsets);
        cmd.draw(6, written, 0, first);
        ++m_ctx.stats.drawCalls;
    }
}

u32 Scene3D::writeObjects(std::span<const Drawn> meshes, u32& count) {
    count = static_cast<u32>(meshes.size());
    if (count == 0) return 0;
    void* cpu = nullptr;
    const u32 first = m_ctx.allocFrom(m_objects, count, cpu); // one each, which its draw finds by its instance number (D-227)
    if (count < meshes.size() && !m_warnedObjects) {
        log::warn("Too many meshes in view: drawing {} of {}", count, meshes.size());
        m_warnedObjects = true;
    }
    auto* objects = static_cast<ObjectInstance*>(cpu);
    for (u32 i = 0; i < count; ++i) {
        const Drawn& d = meshes[i];
        objects[i] = objectOf(*d.item, d.key.shadow && !d.key.shader, m_firstJoint, beforeOf(*d.item));
        if (d.key.far) objects[i].emissive = vec4((d.mesh->boundsMin + d.mesh->boundsMax) * 0.5f, std::max(length(d.mesh->boundsMax - d.mesh->boundsMin) * 0.5f, 1e-5f)); // far.slangh: the ball that's in its pictures, and which they are
        if (d.key.far) objects[i].joints[0] = d.item->firstShape, objects[i].joints[1] = d.item->shapeCount;
    }
    return first;
}

Scene3D::ShadowMap Scene3D::makeShadowMap(u32 size, u32 layers) {
    ShadowMap m;
    m.layers = layers;
    m.texture = m_ctx.device.createTexture({.type = rhi::TextureType::Array2D, .width = size, .height = size, .layers = layers,
                                            .format = rhi::Format::D32Float,
                                            .usage = rhi::TextureUsage::DepthStencil | rhi::TextureUsage::Sampled, .debugName = "SunShadows"});
    return m;
}

rhi::DescriptorSetHandle Scene3D::viewSet(ShadowMap& m, rhi::TextureHandle sky, rhi::TextureHandle local, rhi::TextureHandle open, rhi::TextureHandle early, rhi::TextureHandle before) {
    const rhi::TextureHandle probes = m_reflections.ready() ? m_reflections.atlas() : m_ctx.white;
    const rhi::TextureHandle mist = m_mist.on() ? m_mist.picture() : m_ctx.white;
    const std::vector<rhi::TextureHandle> kept = m_tracks.textures();
    const rhi::TextureHandle tracks = kept.empty() ? m_ctx.white : kept.front();
    if (m.set && m.tracks == tracks && m.decals == m_decals.decals().buffer && m.decalCells == m_decals.cells().buffer && m.decalPictures == m_decals.pictures() && m.mist == mist && m.probes == probes && m.early == early && m.before == before && m.sky == sky && m.local == local && m.open == open && m.views == m_shadowViews.buffer && m.lights == m_lights.buffer && m.cells == m_lightCells.buffer &&
        m.giLight == m_gi.light() && (!m_traced || (m.traced == m_rays.scene() && m.tracedObjects == m_rays.objects().buffer && m.tracedTriangles == m_rays.triangles() && m.tracedPictures == m_rays.pictures())))
        return m.set;
    m.giLight = m_gi.light();
    if (m.set) m_ctx.device.destroy(m.set);
    m.lights = m_lights.buffer;
    m.cells = m_lightCells.buffer;
    m.sky = sky;
    m.local = local;
    m.open = open;
    m.probes = probes;
    m.mist = mist;
    m.tracks = tracks;
    m.decals = m_decals.decals().buffer;
    m.decalCells = m_decals.cells().buffer;
    m.decalPictures = m_decals.pictures();
    m.early = early;
    m.before = before;
    m.views = m_shadowViews.buffer;
    m.set = m_ctx.device.createDescriptorSet(m_viewLayout);
    const auto bytes = [](const StorageRing& r) { return u64{r.perFrame} * r.stride * rhi::kMaxFramesInFlight; };
    const rhi::DescriptorWrite writes[] = {{.binding = 0, .texture = m.texture},
                                           {.binding = 1, .sampler = m_shadowSampler},
                                           {.binding = 2, .buffer = m.lights, .range = bytes(m_lights)},
                                           {.binding = 3, .buffer = m.cells, .range = bytes(m_lightCells)},
                                           {.binding = 4, .texture = m.sky},
                                           {.binding = 5, .sampler = m_skySampler},
                                           {.binding = 6, .texture = m.local},
                                           {.binding = 7, .buffer = m.views, .range = bytes(m_shadowViews)},
                                           {.binding = 8, .texture = m.open},
                                           {.binding = 9, .buffer = m_gi.light(), .range = m_gi.lightBytes()},
                                           {.binding = 10, .buffer = m_gi.moments(), .range = m_gi.momentBytes()},
                                           {.binding = 11, .texture = probes},
                                           {.binding = 12, .texture = early},
                                           {.binding = 13, .texture = before},
                                           {.binding = 14, .sampler = m_ctx.linearClamp},
                                           {.binding = 15, .texture = mist},
                                           {.binding = 16, .buffer = m.decals, .range = bytes(m_decals.decals())},
                                           {.binding = 17, .buffer = m.decalCells, .range = bytes(m_decals.cells())},
                                           {.binding = 18, .texture = m_decals.pictures()},
                                           {.binding = 19, .texture = m_decals.normals()},
                                           {.binding = 24, .texture = tracks}};
    m_ctx.device.updateDescriptorSet(m.set, writes);
    m.traced = {};
    if (!m_traced) return m.set;
    m.traced = m_rays.scene();
    m.tracedObjects = m_rays.objects().buffer;
    m.tracedTriangles = m_rays.triangles();
    m.tracedPictures = m_rays.pictures();
    const rhi::DescriptorWrite rays[] = {{.binding = 20, .acceleration = m.traced},
                                         {.binding = 21, .buffer = m.tracedObjects, .range = bytes(m_rays.objects())},
                                         {.binding = 22, .buffer = m.tracedTriangles, .range = m_rays.triangleBytes()},
                                         {.binding = 23, .texture = m.tracedPictures}};
    m_ctx.device.updateDescriptorSet(m.set, rays);
    return m.set;
}

void Scene3D::addLights(const RenderWorld& world, const Camera& camera, float aspect, FrameUniforms& fu) {
    m_lamps = false;
    if (world.lights.empty()) return;
    AYANA_PROFILE_SCOPE_IN(Render, "Sort the lights");
    const Frustum view(fu.viewProj);
    m_viewLights.clear();
    m_farLights.clear();
    for (const LocalLight& l : world.lights) {
        const vec3 r{l.range, l.range, l.range};
        if (view.sees(math::translation(l.position), -r, r)) m_viewLights.push_back(l);
        else if (m_traced) m_farLights.push_back(l);
    }
    if (m_viewLights.size() > LightGrid::kMaxLights) { // the nearest ones count
        if (!m_warnedLights) log::warn("Too many lights in view: {} of {} shine", LightGrid::kMaxLights, m_viewLights.size());
        m_warnedLights = true;
        std::ranges::stable_sort(m_viewLights, {}, [&](const LocalLight& l) { return length(l.position - camera.position) - l.range; });
        m_viewLights.resize(LightGrid::kMaxLights);
    }
    if (m_farLights.size() > kFarLights) {
        std::ranges::nth_element(m_farLights, m_farLights.begin() + kFarLights, {}, [&](const LocalLight& l) { return length(l.position - camera.position) - l.range; });
        m_farLights.resize(kFarLights);
    }
    if (m_viewLights.empty() && m_farLights.empty()) return;
    m_lightGrid.build(m_viewLights, camera, aspect);
    m_localShadows.share(m_viewLights, camera.position);
    const auto near = static_cast<u32>(m_viewLights.size());
    auto count = near + static_cast<u32>(m_farLights.size()), cells = static_cast<u32>(m_lightGrid.cells.size());
    const u32 wantedLights = count, wantedCells = cells;
    void *lightData = nullptr, *cellData = nullptr;
    const u32 firstLight = m_ctx.allocFrom(m_lights, count, lightData), firstCell = m_ctx.allocFrom(m_lightCells, cells, cellData);
    if (count < wantedLights || cells < wantedCells) return; // far too many views in a frame: this one goes without
    auto* out = static_cast<LightInstance*>(lightData);
    bool shadows = false;
    for (usize i = 0; i < m_viewLights.size(); ++i) {
        const LocalLight& l = m_viewLights[i];
        const LocalShadows::Lit& lit = m_localShadows.lights()[i];
        shadows |= lit.maps > 0;
        *out++ = {vec4(l.position, l.range), vec4(l.color, l.cosOuter), vec4(l.direction, 1.0f / std::max(l.cosInner - l.cosOuter, 1e-4f)),
                  lit.maps ? vec4(static_cast<float>(lit.first), l.shadowStrength, lit.maps == 6 ? 1.0f : 0.0f, lit.texel) : vec4(0, 0, 0, 0), vec4(l.inFog, l.shadows ? l.shadowStrength : 0.0f, l.shadowStart, 0)};
    }
    for (const LocalLight& l : m_farLights) // no part of the view has them in its list
        *out++ = {vec4(l.position, l.range), vec4(l.color, l.cosOuter), vec4(l.direction, 1.0f / std::max(l.cosInner - l.cosOuter, 1e-4f)), {}, vec4(l.inFog, l.shadows ? l.shadowStrength : 0.0f, l.shadowStart, 0)};
    fu.rays.y = m_traced ? static_cast<float>(std::min(count, kTracedLights)) : 0.0f;
    m_lamps = shadows;
    if (shadows) {
        // From -1 to 1 with y up, to a texture's 0 to 1 with y down.
        const mat4 toPicture{{0.5f, 0, 0, 0}, {0, -0.5f, 0, 0}, {0, 0, 1, 0}, {0.5f, 0.5f, 0, 1}};
        u32 maps = LocalShadows::kMaps;
        void* views = nullptr;
        fu.lights[3] = m_ctx.allocFrom(m_shadowViews, maps, views);
        for (u32 i = 0; i < maps; ++i) static_cast<mat4*>(views)[i] = toPicture * m_localShadows.viewProj(i);
    }
    std::memcpy(cellData, m_lightGrid.cells.data(), m_lightGrid.cells.size() * sizeof(u32));
    fu.lights[0] = firstLight;
    fu.lights[1] = firstCell;
    fu.lights[2] = near;
    fu.lightSlices = vec4(m_lightGrid.start, m_lightGrid.scale, 0, 0);
    m_ctx.stats.lights = near;
}

u32 Scene3D::levelOf(const DrawItem& item, const GpuMesh& mesh) const {
    if (mesh.levels.empty() || m_detail.pixel <= 0.0f) return 0;
    const float scale = std::max({length(item.model.cols[0].xyz()), length(item.model.cols[1].xyz()), length(item.model.cols[2].xyz())});
    if (!(scale > 0.0f)) return 0;
    float away = 1.0f;
    if (!m_detail.flat) { // of its nearest point
        const Box box = boxOf(item, mesh);
        away = length(transformPoint(item.model, (box.min + box.max) * 0.5f) - m_detail.eye) - length(box.max - box.min) * 0.5f * scale;
        if (!(away > 0.0f)) return 0;
    }
    return mesh.levelFor(m_detail.pixel * away / scale);
}

Scene3D::Drawn Scene3D::shadowOf(const DrawItem& item, const GpuMesh& gm) {
    const PipelineKey look = keyOf(item, gm);
    const bool holes = look.blend == MaterialBlend::Cutout;
    Drawn d{&item, &gm, {.blend = look.blend, .doubleSided = look.doubleSided, .textured = holes, .mirrored = look.mirrored, .shadow = true, .posed = look.posed}};
    if (look.shader && reshaped(item, look.blend)) {
        d.key.shader = look.shader;
        d.key.colored = look.colored;
        d.key.textured = true;
        d.block = blockOf(item, false);
    }
    if (d.key.textured) d.textures = texturesOf(*item.gpuMaterial, d.key.shader != 0);
    d.level = levelOf(item, gm);
    return d;
}

bool Scene3D::addOutlined(PassList& passes, const RenderWorld& world, const Camera& camera, SelectionOutline& outline, u32 width, u32 height) {
    m_outlined.clear();
    const Frustum sees(camera.projection(static_cast<float>(width) / static_cast<float>(height)) * camera.view());
    const auto take = [&](const DrawItem& item) {
        const GpuMesh* gm = item.gpuMesh ? item.gpuMesh : mesh(item.mesh);
        if (!gm) return;
        if (const Box box = boxOf(item, *gm); !sees.sees(item.model, box.min, box.max)) return;
        Drawn d = shadowOf(item, *gm);
        if (d.key.blended()) { // all of it, however see-through
            d.key = {.doubleSided = d.key.doubleSided, .mirrored = d.key.mirrored, .shadow = true, .posed = d.key.posed};
            d.textures = d.block = 0;
        }
        m_outlined.push_back(d);
    };
    for (const OutlineDraw::Range& r : world.outline.draws) // m_draws has the world's first, in their order
        for (u32 i = r.first; i < r.first + r.count && i < m_draws.size(); ++i) take(m_draws[i]);
    if (!world.outline.cloths.empty())
        for (usize i = world.draws.size(); i < m_draws.size(); ++i)
            if (std::ranges::any_of(world.outline.cloths, [&](u64 id) { return ((m_draws[i].id ^ id) & ((u64{1} << 54) - 1)) == 0; })) take(m_draws[i]);
    if (m_outlined.empty()) return false;
    std::ranges::stable_sort(m_outlined, {}, &Drawn::order);
    FrameUniforms fu{};
    fu.viewProj = camera.projection(static_cast<float>(width) / static_cast<float>(height)) * camera.view();
    fu.cameraPos = vec4(camera.position, camera.orthoHeight > 0.0f ? 1.0f : 0.0f);
    fu.params.x = world.time;
    passes.add({.name = "Selected meshes",
                .color = {},
                .depth = {.texture = outline.meshes(width, height), .store = rhi::StoreOp::Store},
                .width = width,
                .height = height,
                .record = [this, frame = m_ctx.uniforms(fu)](rhi::CommandList& cmd) {
        u32 n = 0;
        const u32 first = writeObjects(m_outlined, n);
        drawMeshes(cmd, std::span(m_outlined).first(n), first, frame, {});
    }});
    return true;
}

// What throws shadows without being a mesh (D-456): the ball around it, of no size if it throws none.
Particles3D::Ball Scene3D::throws(const ParticleDraw3D& p) const { return Particles3D::casts(p) ? m_particles3D.around(p) : Particles3D::Ball{}; }
Particles3D::Ball Scene3D::throws(const HairDraw& h) const {
    if (!h.shadows) return {};
    return {h.model.cols[3].xyz(), (h.length * 1.2f + h.scalpRadius) * std::max({length(h.model.cols[0].xyz()), length(h.model.cols[1].xyz()), length(h.model.cols[2].xyz())})};
}
// Whether a shadow map sees any of it. The sun's has no near end: what's above it all is drawn at its edge.
static bool onMap(const mat4& viewProj, const Particles3D::Ball& ball) {
    if (ball.radius <= 0.0f) return false;
    const vec4 at = viewProj * vec4(ball.middle, 1.0f);
    const auto& c = viewProj.cols;
    const vec3 x{c[0].x, c[1].x, c[2].x}, y{c[0].y, c[1].y, c[2].y}, w{c[0].w, c[1].w, c[2].w};
    const auto inside = [&](float distance, vec3 normal) { return distance >= -ball.radius * length(normal); };
    return inside(at.w - at.x, w - x) && inside(at.w + at.x, w + x) && inside(at.w - at.y, w - y) && inside(at.w + at.y, w + y);
}

// A number that changes as what throws shadows in a lamp's map moves, or 0 if nothing does.
u64 Scene3D::airCasters(const RenderWorld& world, const mat4& viewProj) const {
    if (m_capture) return 0;
    u64 what = 0;
    const auto add = [&](const auto& it, bool moves) {
        if (!onMap(viewProj, throws(it))) return;
        const u64 mark[] = {it.id, it.generation, moves ? m_ctx.device.frameNumber() + 1 : 0};
        what = mixHash(mixHash(what, mark, sizeof(mark)), &it.model, sizeof(mat4)) | 1;
    };
    for (const ParticleDraw3D& p : world.particles3D) add(p, p.dt > 0.0f || p.spawn > 0);
    for (const HairDraw& h : world.hair) add(h, h.dt > 0.0f);
    return what;
}

void Scene3D::drawAirShadows(rhi::CommandList& cmd, const RenderWorld& world, const mat4& viewProj, u32 frame) {
    if (m_capture) return;
    for (const ParticleDraw3D& p : world.particles3D)
        if (onMap(viewProj, throws(p))) m_particles3D.drawShadow(cmd, p, frame);
    for (const HairDraw& h : world.hair)
        if (onMap(viewProj, throws(h))) m_hair.drawShadow(cmd, h, frame);
}

void Scene3D::addLocalShadows(PassList& passes, const RenderWorld& world) {
    AYANA_PROFILE_SCOPE_IN(Render, "Find what casts the lamps' shadows");
    const bool isNew = !m_localMaps.texture;
    if (isNew) {
        m_localMaps = makeShadowMap(LocalShadows::kSize, LocalShadows::kMaps);
        m_localShadows.forget();
    } else {
        passes.keep(m_localMaps.texture, rhi::ResourceState::ShaderRead);
    }
    std::array<bool, LocalShadows::kMaps> draw{};
    for (std::vector<Drawn>& list : m_localCasters) list.clear();
    for (usize i = 0; i < m_viewLights.size(); ++i) {
        const LocalShadows::Lit& lit = m_localShadows.lights()[i];
        if (!lit.maps) continue;
        std::array<u64, 6> content{};
        content.fill(1469598103934665603ull);
        std::vector<Frustum> sides;
        for (u32 s = 0; s < lit.maps; ++s) sides.emplace_back(m_localShadows.viewProj(lit.first + s));
        const LocalLight& light = m_viewLights[i];
        for (const DrawItem& item : m_draws) {
            const GpuMesh* gm = item.gpuMesh ? item.gpuMesh : mesh(item.mesh);
            if (!gm || !casts(item)) continue;
            const Box box = boxOf(item, *gm);
            const vec3 half = (box.max - box.min) * 0.5f, middle = transformPoint(item.model, (box.min + box.max) * 0.5f) - light.position;
            const float size = length(item.model.cols[0].xyz()) * half.x + length(item.model.cols[1].xyz()) * half.y + length(item.model.cols[2].xyz()) * half.z;
            if (dot(middle, middle) > (light.range + size) * (light.range + size)) continue; // most are far away
            for (u32 s = 0; s < lit.maps; ++s) {
                if (!sides[s].sees(item.model, box.min, box.max)) continue;
                const Drawn d = shadowOf(item, *gm);
                m_localCasters[lit.first + s].push_back(d);
                const u64 what[] = {u64{gm->vertexBuffer.generation} << 32 | gm->vertexBuffer.index, d.key.value(), d.key.textured ? d.textures + 1u : 0u, d.level};
                content[s] = mixHash(mixHash(content[s], &item.model, sizeof(mat4)), what, sizeof(what));
                if (item.firstJoint >= 0) content[s] = mixHash(content[s], &world.joints[static_cast<usize>(item.firstJoint)], item.jointCount * sizeof(mat4));
                if (item.morph) content[s] = mixHash(content[s], &world.shapes[item.firstShape], item.shapeCount * sizeof(float));
                if (d.key.textured) {
                    const MaterialAsset& m = item.gpuMaterial->asset;
                    const float holes[] = {m.opacity, m.cutoff, m.tiling.x, m.tiling.y};
                    content[s] = mixHash(content[s], holes, sizeof(holes));
                    if (d.key.shader) {
                        const auto block = item.gpuMaterial->block(item.values ? std::span(*item.values) : std::span<const MaterialSetting>(), item.gpuMaterial->shader->asset.moves ? world.time : 0.0f, {});
                        content[s] = mixHash(content[s], block.data(), sizeof(block));
                    }
                }
            }
        }
        for (u32 s = 0; s < lit.maps; ++s)
            if (const u64 moving = airCasters(world, m_localShadows.viewProj(lit.first + s))) content[s] = mixHash(content[s], &moving, sizeof(moving)); // D-456
        for (u32 s = 0; s < lit.maps; ++s) draw[lit.first + s] = m_localShadows.stale(lit.first + s, content[s]);
    }
    for (u32 map = 0; map < LocalShadows::kMaps; ++map) {
        if (!draw[map] && !isNew) continue; // what's in it is still right. A new texture needs something everywhere
        std::vector<Drawn>& list = m_localCasters[map];
        std::ranges::stable_sort(list, {}, &Drawn::order);
        m_ctx.stats.shadowMeshes += static_cast<u32>(list.size());
        ++m_ctx.stats.lampMaps;
        FrameUniforms view{};
        view.viewProj = m_localShadows.viewProj(map);
        view.params.y = static_cast<float>(LocalShadows::kSize);
        view.cameraPos = vec4(m_detail.eye, m_detail.flat ? 1.0f : 0.0f);
        passes.add({.name = "LampShadow",
                    .color = {},
                    .depth = {.texture = m_localMaps.texture, .store = rhi::StoreOp::Store, .layer = map},
                    .width = LocalShadows::kSize,
                    .height = LocalShadows::kSize,
                    .record = [this, map, &world, frame = m_ctx.uniforms(view)](rhi::CommandList& cmd) {
            drawAirShadows(cmd, world, m_localShadows.viewProj(map), frame);
            if (m_localCasters[map].empty()) return;
            u32 n = 0;
            const u32 first = writeObjects(m_localCasters[map], n);
            drawMeshes(cmd, std::span(m_localCasters[map]).first(n), first, frame, {});
        }});
    }
}

void Scene3D::destroyShadowMap(ShadowMap& map) {
    if (map.set) m_ctx.device.destroy(map.set);
    if (map.texture) m_ctx.device.destroy(map.texture);
    map = {};
}

void Scene3D::needShadowLayers(u32 layers) {
    if (m_shadowMap.layers == layers) return;
    destroyShadowMap(m_shadowMap);
    m_shadowMap = makeShadowMap(kShadowSize, layers);
}

// The depths of all that casts shadows around the camera, seen from straight above: what's highest at each place is under the open sky, and the rest has a roof (D-369).
void Scene3D::addAbove(PassList& passes, const Camera& camera, FrameUniforms& fu) {
    constexpr float kWide = 96.0f, kTexel = kWide / static_cast<float>(kShadowSize), kUp = 120.0f, kDown = 120.0f; // mesh_pbr.slang has the first
    const auto layer = static_cast<u32>(fu.shadow.x);
    needShadowLayers(layer + 1);
    const WeatherDraw& w = *m_falls;
    // In whole pixels, so that roofs' edges keep still.
    const float x = std::floor(camera.position.x / kTexel) * kTexel, z = std::floor(camera.position.z / kTexel) * kTexel, y = std::floor(camera.position.y);
    const mat4 toAbove = math::lookAt({0, 0, 0}, {0, -1, 0}, {0, 0, -1}); // right is x, up is -z
    const mat4 view = orthographicReverseZ(x - kWide * 0.5f, x + kWide * 0.5f, -z - kWide * 0.5f, -z + kWide * 0.5f, -(y + kUp), -(y - kDown)) * toAbove;
    const mat4 toPicture{{0.5f, 0, 0, 0}, {0, -0.5f, 0, 0}, {0, 0, 1, 0}, {0.5f, 0.5f, 0, 1}};
    fu.above = toPicture * view;
    fu.weather = {w.wet, w.white, w.stars, static_cast<float>(layer + 1)};
    fu.rain = vec4(w.rainWay, w.rain);
    fu.snow = vec4(w.snowWay, w.snow);
    fu.rainCome = vec4(w.rainCome, 0.0f);
    fu.snowCome = vec4(w.snowCome, 0.0f);
    fu.tracks = vec4(w.tracksMiddle.x, w.tracksMiddle.y, w.tracks.pixels ? w.trackDepth : 0.0f, w.trackTime);
    m_roofs.clear();
    const Frustum sees(view);
    for (const DrawItem& item : m_draws) {
        const GpuMesh* gm = item.gpuMesh ? item.gpuMesh : mesh(item.mesh);
        if (!gm || !casts(item)) continue;
        if (const Box box = boxOf(item, *gm); !sees.sees(item.model, box.min, box.max)) continue;
        m_roofs.push_back(shadowOf(item, *gm));
        if (gm->clusters)
            if (const float scale = std::max({length(item.model.cols[0].xyz()), length(item.model.cols[1].xyz()), length(item.model.cols[2].xyz())}); scale > 0.0f)
                m_roofs.back().level = gm->levelFor(kTexel / scale);
    }
    std::ranges::stable_sort(m_roofs, {}, &Drawn::order);
    m_ctx.stats.shadowMeshes += static_cast<u32>(m_roofs.size());
    FrameUniforms light{};
    light.viewProj = view;
    light.cameraPos = vec4(camera.position, camera.orthoHeight > 0.0f ? 1.0f : 0.0f);
    passes.add({.name = "Above",
                .color = {},
                .depth = {.texture = m_shadowMap.texture, .store = rhi::StoreOp::Store, .layer = layer},
                .width = kShadowSize,
                .height = kShadowSize,
                .record = [this, frame = m_ctx.uniforms(light)](rhi::CommandList& cmd) {
        u32 n = 0;
        const u32 first = writeObjects(m_roofs, n);
        drawMeshes(cmd, std::span(m_roofs).first(n), first, frame, {});
    }});
}

void Scene3D::addShadows(PassList& passes, const RenderWorld& world, const Camera& camera, float aspect, FrameUniforms& fu) {
    AYANA_PROFILE_SCOPE_IN(Render, "Fit the shadows");
    const vec3 toSun = normalize(world.sun.direction) * -1.0f;
    float reach = -std::numeric_limits<float>::infinity(); // the highest of them, as the sun sees it
    const auto reaches = [&](const mat4& model, vec3 low, vec3 high) {
        const vec3 half = (high - low) * 0.5f, middle = transformPoint(model, (low + high) * 0.5f);
        const float size = std::abs(dot(toSun, model.cols[0].xyz())) * half.x + std::abs(dot(toSun, model.cols[1].xyz())) * half.y +
                           std::abs(dot(toSun, model.cols[2].xyz())) * half.z;
        if (const float top = dot(toSun, middle) + size; std::isfinite(top)) reach = std::max(reach, top);
    };
    for (const DrawItem& item : m_draws) {
        const GpuMesh* gm = item.gpuMesh ? item.gpuMesh : mesh(item.mesh);
        if (!gm || !casts(item)) continue;
        const Box box = boxOf(item, *gm);
        reaches(item.model, box.min, box.max);
    }
    if (!m_capture)
        for (const FoliageDraw& f : world.foliage) // D-368
            if (std::ranges::any_of(f.kinds, &FoliageDraw::Kind::shadows)) reaches(f.model, f.boxMin, f.boxMax);
    if (!std::isfinite(reach)) return; // nothing casts any
    const std::vector<Cascade> cascades = fitCascades(camera, aspect, world.sun.direction, world.sun.cascades, world.sun.shadowDistance, kShadowSize, reach);
    const auto count = static_cast<u32>(cascades.size());
    needShadowLayers(count + (m_open ? 1 : 0));
    // From -1 to 1 with y up, to a texture's 0 to 1 with y down.
    const mat4 toPicture{{0.5f, 0, 0, 0}, {0, -0.5f, 0, 0}, {0, 0, 1, 0}, {0.5f, 0.5f, 0, 1}};
    fu.shadow = vec4(static_cast<float>(count), world.sun.shadowStrength, world.sun.shadowDistance, 1.0f / static_cast<float>(kShadowSize));
    for (u32 i = 0; i < count; ++i) {
        fu.cascades[i] = toPicture * cascades[i].viewProj;
        fu.cascadeTexels[static_cast<int>(i)] = cascades[i].texel;
        std::vector<Drawn>& list = m_casters[i];
        list.clear();
        const Frustum view(cascades[i].viewProj);
        for (const DrawItem& item : m_draws) {
            const GpuMesh* gm = item.gpuMesh ? item.gpuMesh : mesh(item.mesh);
            if (!gm || !casts(item)) continue;
            if (const Box box = boxOf(item, *gm); !view.sees(item.model, box.min, box.max)) continue;
            list.push_back(shadowOf(item, *gm));
            // Virtualized geometry (D-289): the view draws its clusters, not a level of this mesh, so its shadow needn't match one.
            // Off by a texel of this map at most: no finer than the map can show.
            if (gm->clusters)
                if (const float scale = std::max({length(item.model.cols[0].xyz()), length(item.model.cols[1].xyz()), length(item.model.cols[2].xyz())}); scale > 0.0f)
                    list.back().level = gm->levelFor(cascades[i].texel / scale);
        }
        std::ranges::stable_sort(list, {}, &Drawn::order);
        m_ctx.stats.shadowMeshes += static_cast<u32>(list.size());
        FrameUniforms light{};
        light.viewProj = cascades[i].viewProj;
        light.params.y = static_cast<float>(kShadowSize);
        light.cameraPos = vec4(camera.position, camera.orthoHeight > 0.0f ? 1.0f : 0.0f);
        const bool plants = !m_capture && m_foliage.any(); // D-368: slot 0 is the view's
        if (plants) m_foliage.cull(passes, world, i + 1, {.frustum = view, .eye = camera.position, .flat = m_detail.flat, .pixel = m_detail.pixel, .furthest = world.sun.shadowDistance, .shadows = true});
        passes.add({.name = "SunShadow",
                    .color = {},
                    .depth = {.texture = m_shadowMap.texture, .store = rhi::StoreOp::Store, .layer = i},
                    .width = kShadowSize,
                    .height = kShadowSize,
                    .record = [this, i, plants, &world, sunView = light.viewProj, frame = m_ctx.uniforms(light)](rhi::CommandList& cmd) {
            if (plants) drawPlants(cmd, i + 1, Foliage::Into::Shadow, frame, {});
            drawAirShadows(cmd, world, sunView, frame);
            u32 n = 0;
            const u32 first = writeObjects(m_casters[i], n);
            drawMeshes(cmd, std::span(m_casters[i]).first(n), first, frame, {});
        }});
    }
}

void Scene3D::fullscreen(rhi::CommandList& cmd, rhi::PipelineHandle pipeline, u32 frame, rhi::DescriptorSetHandle texture, rhi::DescriptorSetHandle second) {
    const u32 offsets[1] = {frame};
    cmd.setPipeline(pipeline);
    cmd.bindDescriptorSet(0, m_frameSet, offsets);
    if (texture) cmd.bindDescriptorSet(1, texture);
    if (second) cmd.bindDescriptorSet(2, second);
    cmd.draw(3);
    ++m_ctx.stats.drawCalls;
}

Scene3D::PipelineKey Scene3D::keyOf(const DrawItem& item, const GpuMesh& mesh) const {
    PipelineKey key{.mirrored = mirrored(item.model), .colored = has(mesh.streams(), VertexStreams::Colors), .posed = item.firstJoint >= 0 && has(mesh.streams(), VertexStreams::Skin)};
    // Only what's smooth enough to mirror something is drawn with rays, or can be wet: a shader that can trace takes longer even where it doesn't.
    key.rays = m_traced && (m_wet || item.material.roughness < 0.6f || (item.gpuMaterial && item.gpuMaterial->asset.clearCoat > 0.0f));
    if (!item.gpuMaterial) return key;
    const GpuMaterial& m = *item.gpuMaterial;
    key.blend = m.asset.blend;
    key.doubleSided = m.asset.doubleSided;
    key.normalMapped = m.normal && has(mesh.streams(), VertexStreams::Tangents); // without tangents it can't be read
    key.textured = key.normalMapped || m.baseColor || m.metallicRoughness || m.emissive || m.occlusion || key.blend == MaterialBlend::Cutout;
    if (const GpuShader* s = m.shaderFor(ShaderUse::Mesh)) {
        key.shader = static_cast<u32>(s->id);
        key.textured = true; // it has its textures in any case
        if (s->asset.cutout && key.blend == MaterialBlend::Opaque) key.blend = MaterialBlend::Cutout;
    }
    key.rich = !key.shader && m.asset.rich(); // D-361
    return key;
}

rhi::PipelineHandle Scene3D::pipelineFor(PipelineKey key, const GpuMaterial* material) {
    key.rays = key.rays && !key.shader && !key.shadow && !key.early && !key.wire;
    auto it = m_meshes.end(); // the project's shaders have theirs in m_custom
    if (!key.shader) {
        bool isNew = false;
        std::tie(it, isNew) = m_meshes.try_emplace(key.value());
        if (!isNew) return it->second;
    }
    AYANA_PROFILE_SCOPE_IN(Render, "Make a pipeline");
    const auto shader = [&](rhi::ShaderStage stage, std::string_view entry) {
        const bool rays = key.rays && stage == rhi::ShaderStage::Fragment; // the vertex shaders are the same ones
        if (rays && key.rich) return m_ctx.shader(shaders::mesh_rich_rays::codes(), stage, entry, entry);
        if (rays) return m_ctx.shader(shaders::mesh_pbr_rays::codes(), stage, entry, entry);
        if (key.rich) return m_ctx.shader(shaders::mesh_rich::codes(), stage, entry, entry);
        return m_ctx.shader(shaders::mesh_pbr::codes(), stage, entry, entry);
    };
    if (key.far) { // D-464: its corners are only numbers
        const rhi::DescriptorSetLayoutHandle sets[] = {m_ctx.ringLayout, m_mapsLayout, m_viewLayout};
        const rhi::Format motion[] = {Screen::kMotionFormat};
        const auto code = [&](rhi::ShaderStage stage, std::string_view entry) { return key.early ? m_ctx.shader(shaders::mesh_motion::codes(), stage, entry, entry) : shader(stage, entry); };
        return it->second = m_ctx.pipeline({.vertexShader = code(rhi::ShaderStage::Vertex, "vsFar"),
                                            .fragmentShader = code(rhi::ShaderStage::Fragment, key.samples && !key.early ? "fsFarSamples" : "fsFar"),
                                            .setLayouts = std::span(sets).first(key.early ? 2 : 3),
                                            .cullMode = rhi::CullMode::None,
                                            .wireframe = key.wire,
                                            .depth = {true, true, rhi::CompareOp::Greater},
                                            .colorFormats = key.early ? std::span<const rhi::Format>(motion) : std::span<const rhi::Format>(kHdrFormats),
                                            .depthFormat = kDepthFormat,
                                            .sampleCount = key.samples && !key.early ? 4u : 1u,
                                            .debugName = "FarPicture"});
    }
    const bool cutout = key.blend == MaterialBlend::Cutout;
    const VertexInput input = vertexInput(key.streams());
    const rhi::DescriptorSetLayoutHandle customLayouts[] = {m_ctx.ringLayout, m_customLayout, m_viewLayout, m_jointLayout};
    const rhi::DescriptorSetLayoutHandle layouts[] = {m_ctx.ringLayout, m_mapsLayout, m_viewLayout, m_jointLayout}, shadowLayouts[] = {m_ctx.ringLayout, m_mapsLayout, m_jointLayout};
    const rhi::CullMode cull = key.shell ? (key.mirrored ? rhi::CullMode::Back : rhi::CullMode::Front) : key.doubleSided ? rhi::CullMode::None : key.mirrored ? rhi::CullMode::Front : rhi::CullMode::Back;
    if (key.shadow && key.shader) // D-457: where the project's shader puts it
        return m_custom.get(material->shader, ShaderUse::Mesh, key.value(),
                            {.vertexAttributes = input.attributes,
                             .vertexBuffers = input.buffers,
                             .setLayouts = std::span(customLayouts).first(key.posed ? 4 : 2),
                             .cullMode = cull,
                             .depth = {.testEnable = true, .writeEnable = true, .biasSlope = -1.5f},
                             .depthFormat = rhi::Format::D32Float,
                             .debugName = "MeshCustomShadow"},
                            key.posed ? (key.colored ? "vsPosedColored" : "vsPosed") : key.colored ? "vsColored" : "vsMain", cutout ? "fsCustomShadow" : "");
    if (key.shadow) {
        const auto depthOnly = [&](rhi::ShaderStage stage, std::string_view entry) {
            return m_ctx.shader(shaders::mesh_shadow::codes(), stage, entry, entry);
        };
        return it->second = m_ctx.pipeline({.vertexShader = depthOnly(rhi::ShaderStage::Vertex, key.posed ? "vsPosed" : "vsMain"),
                                            .fragmentShader = cutout ? depthOnly(rhi::ShaderStage::Fragment, "fsCutout") : rhi::ShaderHandle{},
                                            .vertexAttributes = input.attributes,
                                            .vertexBuffers = input.buffers,
                                            .setLayouts = std::span(shadowLayouts).first(key.posed ? 3 : cutout ? 2 : 1),
                                            .cullMode = cull,
                                            // Away from the sun, more where it grazes the surface, which would else shadow itself.
                                            .depth = {.testEnable = true, .writeEnable = true, .biasSlope = -1.5f},
                                            .depthFormat = rhi::Format::D32Float,
                                            .sampleCount = key.samples ? 4u : 1u,
                                            .debugName = "MeshShadow"});
    }
    if (key.early) {
        const auto early = [&](rhi::ShaderStage stage, std::string_view entry) { return m_ctx.shader(shaders::mesh_motion::codes(), stage, entry, entry); };
        const rhi::Format motion[] = {Screen::kMotionFormat};
        if (key.shader)
            return m_custom.get(material->shader, ShaderUse::Mesh, key.value(),
                                {.vertexAttributes = input.attributes,
                                 .vertexBuffers = input.buffers,
                                 .setLayouts = std::span(customLayouts).first(key.posed ? 4 : 2),
                                 .cullMode = cull,
                                 .depth = {true, true, rhi::CompareOp::Greater},
                                 .colorFormats = motion,
                                 .depthFormat = kDepthFormat,
                                 .debugName = "MeshCustomEarly"},
                                key.posed ? (key.colored ? "vsEarlyPosedColored" : "vsEarlyPosed") : key.colored ? "vsEarlyColored" : "vsEarly", cutout ? "fsEarlyCutout" : "fsEarly");
        return it->second = m_ctx.pipeline({.vertexShader = early(rhi::ShaderStage::Vertex, key.posed ? "vsPosed" : "vsMain"),
                                            .fragmentShader = early(rhi::ShaderStage::Fragment, cutout ? "fsCutout" : "fsMain"),
                                            .vertexAttributes = input.attributes,
                                            .vertexBuffers = input.buffers,
                                            .setLayouts = std::span(shadowLayouts).first(key.posed ? 3 : cutout ? 2 : 1),
                                            .cullMode = cull,
                                            .depth = {true, true, rhi::CompareOp::Greater},
                                            .colorFormats = motion,
                                            .depthFormat = kDepthFormat,
                                            .debugName = "MeshEarly"});
    }
    const rhi::BlendState mixed[] = {{.enable = true}};
    const rhi::BlendState added[] = {{.enable = true,
                                      .srcColor = rhi::BlendFactor::SrcAlpha,
                                      .dstColor = rhi::BlendFactor::One,
                                      .srcAlpha = rhi::BlendFactor::Zero,
                                      .dstAlpha = rhi::BlendFactor::One}};
    std::string entry = key.posed ? "vsPosed" : "vs";
    if (key.normalMapped) entry += "Mapped";
    if (key.colored) entry += "Colored";
    if (entry == "vs") entry = "vsMain";
    rhi::GraphicsPipelineDesc desc{
        .vertexAttributes = input.attributes,
        .vertexBuffers = input.buffers,
        .setLayouts = std::span(layouts).first(key.posed ? 4 : 3),
        .cullMode = cull,
        .wireframe = key.wire,
        .depth = {true, !key.blended(), rhi::CompareOp::Greater},
        .colorFormats = kHdrFormats,
        .depthFormat = kDepthFormat,
        .sampleCount = key.samples ? 4u : 1u,
        .debugName = "MeshPBR"};
    if (key.blend == MaterialBlend::Transparent) desc.blend = mixed;
    if (key.blend == MaterialBlend::Additive) desc.blend = added;
    if (key.shader) {
        desc.setLayouts = std::span(customLayouts).first(key.posed ? 4 : 3);
        desc.debugName = "MeshCustom";
        if (key.cover) {
            const rhi::BlendState nothing[] = {{.enable = true, .srcColor = rhi::BlendFactor::Zero, .dstColor = rhi::BlendFactor::One, .srcAlpha = rhi::BlendFactor::Zero, .dstAlpha = rhi::BlendFactor::One}};
            desc.blend = nothing;
            desc.depth.writeEnable = true;
            return m_custom.get(material->shader, ShaderUse::Mesh, key.value(), desc, entry, "fsNothing");
        }
        return m_custom.get(material->shader, ShaderUse::Mesh, key.value(), desc, entry, key.normalMapped ? (cutout ? "fsCustomMappedCutout" : "fsCustomMapped") : cutout ? "fsCustomCutout" : "fsCustom");
    }
    desc.vertexShader = shader(rhi::ShaderStage::Vertex, entry);
    desc.fragmentShader = shader(rhi::ShaderStage::Fragment, key.normalMapped ? (cutout ? "fsMappedCutout" : "fsMapped")
                                                             : key.textured   ? (cutout ? "fsTexturedCutout" : "fsTextured")
                                                                              : "fsMain");
    return it->second = m_ctx.pipeline(desc);
}

u32 Scene3D::texturesOf(const GpuMaterial& m, bool custom) {
    const auto [known, isNew] = m_materialSets.try_emplace({&m, custom});
    if (!isNew) return known->second;
    const auto or_ = [](rhi::TextureHandle t, rhi::TextureHandle other) { return t ? t : other; };
    TextureSetKey key{or_(m.baseColor, m_ctx.white), or_(m.metallicRoughness, m_ctx.white), or_(m.normal, m_flat),
                            or_(m.emissive, m_ctx.white), or_(m.occlusion, m_ctx.white), rhi::TextureHandle{static_cast<u32>(m.sampling), 0}};
    if (custom) {
        std::ranges::copy(m.textures, key.begin() + 6);
        key.back() = {1, 0};
    }
    const auto [at, isNewSet] = m_textureSetAt.try_emplace(key, static_cast<u32>(m_textureSets.size()));
    known->second = at->second;
    if (!isNewSet) return at->second;
    const rhi::DescriptorSetHandle set = m_ctx.device.createDescriptorSet(custom ? m_customLayout : m_mapsLayout);
    const rhi::DescriptorWrite writes[] = {{.binding = 0, .texture = key[0]},
                                           {.binding = 1, .texture = key[1]},
                                           {.binding = 2, .texture = key[2]},
                                           {.binding = 3, .texture = key[3]},
                                           {.binding = 4, .texture = key[4]},
                                           {.binding = 5, .sampler = m.sampling == GpuMaterial::Sampling::SpritePixelated ? m_spritePixelated
                                                                    : m.sampling == GpuMaterial::Sampling::SpriteSmooth  ? m_spriteSmooth
                                                                                                                          : m_mapSampler}};
    m_ctx.device.updateDescriptorSet(set, writes);
    if (custom) m_ctx.device.updateDescriptorSet(set, m_ctx.customWrites(m.textures));
    m_textureSets.emplace_back(key, set);
    return at->second;
}

u32 Scene3D::blockOf(const DrawItem& item, bool shell) { // a sprite has its texture's size where a mesh has these two
    const auto [block, isNew] = m_blocks.try_emplace({item.gpuMaterial, item.values.get(), shell});
    if (isNew) block->second = m_ctx.customBlock(*item.gpuMaterial, item.values.get(), {shell ? 1.0f : 0.0f, m_passed});
    return block->second;
}

void Scene3D::releaseStaleTextureSets() {
    const usize before = m_textureSets.size();
    std::erase_if(m_textureSets, [&](const auto& entry) { // a reloaded texture's
        const TextureSetKey& key = entry.first;
        bool gone = false;
        for (usize i = 0; i + 1 < key.size(); ++i) gone |= i != 5 && key[i] && !m_ctx.device.textureDesc(key[i]); // the 6th and the last aren't textures
        if (!gone) return false;
        m_ctx.device.destroy(entry.second);
        return true;
    });
    if (m_textureSets.size() == before) return;
    m_textureSetAt.clear();
    for (usize i = 0; i < m_textureSets.size(); ++i) m_textureSetAt.emplace(m_textureSets[i].first, static_cast<u32>(i));
}

void Scene3D::sortMeshes(const RenderWorld& world, // its meshes: m_draws
                         const Camera& camera, const Frustum& view, bool samples) {
    AYANA_PROFILE_SCOPE_IN(Render, "Sort the meshes");
    m_solid.clear();
    m_blended.clear();
    m_virtualDraws.clear();
    m_farItems.clear();
    const auto far = [&](std::span<const DrawItem> parts) { // whether these are drawn as a picture (D-464)
        if (!(m_detail.far > 0.0f) || m_capture || world.shading != Shading::Lit) return false;
        const DrawItem& first = parts.front();
        if (!std::ranges::all_of(parts, FarPictures::can)) return false;
        const bool posed = first.firstJoint >= 0;
        vec3 low = posed ? first.moments->boxMin : first.gpuMesh->boundsMin, high = posed ? first.moments->boxMax : first.gpuMesh->boundsMax;
        u32 triangles = 0;
        for (const DrawItem& p : parts) {
            if (!posed) low = math::min(low, p.gpuMesh->boundsMin), high = math::max(high, p.gpuMesh->boundsMax);
            triangles += p.gpuMesh->level(levelOf(p, *p.gpuMesh)).indexCount / 3;
        }
        if (triangles < FarPictures::kFewest) return false;
        const float scale = std::max({length(first.model.cols[0].xyz()), length(first.model.cols[1].xyz()), length(first.model.cols[2].xyz())}), across = length(high - low) * scale;
        const float away = m_detail.flat ? 1.0f : length(transformPoint(first.model, (low + high) * 0.5f) - m_detail.eye);
        if (!(across > 0.0f) || across > m_detail.far * (posed ? m_detail.farPosed : 1.0f) * away) return false;
        if (!view.sees(first.model, low, high)) return m_ctx.stats.meshesOutside += static_cast<u32>(parts.size()), true;
        const FarPictures::Picture* picture = m_far->of(parts);
        if (!picture) return false;
        DrawItem card = first;
        card.gpuMesh = &picture->card;
        card.gpuMaterial = &picture->material;
        card.firstJoint = -1;
        if (posed) card.decals = false; // as on the character: only its own, and it has none
        if (!first.gpuMaterial) card.tint = {1, 1, 1}; // it's in the pictures
        Drawn d{nullptr, &picture->card, {.blend = MaterialBlend::Cutout, .doubleSided = true, .textured = true, .samples = samples, .rich = picture->material.asset.rich(), .far = true}};
        d.textures = texturesOf(picture->material);
        d.distance = away;
        const std::array<u32, 2> sheet = picture->sheet.packed(card.moment); // which pictures: kept where a card has nothing else
        card.firstShape = sheet[0];
        card.shapeCount = sheet[1];
        m_farItems.push_back(card);
        m_solid.push_back(d);
        return true;
    };
    u32 together = 0; // how many of the next ones were drawn with the first of them
    for (const DrawItem& item : m_draws) {
        if (together > 0) {
            --together;
            continue;
        }
        if (const auto at = static_cast<usize>(&item - m_draws.data()); item.parts > 0 && at + item.parts <= m_draws.size() && far(m_draws.subspan(at, item.parts))) {
            together = item.parts - 1;
            continue;
        }
        const GpuMesh* gm = item.gpuMesh ? item.gpuMesh : mesh(item.mesh);
        if (!gm) continue;
        if (const Box box = boxOf(item, *gm); !view.sees(item.model, box.min, box.max)) {
            ++m_ctx.stats.meshesOutside;
            continue;
        }
        Drawn d{&item, gm, keyOf(item, *gm)};
        d.key.samples = samples;
        d.key.wire = world.shading == Shading::Wireframe;
        if (d.key.textured) d.textures = texturesOf(*item.gpuMaterial, d.key.shader != 0);
        if (d.key.shader) {
            d.block = blockOf(item, false);
        }
        d.level = levelOf(item, *gm);
        const vec3 away = item.model.cols[3].xyz() - camera.position;
        d.distance = camera.orthoHeight > 0.0f ? dot(away, camera.forward()) : length(away);
        // Its clusters (D-289, D-362), but for what only the ordinary mesh can do: holes, blending, a pose, the project's shaders.
        const bool virtualized = gm->clusters && d.key.blend == MaterialBlend::Opaque && !d.key.posed && !d.key.shader;
        (virtualized ? m_virtualDraws : d.key.blended() ? m_blended : m_solid).push_back(d);
        if (d.key.shader && item.gpuMaterial->shader->asset.shell && !d.key.wire && world.shading == Shading::Lit) {
            // A see-through mesh doesn't hide the inside of its shell, so its depth does, once it's drawn itself (D-457). All three at
            // one distance, they stay together and in this order.
            std::vector<Drawn>& into = d.key.blended() ? m_blended : m_solid;
            if (d.key.blended()) {
                Drawn cover = d;
                cover.key.cover = true;
                into.push_back(cover);
                d.key.blend = MaterialBlend::Opaque;
            }
            d.key.shell = true;
            d.block = blockOf(item, true);
            into.push_back(d);
        }
    }
    for (usize i = 0, n = 0; i < m_solid.size() && n < m_farItems.size(); ++i) // now that they stay where they are
        if (!m_solid[i].item) m_solid[i].item = &m_farItems[n++];
    m_ctx.stats.farPictures = static_cast<u32>(m_farItems.size());
    // Solid ones with their likes, which are then drawn together; blended ones from the furthest to the nearest, so they mix right.
    std::ranges::stable_sort(m_solid, {}, &Drawn::order);
    std::ranges::stable_sort(m_virtualDraws, {}, &Drawn::order);
    std::ranges::stable_sort(m_blended, std::greater{}, &Drawn::distance);
}

bool Scene3D::findOccluders(const Camera& camera, bool samples) {
    constexpr usize kFewest = 24;         // meshes in view: fewer aren't worth a look
    constexpr float kSize = 0.12f;        // of the view's height, that hides something
    constexpr usize kMost = 256;
    constexpr u32 kTriangles = 100'000;   // altogether: they're drawn twice
    m_occluders.clear();
    if (m_solid.size() < kFewest) return false;
    std::vector<std::pair<float, const Drawn*>> large;
    for (const Drawn& d : m_solid) {
        if (d.key.blend != MaterialBlend::Opaque || d.key.posed) continue;
        if (d.key.shader && d.item->gpuMaterial->shader->asset.vertex) continue; // it isn't where its mesh says
        const mat4& m = d.item->model;
        const vec3 half = (d.mesh->boundsMax - d.mesh->boundsMin) * 0.5f;
        const float sides[3] = {length(m.cols[0].xyz()) * half.x, length(m.cols[1].xyz()) * half.y, length(m.cols[2].xyz()) * half.z};
        // A pole is long, but it's the second side that says how much is behind it.
        const float most = std::max({sides[0], sides[1], sides[2]}), least = std::min({sides[0], sides[1], sides[2]}), second = sides[0] + sides[1] + sides[2] - most - least;
        float size = 2.0f * second;
        if (camera.orthoHeight > 0.0f) size /= camera.orthoHeight;
        else if (const float away = length(transformPoint(m, (d.mesh->boundsMin + d.mesh->boundsMax) * 0.5f) - camera.position) - most; away > 0.0f) size /= 2.0f * away * std::tan(camera.fovY * 0.5f);
        else size = 1e9f; // it's around the camera
        if (size > kSize) large.emplace_back(size, &d);
    }
    std::ranges::stable_sort(large, std::greater{}, &std::pair<float, const Drawn*>::first);
    u32 triangles = 0;
    for (const auto& [size, d] : large) {
        const u32 more = d->mesh->level(d->level).indexCount / 3;
        if (m_occluders.size() == kMost) break;
        if (triangles + more > kTriangles) continue;
        triangles += more;
        Drawn o = *d;
        o.key = {.doubleSided = d->key.doubleSided, .mirrored = d->key.mirrored, .shadow = true, .samples = samples}; // only its depth, and a little further away than it is
        o.textures = 0;
        m_occluders.push_back(o);
    }
    std::ranges::stable_sort(m_occluders, {}, &Drawn::order);
    return !m_occluders.empty();
}

void Scene3D::addOcclusion(PassList& passes, const mat4& viewProj, const SceneTarget& scene, u32 frame) {
    m_solidBoxes.clear();
    m_solidBatches.clear();
    for (usize i = 0; i < m_solid.size(); ++i) {
        const Drawn& d = m_solid[i];
        const Box box = boxOf(*d.item, *d.mesh);
        m_solidBoxes.push_back({vec4(box.min, 1), vec4(box.max, 1)});
        if (i > 0 && d.alike(m_solid[i - 1])) {
            ++m_solidBatches.back().count;
            continue;
        }
        const MeshLevel level = d.mesh->level(d.level);
        m_solidBatches.push_back({static_cast<u32>(i), 1, level.indexCount, level.firstIndex});
    }
    const bool samples = scene.hdrSamples.valid();
    m_occlusion.prepare(scene.width, scene.height, samples);
    passes.add({.name = "Occluders",
                .color = {},
                .depth = {.texture = samples ? m_occlusion.samples() : m_occlusion.depth(), .store = samples ? rhi::StoreOp::DontCare : rhi::StoreOp::Store,
                          .resolve = samples ? m_occlusion.depth() : rhi::TextureHandle{}, .resolveFurthest = true},
                .width = m_occlusion.width(),
                .height = m_occlusion.height(),
                .record = [this, frame](rhi::CommandList& cmd) {
        u32 n = 0;
        const u32 first = writeObjects(m_occluders, n);
        drawMeshes(cmd, std::span(m_occluders).first(n), first, frame, {});
    }});
    passes.add({.name = "Occlusion", .reads = {m_occlusion.depth()}, .color = {}, .depth = {}, .compute = true, .record = [this, viewProj](rhi::CommandList& cmd) {
        u32 n = 0;
        const u32 first = writeObjects(m_solid, n);
        if (n < m_solid.size()) { // far too many: those that fit, whole batches of them
            while (!m_solidBatches.empty() && m_solidBatches.back().first >= n) m_solidBatches.pop_back();
            m_solidBatches.back().count = std::min(m_solidBatches.back().count, n - m_solidBatches.back().first);
            m_solid.resize(n);
            m_solidBoxes.resize(n);
        }
        m_occlusion.cull(cmd, viewProj, m_objects, first, m_solidBoxes, m_solidBatches, m_view);
    }});
}

void Scene3D::drawMeshes(rhi::CommandList& cmd, std::span<const Drawn> meshes, u32 firstObject, u32 frame, rhi::DescriptorSetHandle view, bool culled, bool early) {
    const u32 offsets[1] = {frame};
    u64 arguments = 0; // in m_occlusion.draws()
    std::optional<u64> bound;
    std::optional<std::pair<u32, u32>> textures; // the set, and its block
    for (usize i = 0; i < meshes.size();) {
        const Drawn& d = meshes[i];
        usize end = i + 1;
        while (end < meshes.size() && meshes[end].alike(d)) ++end;
        const auto count = static_cast<u32>(end - i);
        PipelineKey key = d.key;
        if (early && key.shell) { // it isn't the surface that's smoothed and shaded
            if (culled) arguments += sizeof(rhi::DrawIndexedArguments);
            i = end;
            continue;
        }
        const bool own = key.shader && reshaped(*d.item, key.blend); // in its shader's shape
        if (early) key = {.blend = key.blend, .doubleSided = key.doubleSided, .textured = own || key.blend == MaterialBlend::Cutout, .mirrored = key.mirrored, .colored = own && key.colored, .posed = key.posed, .early = true, .far = key.far, .shader = own ? key.shader : 0};
        if (bound != key.value()) {
            bound = key.value();
            textures.reset();
            const rhi::PipelineHandle pipeline = pipelineFor(key, d.item->gpuMaterial);
            if (!pipeline) { // the project's shader, which the driver didn't take
                bound.reset();
                if (culled) arguments += sizeof(rhi::DrawIndexedArguments);
                i = end;
                continue;
            }
            cmd.setPipeline(pipeline);
            cmd.bindDescriptorSet(0, culled ? m_occlusion.visible() : m_objects.set, offsets);
            if (view) cmd.bindDescriptorSet(2, view);
            if (key.posed) cmd.bindDescriptorSet((key.shadow || key.early) && !key.shader ? 2 : 3, m_jointSet);
        }
        // What the early pass draws as the engine would takes the engine's kind of set.
        if (const std::pair set{early && d.key.shader && !key.shader && key.textured ? texturesOf(*d.item->gpuMaterial) : d.textures, d.block}; key.textured && textures != set) {
            textures = set;
            const u32 block[1] = {set.second};
            cmd.bindDescriptorSet(1, m_textureSets[set.first].second, key.shader ? std::span<const u32>(block) : std::span<const u32>());
        }
        if (!key.far) bindVertices(cmd, *d.mesh, key.streams());
        cmd.setIndexBuffer(d.mesh->indexBuffer, d.mesh->indexType);
        const MeshLevel level = d.mesh->level(d.level);
        if (culled) cmd.drawIndexedIndirect(m_occlusion.draws(), std::exchange(arguments, arguments + sizeof(rhi::DrawIndexedArguments)), 1, m_occlusion.objectRoom());
        else cmd.drawIndexed(level.indexCount, count, level.firstIndex, 0, firstObject + static_cast<u32>(i)); // each finds its own data by its number
        ++m_ctx.stats.drawCalls;
        if (!key.shadow && !key.early && !key.shell && !key.cover) m_ctx.stats.meshes += count;
        m_ctx.stats.triangles += level.indexCount / 3 * count;
        i = end;
    }
}

} // namespace ayana::render
