#include "Foliage.h"

#include "Screen.h"

#include <ayana/shaders/foliage.h>
#include <ayana/shaders/mesh_motion.h>
#include <ayana/shaders/mesh_pbr.h>
#include <ayana/shaders/mesh_rich.h>
#include <ayana/shaders/mesh_shadow.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace ayana::render {

using namespace math;
using rhi::ResourceState;

namespace {
constexpr u32 kKinds = assets::kPlantKinds, kLevels = 4, kSteps = kLevels + 1, kLists = kKinds * kSteps; // the last step is a picture
constexpr u32 kDraws = 64; // of a slot: parts of the kinds' meshes, at each level
constexpr u32 kPushers = 16;

// Mirrors Cull in shaders/foliage.slang.
struct alignas(16) CullUniforms {
    mat4 ground;
    vec4 planes[6];
    vec4 eye, detail;
    float errors[kKinds][4];
    vec4 kinds[kKinds];
    vec4 pushers[kPushers];
    u32 count = 0, first = 0, base = 0, draws = 0;
    u32 pushing = 0, lists = 0, args = 0, slot = 0;
    u32 casts[4];
    float cards[4]{};
};
static_assert(sizeof(CullUniforms) == 640);
struct Template {
    u32 list, indexCount, firstIndex, pad;
};
// Mirrors PlantPart in shaders/foliage.slangh.
struct alignas(16) PartUniforms {
    ObjectInstance look;
    mat4 ground;
    vec4 wind, moves, now, before, root, tip;
};
static_assert(sizeof(PartUniforms) == 480);

// Which of a mesh's simpler versions stand for the three that a kind has: all, or evenly from as many as there are. 0: the mesh itself.
u32 levelOf(const GpuMesh& mesh, u32 level) {
    const auto n = static_cast<u32>(mesh.levels.size());
    if (level == 0 || n <= kLevels - 1) return std::min(level, n);
    return (level * n + (kLevels - 1) / 2) / (kLevels - 1);
}
} // namespace

Foliage::Foliage(Context& ctx) : m_ctx(ctx) {
    using rhi::DescriptorType;
    using rhi::ShaderStage;
    rhi::Device& d = ctx.device;
    constexpr auto kCompute = ShaderStage::Compute;
    const rhi::DescriptorBinding cull[] = {{0, DescriptorType::UniformBufferDynamic, kCompute}, {1, DescriptorType::StorageBuffer, kCompute}, {2, DescriptorType::StorageBuffer, kCompute},
                                           {3, DescriptorType::StorageBuffer, kCompute, true},        {4, DescriptorType::StorageBuffer, kCompute, true}, {5, DescriptorType::StorageBuffer, kCompute, true},
                                           {6, DescriptorType::StorageBuffer, kCompute, true}};
    m_cullLayout = d.createDescriptorSetLayout({cull});
    // What comes before them in the shaders' sets counts in Metal's numbering: something stands in for it.
    std::vector<rhi::DescriptorBinding> drawn;
    for (u32 i = 0; i < 6; ++i) drawn.push_back({i, DescriptorType::StorageBuffer, i == 5 ? ShaderStage::Fragment : ShaderStage::Vertex});
    drawn.push_back({6, DescriptorType::UniformBufferDynamic, ShaderStage::Vertex});
    drawn.push_back({7, DescriptorType::StorageBuffer, ShaderStage::Vertex});
    drawn.push_back({8, DescriptorType::StorageBuffer, ShaderStage::Vertex});
    m_drawLayout = d.createDescriptorSetLayout({drawn});
    const rhi::DescriptorBinding depth[] = {{0, DescriptorType::StorageBuffer, ShaderStage::Vertex}, {1, DescriptorType::UniformBufferDynamic, ShaderStage::Vertex},
                                            {2, DescriptorType::StorageBuffer, ShaderStage::Vertex}, {3, DescriptorType::StorageBuffer, ShaderStage::Vertex}};
    m_depthLayout = d.createDescriptorSetLayout({depth});
    const auto pipeline = [&](const char* entry, u32 group) {
        return ctx.computePipeline({.shader = ctx.shader(shaders::foliage::codes(), kCompute, entry, entry), .setLayouts = {&m_cullLayout, 1}, .groupX = group, .debugName = entry});
    };
    m_clear = pipeline("csClear", 1);
    m_count = pipeline("csCount", 64);
    m_layout = pipeline("csLayout", 1);
    m_write = pipeline("csWrite", 64);
    m_templates = {.what = "plants' draws", .stride = sizeof(Template), .perFrame = 256, .maxPerFrame = 1u << 14};
    ctx.createRing(m_templates, m_templates.perFrame);
}

