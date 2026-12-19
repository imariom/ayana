#include "Gi2D.h"

#include <ayana/shaders/gi2d.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <array>
#include <vector>

namespace ayana::render {

using namespace math;
using rhi::ResourceState;

namespace {
// Mirrors Gi in shaders/gi2d.slang.
struct alignas(16) Gi2DUniforms {
    mat4 viewProj;
    u32 size[4];
    u32 pass[4];
    vec4 amounts;
};
static_assert(sizeof(Gi2DUniforms) == 112);

u64 key(rhi::TextureHandle t) { return u64{t.index} << 32 | t.generation; }
constexpr u32 kBaseSpacing = 4;                              // as kBase in gi2d.slang
constexpr float kBase = static_cast<float>(kBaseSpacing);
} // namespace

Gi2D::Gi2D(Context& ctx, Sprites& sprites) : m_ctx(ctx), m_sprites(sprites) {
    using rhi::DescriptorType;
    using rhi::ShaderStage;
    const auto all = ShaderStage::Compute | ShaderStage::Vertex | ShaderStage::Fragment;
    const auto c = ShaderStage::Compute;
    const rhi::DescriptorBinding bindings[] = {{0, DescriptorType::UniformBufferDynamic, all}, {1, DescriptorType::StorageBuffer, all},
                                               {2, DescriptorType::SampledTexture, c},        {3, DescriptorType::SampledTexture, c},
                                               {4, DescriptorType::SampledTexture, c},        {5, DescriptorType::SampledTexture, c},
                                               {6, DescriptorType::StorageTexture, c},        {7, DescriptorType::SampledTexture, c},
                                               {8, DescriptorType::StorageTexture, c},        {9, DescriptorType::SampledTexture, c},
                                               {10, DescriptorType::StorageTexture, c},       {11, DescriptorType::StorageTexture, c},
                                               {12, DescriptorType::StorageTexture, c},       {13, DescriptorType::SampledTexture, c},
                                               {14, DescriptorType::SampledTexture, c}};
    m_layout = ctx.device.createDescriptorSetLayout({bindings});
    const auto shader = [&](ShaderStage stage, const char* entry) {
        return ctx.shader(shaders::gi2d::metalCode(), shaders::gi2d::spirvCode(), stage, entry, entry);
    };
    const auto compute = [&](const char* entry, const char* name) {
        return ctx.computePipeline({.shader = shader(ShaderStage::Compute, entry), .setLayouts = {&m_layout, 1}, .groupX = 8, .groupY = 8, .debugName = name});
    };
    m_scene = compute("csScene", "Gi2DScene");
    m_seed = compute("csSeed", "Gi2DSeed");
    m_jump = compute("csJump", "Gi2DJump");
    m_gaps = compute("csGaps", "Gi2DGaps");
    m_cascade = compute("csCascade", "Gi2DCascade");
    m_apply = compute("csApply", "Gi2DApply");
    const rhi::BlendState count[] = {{.enable = true, .srcColor = rhi::BlendFactor::One, .dstColor = rhi::BlendFactor::One,
                                      .srcAlpha = rhi::BlendFactor::One, .dstAlpha = rhi::BlendFactor::One}};
    const rhi::Format covered[] = {rhi::Format::R16Float};
    m_occluders = ctx.pipeline({.vertexShader = shader(ShaderStage::Vertex, "vsOccluder"),
                                .fragmentShader = shader(ShaderStage::Fragment, "fsOccluder"),
                                .setLayouts = {&m_layout, 1},
                                .cullMode = rhi::CullMode::None,
                                .colorFormats = covered,
                                .blend = count,
                                .debugName = "Gi2DOccluders"});
    m_corners = {.what = "2D occluder corners", .stride = sizeof(vec2), .perFrame = 3 * 1024, .maxPerFrame = 3u << 18};
    ctx.createRing(m_corners, m_corners.perFrame);
}

Gi2D::~Gi2D() {
    drop();
    m_ctx.destroyRing(m_corners);
    m_ctx.device.destroy(m_layout);
}

void Gi2D::drop() {
    rhi::Device& d = m_ctx.device;
    for (auto& [k, set] : m_sets) d.destroy(set);
    m_sets.clear();
    for (rhi::TextureHandle* t : {&m_emission, &m_albedo, &m_covered, &m_sceneTex, &m_seeds[0], &m_seeds[1], &m_rays[0], &m_rays[1], &m_gapsTex})
        if (*t) {
            d.destroy(*t);
            *t = {};
        }
    m_width = m_height = 0;
}

void Gi2D::resize(u32 width, u32 height) {
    if (width == m_width && height == m_height && m_emission) return;
    drop();
    m_width = width;
    m_height = height;
    // Enough cascades that the last reaches across the picture: cascade c's rays go out to (4^(c+1) - 1) / 3 pixels.
    const float across = std::sqrt(static_cast<float>(width * width + height * height));
    m_cascades = 1;
    while (m_cascades < 8 && kBase * (std::pow(4.0f, static_cast<float>(m_cascades)) - 1.0f) / 3.0f < across) ++m_cascades;
    m_cascadeWidth = m_cascadeHeight = 0;
    for (u32 c = 0; c < m_cascades; ++c) {
        const u32 spacing = kBaseSpacing << c, side = 2u << c;
        m_cascadeWidth = std::max(m_cascadeWidth, (width + spacing - 1) / spacing * side);
        m_cascadeHeight = std::max(m_cascadeHeight, (height + spacing - 1) / spacing * side);
    }
    rhi::Device& d = m_ctx.device;
    const auto make = [&](u32 w, u32 h, rhi::Format f, rhi::TextureUsage u, const char* name) {
        return d.createTexture({.width = w, .height = h, .format = f, .usage = u, .debugName = name});
    };
    const auto drawn = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::Sampled;
    m_emission = make(width, height, kHdrFormat, drawn, "Gi2DEmission");
    m_albedo = make(width, height, kHdrFormat, drawn, "Gi2DAlbedo");
    m_covered = make(width, height, rhi::Format::R16Float, drawn, "Gi2DCovered");
    // Written in compute, then read through the texture cache (much faster than reading them as storage).
    const auto both = rhi::TextureUsage::Storage | rhi::TextureUsage::Sampled;
    m_sceneTex = make(width, height, kHdrFormat, both, "Gi2DScene");
    m_gapsTex = make(width, height, rhi::Format::R32Float, both, "Gi2DGaps");
    for (int i = 0; i < 2; ++i) {
        m_seeds[i] = make((width + 1) / 2, (height + 1) / 2, rhi::Format::RG32Float, both, "Gi2DSeeds"); // the flood's: half the size
        m_rays[i] = make(m_cascadeWidth, m_cascadeHeight, kHdrFormat, both, "Gi2DCascade");
    }
}

void Gi2D::to(rhi::CommandList& cmd, std::initializer_list<rhi::TextureHandle> textures, ResourceState state) {
    std::vector<rhi::TextureBarrier> b;
    for (const rhi::TextureHandle t : textures) {
        ResourceState& now = m_states.try_emplace(key(t), ResourceState::Undefined).first->second;
        if (now != state || state == ResourceState::ShaderWrite) b.push_back({t, now, state}); // writes after writes wait too
        now = state;
    }
    if (!b.empty()) cmd.barrier(b);
}

rhi::DescriptorSetHandle Gi2D::setFor(rhi::TextureHandle seedFrom, rhi::TextureHandle seedTo, rhi::TextureHandle above, rhi::TextureHandle here,
                                      rhi::TextureHandle light, rhi::TextureHandle direct) {
    const auto k = std::tuple(key(seedFrom), key(seedTo), key(above), key(here), key(light), key(direct), u64{m_corners.buffer.index} << 32 | m_corners.buffer.generation);
    if (const auto it = m_sets.find(k); it != m_sets.end()) return it->second;
    rhi::Device& d = m_ctx.device;
    const rhi::DescriptorSetHandle set = d.createDescriptorSet(m_layout);
    const rhi::DescriptorWrite writes[] = {m_ctx.uniformWrite(0, sizeof(Gi2DUniforms)),
                                           {.binding = 1, .buffer = m_corners.buffer, .range = u64{m_corners.perFrame} * m_corners.stride * rhi::kMaxFramesInFlight},
                                           {.binding = 2, .texture = m_emission},
                                           {.binding = 3, .texture = m_albedo},
                                           {.binding = 4, .texture = m_covered},
                                           {.binding = 5, .texture = direct},
                                           {.binding = 6, .texture = m_sceneTex},
                                           {.binding = 7, .texture = seedFrom},
                                           {.binding = 8, .texture = seedTo},
                                           {.binding = 9, .texture = above},
                                           {.binding = 10, .texture = here},
                                           {.binding = 11, .texture = light},
                                           {.binding = 12, .texture = m_gapsTex},
                                           {.binding = 13, .texture = m_gapsTex},
                                           {.binding = 14, .texture = m_sceneTex}};
    d.updateDescriptorSet(set, writes);
    return m_sets[k] = set;
}

void Gi2D::add(PassList& passes, const RenderWorld& world, const mat4& viewProj, Lights2D::Target& light) {
    if (!world.globalLight2D.enabled || !light.texture) return;
    resize(light.width, light.height);
    const u32 w = m_width, h = m_height;

    // The occluders' corners, this frame's, for the triangles' pass.
    auto corners = static_cast<u32>(world.occluders2D.size());
    corners -= corners % 3;
    void* cpu = nullptr;
    const u32 firstCorner = corners ? m_ctx.allocFrom(m_corners, corners, cpu) : 0;
    corners -= corners % 3;
    if (corners) std::memcpy(cpu, world.occluders2D.data(), usize{corners} * sizeof(vec2));

    Gi2DUniforms base{};
    base.viewProj = viewProj;
    base.size[0] = w;
    base.size[1] = h;
    base.size[2] = m_cascadeWidth;
    base.size[3] = m_cascadeHeight;
    base.pass[1] = m_cascades;
    base.pass[3] = firstCorner;
    const u32 fw = (w + 1) / 2, fh = (h + 1) / 2; // the flood's size
    base.amounts = {world.globalLight2D.intensity, world.globalLight2D.bounce, static_cast<float>(fw), static_cast<float>(fh)};
    const u32 firstUniforms = m_ctx.uniforms(base);
    // The sets: the triangles' and the scene's; then the jump flood's, from one seed texture to the other and back; the
    // cascades', from one rays texture to the other and back; the apply's.
    const rhi::DescriptorSetHandle drawSet = setFor(m_seeds[0], m_seeds[1], m_rays[0], m_rays[1], m_rays[1], light.texture);
    passes.add({.name = "Gi2DOccluders", .color = {m_covered, rhi::LoadOp::Clear, rhi::StoreOp::Store, {0, 0, 0, 0}}, .width = w, .height = h,
                .record = [this, drawSet, firstUniforms, corners](rhi::CommandList& cmd) {
        if (corners == 0) return;
        const u32 offsets[] = {firstUniforms};
        cmd.setPipeline(m_occluders);
        cmd.bindDescriptorSet(0, drawSet, offsets);
        cmd.draw(corners); // from 0: the shader adds the first (SPIR-V's vertex numbers don't count it)
        ++m_ctx.stats.drawCalls;
    }});
    // The sprites, unlit, at the light buffer's size: the walls' colors; and the emissive ones by themselves.
    const Sprites::View flat{viewProj, m_sprites.flat2D, m_ctx.whiteSet, w, h};
    passes.add({.name = "Gi2DAlbedo", .color = {m_albedo, rhi::LoadOp::Clear, rhi::StoreOp::Store, {0, 0, 0, 0}}, .width = w, .height = h,
                .record = [this, &world, flat](rhi::CommandList& cmd) { m_sprites.draw(cmd, world.sprites, world.chunks, flat); }});
    passes.add({.name = "Gi2DEmission", .color = {m_emission, rhi::LoadOp::Clear, rhi::StoreOp::Store, {0, 0, 0, 0}}, .width = w, .height = h,
                .record = [this, &world, flat](rhi::CommandList& cmd) {
        std::vector<SpriteDraw> glowing;
        for (const SpriteDraw& s : world.sprites)
            if (s.emissive > 0.5f && s.chunk < 0) glowing.push_back(s);
        if (!glowing.empty()) m_sprites.draw(cmd, glowing, {}, flat);
    }});

    // The jump flood's steps: from half the larger side down to 1.
    std::vector<u32> steps;
    for (u32 s = std::bit_ceil(std::max(fw, fh)) / 2; s >= 1; s /= 2) steps.push_back(s);
    std::vector<u32> jumpUniforms, cascadeUniforms;
    for (const u32 s : steps) {
        Gi2DUniforms u = base;
        u.pass[2] = s;
        jumpUniforms.push_back(m_ctx.uniforms(u));
    }
    for (u32 c = m_cascades; c-- > 0;) {
        Gi2DUniforms u = base;
        u.pass[0] = c;
        cascadeUniforms.push_back(m_ctx.uniforms(u));
    }
    // Which seed texture holds the flood's end: the scene writes seeds[1]; each step reads one and writes the other.
    const usize finalSeed = steps.size() % 2 == 0 ? 1 : 0;
    const rhi::DescriptorSetHandle sceneSet = setFor(m_seeds[0], m_seeds[1], m_rays[0], m_rays[1], m_rays[1], light.texture);
    const rhi::DescriptorSetHandle jumpSets[2] = {setFor(m_seeds[1], m_seeds[0], m_rays[0], m_rays[1], m_rays[1], light.texture),
                                                  setFor(m_seeds[0], m_seeds[1], m_rays[0], m_rays[1], m_rays[1], light.texture)};
    // Cascades from the top: the top one writes rays[0]; each next reads the one just written and writes the other.
    const rhi::DescriptorSetHandle cascadeSets[2] = {setFor(m_seeds[finalSeed], m_seeds[1 - finalSeed], m_rays[1], m_rays[0], m_rays[1], m_ctx.white),
                                                     setFor(m_seeds[finalSeed], m_seeds[1 - finalSeed], m_rays[0], m_rays[1], m_rays[0], m_ctx.white)};
    const usize lastRays = (m_cascades - 1) % 2; // cascade 0's: rays[0] if an odd number of cascades
    const rhi::DescriptorSetHandle applySet = setFor(m_seeds[0], m_seeds[1], m_rays[lastRays], m_rays[1 - lastRays], light.texture, m_ctx.white);
    const rhi::TextureHandle lightTex = light.texture;
    // In four passes, each timed by itself: the scene, the flood, the cascades, and adding their light. The textures go
    // between being written and being read: their states are followed as the passes are recorded, in the order they run.
    const u32 gx = (w + 7) / 8, gy = (h + 7) / 8;
    passes.add({.name = "Gi2DScene", .reads = {m_emission, m_albedo, m_covered, lightTex}, .color = {}, .depth = {}, .compute = true,
                .record = [=, this](rhi::CommandList& cmd) {
        m_states.clear(); // all as nothing wrote them yet this frame
        to(cmd, {m_sceneTex}, ResourceState::ShaderWrite);
        const u32 first[] = {firstUniforms};
        cmd.setPipeline(m_scene);
        cmd.bindDescriptorSet(0, sceneSet, first);
        cmd.dispatch(gx, gy);
        to(cmd, {m_sceneTex}, ResourceState::ShaderRead);
        to(cmd, {m_seeds[1]}, ResourceState::ShaderWrite);
        cmd.setPipeline(m_seed); // the flood's seeds, at half the size
        cmd.bindDescriptorSet(0, sceneSet, first);
        cmd.dispatch((fw + 7) / 8, (fh + 7) / 8);
    }});
    passes.add({.name = "Gi2DFlood", .color = {}, .depth = {}, .compute = true, .record = [=, this](rhi::CommandList& cmd) {
        cmd.setPipeline(m_jump);
        const u32 fx = (fw + 7) / 8, fy = (fh + 7) / 8;
        for (usize i = 0; i < steps.size(); ++i) {
            const usize from = i % 2 == 0 ? 1 : 0; // the scene wrote seeds[1]
            to(cmd, {m_seeds[from]}, ResourceState::ShaderRead);
            to(cmd, {m_seeds[1 - from]}, ResourceState::ShaderWrite);
            const u32 offsets[] = {jumpUniforms[i]};
            cmd.bindDescriptorSet(0, jumpSets[i % 2], offsets);
            cmd.dispatch(fx, fy);
        }
    }});
    passes.add({.name = "Gi2DCascades", .color = {}, .depth = {}, .compute = true, .record = [=, this](rhi::CommandList& cmd) {
        const u32 first[] = {firstUniforms};
        to(cmd, {m_seeds[finalSeed]}, ResourceState::ShaderRead);
        to(cmd, {m_gapsTex}, ResourceState::ShaderWrite);
        cmd.setPipeline(m_gaps); // the distances, from the flood's end
        cmd.bindDescriptorSet(0, cascadeSets[0], first);
        cmd.dispatch(gx, gy);
        to(cmd, {m_gapsTex}, ResourceState::ShaderRead);
        cmd.setPipeline(m_cascade);
        for (usize i = 0; i < cascadeUniforms.size(); ++i) {
            const usize here = i % 2 == 0 ? 0 : 1; // the top writes rays[0]; each next reads the last and writes the other
            if (i) to(cmd, {m_rays[1 - here]}, ResourceState::ShaderRead);
            to(cmd, {m_rays[here]}, ResourceState::ShaderWrite);
            const u32 offsets[] = {cascadeUniforms[i]};
            cmd.bindDescriptorSet(0, cascadeSets[i % 2], offsets);
            cmd.dispatch((m_cascadeWidth + 7) / 8, (m_cascadeHeight + 7) / 8);
        }
        to(cmd, {m_rays[lastRays]}, ResourceState::ShaderRead);
    }});
    passes.add({.name = "Gi2DApply", .color = {}, .depth = {}, .compute = true, .record = [=, this](rhi::CommandList& cmd) {
        // The light buffer: read until now, written here, then read again as the passes after expect.
        const u32 first[] = {firstUniforms};
        cmd.barrier(std::array{rhi::TextureBarrier{lightTex, ResourceState::ShaderRead, ResourceState::ShaderWrite}});
        cmd.setPipeline(m_apply);
        cmd.bindDescriptorSet(0, applySet, first);
        cmd.dispatch(gx, gy);
        cmd.barrier(std::array{rhi::TextureBarrier{lightTex, ResourceState::ShaderWrite, ResourceState::ShaderRead}});
    }});
}

} // namespace ayana::render
