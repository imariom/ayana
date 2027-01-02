#include "ayana/render/Renderer.h"

#include "ayana/core/Log.h"
#include "ayana/core/Profile.h"
#include "ayana/render/SteadySize.h"

#include "passes/Post.h"
#include "passes/Scene2D.h"
#include "passes/Scene3D.h"
#include "passes/SelectionOutline.h"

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
    SelectionOutline outline;
    SteadySize steady;
    SceneTarget scene, small; // `small`: what a 3D view is drawn into when it's upscaled (D-363)

    Impl(rhi::Device& device, rhi::Format format, std::function<void()> made = {})
        : ctx(device, format, std::move(made)), sprites(ctx), scene3D(ctx, sprites), scene2D(ctx, sprites), bloom(ctx), shafts(ctx), output(ctx), outline(ctx) {}
    ~Impl() {
        destroyTarget(scene);
        destroyTarget(small);
    }

    void destroyTarget(SceneTarget& target) {
        if (target.hdr) ctx.device.destroy(target.hdr);
        for (const rhi::TextureHandle t : {target.depth, target.hdrSamples, target.depthSamples})
            if (t) ctx.device.destroy(t);
        if (target.set) ctx.device.destroy(target.set);
        target = {};
    }

    void ensureTarget(SceneTarget& target, u32 width, u32 height) {
        if (width == target.width && height == target.height && target.hdr) return;
        destroyTarget(target);
        target.width = width;
        target.height = height;
        target.hdr = ctx.device.createTexture({.width = width,
                                              .height = height,
                                              .format = kHdrFormat,
                                              .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::Sampled,
                                              .debugName = "SceneHDR"});
        target.depth = ctx.device.createTexture({.width = width,
                                                .height = height,
                                                .format = kDepthFormat,
                                                .usage = rhi::TextureUsage::DepthStencil | rhi::TextureUsage::Sampled,
                                                .debugName = "SceneDepth"});
        // A fresh set per target generation keeps in-flight frames valid on
        // backends where descriptor sets are GPU objects.
        target.set = ctx.textureSet(target.hdr, ctx.linearClamp);
    }

    // The line around what's selected (D-471), over the picture and under the game's UI.
    void addOutline(PassList& passes, const RenderWorld& world, const Camera* camera, const math::mat4& viewProj, rhi::TextureHandle target, u32 width, u32 height) {
        if (world.outline.draws.empty() && world.outline.sprites.empty() && world.outline.cloths.empty()) return outline.drop();
        const bool meshes = camera && scene3D.addOutlined(passes, world, *camera, outline, width, height);
        outlined.clear();
        for (const OutlineDraw::Range& r : world.outline.sprites)
            for (u32 i = r.first; i < r.first + r.count && i < world.sprites.size(); ++i) {
                if (camera && world.sprites[i].only2D) continue; // it's one of the meshes
                SpriteDraw s = world.sprites[i];
                s.color = {1, 1, 1, 1}; // also one that's faded out
                s.blend = SpriteBlend::Alpha;
                outlined.push_back(std::move(s));
            }
        if (!outlined.empty())
            passes.add({.name = "Selected sprites",
                        .color = {outline.sprites(width, height), rhi::LoadOp::Clear, rhi::StoreOp::Store, {0, 0, 0, 0}},
                        .width = width,
                        .height = height,
                        .record = [this, &world, viewProj, width, height](rhi::CommandList& cmd) {
                sprites.draw(cmd, outlined, world.chunks, {viewProj, sprites.flat2D, ctx.whiteSet, width, height});
            }});
        if (meshes || !outlined.empty()) outline.add(passes, target, width, height, world.outline.color, world.outline.width, meshes, !outlined.empty());
    }
    std::vector<SpriteDraw> outlined; // this view's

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

