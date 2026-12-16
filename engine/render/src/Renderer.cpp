#include "ayana/render/Renderer.h"

#include "ayana/core/Assert.h"
#include "ayana/core/Log.h"
#include "ayana/core/Memory.h"
#include "ayana/core/Profile.h"

#include <ayana/shaders/bloom.h>
#include <ayana/shaders/grid.h>
#include <ayana/shaders/grid2d.h>
#include <ayana/shaders/light2d.h>
#include <ayana/shaders/water2d.h>
#include <ayana/shaders/mesh_pbr.h>
#include <ayana/shaders/sky.h>
#include <ayana/shaders/sprite.h>
#include <ayana/shaders/tonemap.h>

#include <algorithm>
#include <limits>
#include <cstring>
#include <optional>

namespace ayana::render {

using namespace math;

namespace {

constexpr rhi::Format kHdrFormat = rhi::Format::RGBA16Float;
constexpr rhi::Format kDepthFormat = rhi::Format::D32Float;

// Mirrors FrameData / ObjectData in shaders/common.slang.
struct alignas(16) FrameUniforms {
    mat4 view, proj, viewProj, invViewProj;
    vec4 cameraPos, lightDir, lightColor, skyColor, groundColor, params;
};
struct alignas(16) SpriteFrameUniforms {
    mat4 viewProj;
    vec4 params; // x = alpha cutoff, y = the first sprite (light2d only; sprites use the vertex id), zw = 1 / target size
};
struct alignas(16) BloomUniforms {
    vec4 params; // x = the pass's output weight
};
struct alignas(16) WaterUniforms { // water2d.slang
    mat4 viewProj;
    vec4 rect, tint, ripple, params;
};
struct alignas(16) Grid2DUniforms {
    mat4 invViewProj;
    vec4 params; // x = cell size, y = world units per screen pixel, z = an art pixel's size, w = how strongly those show
    vec4 color;
    vec4 cells; // x = 1 with the cells and axes, 0 = the art's pixels only
};
// Mirrors `SpriteData` in shaders/sprite.slang (64 bytes).
struct SpriteInstance {
    float center[2];
    float size[2];
    float uvRect[4];
    float color[4];
    float rotDepth[2];
    float emissive;
    float pad;
};
static_assert(sizeof(SpriteInstance) == 64);

struct alignas(16) ObjectInstance {
    mat4 model, normalMatrix;
    vec4 baseColor, material;
};
static_assert(sizeof(ObjectInstance) == 160);

} // namespace

rhi::ShaderHandle Renderer::loadShader(std::span<const u8> msl, std::span<const u8> spirv, rhi::ShaderStage stage,
                                       std::string_view entry, std::string_view name) {
    rhi::ShaderHandle h = m_device->createShader(rhi::shaderDesc(*m_device, msl, spirv, stage, entry, name));
    if (h) m_shaders.push_back(h);
    return h;
}

bool Renderer::init(rhi::Device& device, rhi::Format outputFormat) {
    AYANA_PROFILE_FUNCTION();
    m_device = &device;
    m_outputFormat = outputFormat;

    m_uniformRing = device.createBuffer({.size = u64{kRingBytesPerFrame} * rhi::kMaxFramesInFlight,
                                         .usage = rhi::BufferUsage::Uniform,
                                         .memory = rhi::MemoryType::Upload,
                                         .debugName = "UniformRing"});
    m_ringCpu = static_cast<u8*>(device.mappedPointer(m_uniformRing));

    const rhi::DescriptorBinding sceneBindings[] = {
        {0, rhi::DescriptorType::UniformBufferDynamic, rhi::ShaderStage::AllGraphics},
    };
    m_sceneLayout = device.createDescriptorSetLayout({sceneBindings});
    const rhi::DescriptorBinding tonemapBindings[] = {
        {0, rhi::DescriptorType::SampledTexture, rhi::ShaderStage::Fragment},
        {1, rhi::DescriptorType::Sampler, rhi::ShaderStage::Fragment},
    };
    m_tonemapLayout = device.createDescriptorSetLayout({tonemapBindings});

    m_sceneSet = device.createDescriptorSet(m_sceneLayout);
    const rhi::DescriptorWrite sceneWrites[] = {
        {.binding = 0, .buffer = m_uniformRing, .offset = 0, .range = sizeof(FrameUniforms)},
    };
    device.updateDescriptorSet(m_sceneSet, sceneWrites);

    m_linearClamp = device.createSampler({.addressU = rhi::AddressMode::ClampToEdge,
                                          .addressV = rhi::AddressMode::ClampToEdge,
                                          .addressW = rhi::AddressMode::ClampToEdge});

    using rhi::ShaderStage;
    const auto meshVs = loadShader(shaders::mesh_pbr::metalCode(), shaders::mesh_pbr::spirvCode(), ShaderStage::Vertex, "vsMain", "mesh_pbr.vs");
    const auto meshFs = loadShader(shaders::mesh_pbr::metalCode(), shaders::mesh_pbr::spirvCode(), ShaderStage::Fragment, "fsMain", "mesh_pbr.fs");
    const auto skyVs = loadShader(shaders::sky::metalCode(), shaders::sky::spirvCode(), ShaderStage::Vertex, "vsMain", "sky.vs");
    const auto skyFs = loadShader(shaders::sky::metalCode(), shaders::sky::spirvCode(), ShaderStage::Fragment, "fsMain", "sky.fs");
    const auto gridVs = loadShader(shaders::grid::metalCode(), shaders::grid::spirvCode(), ShaderStage::Vertex, "vsMain", "grid.vs");
    const auto gridFs = loadShader(shaders::grid::metalCode(), shaders::grid::spirvCode(), ShaderStage::Fragment, "fsMain", "grid.fs");
    const auto tmVs = loadShader(shaders::tonemap::metalCode(), shaders::tonemap::spirvCode(), ShaderStage::Vertex, "vsMain", "tonemap.vs");
    const auto tmFs = loadShader(shaders::tonemap::metalCode(), shaders::tonemap::spirvCode(), ShaderStage::Fragment, "fsMain", "tonemap.fs");

    const rhi::Format hdrFormats[] = {kHdrFormat};
    const rhi::DescriptorSetLayoutHandle sceneLayouts[] = {m_sceneLayout};
    const rhi::DescriptorBinding ringBindings[] = {
        {0, rhi::DescriptorType::UniformBufferDynamic, rhi::ShaderStage::AllGraphics},
        {1, rhi::DescriptorType::StorageBuffer, rhi::ShaderStage::Vertex},
    };
    m_ringLayout = device.createDescriptorSetLayout({ringBindings});
    const rhi::DescriptorSetLayoutHandle meshLayouts[] = {m_ringLayout};
    m_spriteRing = {.what = "sprites", .stride = kSpriteInstanceBytes, .perFrame = 32768, .maxPerFrame = 1u << 20,
                    .uniformRange = sizeof(SpriteFrameUniforms)};
    m_objectRing = {.what = "meshes", .stride = sizeof(ObjectInstance), .perFrame = 1024, .maxPerFrame = 1u << 18,
                    .uniformRange = sizeof(FrameUniforms)};
    createRing(m_spriteRing, m_spriteRing.perFrame);
    createRing(m_objectRing, m_objectRing.perFrame);

    m_skyPipeline = device.createGraphicsPipeline({.vertexShader = skyVs,
                                                   .fragmentShader = skyFs,
                                                   .setLayouts = sceneLayouts,
                                                   .cullMode = rhi::CullMode::None,
                                                   .depth = {false, false, rhi::CompareOp::Always},
                                                   .colorFormats = hdrFormats,
                                                   .depthFormat = kDepthFormat,
                                                   .debugName = "Sky"});

    const rhi::VertexAttribute attrs[] = {
        {0, 0, rhi::Format::RGB32Float, offsetof(Vertex, position)},
        {1, 0, rhi::Format::RGB32Float, offsetof(Vertex, normal)},
        {2, 0, rhi::Format::RG32Float, offsetof(Vertex, uv)},
    };
    const rhi::VertexBufferLayout vbs[] = {{sizeof(Vertex), false}};
    m_meshPipeline = device.createGraphicsPipeline({.vertexShader = meshVs,
                                                    .fragmentShader = meshFs,
                                                    .vertexAttributes = attrs,
                                                    .vertexBuffers = vbs,
                                                    .setLayouts = meshLayouts,
                                                    .cullMode = rhi::CullMode::Back,
                                                    .depth = {true, true, rhi::CompareOp::Greater},
                                                    .colorFormats = hdrFormats,
                                                    .depthFormat = kDepthFormat,
                                                    .debugName = "MeshPBR"});

    const rhi::BlendState alphaBlend[] = {{.enable = true}};
    m_gridPipeline = device.createGraphicsPipeline({.vertexShader = gridVs,
                                                    .fragmentShader = gridFs,
                                                    .setLayouts = sceneLayouts,
                                                    .cullMode = rhi::CullMode::None,
                                                    .depth = {true, false, rhi::CompareOp::GreaterEqual},
                                                    .colorFormats = hdrFormats,
                                                    .blend = alphaBlend,
                                                    .depthFormat = kDepthFormat,
                                                    .debugName = "Grid"});

    const rhi::Format outFormats[] = {outputFormat};
    const rhi::DescriptorSetLayoutHandle tmLayouts[] = {m_tonemapLayout};
    m_tonemapPipeline = device.createGraphicsPipeline({.vertexShader = tmVs,
                                                       .fragmentShader = tmFs,
                                                       .setLayouts = tmLayouts,
                                                       .cullMode = rhi::CullMode::None,
                                                       .colorFormats = outFormats,
                                                       .debugName = "Tonemap"});

    // --- 2D: sprites, 2D grid, passthrough output ---
    m_nearestClamp = device.createSampler({.minFilter = rhi::Filter::Nearest,
                                           .magFilter = rhi::Filter::Nearest,
                                           .mipFilter = rhi::Filter::Nearest,
                                           .addressU = rhi::AddressMode::ClampToEdge,
                                           .addressV = rhi::AddressMode::ClampToEdge,
                                           .addressW = rhi::AddressMode::ClampToEdge});

    const auto spriteVs = loadShader(shaders::sprite::metalCode(), shaders::sprite::spirvCode(), ShaderStage::Vertex, "vsMain", "sprite.vs");
    const auto spriteFs = loadShader(shaders::sprite::metalCode(), shaders::sprite::spirvCode(), ShaderStage::Fragment, "fsMain", "sprite.fs");
    const rhi::DescriptorSetLayoutHandle spriteLayouts[] = {m_ringLayout, m_tonemapLayout, m_tonemapLayout};
    // Additive: add the sprite's color, weighted by its alpha, and leave the target's alpha alone.
    const rhi::BlendState additiveBlend[] = {{.enable = true,
                                              .srcColor = rhi::BlendFactor::SrcAlpha,
                                              .dstColor = rhi::BlendFactor::One,
                                              .srcAlpha = rhi::BlendFactor::Zero,
                                              .dstAlpha = rhi::BlendFactor::One}};
    rhi::GraphicsPipelineDesc spriteDesc{.vertexShader = spriteVs,
                                         .fragmentShader = spriteFs,
                                         .setLayouts = spriteLayouts,
                                         .cullMode = rhi::CullMode::None,
                                         .depth = {true, true, rhi::CompareOp::Greater},
                                         .colorFormats = hdrFormats,
                                         .blend = alphaBlend,
                                         .depthFormat = kDepthFormat,
                                         .debugName = "Sprites3D"};
    m_spritePipelines3D[0] = device.createGraphicsPipeline(spriteDesc);
    spriteDesc.blend = additiveBlend;
    spriteDesc.depth = {true, false, rhi::CompareOp::Greater}; // glows don't hide what's behind them
    spriteDesc.debugName = "Sprites3DAdditive";
    m_spritePipelines3D[1] = device.createGraphicsPipeline(spriteDesc);
    spriteDesc.depth = {false, false, rhi::CompareOp::Always};
    spriteDesc.debugName = "Sprites2DAdditive";
    m_spritePipelines2D[1] = device.createGraphicsPipeline(spriteDesc);
    spriteDesc.blend = alphaBlend;
    spriteDesc.debugName = "Sprites2D";
    m_spritePipelines2D[0] = device.createGraphicsPipeline(spriteDesc);

    // 2D lights: added into the light buffer.
    const std::array<u8, 4> whitePixel = {255, 255, 255, 255};
    m_white = device.createTexture({.width = 1,
                                    .height = 1,
                                    .format = rhi::Format::RGBA8Unorm,
                                    .usage = rhi::TextureUsage::Sampled,
                                    .initialData = whitePixel.data(),
                                    .debugName = "White"});
    m_whiteSet = device.createDescriptorSet(m_tonemapLayout);
    const rhi::DescriptorWrite whiteWrites[] = {{.binding = 0, .texture = m_white},
                                                {.binding = 1, .sampler = m_linearClamp}};
    device.updateDescriptorSet(m_whiteSet, whiteWrites);

    const auto lightVs = loadShader(shaders::light2d::metalCode(), shaders::light2d::spirvCode(), ShaderStage::Vertex, "vsMain", "light2d.vs");
    const auto lightFs = loadShader(shaders::light2d::metalCode(), shaders::light2d::spirvCode(), ShaderStage::Fragment, "fsMain", "light2d.fs");
    const rhi::BlendState sumBlend[] = {{.enable = true,
                                         .srcColor = rhi::BlendFactor::One,
                                         .dstColor = rhi::BlendFactor::One,
                                         .srcAlpha = rhi::BlendFactor::Zero,
                                         .dstAlpha = rhi::BlendFactor::One}};
    ensureShadowMap(1);
    const rhi::DescriptorSetLayoutHandle lightLayouts[] = {m_ringLayout, m_tonemapLayout};
    m_lightPipeline = device.createGraphicsPipeline({.vertexShader = lightVs,
                                                     .fragmentShader = lightFs,
                                                     .setLayouts = lightLayouts,
                                                     .cullMode = rhi::CullMode::None,
                                                     .colorFormats = hdrFormats,
                                                     .blend = sumBlend,
                                                     .debugName = "Lights2D"});

    // 2D water (D-143): one uniform block per surface, and its reflection target. The reflection is premultiplied
    // (D-145): covered pixels replace the water by their coverage, and additive glows add their light.
    const rhi::BlendState premultipliedBlend[] = {{.enable = true, .srcColor = rhi::BlendFactor::One}};
    const rhi::DescriptorBinding waterBindings[] = {
        {0, rhi::DescriptorType::UniformBufferDynamic, rhi::ShaderStage::AllGraphics}};
    m_waterLayout = device.createDescriptorSetLayout({waterBindings});
    const auto waterVs = loadShader(shaders::water2d::metalCode(), shaders::water2d::spirvCode(), ShaderStage::Vertex, "vsMain", "water2d.vs");
    const auto waterFs = loadShader(shaders::water2d::metalCode(), shaders::water2d::spirvCode(), ShaderStage::Fragment, "fsMain", "water2d.fs");
    const rhi::DescriptorSetLayoutHandle waterLayouts[] = {m_waterLayout, m_tonemapLayout};
    m_waterPipeline = device.createGraphicsPipeline({.vertexShader = waterVs,
                                                     .fragmentShader = waterFs,
                                                     .setLayouts = waterLayouts,
                                                     .cullMode = rhi::CullMode::None,
                                                     .depth = {false, false, rhi::CompareOp::Always},
                                                     .colorFormats = hdrFormats,
                                                     .blend = premultipliedBlend,
                                                     .depthFormat = kDepthFormat,
                                                     .debugName = "Water2D"});

    // 2D bloom.
    const rhi::DescriptorBinding bloomBindings[] = {
        {0, rhi::DescriptorType::UniformBufferDynamic, rhi::ShaderStage::Fragment}};
    m_bloomParamsLayout = device.createDescriptorSetLayout({bloomBindings});
    m_bloomParamsSet = device.createDescriptorSet(m_bloomParamsLayout);
    const rhi::DescriptorWrite bloomWrites[] = {
        {.binding = 0, .buffer = m_uniformRing, .offset = 0, .range = sizeof(BloomUniforms)}};
    device.updateDescriptorSet(m_bloomParamsSet, bloomWrites);
    const auto bloomVs = loadShader(shaders::bloom::metalCode(), shaders::bloom::spirvCode(), ShaderStage::Vertex, "vsMain", "bloom.vs");
    const auto bloomBright = loadShader(shaders::bloom::metalCode(), shaders::bloom::spirvCode(), ShaderStage::Fragment, "fsBright", "bloom.bright");
    const auto bloomDown = loadShader(shaders::bloom::metalCode(), shaders::bloom::spirvCode(), ShaderStage::Fragment, "fsDown", "bloom.down");
    const auto bloomUp = loadShader(shaders::bloom::metalCode(), shaders::bloom::spirvCode(), ShaderStage::Fragment, "fsUp", "bloom.up");
    const rhi::DescriptorSetLayoutHandle bloomLayouts[] = {m_tonemapLayout, m_bloomParamsLayout};
    rhi::GraphicsPipelineDesc bloomDesc{.vertexShader = bloomVs,
                                        .fragmentShader = bloomBright,
                                        .setLayouts = bloomLayouts,
                                        .cullMode = rhi::CullMode::None,
                                        .colorFormats = hdrFormats,
                                        .debugName = "BloomBright"};
    m_bloomBrightPipeline = device.createGraphicsPipeline(bloomDesc);
    bloomDesc.fragmentShader = bloomDown;
    bloomDesc.debugName = "BloomDown";
    m_bloomDownPipeline = device.createGraphicsPipeline(bloomDesc);
    bloomDesc.fragmentShader = bloomUp;
    bloomDesc.blend = sumBlend;
    bloomDesc.debugName = "BloomUp";
    m_bloomUpPipeline = device.createGraphicsPipeline(bloomDesc);

    const auto grid2DVs = loadShader(shaders::grid2d::metalCode(), shaders::grid2d::spirvCode(), ShaderStage::Vertex, "vsMain", "grid2d.vs");
    const auto grid2DFs = loadShader(shaders::grid2d::metalCode(), shaders::grid2d::spirvCode(), ShaderStage::Fragment, "fsMain", "grid2d.fs");
    m_grid2DPipeline = device.createGraphicsPipeline({.vertexShader = grid2DVs,
                                                      .fragmentShader = grid2DFs,
                                                      .setLayouts = sceneLayouts,
                                                      .cullMode = rhi::CullMode::None,
                                                      .depth = {false, false, rhi::CompareOp::Always},
                                                      .colorFormats = hdrFormats,
                                                      .blend = alphaBlend,
                                                      .depthFormat = kDepthFormat,
                                                      .debugName = "Grid2D"});

    const auto passFs = loadShader(shaders::tonemap::metalCode(), shaders::tonemap::spirvCode(), ShaderStage::Fragment, "fsPassthrough", "passthrough.fs");
    m_passthroughPipeline = device.createGraphicsPipeline({.vertexShader = tmVs,
                                                           .fragmentShader = passFs,
                                                           .setLayouts = tmLayouts,
                                                           .cullMode = rhi::CullMode::None,
                                                           .colorFormats = outFormats,
                                                           .debugName = "Passthrough"});

    // Game UI: the sprite shader onto the output format, alpha-blended, no depth (D-102).
    const auto uiFs = loadShader(shaders::sprite::metalCode(), shaders::sprite::spirvCode(), ShaderStage::Fragment, "fsUi", "ui.fs");
    m_uiPipeline = device.createGraphicsPipeline({.vertexShader = spriteVs,
                                                  .fragmentShader = uiFs,
                                                  .setLayouts = spriteLayouts,
                                                  .cullMode = rhi::CullMode::None,
                                                  .colorFormats = outFormats,
                                                  .blend = alphaBlend,
                                                  .debugName = "UI"});

    m_cube = uploadMesh(device, makeCube(0.5f), "Cube");
    m_sphere = uploadMesh(device, makeSphere(0.5f), "Sphere");

    const bool ok = m_skyPipeline && m_meshPipeline && m_gridPipeline && m_tonemapPipeline && m_passthroughPipeline &&
                    m_uiPipeline &&
                    m_spritePipelines3D[0] && m_spritePipelines3D[1] && m_spritePipelines2D[0] &&
                    m_spritePipelines2D[1] && m_lightPipeline && m_bloomBrightPipeline &&
                    m_bloomDownPipeline && m_bloomUpPipeline && m_grid2DPipeline;
    if (!ok) log::error("Renderer: failed to create pipelines");
    return ok;
}

void Renderer::shutdown() {
    if (!m_device) return;
    rhi::Device& d = *m_device;
    destroyMesh(d, m_cube);
    destroyMesh(d, m_sphere);
    if (m_hdr) d.destroy(m_hdr);
    if (m_depth) d.destroy(m_depth);
    if (m_tonemapSet) d.destroy(m_tonemapSet);
    if (m_mainLight.texture) d.destroy(m_mainLight.texture);
    if (m_mainLight.set) d.destroy(m_mainLight.set);
    m_mainLight.texture = {};
    m_mainLight.set = {};
    m_mainLight.width = m_mainLight.height = 0;
    destroyBloomTargets();
    for (ReflectionTarget& r : m_reflections) destroyReflection(r);
    m_reflections.clear();
    destroyLightTarget(m_mainLight);
    if (m_waterSet) d.destroy(m_waterSet);
    if (m_waterLayout) d.destroy(m_waterLayout);
    d.destroy(m_bloomParamsSet);
    d.destroy(m_bloomParamsLayout);
    d.destroy(m_whiteSet);
    d.destroy(m_white);
    d.destroy(m_shadowSet);
    d.destroy(m_shadowMap);
    if (m_shadowStaging) d.destroy(m_shadowStaging);
    for (auto p : {m_skyPipeline, m_meshPipeline, m_gridPipeline, m_tonemapPipeline, m_passthroughPipeline, m_uiPipeline,
                   m_spritePipelines3D[0], m_spritePipelines3D[1], m_spritePipelines2D[0], m_spritePipelines2D[1],
                   m_lightPipeline, m_bloomBrightPipeline, m_bloomDownPipeline, m_bloomUpPipeline, m_grid2DPipeline,
                   m_waterPipeline})
        if (p) d.destroy(p);
    for (auto& [key, set] : m_spriteSets) d.destroy(set);
    m_spriteSets.clear();
    for (StorageRing* ring : {&m_spriteRing, &m_objectRing}) {
        d.destroy(ring->set);
        d.destroy(ring->buffer);
        *ring = {};
    }
    d.destroy(m_ringLayout);
    if (m_chunkSet) d.destroy(m_chunkSet);
    if (m_chunkBuffer) d.destroy(m_chunkBuffer);
    m_chunkSet = {};
    m_chunkBuffer = {};
    m_chunkSlots.clear();
    m_freeChunkSlots.clear();
    m_chunkSlotCount = 0;
    d.destroy(m_nearestClamp);
    for (auto s : m_shaders) d.destroy(s);
    m_shaders.clear();
    d.destroy(m_sceneSet);
    d.destroy(m_sceneLayout);
    d.destroy(m_tonemapLayout);
    d.destroy(m_linearClamp);
    d.destroy(m_uniformRing);
    m_device = nullptr;
}

Renderer::UniformAlloc Renderer::allocUniform(usize size) {
    const u64 frame = m_device->frameNumber();
    if (frame != m_ringFrame) {
        m_ringFrame = frame;
        m_ringHead = 0;
    }
    const u32 aligned = static_cast<u32>(alignUp(size, kUniformAlign));
    AYANA_VERIFY(m_ringHead + aligned <= kRingBytesPerFrame, "uniform ring overflow");
    const u32 offset = m_device->frameIndex() * kRingBytesPerFrame + m_ringHead;
    m_ringHead += aligned;
    return {offset, m_ringCpu + offset};
}

void Renderer::ensureTargets(u32 width, u32 height) {
    if (width == m_width && height == m_height && m_hdr) return;
    rhi::Device& d = *m_device;
    if (m_hdr) d.destroy(m_hdr);
    if (m_depth) d.destroy(m_depth);
    if (m_tonemapSet) d.destroy(m_tonemapSet);
    m_width = width;
    m_height = height;
    m_hdr = d.createTexture({.width = width,
                             .height = height,
                             .format = kHdrFormat,
                             .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::Sampled,
                             .debugName = "SceneHDR"});
    m_depth = d.createTexture({.width = width,
                               .height = height,
                               .format = kDepthFormat,
                               .usage = rhi::TextureUsage::DepthStencil,
                               .debugName = "SceneDepth"});
    // A fresh set per target generation keeps in-flight frames valid on
    // backends where descriptor sets are GPU objects.
    m_tonemapSet = d.createDescriptorSet(m_tonemapLayout);
    const rhi::DescriptorWrite writes[] = {{.binding = 0, .texture = m_hdr}, {.binding = 1, .sampler = m_linearClamp}};
    d.updateDescriptorSet(m_tonemapSet, writes);
}

std::pair<u32, u32> Renderer::pipelineStatus() const {
    const rhi::PipelineHandle all[] = {m_skyPipeline,          m_meshPipeline,         m_gridPipeline,
                                       m_tonemapPipeline,      m_passthroughPipeline,  m_spritePipelines3D[0],
                                       m_spritePipelines3D[1], m_spritePipelines2D[0], m_spritePipelines2D[1],
                                       m_lightPipeline,        m_bloomBrightPipeline,  m_bloomDownPipeline,
                                       m_bloomUpPipeline,      m_grid2DPipeline};
    u32 ready = 0;
    for (const rhi::PipelineHandle& p : all) ready += p ? 1u : 0u;
    return {ready, static_cast<u32>(std::size(all))};
}

const GpuMesh* Renderer::mesh(MeshId id) const {
    switch (id) {
    case MeshId::Cube: return &m_cube;
    case MeshId::Sphere: return &m_sphere;
    default: return nullptr;
    }
}

void Renderer::render(rhi::CommandList& cmd, const RenderWorld& world, const Camera& camera,
                      rhi::TextureHandle target, u32 width, u32 height) {
    AYANA_PROFILE_SCOPE_IN(Render, "Record drawing");
    if (width == 0 || height == 0) return;
    ensureTargets(width, height);
    m_stats = {};

    // --- Frame uniforms ---
    const float aspect = static_cast<float>(width) / static_cast<float>(height);
    FrameUniforms fu;
    fu.view = camera.view();
    fu.proj = camera.projection(aspect);
    fu.viewProj = fu.proj * fu.view;
    fu.invViewProj = inverse(fu.viewProj);
    fu.cameraPos = vec4(camera.position, 1.0f);
    fu.lightDir = vec4(normalize(world.sun.direction), world.sun.intensity);
    fu.lightColor = vec4(world.sun.color, 1.0f);
    fu.skyColor = vec4(world.skyAmbient, 1.0f);
    fu.groundColor = vec4(world.groundAmbient, 1.0f);
    fu.params = vec4(world.time, static_cast<float>(width), static_cast<float>(height), 1.0f);
    const UniformAlloc frameAlloc = allocUniform(sizeof(FrameUniforms));
    std::memcpy(frameAlloc.cpu, &fu, sizeof(fu));

    const rhi::Viewport vp{0, 0, static_cast<float>(width), static_cast<float>(height), 0, 1};
    const rhi::Rect scissor{0, 0, width, height};

    // --- HDR scene pass ---
    {
        const rhi::TextureBarrier toTarget[] = {{m_hdr, rhi::ResourceState::Undefined, rhi::ResourceState::RenderTarget},
                                                {m_depth, rhi::ResourceState::Undefined, rhi::ResourceState::DepthWrite}};
        cmd.barrier(toTarget);
        const rhi::ColorAttachment color{m_hdr, rhi::LoadOp::Clear, rhi::StoreOp::Store,
                                         {world.clearColor.x, world.clearColor.y, world.clearColor.z, 1}};
        cmd.beginRenderPass({.colors = {&color, 1},
                             .depth = {m_depth, rhi::LoadOp::Clear, rhi::StoreOp::DontCare, 0.0f},
                             .debugName = "SceneHDR"});
        cmd.setViewport(vp);
        cmd.setScissor(scissor);

        const u32 offsets[1] = {frameAlloc.offset};
        if (world.drawSky) {
            cmd.setPipeline(m_skyPipeline);
            cmd.bindDescriptorSet(0, m_sceneSet, offsets);
            cmd.draw(3);
            ++m_stats.drawCalls;
        }

        // One entry per object, which its draw finds by its instance number (D-227).
        auto count = static_cast<u32>(world.draws.size());
        void* cpu = nullptr;
        const u32 first = count > 0 ? allocFrom(m_objectRing, count, cpu) : 0;
        if (count < world.draws.size() && !m_warnedObjects) {
            log::warn("Too many meshes in view: drawing {} of {}", count, world.draws.size());
            m_warnedObjects = true;
        }
        if (count > 0) {
            cmd.setPipeline(m_meshPipeline);
            cmd.bindDescriptorSet(0, m_objectRing.set, offsets);
        }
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
            ++m_stats.drawCalls;
            m_stats.triangles += gm->indexCount / 3;
        }

        if (!world.sprites.empty()) drawSprites(cmd, world.sprites, world.chunks, fu.viewProj, m_spritePipelines3D, m_whiteSet);

        if (world.drawGrid) {
            cmd.setPipeline(m_gridPipeline);
            cmd.bindDescriptorSet(0, m_sceneSet, offsets);
            cmd.draw(3);
            ++m_stats.drawCalls;
        }
        cmd.endRenderPass();
    }

