#include "Scene2D.h"

#include <ayana/shaders/grid2d.h>

#include <algorithm>
#include <limits>
#include <utility>

namespace ayana::render {

using namespace math;

namespace {
struct alignas(16) Grid2DUniforms {
    mat4 invViewProj;
    vec4 params; // x = cell size, y = world units per screen pixel, z = an art pixel's size, w = how strongly those show
    vec4 color;
    vec4 cells; // x = 1 with the cells and axes, 0 = the art's pixels only
};
} // namespace

Scene2D::Scene2D(Context& ctx, Sprites& sprites) : m_ctx(ctx), m_sprites(sprites), m_lights(ctx, sprites), m_gi(ctx, sprites), m_pixelWorlds(ctx), m_water(ctx, sprites, m_lights), m_haze(ctx), m_weather(ctx) {
    const auto vs = ctx.shader(shaders::grid2d::codes(), rhi::ShaderStage::Vertex, "vsMain", "grid2d.vs");
    const auto fs = ctx.shader(shaders::grid2d::codes(), rhi::ShaderStage::Fragment, "fsMain", "grid2d.fs");
    const rhi::DescriptorSetLayoutHandle layouts[] = {ctx.uniformLayout};
    const rhi::BlendState alphaBlend[] = {{.enable = true}};
    m_grid = ctx.pipeline({.vertexShader = vs,
                           .fragmentShader = fs,
                           .setLayouts = layouts,
                           .cullMode = rhi::CullMode::None,
                           .depth = {false, false, rhi::CompareOp::Always},
                           .colorFormats = kHdrFormats,
                           .blend = alphaBlend,
                           .depthFormat = kDepthFormat,
                           .debugName = "Grid2D"});
    m_gridSet = ctx.uniformSet(sizeof(Grid2DUniforms));
}

Scene2D::~Scene2D() {
    m_lights.destroyTarget(m_light);
    m_lights.destroyTarget(m_normals);
    m_ctx.device.destroy(m_gridSet);
}

void Scene2D::add(PassList& passes, const RenderWorld& world, const Camera2D& camera, const SceneTarget& scene,
                  float framebufferScale, Bloom& bloom) {
    const mat4 viewProj = camera.viewProj(scene.width, scene.height, framebufferScale);
    std::vector<rhi::TextureHandle> reads;
    const bool lit = world.lit2D() || (world.lighting2D && world.globalLight2D.enabled); // D-297: its light needs the buffer
    if (lit) {
        m_lights.addShadows(passes, world);
        const bool normals = world.normalMaps2D();
        if (normals) addNormals(passes, world, viewProj, scene.width, scene.height);
        else m_lights.destroyTarget(m_normals);
        m_lights.add(passes, world, viewProj, m_light, scene.width, scene.height, normals ? &m_normals : nullptr);
        if (world.globalLight2D.enabled) m_gi.add(passes, world, viewProj, m_light); // light that spreads and bounces (D-297)
        reads.push_back(m_light.texture);
    }

    // Pixel worlds (D-298): what changed copied in, and drawn among the sprites by their order.
    m_pixelWorlds.upload(passes, world.pixelWorlds);
    m_withWorlds.clear();
    if (!world.pixelWorlds.empty()) {
        m_withWorlds = world.sprites;
        m_pixelWorlds.addSprites(world, m_withWorlds);
        for (const rhi::TextureHandle t : m_pixelWorlds.textures()) reads.push_back(t);
    }

    // Water (D-143): each visible surface's reflection is rendered first.
    m_waters.clear();
    if (!world.water2D.empty()) {
        const vec4 seen = camera.visibleRect(scene.width, scene.height, framebufferScale);
        for (const Water2DDraw& w : world.water2D)
            if (w.rect.x < seen.z && w.rect.z > seen.x && w.rect.y < seen.w && w.rect.w > seen.y) m_waters.push_back(&w);
        std::stable_sort(m_waters.begin(), m_waters.end(), [](auto* a, auto* b) { return a->order < b->order; });
        m_water.addReflections(passes, world, m_waters, viewProj.cols[0].x * static_cast<float>(scene.width) * 0.5f, lit);
        for (usize i = 0; i < m_waters.size(); ++i) reads.push_back(m_water.reflection(i));
    }

    if (world.weather2D.falls() || world.weather2D.lies())
        m_weather.prepare(world.weather2D, viewProj, camera.visibleRect(scene.width, scene.height, framebufferScale), camera.screenPixelsPerUnit(framebufferScale), scene.width, scene.height);

    const bool grid = world.drawGrid || world.pixelGrid2D > 0.0f;
    const bool blooms = world.lighting2D && world.bloomStrength > 0.0f;
    const u32 gridUniforms =
        grid ? m_ctx.uniforms(Grid2DUniforms{inverse(viewProj),
                                             {world.gridCell2D, 1.0f / camera.screenPixelsPerUnit(framebufferScale),
                                              1.0f / camera.pixelsPerUnit, world.pixelGrid2D},
                                             world.gridColor2D,
                                             {world.drawGrid ? 1.0f : 0.0f, 0, 0, 0}})
             : 0;
    // The empty background takes the ambient light too.
    const vec3 clear = lit ? world.clearColor * world.ambient2D : world.clearColor;
    passes.add({.name = "Scene2D",
                .reads = std::move(reads),
                .color = {scene.hdr, rhi::LoadOp::Clear, rhi::StoreOp::Store, {clear.x, clear.y, clear.z, 1}},
                .depth = {scene.depth},
                .width = scene.width,
                .height = scene.height,
                .record = [this, &world, &scene, viewProj, lit, gridUniforms, gridHere = grid && !blooms](rhi::CommandList& cmd) {
        drawScene(cmd, world, {viewProj, m_sprites.in2D, lit ? m_light.set : m_ctx.whiteSet, scene.width, scene.height});
        if (gridHere) drawGrid(cmd, gridUniforms);
    }});
    if (!blooms) return;

    // Bloom comes before the grid, so editor lines don't glow.
    bloom.add(passes, scene, world.bloomStrength, world.bloomSpread);
    if (grid)
        passes.add({.name = "Overlay2D",
                    .color = {scene.hdr, rhi::LoadOp::Load},
                    .depth = {scene.depth},
                    .width = scene.width,
                    .height = scene.height,
                    .record = [this, gridUniforms](rhi::CommandList& cmd) { drawGrid(cmd, gridUniforms); }});
}

void Scene2D::drawScene(rhi::CommandList& cmd, const RenderWorld& world, const Sprites::View& view) {
    const std::vector<SpriteDraw>& sprites = m_withWorlds.empty() ? world.sprites : m_withWorlds; // with the pixel worlds (D-298)
    // What lies between the sprites: over those up to its order, water first, then what the weather leaves on the ground, haze, beams and what falls.
    struct Between {
        i64 order;
        enum { Water, Ground, Haze, Beams, Falls } kind;
        usize index = 0;
    };
    std::vector<Between> between;
    for (usize i = 0; i < m_waters.size(); ++i) between.push_back({m_waters[i]->order, Between::Water, i});
    for (usize i = 0; i < world.haze2D.size(); ++i)
        if (world.haze2D[i].color.w > 0.0f) between.push_back({world.haze2D[i].order, Between::Haze, i});
    if (world.lighting2D)
        for (const Light2DDraw& l : world.lights2D)
            if (l.beam > 0.0f && std::ranges::none_of(between, [&](const Between& b) { return b.kind == Between::Beams && b.order == l.beamOrder; }))
                between.push_back({l.beamOrder, Between::Beams});
    if (world.weather2D.lies()) between.push_back({world.weather2D.groundOrder, Between::Ground});
    if (world.weather2D.falls()) between.push_back({world.weather2D.order, Between::Falls});
    if (between.empty()) {
        m_sprites.draw(cmd, sprites, world.chunks, view);
        return;
    }
    std::ranges::stable_sort(between, {}, [](const Between& b) { return std::pair(b.order, static_cast<int>(b.kind)); });
    std::vector<SpriteDraw> group;
    group.reserve(sprites.size());
    const auto drawGroup = [&](i64 above, i64 upTo) {
        group.clear();
        for (const SpriteDraw& s : sprites)
            if (s.order > above && s.order <= upTo) group.push_back(s);
        if (!group.empty()) m_sprites.draw(cmd, group, world.chunks, view);
    };
    i64 drawnUpTo = std::numeric_limits<i64>::min();
    for (const Between& b : between) {
        if (b.order > drawnUpTo) drawGroup(drawnUpTo, b.order);
        drawnUpTo = std::max(drawnUpTo, b.order);
        if (b.kind == Between::Water) m_water.draw(cmd, world, *m_waters[b.index], b.index, view.viewProj);
        else if (b.kind == Between::Haze) m_haze.draw(cmd, world.haze2D[b.index], view.viewProj, view.light, view.width, view.height);
        else if (b.kind == Between::Ground) m_weather.drawGround(cmd, world.weather2D, view.light);
        else if (b.kind == Between::Falls) m_weather.drawFalling(cmd, world.weather2D, view.light);
        else m_lights.drawBeams(cmd, world, b.order, view.viewProj);
    }
    drawGroup(drawnUpTo, std::numeric_limits<i64>::max());
}

void Scene2D::addNormals(PassList& passes, const RenderWorld& world, const mat4& viewProj, u32 width, u32 height) {
    if (width != m_normals.width || height != m_normals.height || !m_normals.texture) {
        m_lights.destroyTarget(m_normals);
        m_normals.width = width;
        m_normals.height = height;
        m_normals.texture = m_ctx.device.createTexture({.width = width,
                                                        .height = height,
                                                        .format = Sprites::kNormalFormat,
                                                        .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::Sampled,
                                                        .debugName = "Normals2D"});
        m_normals.set = m_ctx.textureSet(m_normals.texture, m_ctx.nearestClamp);
    }
    passes.add({.name = "Normals2D",
                .color = {m_normals.texture, rhi::LoadOp::Clear, rhi::StoreOp::Store, {0, 0, 0, 0}}, // "none" everywhere
                .width = width,
                .height = height,
                .record = [this, &world, viewProj, width, height](rhi::CommandList& cmd) {
        m_sprites.draw(cmd, world.sprites, world.chunks, {viewProj, m_sprites.normals2D, m_ctx.whiteSet, width, height, false, true});
    }});
}

void Scene2D::drawGrid(rhi::CommandList& cmd, u32 uniforms) {
    const u32 offsets[1] = {uniforms};
    cmd.setPipeline(m_grid);
    cmd.bindDescriptorSet(0, m_gridSet, offsets);
    cmd.draw(3);
    ++m_ctx.stats.drawCalls;
}

} // namespace ayana::render