bool Renderer::init(rhi::Device& device, rhi::Format outputFormat, std::function<void()> made) {
    AYANA_PROFILE_FUNCTION();
    m_impl = std::make_unique<Impl>(device, outputFormat, std::move(made));
    m_impl->ctx.started(); // one that's made later is made while a frame is drawn: nobody may draw another then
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
    r.ensureTarget(r.scene, width, height);
    const bool upscales = world.post.upscales();
    float scale = std::clamp(world.post.scale, 0.5f, 1.0f);
    if (world.post.frameRate > 0.0f) { // D-459
        rhi::Device& device = r.ctx.device;
        device.timeNextFrames();
        const rhi::GpuFrameTimes& t = device.gpuTimes();
        scale = r.steady.next(world.post.frameRate, scale, world.post.smallest, t.frame, t.busyMs, device.frameNumber());
    } else {
        r.steady = {};
    }
    if (upscales) {
        const auto part = [&](u32 of) { return std::max(1u, static_cast<u32>(std::lround(static_cast<float>(of) * scale))); };
        r.ensureTarget(r.small, part(width), part(height));
    } else {
        r.destroyTarget(r.small);
    }
    r.ctx.stats = {};
    r.ctx.time = world.time;
    r.scene3D.updateReflections(cmd, world, camera, r.bloom, r.shafts); // D-358
    r.ctx.stats = {}; // of the view alone
    r.ctx.stats.size3D = upscales ? scale : 1.0f;
    PassList passes;
    const rhi::TextureHandle shown = target;
    if (world.colorFilter) target = r.output.beforeFilter(width, height); // D-382
    else r.output.dropFilter();
    r.ensureSamples(world.antiAlias && !r.scene3D.temporal(world));
    r.scene3D.add(passes, world, camera, upscales ? r.small : r.scene, r.scene, r.bloom, r.shafts);
    if (world.post.grades()) r.output.addGraded(passes, r.scene, target, world.post, world.time);
    else r.output.add(passes, r.scene, target, Output::Curve::Filmic);
    r.addOutline(passes, world, &camera, camera.projection(static_cast<float>(width) / static_cast<float>(height)) * camera.view(), target, width, height);
    r.sprites.addUi(passes, world, target, width, height);
    if (world.colorFilter) r.output.addFilter(passes, shown, *world.colorFilter);
    passes.run(cmd);
    r.scene3D.finish(world);
}

void Renderer::render2D(rhi::CommandList& cmd, const RenderWorld& world, const Camera2D& camera, rhi::TextureHandle target,
                        u32 width, u32 height, float framebufferScale) {
    AYANA_PROFILE_SCOPE_IN(Render, "Record drawing");
    if (width == 0 || height == 0) return;
    Impl& r = *m_impl;
    r.ensureTarget(r.scene, width, height);
    r.ctx.stats = {};
    r.ctx.time = world.time;
    PassList passes;
    const rhi::TextureHandle shown = target;
    if (world.colorFilter) target = r.output.beforeFilter(width, height); // D-382
    else r.output.dropFilter();
    r.scene2D.add(passes, world, camera, r.scene, framebufferScale, r.bloom);
    if (world.lighting2D && world.post.grades()) r.output.addGraded(passes, r.scene, target, world.post, world.time, true); // D-353
    else r.output.add(passes, r.scene, target, Output::Curve::None);
    r.addOutline(passes, world, nullptr, camera.viewProj(width, height, framebufferScale), target, width, height);
    r.sprites.addUi(passes, world, target, width, height);
    if (world.colorFilter) r.output.addFilter(passes, shown, *world.colorFilter);
    passes.run(cmd);
}

void Renderer::putTogether(rhi::CommandList& cmd, const RenderWorld& world, std::span<const Part> parts, rhi::TextureHandle target, u32 width, u32 height) {
    AYANA_PROFILE_SCOPE_IN(Render, "Record drawing");
    if (width == 0 || height == 0) return;
    Impl& r = *m_impl;
    r.ctx.stats = {};
    PassList passes;
    const rhi::TextureHandle shown = target;
    if (world.colorFilter) target = r.output.beforeFilter(width, height);
    else r.output.dropFilter();
    r.output.addParts(passes, parts, target, width, height);
    r.sprites.addUi(passes, world, target, width, height);
    if (world.colorFilter) r.output.addFilter(passes, shown, *world.colorFilter);
    passes.run(cmd);
}

void Renderer::makePicture(rhi::CommandList& cmd, rhi::TextureHandle drawn, rhi::TextureHandle picture, u32 width, u32 height) {
    PassList passes;
    m_impl->output.addPicture(passes, drawn, picture, width, height);
    passes.run(cmd);
}

} // namespace ayana::render