    resolve(cmd, target, width, height, m_tonemapPipeline);
    drawUi(cmd, world, target, width, height);
}

void Renderer::resolve(rhi::CommandList& cmd, rhi::TextureHandle target, u32 width, u32 height,
                       rhi::PipelineHandle pipeline) {
    const rhi::TextureBarrier barriers[] = {{m_hdr, rhi::ResourceState::RenderTarget, rhi::ResourceState::ShaderRead},
                                            {target, rhi::ResourceState::Undefined, rhi::ResourceState::RenderTarget}};
    cmd.barrier(barriers);
    const rhi::ColorAttachment color{target, rhi::LoadOp::DontCare, rhi::StoreOp::Store, {}};
    cmd.beginRenderPass({.colors = {&color, 1}, .depth = {}, .debugName = "Resolve"});
    cmd.setViewport({0, 0, static_cast<float>(width), static_cast<float>(height), 0, 1});
    cmd.setScissor({0, 0, width, height});
    cmd.setPipeline(pipeline);
    cmd.bindDescriptorSet(0, m_tonemapSet);
    cmd.draw(3);
    ++m_stats.drawCalls;
    cmd.endRenderPass();
}

rhi::DescriptorSetHandle Renderer::spriteSet(rhi::TextureHandle texture, SpriteFilter filter) {
    const u64 key = (u64{texture.index} << 32) | (u64{texture.generation} << 1) | (filter == SpriteFilter::Linear ? 1u : 0u);
    if (auto it = m_spriteSets.find(key); it != m_spriteSets.end()) return it->second;
    rhi::DescriptorSetHandle set = m_device->createDescriptorSet(m_tonemapLayout); // texture + sampler
    const rhi::DescriptorWrite writes[] = {
        {.binding = 0, .texture = texture},
        {.binding = 1, .sampler = filter == SpriteFilter::Linear ? m_linearClamp : m_nearestClamp}};
    m_device->updateDescriptorSet(set, writes);
    m_spriteSets.emplace(key, set);
    return set;
}