Foliage::~Foliage() {
    for (auto& [id, s] : m_states) drop(s);
    for (std::vector<GpuMesh>& parts : m_shapes)
        for (GpuMesh& m : parts) destroyMesh(m_ctx.device, m);
    m_ctx.destroyRing(m_templates);
    m_ctx.device.destroy(m_cullLayout);
    m_ctx.device.destroy(m_drawLayout);
    m_ctx.device.destroy(m_depthLayout);
}

void Foliage::drop(State& s) {
    rhi::Device& d = m_ctx.device;
    for (const rhi::BufferHandle b : {s.plants, s.seen, s.counts, s.draws, s.drawn})
        if (b) d.destroy(b);
    for (const rhi::DescriptorSetHandle set : {s.cullSet, s.drawSet, s.depthSet})
        if (set) d.destroy(set);
    s = {};
}

const std::vector<GpuMesh>& Foliage::shape(PlantShape shape) {
    std::vector<GpuMesh>& parts = m_shapes[static_cast<usize>(shape) % m_shapes.size()];
    if (parts.empty())
        for (const MeshData& m : plantShape(shape)) parts.push_back(uploadMesh(m_ctx.device, m, "Plant"));
    return parts;
}

void Foliage::begin(const RenderWorld& world) {
    rhi::Device& d = m_ctx.device;
    const u64 now = d.frameNumber();
    std::erase_if(m_states, [&](auto& entry) { // not drawn for a while
        if (now - entry.second.used < 120) return false;
        drop(entry.second);
        return true;
    });
    m_any = false;
    for (const FoliageDraw& f : world.foliage) {
        if (!f.plants || f.plants->empty()) continue;
        m_any = true;
        State& s = m_states[f.id];
        s.used = now;
        for (std::vector<Drawing>& list : s.drawings) list.clear();
        if (!s.blew || world.time != s.clock) {
            const float speed = length(vec2{f.wind.x, f.wind.z});
            const vec3 rate{0.7f + speed * 0.32f, 0.21f, 2.6f + speed * 0.35f};
            const bool goesOn = s.blew && world.time > s.clock; // otherwise it's worked out from the time alone
            const vec3 come = goesOn ? s.come + rate * (world.time - s.clock) : rate * world.time;
            const auto turn = [](float a) { return std::fmod(a, 6.2831853f); };
            s.comeBefore = s.come;
            s.come = {turn(come.x), turn(come.y), turn(come.z)};
            if (!goesOn) s.comeBefore = s.come;
            s.clock = world.time;
            s.blew = true;
        }
        if (s.revision != f.revision || !s.plants) {
            const auto count = static_cast<u32>(f.plants->size());
            const bool same = count == s.count && s.plants; // as many: what the lists need hasn't changed
            if (s.plants) d.destroy(s.plants);              // once the frames that use them are done
            s.plants = d.createBuffer({.size = u64{count} * sizeof(assets::Plant), .usage = rhi::BufferUsage::Storage, .memory = rhi::MemoryType::GpuOnly, .initialData = f.plants->data(), .debugName = "Plants"});
            if (!same) {
                if (s.seen) d.destroy(s.seen);
                s.seen = d.createBuffer({.size = u64{count} * kSlots * sizeof(u32) * 2, .usage = rhi::BufferUsage::Storage, .memory = rhi::MemoryType::GpuOnly, .debugName = "PlantsSeen"});
            }
            s.count = count;
            s.revision = f.revision;
            s.templates = {}; // the sets are made again
        }
        if (!s.counts) {
            s.counts = d.createBuffer({.size = u64{kSlots} * kLists * 3 * sizeof(u32), .usage = rhi::BufferUsage::Storage, .memory = rhi::MemoryType::GpuOnly, .debugName = "PlantCounts"});
            s.draws = d.createBuffer({.size = u64{kSlots} * kDraws * sizeof(rhi::DrawIndexedArguments), .usage = rhi::BufferUsage::Storage | rhi::BufferUsage::Indirect, .memory = rhi::MemoryType::GpuOnly, .debugName = "PlantDraws"});
            const std::vector<u32> zeros(rhi::kMaxFramesInFlight * 2, 0);
            s.drawn = d.createBuffer({.size = zeros.size() * sizeof(u32), .usage = rhi::BufferUsage::Storage, .memory = rhi::MemoryType::Readback, .initialData = zeros.data(), .debugName = "PlantsDrawn"});
        }
        if (const auto* said = static_cast<const u32*>(d.mappedPointer(s.drawn))) { // some frames ago
            m_ctx.stats.plants += said[d.frameIndex() * 2];
            m_ctx.stats.triangles += said[d.frameIndex() * 2 + 1];
        }
    }
}

