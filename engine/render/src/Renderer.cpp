#include "ayana/render/Renderer.h"

#include "ayana/core/Log.h"
#include "ayana/core/Profile.h"

#include "passes/Post.h"
#include "passes/Scene2D.h"
#include "passes/Scene3D.h"

#include <algorithm>
#include <cmath>

namespace ayana::render {

struct Renderer::Impl {
    Context ctx; // first: the passes' destructors use it
    Sprites sprites;
    Scene3D scene3D;
    Scene2D scene2D;
    Bloom bloom;
    Shafts shafts;
    Output output;
    SceneTarget scene;

    Impl(rhi::Device& device, rhi::Format format)
        : ctx(device, format), sprites(ctx), scene3D(ctx, sprites), scene2D(ctx, sprites), bloom(ctx), shafts(ctx), output(ctx) {}
    ~Impl() { destroyTarget(); }

    void destroyTarget() {
        if (scene.hdr) ctx.device.destroy(scene.hdr);
        for (const rhi::TextureHandle t : {scene.depth, scene.hdrSamples, scene.depthSamples})
            if (t) ctx.device.destroy(t);
        if (scene.set) ctx.device.destroy(scene.set);
        scene = {};
    }

    void ensureTarget(u32 width, u32 height) {
        if (width == scene.width && height == scene.height && scene.hdr) return;
        destroyTarget();
        scene.width = width;
        scene.height = height;
        scene.hdr = ctx.device.createTexture({.width = width,
                                              .height = height,
                                              .format = kHdrFormat,
                                              .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::Sampled,
                                              .debugName = "SceneHDR"});
        scene.depth = ctx.device.createTexture({.width = width,
                                                .height = height,
                                                .format = kDepthFormat,
                                                .usage = rhi::TextureUsage::DepthStencil,
                                                .debugName = "SceneDepth"});
        // A fresh set per target generation keeps in-flight frames valid on
        // backends where descriptor sets are GPU objects.
        scene.set = ctx.textureSet(scene.hdr, ctx.linearClamp);
    }

    // The textures with several samples are made when they're first asked for, and go when they haven't been.
    void ensureSamples(bool wanted) {
        if (wanted == scene.hdrSamples.valid()) return;
        for (rhi::TextureHandle* t : {&scene.hdrSamples, &scene.depthSamples}) {
            if (*t) ctx.device.destroy(*t);
            *t = {};
        }
        if (!wanted) return;
        scene.hdrSamples = ctx.device.createTexture({.width = scene.width, .height = scene.height, .sampleCount = 4, .format = kHdrFormat,
                                                     .usage = rhi::TextureUsage::RenderTarget, .debugName = "SceneSamples"});
        scene.depthSamples = ctx.device.createTexture({.width = scene.width, .height = scene.height, .sampleCount = 4, .format = kDepthFormat,
                                                       .usage = rhi::TextureUsage::DepthStencil, .debugName = "SceneDepthSamples"});
    }
};

Renderer::Renderer() = default;
Renderer::~Renderer() = default;

bool Renderer::init(rhi::Device& device, rhi::Format outputFormat) {
    AYANA_PROFILE_FUNCTION();
    m_impl = std::make_unique<Impl>(device, outputFormat);
    const auto [ready, total] = pipelineStatus();
    if (ready == total) return true;
    log::error("Renderer: failed to create {} of {} pipelines", total - ready, total);
    shutdown();
    return false;
}

void Renderer::shutdown() { m_impl.reset(); }

bool Renderer::reloadShaders() {
    AYANA_PROFILE_FUNCTION();
    if (!m_impl) return false;
    rhi::Device& device = m_impl->ctx.device;
    device.waitIdle();
    auto fresh = std::make_unique<Impl>(device, m_impl->ctx.outputFormat);
    if (fresh->ctx.pipelinesReady() != fresh->ctx.pipelinesTotal()) {
        log::error("Renderer: {} of {} pipelines failed with the new shaders; the old ones stay",
                   fresh->ctx.pipelinesTotal() - fresh->ctx.pipelinesReady(), fresh->ctx.pipelinesTotal());
        return false;
    }
    m_impl = std::move(fresh);
    return true;
}

std::pair<u32, u32> Renderer::pipelineStatus() const {
    return m_impl ? std::pair{m_impl->ctx.pipelinesReady(), m_impl->ctx.pipelinesTotal()} : std::pair{0u, 0u};
}

const RenderStats& Renderer::stats() const {
    static const RenderStats none;
    return m_impl ? m_impl->ctx.stats : none;
}

u32 Renderer::bloomLevelsFor(u32 height) {
    // 5 levels at 720 pixels (the look D-088 was tuned at), one more for each doubling.
    constexpr float kSmallest = 22.5f;
    const float levels = std::round(std::log2(std::max(1.0f, static_cast<float>(height)) / kSmallest));
    return static_cast<u32>(std::clamp(levels, 1.0f, static_cast<float>(kBloomLevels)));
}

void Renderer::render(rhi::CommandList& cmd, const RenderWorld& world, const Camera& camera, rhi::TextureHandle target,
                      u32 width, u32 height) {
    AYANA_PROFILE_SCOPE_IN(Render, "Record drawing");
    if (width == 0 || height == 0) return;
    Impl& r = *m_impl;
    r.ensureTarget(width, height);
    r.ctx.stats = {};
    r.ctx.time = world.time;
    r.scene3D.updateReflections(cmd, world, camera, r.bloom, r.shafts); // D-358
    r.ctx.stats = {}; // of the view alone
    PassList passes;
    r.ensureSamples(world.antiAlias && !world.post.temporal);
    r.scene3D.add(passes, world, camera, r.scene, r.bloom, r.shafts);
    if (world.post.grades()) r.output.addGraded(passes, r.scene, target, world.post, world.time);
    else r.output.add(passes, r.scene, target, Output::Curve::Filmic);
    r.sprites.addUi(passes, world, target, width, height);
    passes.run(cmd);
    r.scene3D.finish(world);
}

void Renderer::render2D(rhi::CommandList& cmd, const RenderWorld& world, const Camera2D& camera, rhi::TextureHandle target,
                        u32 width, u32 height, float framebufferScale) {
    AYANA_PROFILE_SCOPE_IN(Render, "Record drawing");
    if (width == 0 || height == 0) return;
    Impl& r = *m_impl;
    r.ensureTarget(width, height);
    r.ctx.stats = {};
    r.ctx.time = world.time;
    PassList passes;
    r.scene2D.add(passes, world, camera, r.scene, framebufferScale, r.bloom);
    if (world.lighting2D && world.post.grades()) r.output.addGraded(passes, r.scene, target, world.post, world.time, true); // D-353
    else r.output.add(passes, r.scene, target, Output::Curve::None);
    r.sprites.addUi(passes, world, target, width, height);
    passes.run(cmd);
}

} // namespace ayana::render