void Renderer::releaseStaleSpriteSets() {
    // Sets whose texture was destroyed (e.g. reloaded asset) are no longer reachable.
    for (auto it = m_spriteSets.begin(); it != m_spriteSets.end();) {
        const rhi::TextureHandle tex{static_cast<u32>(it->first >> 32), static_cast<u32>((it->first >> 1) & 0x7fffffffu)};
        if (!m_device->textureDesc(tex)) {
            m_device->destroy(it->second);
            it = m_spriteSets.erase(it);
        } else {
            ++it;
        }
    }
}

void Renderer::drawSprites(rhi::CommandList& cmd, std::span<const SpriteDraw> sprites,
                           std::span<const std::shared_ptr<const SpriteChunk>> chunks, const mat4& viewProj,
                           const SpritePipelines& pipelines, rhi::DescriptorSetHandle light, u32 targetWidth,
                           u32 targetHeight) {
    const float invW = 1.0f / static_cast<float>(targetWidth ? targetWidth : m_width);
    const float invH = 1.0f / static_cast<float>(targetHeight ? targetHeight : m_height);
    const std::vector<SpriteBatch> batches = buildSpriteBatches(sprites, m_spriteOrder);
    if (batches.empty()) return;
    releaseStaleSpriteSets();

    auto count = static_cast<u32>(m_spriteOrder.size());
    void* cpu = nullptr;
    const u32 regionFirst = allocFrom(m_spriteRing, count, cpu);
    if (count < m_spriteOrder.size()) log::warn("Sprite budget exceeded: drawing {} of {}", count, m_spriteOrder.size());
    if (count == 0) return;

    auto* out = static_cast<SpriteInstance*>(cpu);
    for (u32 i = 0; i < count; ++i) {
        const SpriteDraw& s = sprites[m_spriteOrder[i]];
        out[i] = {{s.center.x, s.center.y},
                  {s.size.x, s.size.y},
                  {s.uvRect.x, s.uvRect.y, s.uvRect.z, s.uvRect.w},
                  {s.color.x, s.color.y, s.color.z, s.color.w},
                  {s.rotation, s.depth},
                  s.emissive,
                  0.0f};
    }
    // One uniform block for the pass; each batch starts at its first sprite's first vertex (D-146), so a scene with
    // many textures doesn't run the uniform ring out.
    const SpriteFrameUniforms fu{viewProj, {0.01f, 0.0f, invW, invH}};
    const UniformAlloc alloc = allocUniform(sizeof(fu));
    std::memcpy(alloc.cpu, &fu, sizeof(fu));
    const u32 offsets[1] = {alloc.offset};
    rhi::PipelineHandle bound;
    // Chunks are in their tilemap's space, so each tilemap has its own block.
    struct Placed {
        vec2 center, size;
        float depth;
        u32 offset;
    };
    std::vector<Placed> places;
    const auto placeOf = [&](const SpriteDraw& s) {
        for (const Placed& p : places)
            if (p.center == s.center && p.size == s.size && p.depth == s.depth) return p.offset;
        const SpriteFrameUniforms at{viewProj * math::translation({s.center.x, s.center.y, s.depth}) * math::scaling({s.size.x, s.size.y, 1.0f}),
                                     fu.params};
        const UniformAlloc block = allocUniform(sizeof(at));
        std::memcpy(block.cpu, &at, sizeof(at));
        places.push_back({s.center, s.size, s.depth, block.offset});
        return block.offset;
    };
    for (const SpriteBatch& b : batches) {
        if (b.first >= count) break;
        const rhi::PipelineHandle pipeline = pipelines[static_cast<usize>(b.blend)];
        if (pipeline != bound) {
            cmd.setPipeline(pipeline);
            bound = pipeline;
        }
        u32 n = std::min(b.count, count - b.first), first = regionFirst + b.first;
        if (b.chunk) {
            const SpriteDraw& s = sprites[m_spriteOrder[b.first]];
            const std::optional<u32> at = chunkOnGpu(*chunks[static_cast<usize>(s.chunk)]);
            if (!at) continue;
            const u32 place[1] = {placeOf(s)};
            n = s.count;
            first = *at + s.first;
            cmd.bindDescriptorSet(0, m_chunkSet, place);
        } else {
            cmd.bindDescriptorSet(0, m_spriteRing.set, offsets);
        }
        cmd.bindDescriptorSet(1, spriteSet(b.texture, b.filter));
        cmd.bindDescriptorSet(2, light);
        cmd.draw(6 * n, 1, 6 * first, 0);
        ++m_stats.drawCalls;
        m_stats.triangles += 2 * n;
    }
}