void Foliage::cull(PassList& passes, const RenderWorld& world, u32 slot, const View& view) {
    rhi::Device& d = m_ctx.device;
    struct Work {
        rhi::DescriptorSetHandle set;
        rhi::BufferHandle seen, counts, draws;
        u32 offset, count;
    };
    std::vector<Work> work;
    std::vector<vec4> pushers = world.pushers; // the nearest count
    if (pushers.size() > kPushers) std::ranges::nth_element(pushers, pushers.begin() + kPushers, {}, [&](const vec4& p) { return length(p.xyz() - view.eye); });
    for (const FoliageDraw& f : world.foliage) {
        const auto found = m_states.find(f.id);
        if (found == m_states.end() || !f.plants || f.plants->empty() || slot >= kSlots) continue;
        State& s = found->second;
        CullUniforms u{};
        u.ground = f.model;
        const auto planes = view.frustum.normalizedPlanes();
        for (usize i = 0; i < 6; ++i) u.planes[i] = planes[i];
        u.eye = vec4(view.eye, view.flat ? 1.0f : 0.0f);
        const float scale = std::max({length(f.model.cols[0].xyz()), length(f.model.cols[1].xyz()), length(f.model.cols[2].xyz())});
        u.detail = {view.pixel, scale, view.furthest, view.shadows ? 1.0f : 0.0f};
        std::vector<Template> templates;
        std::vector<Drawing>& list = s.drawings[slot];
        list.clear();
        for (u32 k = 0; k < std::min<usize>(f.kinds.size(), kKinds); ++k) {
            const FoliageDraw::Kind& kind = f.kinds[k];
            std::vector<FoliageDraw::Part> parts = kind.parts;
            if (parts.empty())
                for (const GpuMesh& m : shape(kind.shape)) parts.push_back({&m, nullptr, {}});
            float high = 0.0f, wide = 0.0f;
            u32 levels = 0;
            for (const FoliageDraw::Part& p : parts) {
                high = std::max(high, p.mesh->boundsMax.y);
                for (const vec3& c : {p.mesh->boundsMin, p.mesh->boundsMax}) wide = std::max({wide, std::abs(c.x), std::abs(c.z)});
                levels = std::max(levels, std::min(static_cast<u32>(p.mesh->levels.size()), kLevels - 1));
            }
            high = std::max(high, 1e-3f);
            for (u32 l = 1; l <= levels; ++l)
                for (const FoliageDraw::Part& p : parts)
                    if (const u32 at = levelOf(*p.mesh, l); at > 0) u.errors[k][l - 1] = std::max(u.errors[k][l - 1], std::max(p.mesh->level(at).error, 1e-6f));
            u.kinds[k] = {kind.distance, high, wide, kind.bend};
            u.casts[k] = kind.shadows ? 1u : 0u;
            if (view.shadows && !kind.shadows) continue;
            for (usize part = 0; part < parts.size(); ++part) {
                const FoliageDraw::Part& p = parts[part];
                const bool head = kind.parts.empty() && part == 1; // a flower's, in its second color
                PartUniforms b{};
                b.look.baseColor = vec4(p.material.baseColor, 1.0f);
                b.look.material = {p.material.metallic, kind.parts.empty() ? 0.75f : p.material.roughness, 0.0f, 0.0f};
                b.look.uvScale = {1.0f, 1.0f, 0.0f, -2.0f}; // decals stay on the ground, and the weather doesn't
                Drawing drawing{.mesh = p.mesh, .look = p.look, .part = 0, .argument = 0, .rich = false, .textured = false, .cutout = false, .doubleSided = false, .colored = p.mesh->colorBuffer.valid()};
                if (p.look) {
                    const MaterialAsset& m = p.look->asset;
                    drawing.cutout = m.blend == MaterialBlend::Cutout;
                    drawing.textured = drawing.cutout || p.look->baseColor || p.look->metallicRoughness || p.look->emissive || p.look->occlusion;
                    drawing.doubleSided = m.doubleSided;
                    drawing.rich = m.rich();
                    b.look.baseColor = vec4(m.baseColor, drawing.cutout ? m.opacity : 1.0f);
                    b.look.material = {m.metallic, m.roughness, 0.0f, 0.0f};
                    b.look.emissive = vec4(m.emissive * m.emissiveStrength, m.cutoff);
                    b.look.uvScale = {m.tiling.x, m.tiling.y, m.occlusionStrength, -2.0f};
                    b.look.coat = {m.clearCoat, m.coatRoughness, m.lightThrough, m.throughDepth};
                    b.look.sheen = vec4(m.sheen, m.sheenRoughness);
                    b.look.through = vec4(m.throughColor, 0.0f);
                }
                b.ground = f.model;
                b.wind = vec4(f.wind, clamp(f.gusts, 0.0f, 1.0f));
                b.moves = {kind.sway, 0.0f, 0.0f, high};
                b.now = vec4(s.come, 0.0f);
                b.before = view.fresh ? b.now : vec4(s.comeBefore, 0.0f);
                // The foot of a tuft is dark, as little light gets there.
                b.root = vec4(head ? kind.tip : kind.parts.empty() ? kind.color * 0.4f : kind.color, kind.variation);
                b.tip = vec4(kind.parts.empty() ? kind.tip : kind.color, kind.leans ? 1.0f : 0.0f);
                if (kind.parts.empty() && kind.shape == PlantShape::Flower && !head) b.tip = vec4(kind.color, b.tip.w);
                drawing.part = m_ctx.uniforms(b);
                for (u32 l = 0; l <= levels && templates.size() < kDraws; ++l) {
                    const MeshLevel level = p.mesh->level(levelOf(*p.mesh, l));
                    drawing.argument = static_cast<u32>(templates.size());
                    templates.push_back({k * kSteps + l, level.indexCount, level.firstIndex, 0});
                    list.push_back(drawing);
                }
            }
        }
        if (templates.empty()) continue;
        for (u32 k = 0; view.pictures && view.far > 0.0f && !view.shadows && k < std::min<usize>(f.kinds.size(), kKinds) && templates.size() < kDraws; ++k) { // D-466
            const FoliageDraw::Kind& kind = f.kinds[k];
            if (kind.parts.empty()) continue; // a tuft is hardly more than a card already
            std::vector<DrawItem> parts;
            vec3 low = kind.parts[0].mesh->boundsMin, high = kind.parts[0].mesh->boundsMax;
            u32 triangles = 0;
            for (const FoliageDraw::Part& p : kind.parts) {
                DrawItem& item = parts.emplace_back();
                item.gpuMesh = p.mesh;
                item.gpuMaterial = p.look;
                item.material = p.material;
                low = math::min(low, p.mesh->boundsMin);
                high = math::max(high, p.mesh->boundsMax);
                triangles += p.mesh->level(static_cast<u32>(p.mesh->levels.size())).indexCount / 3;
            }
            const float from = length(high - low) / view.far; // the smallest are about half as large as the model
            if (triangles < FarPictures::kFewest || (!view.flat && from * scale * 0.5f > kind.distance) || !std::ranges::all_of(parts, FarPictures::can)) continue;
            const FarPictures::Picture* picture = view.pictures->of(parts);
            if (!picture) continue;
            u.cards[k] = from;
            const MaterialAsset& m = picture->material.asset;
            PartUniforms b{};
            b.look.baseColor = vec4(1.0f);
            b.look.material = {m.metallic, m.roughness, m.normalStrength, 0.0f};
            b.look.emissive = vec4((low + high) * 0.5f, std::max(length(high - low) * 0.5f, 1e-5f));
            b.look.uvScale = {1.0f, 1.0f, 0.0f, -2.0f};
            b.look.coat = {m.clearCoat, m.coatRoughness, m.lightThrough, m.throughDepth};
            b.look.sheen = vec4(m.sheen, m.sheenRoughness);
            b.look.through = vec4(m.throughColor, 0.0f);
            std::ranges::copy(picture->sheet.packed(0), b.look.joints);
            b.ground = f.model;
            b.wind = vec4(f.wind, clamp(f.gusts, 0.0f, 1.0f));
            b.moves = {kind.sway, 0.0f, 0.0f, std::max(high.y, 1e-3f)};
            b.now = vec4(s.come, 0.0f);
            b.before = view.fresh ? b.now : vec4(s.comeBefore, 0.0f);
            b.root = vec4(kind.color, kind.variation);
            b.tip = vec4(kind.color, kind.leans ? 1.0f : 0.0f);
            list.push_back({.mesh = &picture->card, .look = &picture->material, .part = m_ctx.uniforms(b), .argument = static_cast<u32>(templates.size()), .rich = m.rich(), .textured = true, .cutout = true, .doubleSided = true, .far = true});
            const MeshLevel card = picture->card.level(0);
            templates.push_back({k * kSteps + kLevels, card.indexCount, card.firstIndex, 0});
        }
        auto count = static_cast<u32>(templates.size());
        void* cpu = nullptr;
        u.base = m_ctx.allocFrom(m_templates, count, cpu);
        std::memcpy(cpu, templates.data(), usize{count} * sizeof(Template));
        list.resize(std::min<usize>(list.size(), count));
        u.count = s.count;
        u.first = slot * s.count;
        u.draws = count;
        u.pushing = static_cast<u32>(std::min<usize>(pushers.size(), kPushers));
        std::copy_n(pushers.begin(), u.pushing, u.pushers);
        u.lists = slot * kLists * 3;
        u.args = slot * kDraws;
        u.slot = d.frameIndex();
        if (s.templates != m_templates.buffer) {
            for (const rhi::DescriptorSetHandle set : {s.cullSet, s.drawSet, s.depthSet})
                if (set) d.destroy(set);
            s.templates = m_templates.buffer;
            s.cullSet = d.createDescriptorSet(m_cullLayout);
            const rhi::DescriptorWrite writes[] = {m_ctx.uniformWrite(0, sizeof(CullUniforms)),
                                                   {.binding = 1, .buffer = s.plants},
                                                   {.binding = 2, .buffer = m_templates.buffer, .range = u64{m_templates.perFrame} * m_templates.stride * rhi::kMaxFramesInFlight},
                                                   {.binding = 3, .buffer = s.seen},
                                                   {.binding = 4, .buffer = s.counts},
                                                   {.binding = 5, .buffer = s.draws},
                                                   {.binding = 6, .buffer = s.drawn}};
            d.updateDescriptorSet(s.cullSet, writes);
            s.drawSet = d.createDescriptorSet(m_drawLayout);
            std::vector<rhi::DescriptorWrite> drawn;
            for (u32 i = 0; i < 6; ++i) drawn.push_back({.binding = i, .buffer = s.plants});
            drawn.push_back(m_ctx.uniformWrite(6, sizeof(PartUniforms)));
            drawn.push_back({.binding = 7, .buffer = s.plants});
            drawn.push_back({.binding = 8, .buffer = s.seen});
            d.updateDescriptorSet(s.drawSet, drawn);
            s.depthSet = d.createDescriptorSet(m_depthLayout);
            const rhi::DescriptorWrite depth[] = {{.binding = 0, .buffer = s.plants}, m_ctx.uniformWrite(1, sizeof(PartUniforms)), {.binding = 2, .buffer = s.plants}, {.binding = 3, .buffer = s.seen}};
            d.updateDescriptorSet(s.depthSet, depth);
        }
        work.push_back({s.cullSet, s.seen, s.counts, s.draws, m_ctx.uniforms(u), s.count});
    }
    if (work.empty()) return;
    passes.add({.name = "Plants", .color = {}, .depth = {}, .compute = true, .record = [this, work](rhi::CommandList& cmd) {
        for (const Work& w : work) {
            const u32 offsets[] = {w.offset};
            const rhi::BufferBarrier counted[] = {{w.counts, ResourceState::ShaderWrite, ResourceState::ShaderWrite}};
            const auto run = [&](rhi::PipelineHandle pipeline, u32 groups) {
                cmd.setPipeline(pipeline);
                cmd.bindDescriptorSet(0, w.set, offsets);
                cmd.dispatch(groups);
            };
            run(m_clear, 1);
            cmd.barrier({}, counted);
            run(m_count, (w.count + 63) / 64);
            cmd.barrier({}, counted);
            run(m_layout, 1);
            cmd.barrier({}, counted);
            run(m_write, (w.count + 63) / 64);
        }
    }});
}

