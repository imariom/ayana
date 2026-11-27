#include "ayana/render/Renderer.h"

#include "ayana/core/Assert.h"
#include "ayana/core/Log.h"
#include "ayana/core/Memory.h"
#include "ayana/core/Profile.h"

#include <ayana/shaders/grid.h>
#include <ayana/shaders/mesh_pbr.h>
#include <ayana/shaders/sky.h>
#include <ayana/shaders/tonemap.h>

#include <cstring>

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
struct alignas(16) ObjectUniforms {
    mat4 model, normalMatrix;
    vec4 baseColor, material;
};

} // namespace

rhi::ShaderHandle Renderer::loadShader(std::span<const u8> msl, rhi::ShaderStage stage, std::string_view entry,
                                       std::string_view name) {
    rhi::ShaderHandle h = m_device->createShader(
        {.stage = stage, .format = rhi::ShaderCodeFormat::MetalSource, .code = msl, .entryPoint = entry,
         .debugName = name});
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
        {1, rhi::DescriptorType::UniformBufferDynamic, rhi::ShaderStage::AllGraphics},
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
        {.binding = 1, .buffer = m_uniformRing, .offset = 0, .range = sizeof(ObjectUniforms)},
    };
    device.updateDescriptorSet(m_sceneSet, sceneWrites);

    m_linearClamp = device.createSampler({.addressU = rhi::AddressMode::ClampToEdge,
                                          .addressV = rhi::AddressMode::ClampToEdge,
                                          .addressW = rhi::AddressMode::ClampToEdge});

    using rhi::ShaderStage;
    const auto meshVs = loadShader(shaders::mesh_pbr::metalCode(), ShaderStage::Vertex, "vsMain", "mesh_pbr.vs");
    const auto meshFs = loadShader(shaders::mesh_pbr::metalCode(), ShaderStage::Fragment, "fsMain", "mesh_pbr.fs");
    const auto skyVs = loadShader(shaders::sky::metalCode(), ShaderStage::Vertex, "vsMain", "sky.vs");
    const auto skyFs = loadShader(shaders::sky::metalCode(), ShaderStage::Fragment, "fsMain", "sky.fs");
    const auto gridVs = loadShader(shaders::grid::metalCode(), ShaderStage::Vertex, "vsMain", "grid.vs");
    const auto gridFs = loadShader(shaders::grid::metalCode(), ShaderStage::Fragment, "fsMain", "grid.fs");
    const auto tmVs = loadShader(shaders::tonemap::metalCode(), ShaderStage::Vertex, "vsMain", "tonemap.vs");
    const auto tmFs = loadShader(shaders::tonemap::metalCode(), ShaderStage::Fragment, "fsMain", "tonemap.fs");

    const rhi::Format hdrFormats[] = {kHdrFormat};
    const rhi::DescriptorSetLayoutHandle sceneLayouts[] = {m_sceneLayout};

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
                                                    .setLayouts = sceneLayouts,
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

    m_cube = uploadMesh(device, makeCube(0.5f), "Cube");
    m_sphere = uploadMesh(device, makeSphere(0.5f), "Sphere");

    const bool ok = m_skyPipeline && m_meshPipeline && m_gridPipeline && m_tonemapPipeline;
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
    for (auto p : {m_skyPipeline, m_meshPipeline, m_gridPipeline, m_tonemapPipeline})
        if (p) d.destroy(p);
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

const GpuMesh* Renderer::mesh(MeshId id) const {
    switch (id) {
    case MeshId::Cube: return &m_cube;
    case MeshId::Sphere: return &m_sphere;
    default: return nullptr;
    }
}

void Renderer::render(rhi::CommandList& cmd, const RenderWorld& world, const Camera& camera,
                      rhi::TextureHandle target, u32 width, u32 height) {
    AYANA_PROFILE_FUNCTION();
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

        u32 offsets[2] = {frameAlloc.offset, frameAlloc.offset};
        if (world.drawSky) {
            cmd.setPipeline(m_skyPipeline);
            cmd.bindDescriptorSet(0, m_sceneSet, offsets);
            cmd.draw(3);
            ++m_stats.drawCalls;
        }

        cmd.setPipeline(m_meshPipeline);
        for (const DrawItem& item : world.draws) {
            const GpuMesh* gm = mesh(item.mesh);
            if (!gm) continue;
            ObjectUniforms ou;
            ou.model = item.model;
            ou.normalMatrix = transpose(inverse(item.model));
            ou.baseColor = vec4(item.material.baseColor, 1.0f);
            ou.material = vec4(item.material.metallic, item.material.roughness, 0, 0);
            const UniformAlloc objAlloc = allocUniform(sizeof(ObjectUniforms));
            std::memcpy(objAlloc.cpu, &ou, sizeof(ou));
            offsets[1] = objAlloc.offset;
            cmd.bindDescriptorSet(0, m_sceneSet, offsets);
            cmd.setVertexBuffer(0, gm->vertexBuffer);
            cmd.setIndexBuffer(gm->indexBuffer, rhi::IndexType::U16);
            cmd.drawIndexed(gm->indexCount);
            ++m_stats.drawCalls;
            m_stats.triangles += gm->indexCount / 3;
        }

        if (world.drawGrid) {
            offsets[1] = frameAlloc.offset;
            cmd.setPipeline(m_gridPipeline);
            cmd.bindDescriptorSet(0, m_sceneSet, offsets);
            cmd.draw(3);
            ++m_stats.drawCalls;
        }
        cmd.endRenderPass();
    }

    // --- Tonemap into the caller's target ---
    {
        const rhi::TextureBarrier barriers[] = {
            {m_hdr, rhi::ResourceState::RenderTarget, rhi::ResourceState::ShaderRead},
            {target, rhi::ResourceState::Undefined, rhi::ResourceState::RenderTarget}};
        cmd.barrier(barriers);
        const rhi::ColorAttachment color{target, rhi::LoadOp::DontCare, rhi::StoreOp::Store, {}};
        cmd.beginRenderPass({.colors = {&color, 1}, .depth = {}, .debugName = "Tonemap"});
        cmd.setViewport(vp);
        cmd.setScissor(scissor);
        cmd.setPipeline(m_tonemapPipeline);
        cmd.bindDescriptorSet(0, m_tonemapSet);
        cmd.draw(3);
        ++m_stats.drawCalls;
        cmd.endRenderPass();
    }
}

} // namespace ayana::render