void Renderer::createChunkBuffer(u32 slots) {
    rhi::Device& d = *m_device;
    // As with the ring: draws already recorded keep the old one until the GPU is done with it.
    if (m_chunkBuffer) d.destroy(m_chunkBuffer);
    if (m_chunkSet) d.destroy(m_chunkSet);
    m_chunkSlotCount = slots;
    const u64 bytes = u64{slots} * SpriteChunk::kMaxSprites * kSpriteInstanceBytes;
    m_chunkBuffer = d.createBuffer(
        {.size = bytes, .usage = rhi::BufferUsage::Storage, .memory = rhi::MemoryType::Upload, .debugName = "SpriteChunks"});
    m_chunkSet = d.createDescriptorSet(m_ringLayout);
    const rhi::DescriptorWrite writes[] = {
        {.binding = 0, .buffer = m_uniformRing, .offset = 0, .range = sizeof(SpriteFrameUniforms)},
        {.binding = 1, .buffer = m_chunkBuffer, .offset = 0, .range = bytes},
    };
    d.updateDescriptorSet(m_chunkSet, writes);
    m_chunkCpu = static_cast<u8*>(d.mappedPointer(m_chunkBuffer));
    m_chunkSlots.clear();
    m_freeChunkSlots.clear();
    for (u32 slot = slots; slot-- > 0;) m_freeChunkSlots.push_back(slot);
}