rhi::PipelineHandle Foliage::pipeline(Into into, const Drawing& d, bool wire) {
    const bool colored = d.colored && (into == Into::Scene || into == Into::Samples);
    const u32 key = static_cast<u32>(into) | (d.rich ? 4u : 0u) | (d.textured ? 8u : 0u) | (d.cutout ? 16u : 0u) | (d.doubleSided ? 32u : 0u) | (wire ? 64u : 0u) | (d.far ? 128u : 0u) | (colored ? 256u : 0u);
    rhi::PipelineHandle& p = m_pipelines[key];
    if (p) return p;
    const VertexInput input = vertexInput(colored ? VertexStreams::Colors : VertexStreams::None);
    const rhi::DescriptorSetLayoutHandle scene[] = {m_ctx.ringLayout, m_mapsLayout, m_viewLayout, m_drawLayout}, depthOnly[] = {m_ctx.ringLayout, m_mapsLayout, m_depthLayout};
    const auto shader = [&](rhi::ShaderStage stage, const char* entry) {
        if (into == Into::Shadow) return m_ctx.shader(shaders::mesh_shadow::codes(), stage, entry, entry);
        if (into == Into::Early) return m_ctx.shader(shaders::mesh_motion::codes(), stage, entry, entry);
        if (d.rich) return m_ctx.shader(shaders::mesh_rich::codes(), stage, entry, entry);
        return m_ctx.shader(shaders::mesh_pbr::codes(), stage, entry, entry);
    };
    const rhi::Format motion[] = {Screen::kMotionFormat};
    rhi::GraphicsPipelineDesc desc{.vertexShader = shader(rhi::ShaderStage::Vertex, d.far ? "vsFarPlant" : colored ? "vsPlantColored" : "vsPlant"),
                                   .vertexAttributes = input.attributes,
                                   .vertexBuffers = input.buffers,
                                   .setLayouts = depthOnly,
                                   .cullMode = d.doubleSided ? rhi::CullMode::None : rhi::CullMode::Back,
                                   .depth = {true, true, rhi::CompareOp::Greater},
                                   .depthFormat = kDepthFormat,
                                   .debugName = "Plants"};
    if (d.far) desc.vertexAttributes = {}, desc.vertexBuffers = {}; // its corners are only numbers
    if (into == Into::Shadow) {
        if (d.cutout) desc.fragmentShader = shader(rhi::ShaderStage::Fragment, "fsCutout");
        desc.depth = {.testEnable = true, .writeEnable = true, .biasSlope = -1.5f};
        desc.depthFormat = rhi::Format::D32Float;
    } else if (into == Into::Early) {
        desc.fragmentShader = shader(rhi::ShaderStage::Fragment, d.far ? "fsFar" : d.cutout ? "fsCutout" : "fsMain");
        desc.colorFormats = motion;
    } else {
        desc.fragmentShader = shader(rhi::ShaderStage::Fragment, d.far ? (into == Into::Samples ? "fsFarSamples" : "fsFar") : d.cutout ? "fsTexturedCutout" : d.textured ? "fsTextured" : "fsMain");
        desc.setLayouts = scene;
        desc.wireframe = wire;
        desc.colorFormats = kHdrFormats;
        desc.sampleCount = into == Into::Samples ? 4u : 1u;
    }
    return p = m_ctx.pipeline(desc);
}

