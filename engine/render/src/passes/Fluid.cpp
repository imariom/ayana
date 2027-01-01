#include "Fluid.h"

#include <ayana/shaders/fluid.h>
#include <ayana/shaders/fluid_surface.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <vector>

namespace ayana::render {

using namespace math;
using rhi::ResourceState;

namespace {
// Mirrors Sim in shaders/fluid.slang and Surface in shaders/fluid_surface.slang.
struct alignas(16) SimUniforms {
    vec4 low, high, spout, pour, cell;
    u32 counts[4];
    u32 grid[4];
    vec4 tune, frame;
    u32 flags[4];
};
static_assert(sizeof(SimUniforms) == 160);

struct alignas(16) SolidUniform {
    vec4 now[3], before[3];
    vec4 shape; // half its size, and a capsule's radius
};
struct alignas(16) SolidsUniforms {
    SolidUniform solids[FluidSolid::kMost];
};
static_assert(sizeof(SolidsUniforms) == 112 * FluidSolid::kMost);

struct alignas(16) SurfaceUniforms {
    vec4 look, blur, size;
};

// Short steps hold water up better than many rounds do (Macklin and others, "Small Steps in Physics Simulation", 2019): with one step of four rounds a deep
// basin sank into a flat layer (D-444). A step is about 1/180 of a second.
constexpr int kMostSubsteps = 4, kIterations = 2;
int substepsFor(float dt) { return std::clamp(static_cast<int>(std::ceil(dt * 180.0f - 0.01f)), 1, kMostSubsteps); }
constexpr u32 kMaxCells = 1024u * 256u; // what the scan's one group can sum
constexpr float kPi = 3.14159265f;

float poly6(float r2, float h) {
    const float h2 = h * h;
    if (r2 >= h2) return 0.0f;
    const float d = h2 - r2;
    return 315.0f / (64.0f * kPi * std::pow(h, 9.0f)) * d * d * d;
}
} // namespace

FluidPass::Tuning FluidPass::tuning(float radius) {
    // Particles at rest are two radii apart; the kernels reach four radii. The density at rest is what a particle of a
    // lattice that spacing has; the relaxation, a little of its constraint's gradient there.
    Tuning t;
    const float spacing = 2.0f * radius;
    t.h = 4.0f * radius;
    float density = 0.0f, gradients = 0.0f;
    const int reach = static_cast<int>(std::ceil(t.h / spacing));
    for (int z = -reach; z <= reach; ++z)
        for (int y = -reach; y <= reach; ++y)
            for (int x = -reach; x <= reach; ++x) {
                const vec3 r = vec3(static_cast<float>(x), static_cast<float>(y), static_cast<float>(z)) * spacing;
                density += poly6(dot(r, r), t.h);
                const float l = length(r);
                if (l > 1e-6f && l < t.h) {
                    const float g = 45.0f / (kPi * std::pow(t.h, 6.0f)) * (t.h - l) * (t.h - l);
                    gradients += g * g;
                }
            }
    t.rest = density;
    t.epsilon = 0.05f * gradients / (density * density);
    return t;
}

FluidPass::FluidPass(Context& ctx) : m_ctx(ctx) {
    using rhi::DescriptorType;
    using rhi::ShaderStage;
    rhi::Device& d = ctx.device;
    const auto c = ShaderStage::Compute;
    std::vector<rhi::DescriptorBinding> sim = {{0, DescriptorType::UniformBufferDynamic, c}};
    for (u32 b = 1; b <= 11; ++b) sim.push_back({b, DescriptorType::StorageBuffer, c, true});
    sim.push_back({12, DescriptorType::UniformBufferDynamic, c});
    m_simLayout = d.createDescriptorSetLayout({sim});
    const auto g = ShaderStage::Vertex | ShaderStage::Fragment;
    const rhi::DescriptorBinding surface[] = {{0, DescriptorType::UniformBufferDynamic, g}, {1, DescriptorType::UniformBufferDynamic, g},
                                              {2, DescriptorType::StorageBuffer, ShaderStage::Vertex}, {3, DescriptorType::SampledTexture, ShaderStage::Fragment},
                                              {4, DescriptorType::SampledTexture, ShaderStage::Fragment}};
    m_surfaceLayout = d.createDescriptorSetLayout({surface});
    const auto compute = [&](const char* entry, u32 group) {
        return ctx.computePipeline({.shader = ctx.shader(shaders::fluid::codes(), ShaderStage::Compute, entry, entry),
                                    .setLayouts = {&m_simLayout, 1},
                                    .groupX = group,
                                    .debugName = entry});
    };
    m_emit = compute("csEmit", 64);
    m_predict = compute("csPredict", 64);
    m_clear = compute("csClear", 64);
    m_count = compute("csCount", 64);
    m_scan = compute("csScan", 1024);
    m_scatter = compute("csScatter", 64);
    m_lambda = compute("csLambda", 64);
    m_delta = compute("csDelta", 64);
    m_apply = compute("csApply", 64);
    m_finish = compute("csFinish", 64);
    m_viscosity = compute("csViscosity", 64);
    m_stats = compute("csStats", 1);
    m_reorder = compute("csReorder", 64);
    const auto shader = [&](ShaderStage stage, const char* entry) {
        return ctx.shader(shaders::fluid_surface::codes(), stage, entry, entry);
    };
    const rhi::Format distance[] = {rhi::Format::R32Float};
    m_sphere = ctx.pipeline({.vertexShader = shader(ShaderStage::Vertex, "vsSphere"),
                             .fragmentShader = shader(ShaderStage::Fragment, "fsSphere"),
                             .setLayouts = {&m_surfaceLayout, 1},
                             .cullMode = rhi::CullMode::None,
                             .depth = {true, true, rhi::CompareOp::Greater},
                             .colorFormats = distance,
                             .depthFormat = kDepthFormat,
                             .debugName = "FluidSpheres"});
    m_blur = ctx.pipeline({.vertexShader = shader(ShaderStage::Vertex, "vsFull"),
                           .fragmentShader = shader(ShaderStage::Fragment, "fsBlur"),
                           .setLayouts = {&m_surfaceLayout, 1},
                           .cullMode = rhi::CullMode::None,
                           .colorFormats = distance,
                           .debugName = "FluidBlur"});
    const rhi::BlendState mixed[] = {{.enable = true}};
    m_surface = ctx.pipeline({.vertexShader = shader(ShaderStage::Vertex, "vsFull"),
                              .fragmentShader = shader(ShaderStage::Fragment, "fsSurface"),
                              .setLayouts = {&m_surfaceLayout, 1},
                              .cullMode = rhi::CullMode::None,
                              .colorFormats = kHdrFormats,
                              .blend = mixed,
                              .debugName = "FluidSurface"});
    const float nothing[4] = {};
    m_empty = d.createBuffer({.size = sizeof(nothing), .usage = rhi::BufferUsage::Storage, .memory = rhi::MemoryType::GpuOnly, .initialData = nothing,
                              .debugName = "FluidNone"});
}

FluidPass::~FluidPass() {
    rhi::Device& d = m_ctx.device;
    for (auto& [id, s] : m_states) drop(s);
    for (const rhi::TextureHandle t : {m_distances, m_sphereDepth, m_blurA, m_blurB})
        if (t) d.destroy(t);
    for (const rhi::DescriptorSetHandle s : {m_blurASet, m_blurBSet, m_surfaceSet})
        if (s) d.destroy(s);
    d.destroy(m_empty);
    d.destroy(m_simLayout);
    d.destroy(m_surfaceLayout);
}

void FluidPass::drop(State& s) {
    rhi::Device& d = m_ctx.device;
    for (const rhi::BufferHandle b : {s.position, s.predicted, s.velocity, s.cellCount, s.cellStart, s.sorted, s.placed, s.lambdas, s.deltas, s.stats, s.ordered})
        if (b) d.destroy(b);
    for (const rhi::DescriptorSetHandle set : {s.simSet, s.sphereSet})
        if (set) d.destroy(set);
    s = {};
}

FluidPass::State& FluidPass::stateOf(const FluidDraw& f) {
    State& s = m_states[f.id];
    if (s.position && s.max == f.maxParticles && s.generation == f.generation) return s;
    drop(s); // afresh: empty
    rhi::Device& d = m_ctx.device;
    s.max = f.maxParticles;
    s.generation = f.generation;
    s.cells = kMaxCells;
    const auto make = [&](u64 bytes, const char* name) {
        return d.createBuffer({.size = std::max<u64>(bytes, 16), .usage = rhi::BufferUsage::Storage, .memory = rhi::MemoryType::GpuOnly, .debugName = name});
    };
    s.position = make(u64{s.max} * 16, "FluidPosition");
    s.predicted = make(u64{s.max} * 16, "FluidPredicted");
    s.velocity = make(u64{s.max} * 16, "FluidVelocity");
    s.cellCount = make(u64{s.cells} * 4, "FluidCellCount");
    s.cellStart = make(u64{s.cells} * 4, "FluidCellStart");
    s.sorted = make(u64{s.max} * 4, "FluidSorted");
    s.placed = make(u64{s.max} * 8, "FluidPlaced");
    s.lambdas = make(u64{s.max} * 4, "FluidLambdas");
    s.deltas = make(u64{s.max} * 16, "FluidDeltas");
    s.ordered = make(u64{s.max} * 16, "FluidOrdered");
    const std::vector<u32> none(8 * rhi::kMaxFramesInFlight, 0);
    s.stats = d.createBuffer({.size = none.size() * 4, .usage = rhi::BufferUsage::Storage, .memory = rhi::MemoryType::Readback, .initialData = none.data(), .debugName = "FluidStats"});
    s.simSet = d.createDescriptorSet(m_simLayout);
    const rhi::DescriptorWrite writes[] = {m_ctx.uniformWrite(0, sizeof(SimUniforms)),
                                           {.binding = 1, .buffer = s.position},
                                           {.binding = 2, .buffer = s.predicted},
                                           {.binding = 3, .buffer = s.velocity},
                                           {.binding = 4, .buffer = s.cellCount},
                                           {.binding = 5, .buffer = s.cellStart},
                                           {.binding = 6, .buffer = s.sorted},
                                           {.binding = 7, .buffer = s.placed},
                                           {.binding = 8, .buffer = s.lambdas},
                                           {.binding = 9, .buffer = s.deltas},
                                           {.binding = 10, .buffer = s.stats},
                                           {.binding = 11, .buffer = s.ordered},
                                           m_ctx.uniformWrite(12, sizeof(SolidsUniforms))};
    d.updateDescriptorSet(s.simSet, writes);
    return s;
}

void FluidPass::forgetOthers(const RenderWorld& world) {
    for (auto it = m_states.begin(); it != m_states.end();) {
        if (std::ranges::any_of(world.fluids, [&](const FluidDraw& f) { return f.id == it->first; })) {
            ++it;
            continue;
        }
        drop(it->second);
        it = m_states.erase(it);
    }
}

void FluidPass::simulate(PassList& passes, const RenderWorld& world) {
    forgetOthers(world);
    if (world.fluids.empty()) return;
    const u64 now = m_ctx.device.frameNumber();
    struct Work {
        State* s;
        std::vector<std::array<u32, 2>> steps; // each sub-step's uniforms, and those of what it meets then
        u32 count, emit;
        rhi::BufferHandle buffers[11];
    };
    std::vector<Work> work;
    bool first = true;
    for (const FluidDraw& f : world.fluids) {
        State& s = stateOf(f);
        if (first) { // what the GPU said of this frame's slot, kMaxFramesInFlight frames ago
            first = false;
            if (const auto* said = static_cast<const u32*>(m_ctx.device.mappedPointer(s.stats)); said && said[m_ctx.device.frameIndex() * 8 + 3] > 0) {
                const u32* slot = said + m_ctx.device.frameIndex() * 8;
                m_ctx.stats.fluidInside = slot[0];
                m_ctx.stats.fluidTop = std::bit_cast<float>(slot[1]) - 1000.0f;
                m_ctx.stats.fluidBottom = std::bit_cast<float>(slot[2]) - 1000.0f;
                m_ctx.stats.fluidParticles = slot[3];
                m_ctx.stats.fluidMiddle = static_cast<float>(slot[4]) / 1000.0f / static_cast<float>(slot[3]);
            }
        }
        if (s.simulated == now) continue;
        s.simulated = now;
        const u32 before = s.active;
        s.active = std::min(f.active, s.max);
        if (f.dt <= 0.0f || s.active == 0) continue;
        const Tuning t = tuning(f.radius);
        // The grid: cells of the smoothing radius over the basin, up to the spout, one cell to spare around.
        vec3 low = f.low, high = f.high;
        u32 n[3];
        for (int a = 0; a < 3; ++a) n[a] = std::max(1u, static_cast<u32>(std::ceil((high[a] - low[a]) / t.h)) + 2);
        while (u64{n[0]} * n[1] * n[2] > kMaxCells)
            for (u32& k : n) k = std::max(1u, k * 4 / 5); // too fine for the scan: the far cells share
        SimUniforms u{};
        u.low = vec4(low, f.radius);
        u.high = vec4(high, t.rest);
        u.spout = vec4(f.spout, f.spoutRadius);
        const float seconds = std::min(f.dt, 1.0f / 30.0f);
        const int substeps = substepsFor(seconds);
        u.pour = vec4(f.velocity, seconds / static_cast<float>(substeps));
        u.cell = vec4(low - vec3(t.h), t.h);
        u.counts[0] = s.active;
        u.counts[1] = std::min(before, s.active);
        u.counts[2] = s.active - std::min(before, s.active);
        u.counts[3] = n[0] * n[1] * n[2];
        u.grid[0] = n[0];
        u.grid[1] = n[1];
        u.grid[2] = n[2];
        u.grid[3] = ++m_frameNumber;
        u.tune = {t.epsilon, 0.0f, 0.01f, -9.81f}; // no tensile term: its constant is for other units, and it pushed them apart
        u.frame.x = seconds;
        u.flags[1] = m_ctx.device.frameIndex();
        u.flags[2] = std::bit_cast<u32>(f.rim);
        std::unordered_map<u64, FluidSolid> seen;
        std::vector<FluidSolid> was; // where each was when the frame began
        const usize many = std::min(f.solids.size(), FluidSolid::kMost);
        for (usize k = 0; k < many; ++k) {
            const FluidSolid& solid = f.solids[k];
            const auto middle = [](const FluidSolid& o) { return -(o.toLocal[0].xyz() * o.toLocal[0].w + o.toLocal[1].xyz() * o.toLocal[1].w + o.toLocal[2].xyz() * o.toLocal[2].w); };
            // One that jumped further than it could have moved is only where it is now, and sweeps nothing along.
            const auto last = s.before.find(solid.id);
            was.push_back(last != s.before.end() && length(middle(solid) - middle(last->second)) < 0.5f ? last->second : solid);
            seen.emplace(solid.id, solid);
        }
        s.before = std::move(seen);
        u.flags[3] = static_cast<u32>(many);
        Work w{&s, {}, s.active, u.counts[2], {s.position, s.predicted, s.velocity, s.cellCount, s.cellStart, s.sorted, s.placed, s.lambdas, s.deltas, s.stats, s.ordered}};
        for (int step = 0; step < substeps; ++step) {
            // What it meets moves along with the sub-steps, in a straight line: a frame turns it by a few degrees at most.
            SolidsUniforms met{};
            const float from = static_cast<float>(step) / static_cast<float>(substeps), to = static_cast<float>(step + 1) / static_cast<float>(substeps);
            for (usize k = 0; k < many; ++k) {
                for (int a = 0; a < 3; ++a) {
                    met.solids[k].before[a] = was[k].toLocal[a] * (1.0f - from) + f.solids[k].toLocal[a] * from;
                    met.solids[k].now[a] = was[k].toLocal[a] * (1.0f - to) + f.solids[k].toLocal[a] * to;
                }
                met.solids[k].shape = vec4(f.solids[k].half, f.solids[k].radius);
            }
            u.flags[0] = step == substeps - 1; // the last one counts for the statistics
            const u32 own = m_ctx.uniforms(u);
            w.steps.push_back({own, many == 0 && step > 0 ? w.steps[0][1] : m_ctx.uniforms(met)});
        }
        work.push_back(std::move(w));
    }
    if (work.empty()) return;
    passes.add({.name = "Fluid", .color = {}, .depth = {}, .compute = true, .record = [this, work](rhi::CommandList& cmd) {
        for (const Work& w : work) {
            std::array<u32, 2> offsets = w.steps.front();
            std::vector<rhi::BufferBarrier> all;
            for (const rhi::BufferHandle b : w.buffers) all.push_back({b, ResourceState::ShaderWrite, ResourceState::ShaderWrite});
            const auto run = [&](rhi::PipelineHandle p, u32 groups) {
                cmd.setPipeline(p);
                cmd.bindDescriptorSet(0, w.s->simSet, offsets);
                cmd.dispatch(std::max(groups, 1u));
                cmd.barrier({}, all);
            };
            const u32 particles = (w.count + 63) / 64, cells = (w.s->cells + 63) / 64;
            run(m_stats, 1);
            if (w.emit > 0) run(m_emit, (w.emit + 63) / 64);
            for (const std::array<u32, 2>& step : w.steps) {
                offsets = step;
                run(m_predict, particles);
                run(m_clear, cells);
                run(m_count, particles);
                run(m_scan, 1);
                run(m_scatter, particles);
                run(m_reorder, particles);
                for (int k = 0; k < kIterations; ++k) {
                    run(m_lambda, particles);
                    run(m_delta, particles);
                    run(m_apply, particles);
                }
                run(m_finish, particles);
                run(m_viscosity, particles);
            }
        }
    }});
}

void FluidPass::prepareTargets(u32 width, u32 height) {
    if (m_distances && m_width == width && m_height == height) return;
    rhi::Device& d = m_ctx.device;
    for (rhi::TextureHandle* t : {&m_distances, &m_sphereDepth, &m_blurA, &m_blurB})
        if (*t) d.destroy(*t);
    for (rhi::DescriptorSetHandle* s : {&m_blurASet, &m_blurBSet, &m_surfaceSet})
        if (*s) d.destroy(*s);
    m_surfaceSetDepth = {};
    m_width = width;
    m_height = height;
    using Usage = rhi::TextureUsage;
    const auto target = [&](const char* name) {
        return d.createTexture({.width = width, .height = height, .format = rhi::Format::R32Float, .usage = Usage::RenderTarget | Usage::Sampled, .debugName = name});
    };
    m_distances = target("FluidDistances");
    m_blurA = target("FluidBlurA");
    m_blurB = target("FluidBlurB");
    m_sphereDepth = d.createTexture({.width = width, .height = height, .format = kDepthFormat, .usage = Usage::DepthStencil, .debugName = "FluidDepth"});
    const auto set = [&](rhi::TextureHandle from, rhi::TextureHandle depth) {
        const rhi::DescriptorSetHandle s = d.createDescriptorSet(m_surfaceLayout);
        const rhi::DescriptorWrite writes[] = {m_ctx.uniformWrite(0, sizeof(FrameUniforms)), m_ctx.uniformWrite(1, sizeof(SurfaceUniforms)),
                                               {.binding = 2, .buffer = m_empty}, {.binding = 3, .texture = from}, {.binding = 4, .texture = depth}};
        d.updateDescriptorSet(s, writes);
        return s;
    };
    m_blurASet = set(m_distances, m_ctx.white);
    m_blurBSet = set(m_blurA, m_ctx.white);
}

void FluidPass::draw(PassList& passes, const RenderWorld& world, const SceneTarget& scene, u32 frame) {
    std::vector<std::pair<State*, const FluidDraw*>> shown;
    for (const FluidDraw& f : world.fluids)
        if (const auto it = m_states.find(f.id); it != m_states.end() && it->second.active > 0) shown.push_back({&it->second, &f});
    if (shown.empty()) return;
    prepareTargets(scene.width, scene.height);
    rhi::Device& d = m_ctx.device;
    if (m_surfaceSetDepth != scene.depth) {
        if (m_surfaceSet) d.destroy(m_surfaceSet);
        m_surfaceSet = d.createDescriptorSet(m_surfaceLayout);
        const rhi::DescriptorWrite writes[] = {m_ctx.uniformWrite(0, sizeof(FrameUniforms)), m_ctx.uniformWrite(1, sizeof(SurfaceUniforms)),
                                               {.binding = 2, .buffer = m_empty}, {.binding = 3, .texture = m_blurB}, {.binding = 4, .texture = scene.depth}};
        d.updateDescriptorSet(m_surfaceSet, writes);
        m_surfaceSetDepth = scene.depth;
    }
    const vec4 size{static_cast<float>(scene.width), static_cast<float>(scene.height), 1.0f / static_cast<float>(scene.width), 1.0f / static_cast<float>(scene.height)};
    const FluidDraw& first = *shown.front().second; // the surface's look: the first fluid's
    struct Sphere {
        State* s;
        u32 offset, count;
    };
    std::vector<Sphere> spheres;
    for (auto& [s, f] : shown) {
        if (!s->sphereSet) {
            s->sphereSet = d.createDescriptorSet(m_surfaceLayout);
            const rhi::DescriptorWrite writes[] = {m_ctx.uniformWrite(0, sizeof(FrameUniforms)), m_ctx.uniformWrite(1, sizeof(SurfaceUniforms)),
                                                   {.binding = 2, .buffer = s->position}, {.binding = 3, .texture = m_ctx.white}, {.binding = 4, .texture = m_ctx.white}};
            d.updateDescriptorSet(s->sphereSet, writes);
        }
        spheres.push_back({s, m_ctx.uniforms(SurfaceUniforms{vec4(f->color, f->radius), {}, size}), s->active});
    }
    passes.add({.name = "FluidSpheres", .color = {.texture = m_distances, .clear = {0, 0, 0, 0}}, .depth = {.texture = m_sphereDepth, .clearDepth = 0.0f},
                .width = scene.width, .height = scene.height, .record = [this, spheres, frame](rhi::CommandList& cmd) {
        cmd.setPipeline(m_sphere);
        for (const Sphere& sp : spheres) {
            const u32 offsets[] = {frame, sp.offset};
            cmd.bindDescriptorSet(0, sp.s->sphereSet, offsets);
            cmd.draw(6, sp.count);
            ++m_ctx.stats.drawCalls;
        }
    }});
    // How far apart neighbours' distances may be and still smooth together: a few particles.
    const float apart = first.radius * 6.0f;
    const u32 across = m_ctx.uniforms(SurfaceUniforms{vec4(first.color, first.radius), {1, 0, apart, 0}, size});
    const u32 down = m_ctx.uniforms(SurfaceUniforms{vec4(first.color, first.radius), {0, 1, apart, 0}, size});
    const u32 look = m_ctx.uniforms(SurfaceUniforms{vec4(first.color, first.radius), {}, size});
    const auto full = [&](const char* name, rhi::PipelineHandle p, rhi::DescriptorSetHandle set, u32 offset, std::vector<rhi::TextureHandle> reads, rhi::TextureHandle target,
                          rhi::LoadOp load) {
        passes.add({.name = name, .reads = std::move(reads), .color = {target, load}, .width = scene.width, .height = scene.height,
                    .record = [this, p, set, offset, frame](rhi::CommandList& cmd) {
            const u32 offsets[] = {frame, offset};
            cmd.setPipeline(p);
            cmd.bindDescriptorSet(0, set, offsets);
            cmd.draw(3);
            ++m_ctx.stats.drawCalls;
        }});
    };
    full("FluidBlurAcross", m_blur, m_blurASet, across, {m_distances}, m_blurA, rhi::LoadOp::DontCare);
    full("FluidBlurDown", m_blur, m_blurBSet, down, {m_blurA}, m_blurB, rhi::LoadOp::DontCare);
    full("FluidSurface", m_surface, m_surfaceSet, look, {m_blurB, scene.depth}, scene.hdr, rhi::LoadOp::Load);
}

} // namespace ayana::render