std::optional<u32> Renderer::chunkOnGpu(const SpriteChunk& chunk) {
    constexpr u32 kPerSlot = static_cast<u32>(SpriteChunk::kMaxSprites);
    const u64 frame = m_device->frameNumber();
    if (const auto it = m_chunkSlots.find(chunk.id); it != m_chunkSlots.end()) {
        it->second.lastFrame = frame;
        return it->second.slot * kPerSlot;
    }
    if (m_freeChunkSlots.empty() && m_chunkSlotCount > 0)
        std::erase_if(m_chunkSlots, [&](const auto& entry) {
            if (entry.second.lastFrame + rhi::kMaxFramesInFlight > frame) return false; // the GPU may be reading it
            m_freeChunkSlots.push_back(entry.second.slot);
            return true;
        });
    if (m_freeChunkSlots.empty()) {
        if (m_chunkSlotCount >= kMaxChunkSlots) {
            if (!m_warnedChunks) log::warn("Too many tiles in view: some blocks of tiles aren't drawn");
            m_warnedChunks = true;
            return std::nullopt;
        }
        createChunkBuffer(m_chunkSlotCount ? m_chunkSlotCount * 2 : kInitialChunkSlots);
    }
    const u32 slot = m_freeChunkSlots.back();
    m_freeChunkSlots.pop_back();
    m_chunkSlots[chunk.id] = {slot, frame};
    auto* out = reinterpret_cast<SpriteInstance*>(m_chunkCpu + u64{slot} * kPerSlot * kSpriteInstanceBytes);
    for (usize i = 0; i < std::min(chunk.quads.size(), SpriteChunk::kMaxSprites); ++i) {
        const SpriteChunk::Quad& q = chunk.quads[i];
        out[i] = {{q.center.x, q.center.y}, {q.size.x, q.size.y}, {q.uvRect.x, q.uvRect.y, q.uvRect.z, q.uvRect.w}, {1.0f, 1.0f, 1.0f, 1.0f},
                  {0.0f, 0.0f}, 0.0f, 0.0f};
    }
    ++m_stats.chunksUploaded;
    return slot * kPerSlot;
}

void Renderer::createRing(StorageRing& ring, u32 perFrame) {
    rhi::Device& d = *m_device;
    // The old buffer and its set stay alive until the GPU is done with them (the device defers destruction), so
    // draws already recorded this frame still read them.
    if (ring.buffer) d.destroy(ring.buffer);
    if (ring.set) d.destroy(ring.set);
    ring.perFrame = perFrame;
    const u64 bytes = u64{perFrame} * ring.stride * rhi::kMaxFramesInFlight;
    ring.buffer = d.createBuffer(
        {.size = bytes, .usage = rhi::BufferUsage::Storage, .memory = rhi::MemoryType::Upload, .debugName = ring.what});
    ring.set = d.createDescriptorSet(m_ringLayout);
    const rhi::DescriptorWrite writes[] = {
        {.binding = 0, .buffer = m_uniformRing, .offset = 0, .range = ring.uniformRange},
        {.binding = 1, .buffer = ring.buffer, .offset = 0, .range = bytes},
    };
    d.updateDescriptorSet(ring.set, writes);
    ring.cpu = static_cast<u8*>(d.mappedPointer(ring.buffer));
}

u32 Renderer::allocFrom(StorageRing& ring, u32& count, void*& cpu) {
    if (const u64 frame = m_device->frameNumber(); frame != ring.frame) {
        ring.frame = frame;
        ring.head = 0;
    }
    if (u64{ring.head} + count > ring.perFrame && ring.perFrame < ring.maxPerFrame) {
        u32 grown = ring.perFrame;
        while (grown < ring.maxPerFrame && u64{ring.head} + count > grown) grown *= 2;
        log::info("Renderer: room for {} {} a frame (was {})", grown, ring.what, ring.perFrame);
        createRing(ring, grown); // the head carries on: this frame's earlier draws used the old buffer
    }
    count = std::min(count, ring.perFrame - ring.head);
    const u32 first = m_device->frameIndex() * ring.perFrame + ring.head;
    cpu = ring.cpu + u64{first} * ring.stride;
    ring.head += count;
    return first;
}

void Renderer::ensureLightTarget(LightTarget& t, u32 width, u32 height) {
    const u32 w = std::max(1u, width / 2), h = std::max(1u, height / 2);
    if (w == t.width && h == t.height && t.texture) return;
    rhi::Device& d = *m_device;
    destroyLightTarget(t);
    t.width = w;
    t.height = h;
    t.texture = d.createTexture({.width = w,
                                 .height = h,
                                 .format = kHdrFormat,
                                 .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::Sampled,
                                 .debugName = "Light2D"});
    t.set = d.createDescriptorSet(m_tonemapLayout);
    const rhi::DescriptorWrite writes[] = {{.binding = 0, .texture = t.texture}, {.binding = 1, .sampler = m_linearClamp}};
    d.updateDescriptorSet(t.set, writes);
}