void Foliage::draw(rhi::CommandList& cmd, u32 slot, Into into, u32 frame, rhi::DescriptorSetHandle objects, rhi::DescriptorSetHandle view, bool wire,
                   const std::function<rhi::DescriptorSetHandle(const GpuMaterial&)>& textures) {
    const bool scene = into == Into::Scene || into == Into::Samples;
    for (auto& [id, s] : m_states) {
        if (slot >= kSlots) continue;
        for (const Drawing& d : s.drawings[slot]) {
            const rhi::PipelineHandle p = pipeline(into, d, wire);
            if (!p) continue;
            const u32 frameOffset[] = {frame}, partOffset[] = {d.part};
            cmd.setPipeline(p);
            cmd.bindDescriptorSet(0, objects, frameOffset);
            if (d.cutout || (scene && d.textured)) cmd.bindDescriptorSet(1, textures(*d.look));
            if (scene) cmd.bindDescriptorSet(2, view);
            cmd.bindDescriptorSet(scene ? 3 : 2, scene ? s.drawSet : s.depthSet, partOffset);
            if (!d.far) bindVertices(cmd, *d.mesh, scene && d.colored ? VertexStreams::Colors : VertexStreams::None);
            cmd.setIndexBuffer(d.mesh->indexBuffer, d.mesh->indexType);
            cmd.drawIndexedIndirect(s.draws, (u64{slot} * kDraws + d.argument) * sizeof(rhi::DrawIndexedArguments), 1, s.count * kSlots);
            ++m_ctx.stats.drawCalls;
        }
    }
}

} // namespace ayana::render
