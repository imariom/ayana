#include "Post.h"

#include <ayana/shaders/color_filter.h>
#include <ayana/shaders/meter.h>
#include <ayana/shaders/picture.h>
#include <ayana/shaders/tonemap.h>

#include <cmath>

namespace ayana::render {

using namespace math;

namespace {
struct alignas(16) GradeUniforms {
    vec4 gain, amount, vignette, lens, looks[4];
};
struct alignas(16) FilterUniforms {
    vec4 red, green, blue;
};
struct alignas(16) MeterUniforms {
    float range = 0.0f, part = 1.0f, pad[2]{};
};
// Colder or warmer, greener or pinker, with gray as bright as before.
vec3 whiteBalance(float temperature, float tint) {
    const vec3 c{1.0f + 0.35f * temperature + 0.12f * tint, 1.0f - 0.2f * tint, 1.0f - 0.35f * temperature + 0.12f * tint};
    return c / dot(c, vec3{0.2126f, 0.7152f, 0.0722f});
}
} // namespace

Output::Output(Context& ctx) : m_ctx(ctx) {
    const auto shader = [&](rhi::ShaderStage stage, std::string_view entry, std::string_view name) {
        return ctx.shader(shaders::tonemap::codes(), stage, entry, name);
    };
    const rhi::Format output[] = {ctx.outputFormat};
    const rhi::DescriptorSetLayoutHandle layouts[] = {ctx.textureLayout};
    rhi::GraphicsPipelineDesc desc{.vertexShader = shader(rhi::ShaderStage::Vertex, "vsMain", "tonemap.vs"),
                                   .fragmentShader = shader(rhi::ShaderStage::Fragment, "fsMain", "tonemap.fs"),
                                   .setLayouts = layouts,
                                   .cullMode = rhi::CullMode::None,
                                   .colorFormats = output,
                                   .debugName = "Tonemap"};
    m_filmic = ctx.pipeline(desc);
    desc.fragmentShader = shader(rhi::ShaderStage::Fragment, "fsPassthrough", "passthrough.fs");
    desc.debugName = "Passthrough";
    m_plain = ctx.pipeline(desc);

    using rhi::DescriptorType;
    const rhi::DescriptorBinding grade[] = {{0, DescriptorType::UniformBufferDynamic, rhi::ShaderStage::Fragment}, {1, DescriptorType::StorageBuffer, rhi::ShaderStage::Fragment}, {2, DescriptorType::SampledTexture, rhi::ShaderStage::Fragment},
                                         {3, DescriptorType::SampledTexture, rhi::ShaderStage::Fragment}, {4, DescriptorType::SampledTexture, rhi::ShaderStage::Fragment}, {5, DescriptorType::SampledTexture, rhi::ShaderStage::Fragment}};
    m_gradeLayout = ctx.device.createDescriptorSetLayout({grade});
    const rhi::DescriptorSetLayoutHandle graded[] = {ctx.textureLayout, m_gradeLayout};
    desc.setLayouts = graded;
    desc.fragmentShader = shader(rhi::ShaderStage::Fragment, "fsGraded", "graded.fs");
    desc.debugName = "Graded";
    m_graded = ctx.pipeline(desc);
    constexpr auto kCompute = rhi::ShaderStage::Compute;
    const rhi::DescriptorBinding meter[] = {{0, DescriptorType::UniformBufferDynamic, kCompute}, {1, DescriptorType::StorageBuffer, kCompute, true}, {2, DescriptorType::SampledTexture, kCompute}};
    m_meterLayout = ctx.device.createDescriptorSetLayout({meter});
    m_meter = ctx.computePipeline({.shader = ctx.shader(shaders::meter::codes(), kCompute, "csMeter", "meter"), .setLayouts = {&m_meterLayout, 1}, .groupX = 16, .groupY = 16, .debugName = "Meter"});
    const float none = 0.0f;
    m_adapted = ctx.device.createBuffer({.size = sizeof(float), .usage = rhi::BufferUsage::Storage, .initialData = &none, .debugName = "Adapted"});
    useLooks({ctx.white, ctx.white, ctx.white, ctx.white});

    const auto filter = [&](rhi::ShaderStage stage, std::string_view entry, std::string_view name) {
        return ctx.shader(shaders::color_filter::codes(), stage, entry, name);
    };
    const rhi::DescriptorSetLayoutHandle filtered[] = {ctx.textureLayout, ctx.uniformLayout};
    desc.vertexShader = filter(rhi::ShaderStage::Vertex, "vsMain", "color_filter.vs");
    desc.fragmentShader = filter(rhi::ShaderStage::Fragment, "fsMain", "color_filter.fs");
    desc.setLayouts = filtered;
    desc.debugName = "ColorFilter";
    m_filter = ctx.pipeline(desc);
    m_filterParams = ctx.uniformSet(sizeof(FilterUniforms));
}

Output::~Output() {
    rhi::Device& d = m_ctx.device;
    dropFilter();
    if (m_pictureSet) d.destroy(m_pictureSet);
    for (const auto& [texture, set] : m_partSets) d.destroy(set);
    d.destroy(m_filterParams);
    d.destroy(m_gradeSet);
    if (m_meterSet) d.destroy(m_meterSet);
    d.destroy(m_adapted);
    d.destroy(m_gradeLayout);
    d.destroy(m_meterLayout);
}

void Output::useLooks(const Looks& looks) {
    if (m_gradeSet && looks == m_gradeSetFor) return;
    if (m_gradeSet) m_ctx.device.destroy(m_gradeSet);
    m_gradeSet = m_ctx.device.createDescriptorSet(m_gradeLayout);
    m_gradeSetFor = looks;
    const rhi::DescriptorWrite writes[] = {m_ctx.uniformWrite(0, sizeof(GradeUniforms)), {.binding = 1, .buffer = m_adapted}, {.binding = 2, .texture = looks[0]},
                                           {.binding = 3, .texture = looks[1]}, {.binding = 4, .texture = looks[2]}, {.binding = 5, .texture = looks[3]}};
    m_ctx.device.updateDescriptorSet(m_gradeSet, writes);
}

rhi::TextureHandle Output::beforeFilter(u32 width, u32 height) {
    if (m_unfiltered && width == m_filterWidth && height == m_filterHeight) return m_unfiltered;
    dropFilter();
    m_filterWidth = width;
    m_filterHeight = height;
    m_unfiltered = m_ctx.device.createTexture({.width = width, .height = height, .format = m_ctx.outputFormat,
                                               .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::Sampled, .debugName = "Unfiltered"});
    m_unfilteredSet = m_ctx.textureSet(m_unfiltered, m_ctx.linearClamp);
    return m_unfiltered;
}

void Output::dropFilter() {
    if (!m_unfiltered) return;
    m_ctx.device.destroy(m_unfilteredSet);
    m_ctx.device.destroy(m_unfiltered);
    m_unfiltered = {};
}

void Output::addFilter(PassList& passes, rhi::TextureHandle target, const std::array<vec3, 3>& rows) {
    const FilterUniforms u{vec4(rows[0], 0.0f), vec4(rows[1], 0.0f), vec4(rows[2], 0.0f)};
    passes.add({.name = "Color filter",
                .reads = {m_unfiltered},
                .color = {target, rhi::LoadOp::DontCare},
                .width = m_filterWidth,
                .height = m_filterHeight,
                .record = [this, u](rhi::CommandList& cmd) {
        const u32 offsets[] = {m_ctx.uniforms(u)};
        cmd.setPipeline(m_filter);
        cmd.bindDescriptorSet(0, m_unfilteredSet);
        cmd.bindDescriptorSet(1, m_filterParams, offsets);
        cmd.draw(3);
        ++m_ctx.stats.drawCalls;
    }});
}

void Output::addPicture(PassList& passes, rhi::TextureHandle drawn, rhi::TextureHandle picture, u32 width, u32 height) {
    if (!m_picture) { // most views are for a screen
        const auto shader = [&](rhi::ShaderStage stage, const char* entry) { return m_ctx.shader(shaders::picture::codes(), stage, entry, entry); };
        const rhi::Format format[] = {rhi::Format::RGBA8UnormSrgb};
        const rhi::DescriptorSetLayoutHandle layouts[] = {m_ctx.textureLayout, m_ctx.uniformLayout};
        m_picture = m_ctx.pipeline({.vertexShader = shader(rhi::ShaderStage::Vertex, "vsMain"), .fragmentShader = shader(rhi::ShaderStage::Fragment, "fsMain"), .setLayouts = layouts,
                                    .cullMode = rhi::CullMode::None, .colorFormats = format, .debugName = "Picture"});
    }
    if (drawn != m_pictureSetFor) {
        if (m_pictureSet) m_ctx.device.destroy(m_pictureSet);
        m_pictureSet = m_ctx.textureSet(drawn, m_ctx.linearClamp);
        m_pictureSetFor = drawn;
    }
    passes.keep(drawn, rhi::ResourceState::RenderTarget);
    passes.keep(picture, rhi::ResourceState::ShaderRead);
    passes.add({.name = "Picture", .reads = {drawn}, .color = {picture, rhi::LoadOp::DontCare}, .width = width, .height = height, .record = [this](rhi::CommandList& cmd) {
        cmd.setPipeline(m_picture);
        const u32 offsets[] = {m_ctx.uniforms(FilterUniforms{})};
        cmd.bindDescriptorSet(0, m_pictureSet);
        cmd.bindDescriptorSet(1, m_filterParams, offsets);
        cmd.draw(3);
        ++m_ctx.stats.drawCalls;
    }});
}

void Output::addParts(PassList& passes, std::span<const Renderer::Part> parts, rhi::TextureHandle target, u32 width, u32 height) {
    if (!m_part) {
        const auto shader = [&](rhi::ShaderStage stage, const char* entry) { return m_ctx.shader(shaders::picture::codes(), stage, entry, entry); };
        const rhi::Format format[] = {m_ctx.outputFormat};
        const rhi::DescriptorSetLayoutHandle layouts[] = {m_ctx.textureLayout, m_ctx.uniformLayout};
        m_part = m_ctx.pipeline({.vertexShader = shader(rhi::ShaderStage::Vertex, "vsMain"), .fragmentShader = shader(rhi::ShaderStage::Fragment, "fsPart"), .setLayouts = layouts,
                                 .cullMode = rhi::CullMode::None, .colorFormats = format, .debugName = "Parts"});
    }
    std::erase_if(m_partSets, [&](const auto& s) {
        if (std::ranges::find(parts, s.first, &Renderer::Part::drawn) != parts.end()) return false;
        m_ctx.device.destroy(s.second);
        return true;
    });
    struct Placed {
        rhi::DescriptorSetHandle set;
        vec4 at, size;
    };
    std::vector<Placed> placed;
    std::vector<rhi::TextureHandle> reads;
    for (const Renderer::Part& p : parts) {
        auto known = std::ranges::find(m_partSets, p.drawn, &std::pair<rhi::TextureHandle, rhi::DescriptorSetHandle>::first);
        if (known == m_partSets.end()) known = m_partSets.insert(m_partSets.end(), {p.drawn, m_ctx.textureSet(p.drawn, m_ctx.linearClamp)});
        passes.keep(p.drawn, rhi::ResourceState::RenderTarget);
        reads.push_back(p.drawn);
        placed.push_back({known->second, p.pixels, p.size.x > 0.0f ? vec4{p.size.x / p.pixels.z, p.size.y / p.pixels.w, 0, 0} : vec4{1, 1, 0, 0}});
    }
    passes.add({.name = "Parts", .reads = std::move(reads), .color = {target, rhi::LoadOp::Clear}, .width = width, .height = height, .record = [this, placed = std::move(placed)](rhi::CommandList& cmd) {
        cmd.setPipeline(m_part);
        for (const Placed& p : placed) {
            const u32 offsets[] = {m_ctx.uniforms(FilterUniforms{p.at, p.size, {}})};
            cmd.setViewport({p.at.x, p.at.y, p.at.z, p.at.w, 0, 1});
            cmd.setScissor({static_cast<i32>(p.at.x), static_cast<i32>(p.at.y), static_cast<u32>(p.at.z), static_cast<u32>(p.at.w)});
            cmd.bindDescriptorSet(0, p.set);
            cmd.bindDescriptorSet(1, m_filterParams, offsets);
            cmd.draw(3);
            ++m_ctx.stats.drawCalls;
        }
    }});
}

void Output::addMeter(PassList& passes, const SceneTarget& scene, const PostProcess& look, float time) {
    // Used to nothing yet: the first time, when time went back (a new game), or after a while without.
    const float passed = time - m_meteredAt;
    const bool fresh = m_meteredAt < 0.0f || passed < 0.0f || passed > 2.0f || m_ctx.device.frameNumber() > m_meteredFrame + 8;
    const MeterUniforms u{look.autoRange, fresh || look.autoSpeed <= 0.0f ? 1.0f : 1.0f - std::exp(-passed * look.autoSpeed)};
    m_meteredAt = std::max(time, 0.0f);
    m_meteredFrame = m_ctx.device.frameNumber();
    if (m_meterSetFor != scene.hdr) {
        if (m_meterSet) m_ctx.device.destroy(m_meterSet);
        m_meterSet = m_ctx.device.createDescriptorSet(m_meterLayout);
        m_meterSetFor = scene.hdr;
        const rhi::DescriptorWrite writes[] = {m_ctx.uniformWrite(0, sizeof(MeterUniforms)), {.binding = 1, .buffer = m_adapted}, {.binding = 2, .texture = scene.hdr}};
        m_ctx.device.updateDescriptorSet(m_meterSet, writes);
    }
    passes.add({.name = "Meter", .reads = {scene.hdr}, .color = {}, .depth = {}, .compute = true, .record = [this, u](rhi::CommandList& cmd) {
        const u32 offsets[] = {m_ctx.uniforms(u)};
        cmd.setPipeline(m_meter);
        cmd.bindDescriptorSet(0, m_meterSet, offsets);
        cmd.dispatch(1);
    }});
}

void Output::addGraded(PassList& passes, const SceneTarget& scene, rhi::TextureHandle target, const PostProcess& look, float time, bool flat) {
    if (look.autoExposure) addMeter(passes, scene, look, time);
    else m_meteredAt = -1.0f;
    const ToneCurve curve = look.curve != ToneCurve::Auto ? look.curve : flat ? ToneCurve::None : ToneCurve::Filmic;
    GradeUniforms u{vec4(look.filter * whiteBalance(look.temperature, look.tint) * std::exp2(look.exposure), look.autoExposure ? 1.0f : 0.0f), {}, {}, {}, {}};
    u.amount = {look.contrast, look.saturation, curve == ToneCurve::Filmic ? 0.0f : curve == ToneCurve::Soft ? 1.0f : 2.0f, look.grain};
    u.vignette = vec4(look.vignetteColor, look.vignette);
    u.lens = {look.vignetteSoftness, look.fringes * 0.01f, std::floor(std::fmod(std::max(time, 0.0f), 1000.0f) * 24.0f), 0.0f}; // new grain as often as film
    Looks looks;
    looks.fill(m_ctx.white);
    for (usize i = 0; i < looks.size(); ++i) {
        const PostProcess::FadingLook l = i == 0 ? PostProcess::FadingLook{look.look, look.lookAt, look.lookSize, look.lookAmount} : look.fading[i - 1];
        const rhi::TextureDesc* in = l.size > 1 && l.amount > 0.0f && l.texture ? m_ctx.device.textureDesc(l.texture) : nullptr;
        if (!in) continue;
        looks[i] = l.texture;
        u.looks[i] = {std::round(l.at.x * static_cast<float>(in->width)), std::round(l.at.y * static_cast<float>(in->height)), static_cast<float>(l.size), l.amount};
    }
    useLooks(looks);
    passes.add({.name = "Resolve",
                .reads = {scene.hdr},
                .color = {target, rhi::LoadOp::DontCare},
                .width = scene.width,
                .height = scene.height,
                .record = [this, set = scene.set, u](rhi::CommandList& cmd) {
        const u32 offsets[] = {m_ctx.uniforms(u)};
        cmd.setPipeline(m_graded);
        cmd.bindDescriptorSet(0, set);
        cmd.bindDescriptorSet(1, m_gradeSet, offsets);
        cmd.draw(3);
        ++m_ctx.stats.drawCalls;
    }});
}

void Output::add(PassList& passes, const SceneTarget& scene, rhi::TextureHandle target, Curve curve) {
    passes.add({.name = "Resolve",
                .reads = {scene.hdr},
                .color = {target, rhi::LoadOp::DontCare},
                .width = scene.width,
                .height = scene.height,
                .record = [this, set = scene.set, pipeline = curve == Curve::Filmic ? m_filmic : m_plain](rhi::CommandList& cmd) {
        cmd.setPipeline(pipeline);
        cmd.bindDescriptorSet(0, set);
        cmd.draw(3);
        ++m_ctx.stats.drawCalls;
    }});
}

} // namespace ayana::render