void Renderer::destroyLightTarget(LightTarget& t) {
    if (t.set) m_device->destroy(t.set);
    if (t.texture) m_device->destroy(t.texture);
    t = {};
}

void Renderer::ensureReflection(ReflectionTarget& t, u32 width, u32 height) {
    if (t.color && t.width == width && t.height == height) return;
    rhi::Device& d = *m_device;
    const LightTarget light = t.light; // kept: it sizes itself
    t.light = {};
    destroyReflection(t);
    t.light = light;
    t.width = width;
    t.height = height;
    t.color = d.createTexture({.width = width,
                               .height = height,
                               .format = kHdrFormat,
                               .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::Sampled,
                               .debugName = "Reflection2D"});
    t.depth = d.createTexture({.width = width,
                               .height = height,
                               .format = kDepthFormat,
                               .usage = rhi::TextureUsage::DepthStencil,
                               .debugName = "Reflection2DDepth"});
    t.set = d.createDescriptorSet(m_tonemapLayout);
    const rhi::DescriptorWrite writes[] = {{.binding = 0, .texture = t.color}, {.binding = 1, .sampler = m_linearClamp}};
    d.updateDescriptorSet(t.set, writes);
}

void Renderer::destroyReflection(ReflectionTarget& t) {
    rhi::Device& d = *m_device;
    if (t.set) d.destroy(t.set);
    if (t.color) d.destroy(t.color);
    if (t.depth) d.destroy(t.depth);
    destroyLightTarget(t.light);
    t = {};
}

void Renderer::renderReflection(rhi::CommandList& cmd, const RenderWorld& world, const Water2DDraw& water,
                                ReflectionTarget& t, bool lit) {
    // The band above the waterline, flipped: the waterline is the target's top row (D-143).
    const float top = water.rect.w;
    const mat4 viewProj = orthographicReverseZ(water.rect.x, water.rect.z, top + water.band, top, -100.0f, 100.0f);
    if (lit) drawLights(cmd, world, viewProj, t.light, t.width, t.height);
    const rhi::TextureBarrier toTarget[] = {{t.color, rhi::ResourceState::Undefined, rhi::ResourceState::RenderTarget},
                                            {t.depth, rhi::ResourceState::Undefined, rhi::ResourceState::DepthWrite}};
    cmd.barrier(toTarget);
    // Cleared to nothing: the alpha it ends with is how much is reflected, so the water shows where nothing is.
    const rhi::ColorAttachment color{t.color, rhi::LoadOp::Clear, rhi::StoreOp::Store, {0, 0, 0, 0}};
    cmd.beginRenderPass({.colors = {&color, 1},
                         .depth = {t.depth, rhi::LoadOp::Clear, rhi::StoreOp::DontCare, 0.0f},
                         .debugName = "Reflection2D"});
    cmd.setViewport({0, 0, static_cast<float>(t.width), static_cast<float>(t.height), 0, 1});
    cmd.setScissor({0, 0, t.width, t.height});
    // Sprites only: other water surfaces aren't drawn here, so reflections never recurse. Those below Reflect From
    // Order are left out (the ground under a top-down pond).
    const rhi::DescriptorSetHandle light = lit ? t.light.set : m_whiteSet;
    const bool all = std::ranges::all_of(world.sprites, [&](const SpriteDraw& sd) { return sd.order >= water.reflectFromOrder; });
    if (all) {
        drawSprites(cmd, world.sprites, world.chunks, viewProj, m_spritePipelines2D, light, t.width, t.height);
    } else {
        std::vector<SpriteDraw> shown;
        for (const SpriteDraw& sd : world.sprites)
            if (sd.order >= water.reflectFromOrder) shown.push_back(sd);
        if (!shown.empty()) drawSprites(cmd, shown, world.chunks, viewProj, m_spritePipelines2D, light, t.width, t.height);
    }
    cmd.endRenderPass();
    const rhi::TextureBarrier toRead[] = {{t.color, rhi::ResourceState::RenderTarget, rhi::ResourceState::ShaderRead}};
    cmd.barrier(toRead);
}

void Renderer::drawWater(rhi::CommandList& cmd, const RenderWorld& world, const Water2DDraw& w,
                         const ReflectionTarget& t, const mat4& viewProj) {
    const WaterUniforms wu{viewProj,
                           w.rect,
                           w.tint,
                           {w.rippleAmplitude, w.rippleWavelength, w.rippleSpeed, world.time},
                           {w.strength, w.fade, w.band, w.ellipse ? 1.0f : 0.0f}};
    const UniformAlloc alloc = allocUniform(sizeof(wu));
    std::memcpy(alloc.cpu, &wu, sizeof(wu));
    if (!m_waterSet) {
        m_waterSet = m_device->createDescriptorSet(m_waterLayout);
        const rhi::DescriptorWrite writes[] = {
            {.binding = 0, .buffer = m_uniformRing, .offset = 0, .range = sizeof(WaterUniforms)}};
        m_device->updateDescriptorSet(m_waterSet, writes);
    }
    const u32 offsets[1] = {alloc.offset};
    cmd.setPipeline(m_waterPipeline);
    cmd.bindDescriptorSet(0, m_waterSet, offsets);
    cmd.bindDescriptorSet(1, t.set);
    cmd.draw(6);
    ++m_stats.drawCalls;
    m_stats.triangles += 2;
}

void Renderer::drawLights(rhi::CommandList& cmd, const RenderWorld& world, const mat4& viewProj, LightTarget& target,
                          u32 width, u32 height) {
    ensureLightTarget(target, width, height);
    const rhi::TextureBarrier toTarget[] = {{target.texture, rhi::ResourceState::Undefined, rhi::ResourceState::RenderTarget}};
    cmd.barrier(toTarget);
    const vec3 a = world.ambient2D;
    const rhi::ColorAttachment color{target.texture, rhi::LoadOp::Clear, rhi::StoreOp::Store, {a.x, a.y, a.z, 1}};
    cmd.beginRenderPass({.colors = {&color, 1}, .depth = {}, .debugName = "Lights2D"});
    cmd.setViewport({0, 0, static_cast<float>(target.width), static_cast<float>(target.height), 0, 1});
    cmd.setScissor({0, 0, target.width, target.height});

    auto count = static_cast<u32>(world.lights2D.size());
    void* cpu = nullptr;
    const u32 first = count > 0 ? allocFrom(m_spriteRing, count, cpu) : 0;
    if (count > 0) {
        auto* out = static_cast<SpriteInstance*>(cpu);
        for (u32 i = 0; i < count; ++i) {
            const Light2DDraw& l = world.lights2D[i];
            out[i] = {{l.center.x, l.center.y},
                      {l.radius * 2.0f, l.radius * 2.0f},
                      {static_cast<float>(l.shadowRow), l.softness, l.shadowStrength, 0.0f}, // D-141
                      {l.color.x, l.color.y, l.color.z, 1.0f},
                      {l.falloff, 0.0f},
                      0.0f,
                      0.0f};
        }
        const SpriteFrameUniforms fu{viewProj, {0.0f, static_cast<float>(first), 0.0f, 0.0f}};
        const UniformAlloc alloc = allocUniform(sizeof(fu));
        std::memcpy(alloc.cpu, &fu, sizeof(fu));
        const u32 offsets[1] = {alloc.offset};
        cmd.setPipeline(m_lightPipeline);
        cmd.bindDescriptorSet(0, m_spriteRing.set, offsets);
        cmd.bindDescriptorSet(1, m_shadowSet);
        cmd.draw(6, count, 0, 0);
        ++m_stats.drawCalls;
        m_stats.triangles += 2 * count;
    }
    cmd.endRenderPass();
    const rhi::TextureBarrier toRead[] = {
        {target.texture, rhi::ResourceState::RenderTarget, rhi::ResourceState::ShaderRead}};
    cmd.barrier(toRead);
}

void Renderer::ensureShadowMap(u32 rows) {
    if (rows <= m_shadowRows && m_shadowMap) return;
    rhi::Device& d = *m_device;
    u32 grown = std::max(1u, m_shadowRows);
    while (grown < rows) grown *= 2;
    // Destroyed after the GPU is done with them, so draws already recorded this frame keep the old map.
    if (m_shadowSet) d.destroy(m_shadowSet);
    if (m_shadowMap) d.destroy(m_shadowMap);
    m_shadowRows = grown;
    const std::vector<float> open(usize{kShadowDirections} * grown, 1.0f); // nothing in the way
    m_shadowMap = d.createTexture({.width = kShadowDirections,
                                   .height = grown,
                                   .format = rhi::Format::R32Float,
                                   .usage = rhi::TextureUsage::Sampled | rhi::TextureUsage::CopyDst,
                                   .initialData = open.data(),
                                   .debugName = "ShadowMap2D"});
    m_shadowSet = d.createDescriptorSet(m_tonemapLayout);
    const rhi::DescriptorWrite writes[] = {{.binding = 0, .texture = m_shadowMap}, {.binding = 1, .sampler = m_nearestClamp}};
    d.updateDescriptorSet(m_shadowSet, writes);
}

