#include "Reflections.h"

#include <ayana/shaders/reflection_probe.h>

#include <algorithm>

namespace ayana::render {

using namespace math;
using rhi::LoadOp;
using rhi::ResourceState;

namespace {
struct alignas(16) TileUniforms { // reflection_probe.slang
    vec4 tile;
};
// Ahead, behind, left, right, up, down: as the strip has them.
Camera facing(vec3 from, u32 face, const Camera& view) {
    constexpr float kQuarter = kPi * 0.5f;
    constexpr vec3 up{0, 1, 0}, right{1, 0, 0};
    const quat turns[] = {quat{}, quat::fromAxisAngle(up, kPi), quat::fromAxisAngle(up, kQuarter), quat::fromAxisAngle(up, -kQuarter),
                          quat::fromAxisAngle(right, kQuarter), quat::fromAxisAngle(right, -kQuarter)};
    Camera c;
    c.position = from;
    c.rotation = turns[face];
    c.fovY = kQuarter;
    c.nearPlane = 0.05f;
    c.farPlane = std::max(view.farPlane, 50.0f);
    return c;
}
// A probe that's taken once is taken a few times more, so that it has what comes late: textures that load, light that settles.
constexpr u64 kAgain[] = {15, 60, 180, 360}; // frames after the first
} // namespace

Reflections::Reflections(Context& ctx) : m_ctx(ctx) {
    const auto shader = [&](rhi::ShaderStage stage, const char* entry) {
        return ctx.shader(shaders::reflection_probe::metalCode(), shaders::reflection_probe::spirvCode(), stage, entry, "reflection_probe");
    };
    const rhi::DescriptorSetLayoutHandle layouts[] = {ctx.uniformLayout, ctx.textureLayout};
    rhi::GraphicsPipelineDesc desc{.vertexShader = shader(rhi::ShaderStage::Vertex, "vsMain"), .fragmentShader = shader(rhi::ShaderStage::Fragment, "fsFace"), .setLayouts = layouts,
                                   .cullMode = rhi::CullMode::None, .colorFormats = kHdrFormats, .debugName = "ReflectionFace"};
    m_face = ctx.pipeline(desc);
    desc.fragmentShader = shader(rhi::ShaderStage::Fragment, "fsTile");
    desc.debugName = "ReflectionTile";
    m_tile = ctx.pipeline(desc);
    m_params = ctx.uniformSet(sizeof(TileUniforms));
}

Reflections::~Reflections() {
    rhi::Device& d = m_ctx.device;
    d.destroy(m_params);
    if (!m_atlas) return;
    for (const rhi::TextureHandle t : {m_target.hdr, m_target.depth, m_strip, m_atlas}) d.destroy(t);
    d.destroy(m_target.set);
    d.destroy(m_stripSet);
}

void Reflections::make() { // for the first probe
    using Usage = rhi::TextureUsage;
    rhi::Device& d = m_ctx.device;
    m_target.width = m_target.height = kFace;
    m_target.hdr = d.createTexture({.width = kFace, .height = kFace, .format = kHdrFormat, .usage = Usage::RenderTarget | Usage::Sampled, .debugName = "ReflectionPicture"});
    m_target.depth = d.createTexture({.width = kFace, .height = kFace, .format = kDepthFormat, .usage = Usage::DepthStencil, .debugName = "ReflectionDepth"});
    m_target.set = m_ctx.textureSet(m_target.hdr, m_ctx.linearClamp);
    m_strip = d.createTexture({.width = kFace * 6, .height = kFace, .format = kHdrFormat, .usage = Usage::RenderTarget | Usage::Sampled, .debugName = "ReflectionStrip"});
    m_atlas = d.createTexture({.width = kAtlasWidth, .height = kAtlasHeight, .format = kHdrFormat, .usage = Usage::RenderTarget | Usage::Sampled, .debugName = "ReflectionProbes"});
    m_stripSet = m_ctx.textureSet(m_strip, m_ctx.linearClamp);
}

std::span<const Reflections::Shot> Reflections::plan(const RenderWorld& world, const Camera& view) {
    const u64 now = m_ctx.device.frameNumber();
    if (m_frame == now) return {}; // another view of this frame had it
    m_frame = now;
    m_shots.clear();
    for (Slot& s : m_slots) s.used = false;
    if (world.reflectionProbes.empty()) return {};
    if (!m_atlas) make();

    std::vector<const ReflectionProbeDraw*> near;
    for (const ReflectionProbeDraw& p : world.reflectionProbes) near.push_back(&p);
    const auto away = [&](const ReflectionProbeDraw* p) { // from its box
        const vec3 d = rotate(conjugate(p->rotation), view.position - p->center);
        return length(max(vec3(std::abs(d.x), std::abs(d.y), std::abs(d.z)) - p->half, vec3(0.0f)));
    };
    std::ranges::stable_sort(near, {}, away);
    if (near.size() > kProbes) near.resize(kProbes);
    std::vector<const ReflectionProbeDraw*> fresh;
    for (const ReflectionProbeDraw* p : near) {
        const auto it = std::ranges::find(m_slots, p->id, &Slot::id);
        if (it == m_slots.end()) {
            fresh.push_back(p);
            continue;
        }
        it->used = true;
        if (it->center != p->center) { // it moved: its old picture is good until the next is ready
            if (m_busy != it - m_slots.begin()) it->faces = 0;
            it->center = p->center;
            it->rounds = std::min(it->rounds, 1u);
            it->finished = 0; // soon
        }
    }
    for (const ReflectionProbeDraw* p : fresh) {
        const auto it = std::ranges::find(m_slots, false, &Slot::used);
        if (m_busy == it - m_slots.begin()) m_busy = -1;
        *it = {.id = p->id, .center = p->center, .used = true};
    }
    const auto probeOf = [&](usize i) { return *std::ranges::find(near, m_slots[i].id, &ReflectionProbeDraw::id); };
    if (m_busy >= 0 && !m_slots[static_cast<usize>(m_busy)].used) m_busy = -1;

    // One that has no picture at all comes first, whole: until then surfaces there mirror the sky.
    for (u32 i = 0; i < kProbes; ++i)
        if (m_slots[i].used && m_slots[i].rounds == 0) {
            m_busy = static_cast<i32>(i);
            m_slots[i].faces = 0;
            for (u32 f = 0; f < 6; ++f) m_shots.push_back({i, f, facing(m_slots[i].center, f, view)});
            return m_shots;
        }
    if (m_busy < 0)
        for (u32 k = 0; k < kProbes && m_busy < 0; ++k) {
            const u32 i = (m_turn + k) % kProbes;
            const Slot& s = m_slots[i];
            if (!s.used) continue;
            const bool due = s.rounds <= std::size(kAgain) && now >= s.finished + kAgain[s.rounds - 1];
            if (due || probeOf(i)->always || world.reflectionsLive) {
                m_busy = static_cast<i32>(i);
                m_slots[i].faces = 0;
                m_turn = i + 1;
            }
        }
    if (m_busy >= 0) {
        const auto i = static_cast<u32>(m_busy);
        m_shots.push_back({i, m_slots[i].faces, facing(m_slots[i].center, m_slots[i].faces, view)});
    }
    return m_shots;
}

void Reflections::store(PassList& passes, const Shot& shot) {
    if (m_stripReady) passes.keep(m_strip, ResourceState::ShaderRead);
    if (m_filled) passes.keep(m_atlas, ResourceState::ShaderRead);
    passes.add({.name = "ReflectionFace", .reads = {m_target.hdr}, .color = {m_strip, m_stripReady ? LoadOp::Load : LoadOp::Clear}, .depth = {}, .width = kFace * 6, .height = kFace,
                .record = [this, face = shot.face](rhi::CommandList& cmd) {
                    const u32 offsets[] = {m_ctx.uniforms(TileUniforms{})};
                    cmd.setViewport({static_cast<float>(face * kFace), 0, kFace, kFace, 0, 1});
                    cmd.setScissor({static_cast<i32>(face * kFace), 0, kFace, kFace});
                    cmd.setPipeline(m_face);
                    cmd.bindDescriptorSet(0, m_params, offsets);
                    cmd.bindDescriptorSet(1, m_target.set);
                    cmd.draw(3);
                }});
    m_stripReady = true;
    Slot& s = m_slots[shot.probe];
    s.faces = shot.face + 1;
    if (s.faces < 6) {
        passes.add({.name = "ReflectionKeep", .reads = {m_strip}, .color = {}, .depth = {}, .compute = true, .record = [](rhi::CommandList&) {}}); // left as the next one says it is
        return;
    }
    passes.add({.name = "ReflectionTiles", .reads = {m_strip}, .color = {m_atlas, m_filled ? LoadOp::Load : LoadOp::Clear}, .depth = {}, .width = kAtlasWidth, .height = kAtlasHeight,
                .record = [this, probe = shot.probe](rhi::CommandList& cmd) {
                    cmd.setPipeline(m_tile);
                    cmd.bindDescriptorSet(1, m_stripSet);
                    for (u32 level = 0; level < kLevels; ++level) {
                        const u32 size = kTile >> level, left = kTile * 2 - size * 2, top = probe * kTile;
                        const u32 offsets[] = {m_ctx.uniforms(TileUniforms{{static_cast<float>(level) / static_cast<float>(kLevels - 1), static_cast<float>(size), 0, 0}})};
                        cmd.setViewport({static_cast<float>(left), static_cast<float>(top), static_cast<float>(size), static_cast<float>(size), 0, 1});
                        cmd.setScissor({static_cast<i32>(left), static_cast<i32>(top), size, size});
                        cmd.bindDescriptorSet(0, m_params, offsets);
                        cmd.draw(3);
                    }
                }});
    passes.add({.name = "ReflectionKeep", .reads = {m_atlas}, .color = {}, .depth = {}, .compute = true, .record = [](rhi::CommandList&) {}});
    m_filled = true;
    s.faces = 0;
    ++s.rounds;
    s.finished = m_ctx.device.frameNumber();
    m_busy = -1;
}

void Reflections::fill(FrameUniforms& fu, const RenderWorld& world) const {
    fu.reflect.x = 0.0f;
    for (vec4& p : fu.probePlace) p = {};
    if (!m_filled) return;
    for (const ReflectionProbeDraw& p : world.reflectionProbes) {
        const auto it = std::ranges::find(m_slots, p.id, &Slot::id);
        if (it == m_slots.end() || !it->used || it->rounds == 0 || p.strength <= 0.0f) continue;
        const auto i = static_cast<usize>(it - m_slots.begin());
        const quat turn = conjugate(p.rotation);
        fu.probePlace[i] = vec4(it->center, p.strength);
        fu.probeHalf[i] = vec4(p.half, p.blend);
        fu.probeTurn[i] = {turn.x, turn.y, turn.z, turn.w};
        fu.reflect.x = 1.0f;
    }
}

} // namespace ayana::render