void Renderer::uploadShadows(rhi::CommandList& cmd, const RenderWorld& world) {
    const auto rows = static_cast<u32>(world.shadowMap2D.size() / kShadowDirections);
    if (rows == 0) return;
    ensureShadowMap(rows);
    rhi::Device& d = *m_device;
    const u64 frame = d.frameNumber();
    if (frame != m_shadowFrame) {
        m_shadowFrame = frame;
        m_shadowHead = 0;
    }
    const u64 bytes = u64{rows} * kShadowDirections * sizeof(float);
    if (m_shadowHead + bytes > m_shadowStagingBytes) {
        u64 grown = std::max<u64>(m_shadowStagingBytes, u64{16} * kShadowDirections * sizeof(float));
        while (grown < m_shadowHead + bytes) grown *= 2;
        if (m_shadowStaging) d.destroy(m_shadowStaging); // deferred: this frame's earlier copies still read it
        m_shadowStagingBytes = grown;
        m_shadowStaging = d.createBuffer({.size = grown * rhi::kMaxFramesInFlight,
                                          .usage = rhi::BufferUsage::CopySrc,
                                          .memory = rhi::MemoryType::Upload,
                                          .debugName = "ShadowStaging"});
        m_shadowCpu = static_cast<u8*>(d.mappedPointer(m_shadowStaging));
    }
    const u64 offset = d.frameIndex() * m_shadowStagingBytes + m_shadowHead;
    std::memcpy(m_shadowCpu + offset, world.shadowMap2D.data(), bytes);
    m_shadowHead += bytes;
    const rhi::TextureBarrier toCopy[] = {{m_shadowMap, rhi::ResourceState::ShaderRead, rhi::ResourceState::CopyDst}};
    cmd.barrier(toCopy);
    cmd.copyBufferToTexture(m_shadowStaging, offset, kShadowDirections * sizeof(float), m_shadowMap,
                            {0, 0, kShadowDirections, rows});
    const rhi::TextureBarrier toRead[] = {{m_shadowMap, rhi::ResourceState::CopyDst, rhi::ResourceState::ShaderRead}};
    cmd.barrier(toRead);
}

void Renderer::destroyBloomTargets() {
    for (BloomLevel& level : m_bloom) {
        if (level.set) m_device->destroy(level.set);
        if (level.texture) m_device->destroy(level.texture);
        level = {};
    }
    m_bloomLevels = 0;
    m_bloomWidth = m_bloomHeight = 0;
}

u32 Renderer::bloomLevelsFor(u32 height) {
    // 5 levels at 720 pixels (the look D-088 was tuned at), one more for each doubling.
    constexpr float kSmallest = 22.5f;
    const float levels = std::round(std::log2(std::max(1.0f, static_cast<float>(height)) / kSmallest));
    return static_cast<u32>(std::clamp(levels, 1.0f, static_cast<float>(kBloomLevels)));
}

void Renderer::ensureBloomTargets(u32 width, u32 height) {
    if (width == m_bloomWidth && height == m_bloomHeight && m_bloomLevels > 0) return;
    destroyBloomTargets();
    m_bloomWidth = width;
    m_bloomHeight = height;
    u32 w = width, h = height;
    const u32 wanted = bloomLevelsFor(height);
    while (m_bloomLevels < wanted) {
        w = std::max(1u, w / 2);
        h = std::max(1u, h / 2);
        BloomLevel& level = m_bloom[m_bloomLevels++];
        level.width = w;
        level.height = h;
        level.texture = m_device->createTexture({.width = w,
                                                 .height = h,
                                                 .format = kHdrFormat,
                                                 .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::Sampled,
                                                 .debugName = "Bloom"});
        level.set = m_device->createDescriptorSet(m_tonemapLayout);
        const rhi::DescriptorWrite writes[] = {{.binding = 0, .texture = level.texture},
                                               {.binding = 1, .sampler = m_linearClamp}};
        m_device->updateDescriptorSet(level.set, writes);
        if (w <= 2 || h <= 2) break;
    }
}

void Renderer::applyBloom(rhi::CommandList& cmd, float strength, float spread) {
    ensureBloomTargets(m_width, m_height);
    spread = std::clamp(spread, 0.0f, 1.0f);

    // One fullscreen pass into `target`, reading `source`.
    const auto pass = [&](rhi::TextureHandle target, u32 width, u32 height, rhi::LoadOp load,
                          rhi::PipelineHandle pipeline, rhi::DescriptorSetHandle source, float weight) {
        const rhi::ColorAttachment color{target, load, rhi::StoreOp::Store, {}};
        cmd.beginRenderPass({.colors = {&color, 1}, .depth = {}, .debugName = "Bloom"});
        cmd.setViewport({0, 0, static_cast<float>(width), static_cast<float>(height), 0, 1});
        cmd.setScissor({0, 0, width, height});
        const BloomUniforms bu{{weight, 0.0f, 0.0f, 0.0f}};
        const UniformAlloc alloc = allocUniform(sizeof(bu));
        std::memcpy(alloc.cpu, &bu, sizeof(bu));
        const u32 offsets[1] = {alloc.offset};
        cmd.setPipeline(pipeline);
        cmd.bindDescriptorSet(0, source);
        cmd.bindDescriptorSet(1, m_bloomParamsSet, offsets);
        cmd.draw(3);
        ++m_stats.drawCalls;
        cmd.endRenderPass();
    };
    const auto move = [&](rhi::TextureHandle texture, rhi::ResourceState before, rhi::ResourceState after) {
        const rhi::TextureBarrier barrier[] = {{texture, before, after}};
        cmd.barrier(barrier);
    };
    using State = rhi::ResourceState;

    // Down: the bright parts, then smaller and smaller.
    move(m_hdr, State::RenderTarget, State::ShaderRead);
    for (u32 i = 0; i < m_bloomLevels; ++i) {
        const BloomLevel& level = m_bloom[i];
        move(level.texture, State::Undefined, State::RenderTarget);
        pass(level.texture, level.width, level.height, rhi::LoadOp::DontCare,
             i == 0 ? m_bloomBrightPipeline : m_bloomDownPipeline, i == 0 ? m_tonemapSet : m_bloom[i - 1].set, 1.0f);
        move(level.texture, State::RenderTarget, State::ShaderRead);
    }
    // Up: each level adds the one below, scaled by the spread.
    for (u32 i = m_bloomLevels - 1; i > 0; --i) {
        const BloomLevel& level = m_bloom[i - 1];
        move(level.texture, State::ShaderRead, State::RenderTarget);
        pass(level.texture, level.width, level.height, rhi::LoadOp::Load, m_bloomUpPipeline, m_bloom[i].set, spread);
        move(level.texture, State::RenderTarget, State::ShaderRead);
    }
    // Onto the scene. The levels' weights are normalized, so the spread changes the reach, not the amount.
    float total = 0.0f, weight = 1.0f;
    for (u32 i = 0; i < m_bloomLevels; ++i, weight *= spread) total += weight;
    move(m_hdr, State::ShaderRead, State::RenderTarget);
    pass(m_hdr, m_width, m_height, rhi::LoadOp::Load, m_bloomUpPipeline, m_bloom[0].set, strength / total);
}

void Renderer::render2D(rhi::CommandList& cmd, const RenderWorld& world, const Camera2D& camera,
                        rhi::TextureHandle target, u32 width, u32 height, float framebufferScale) {
    AYANA_PROFILE_SCOPE_IN(Render, "Record drawing");
    if (width == 0 || height == 0) return;
    ensureTargets(width, height);
    m_stats = {};
    const mat4 viewProj = camera.viewProj(width, height, framebufferScale);

    const bool lit = world.lit2D();
    if (lit) {
        uploadShadows(cmd, world);
        drawLights(cmd, world, viewProj, m_mainLight, width, height);
    }

    // 2D water (D-143): the visible surfaces, in draw order, each with its reflection rendered first.
    std::vector<const Water2DDraw*> waters;
    if (!world.water2D.empty()) {
        const vec4 view = camera.visibleRect(width, height, framebufferScale);
        for (const Water2DDraw& w : world.water2D)
            if (w.rect.x < view.z && w.rect.z > view.x && w.rect.y < view.w && w.rect.w > view.y) waters.push_back(&w);
        std::stable_sort(waters.begin(), waters.end(), [](auto* a, auto* b) { return a->order < b->order; });
    }
    if (m_reflections.size() < waters.size()) m_reflections.resize(waters.size());
    const float pixelsPerUnit = viewProj.cols[0].x * static_cast<float>(width) * 0.5f;
    for (usize i = 0; i < waters.size(); ++i) {
        const Water2DDraw& w = *waters[i];
        // Half resolution, at most 2048 a side: the cost follows the reflection's area.
        const auto side = [&](float units) {
            return std::clamp(static_cast<u32>(std::ceil(units * pixelsPerUnit * 0.5f)), 1u, 2048u);
        };
        ensureReflection(m_reflections[i], side(w.rect.z - w.rect.x), side(w.band));
        renderReflection(cmd, world, w, m_reflections[i], lit);
    }

    const rhi::TextureBarrier toTarget[] = {{m_hdr, rhi::ResourceState::Undefined, rhi::ResourceState::RenderTarget},
                                            {m_depth, rhi::ResourceState::Undefined, rhi::ResourceState::DepthWrite}};
    cmd.barrier(toTarget);
    // The empty background takes the ambient light too.
    const vec3 cc = lit ? world.clearColor * world.ambient2D : world.clearColor;
    const rhi::ColorAttachment color{m_hdr, rhi::LoadOp::Clear, rhi::StoreOp::Store, {cc.x, cc.y, cc.z, 1}};
    cmd.beginRenderPass({.colors = {&color, 1},
                         .depth = {m_depth, rhi::LoadOp::Clear, rhi::StoreOp::DontCare, 0.0f},
                         .debugName = "Scene2D"});
    cmd.setViewport({0, 0, static_cast<float>(width), static_cast<float>(height), 0, 1});
    cmd.setScissor({0, 0, width, height});

    const rhi::DescriptorSetHandle lightSet = lit ? m_mainLight.set : m_whiteSet;
    if (waters.empty()) {
        drawSprites(cmd, world.sprites, world.chunks, viewProj, m_spritePipelines2D, lightSet);
    } else {
        // Sprites up to each water's order, then the water, then the rest.
        std::vector<SpriteDraw> group;
        group.reserve(world.sprites.size());
        auto drawGroup = [&](i64 above, i64 upTo) {
            group.clear();
            for (const SpriteDraw& sd : world.sprites)
                if (sd.order > above && sd.order <= upTo) group.push_back(sd);
            if (!group.empty()) drawSprites(cmd, group, world.chunks, viewProj, m_spritePipelines2D, lightSet);
        };
        i64 drawnUpTo = std::numeric_limits<i64>::min();
        for (usize i = 0; i < waters.size(); ++i) {
            drawGroup(drawnUpTo, waters[i]->order);
            drawnUpTo = std::max<i64>(drawnUpTo, waters[i]->order);
            drawWater(cmd, world, *waters[i], m_reflections[i], viewProj);
        }
        drawGroup(drawnUpTo, std::numeric_limits<i64>::max());
    }

    // Bloom comes before the grid, so editor lines don't glow.
    if (world.lighting2D && world.bloomStrength > 0.0f) {
        cmd.endRenderPass();
        applyBloom(cmd, world.bloomStrength, world.bloomSpread);
        const rhi::ColorAttachment keep{m_hdr, rhi::LoadOp::Load, rhi::StoreOp::Store, {}};
        cmd.beginRenderPass({.colors = {&keep, 1},
                             .depth = {m_depth, rhi::LoadOp::Clear, rhi::StoreOp::DontCare, 0.0f},
                             .debugName = "Overlay2D"});
        cmd.setViewport({0, 0, static_cast<float>(width), static_cast<float>(height), 0, 1});
        cmd.setScissor({0, 0, width, height});
    }

    if (world.drawGrid || world.pixelGrid2D > 0.0f) {
        Grid2DUniforms gu{inverse(viewProj),
                          {world.gridCell2D, 1.0f / camera.screenPixelsPerUnit(framebufferScale),
                           1.0f / camera.pixelsPerUnit, world.pixelGrid2D},
                          world.gridColor2D, {world.drawGrid ? 1.0f : 0.0f, 0, 0, 0}};
        const UniformAlloc alloc = allocUniform(sizeof(gu));
        std::memcpy(alloc.cpu, &gu, sizeof(gu));
        const u32 offsets[1] = {alloc.offset};
        cmd.setPipeline(m_grid2DPipeline);
        cmd.bindDescriptorSet(0, m_sceneSet, offsets);
        cmd.draw(3);
        ++m_stats.drawCalls;
    }
    cmd.endRenderPass();
    resolve(cmd, target, width, height, m_passthroughPipeline);
    drawUi(cmd, world, target, width, height);
}

void Renderer::drawUi(rhi::CommandList& cmd, const RenderWorld& world, rhi::TextureHandle target, u32 width,
                      u32 height) {
    if (world.ui.empty()) return;
    releaseStaleSpriteSets();
    auto count = static_cast<u32>(world.ui.size());
    void* cpu = nullptr;
    const u32 regionFirst = allocFrom(m_spriteRing, count, cpu);
    if (count < world.ui.size()) log::warn("UI budget exceeded: drawing {} of {} quads", count, world.ui.size());
    if (count == 0) return;
    auto* out = static_cast<SpriteInstance*>(cpu);
    for (u32 i = 0; i < count; ++i) {
        const UiQuad& q = world.ui[i];
        // The sprite shader puts uv.w at the quad's first row; with y down that row is the top.
        out[i] = {{q.rect.x + q.rect.z * 0.5f, q.rect.y + q.rect.w * 0.5f},
                  {q.rect.z, q.rect.w},
                  {q.uv.x, q.uv.w, q.uv.z, q.uv.y},
                  {q.color.x, q.color.y, q.color.z, q.color.w},
                  {0.0f, 0.0f},
                  1.0f,
                  0.0f};
    }
    const rhi::ColorAttachment color{target, rhi::LoadOp::Load, rhi::StoreOp::Store, {}};
    cmd.beginRenderPass({.colors = {&color, 1}, .depth = {}, .debugName = "UI"});
    cmd.setViewport({0, 0, static_cast<float>(width), static_cast<float>(height), 0, 1});
    cmd.setPipeline(m_uiPipeline);
    // Pixels, y down.
    const mat4 proj = orthographicReverseZ(0.0f, static_cast<float>(width), static_cast<float>(height), 0.0f, -1.0f, 1.0f);
    const auto scissorOf = [&](const vec4& clip) -> rhi::Rect {
        if (clip.z < 0.0f) return {0, 0, width, height};
        const float x0 = std::clamp(clip.x, 0.0f, static_cast<float>(width));
        const float y0 = std::clamp(clip.y, 0.0f, static_cast<float>(height));
        const float x1 = std::clamp(clip.x + clip.z, x0, static_cast<float>(width));
        const float y1 = std::clamp(clip.y + clip.w, y0, static_cast<float>(height));
        return {static_cast<i32>(x0), static_cast<i32>(y0), static_cast<u32>(x1 - x0), static_cast<u32>(y1 - y0)};
    };
    // Runs of quads that share a texture, filter and clip are one draw, all with one uniform block (D-146).
    const SpriteFrameUniforms fu{proj, {-1.0f, 0.0f, 0.0f, 0.0f}};
    const UniformAlloc alloc = allocUniform(sizeof(fu));
    std::memcpy(alloc.cpu, &fu, sizeof(fu));
    const u32 offsets[1] = {alloc.offset};
    for (u32 first = 0; first < count;) {
        const UiQuad& q = world.ui[first];
        u32 end = first + 1;
        while (end < count && world.ui[end].texture == q.texture && world.ui[end].filter == q.filter &&
               world.ui[end].clip == q.clip)
            ++end;
        if (q.texture) {
            const rhi::Rect sc = scissorOf(q.clip);
            if (sc.width > 0 && sc.height > 0) {
                cmd.setScissor(sc);
                cmd.bindDescriptorSet(0, m_spriteRing.set, offsets);
                cmd.bindDescriptorSet(1, spriteSet(q.texture, q.filter));
                cmd.bindDescriptorSet(2, m_whiteSet);
                cmd.draw(6 * (end - first), 1, 6 * (regionFirst + first), 0);
                ++m_stats.drawCalls;
                m_stats.triangles += 2 * (end - first);
            }
        }
        first = end;
    }
    cmd.endRenderPass();
}

} // namespace ayana::render
