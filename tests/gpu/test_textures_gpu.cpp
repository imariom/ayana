// Mip levels, arrays and cubes (TODO 0.5): uploaded, sampled, rendered to and read back, level by level.
#include <ayana/assets/Compress.h>
#include <ayana/assets/Image.h>
#include <ayana/rhi/Device.h>
#include <ayana/shaders/texture_kinds.h>
#include <doctest/doctest.h>

#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <span>
#include <vector>

using namespace ayana;
using rhi::TextureDesc;
using rhi::TextureHandle;
using rhi::TextureType;
using rhi::TextureUsage;

namespace {

using Pixel = std::array<u8, 4>;

struct Probe {
    float x = 0, y = 0, z = 0, w = 0;
    u32 kind = 0; // 0: 2D, 1: array, 2: cube
    float level = 0;
    u32 pad[2]{};
};

// A color of its own for every texel of every level and layer.
Pixel texel(u32 layer, u32 mip, u32 x, u32 y) {
    return {static_cast<u8>(x * 20), static_cast<u8>(y * 20), static_cast<u8>(layer * 40 + 10), static_cast<u8>(255 - mip * 30)};
}

std::vector<Pixel> contents(const TextureDesc& d) {
    std::vector<Pixel> out;
    for (u32 layer = 0; layer < d.layers; ++layer)
        for (u32 mip = 0; mip < d.mipLevels; ++mip)
            for (u32 y = 0; y < rhi::mipSize(d.height, mip); ++y)
                for (u32 x = 0; x < rhi::mipSize(d.width, mip); ++x) out.push_back(texel(layer, mip, x, y));
    return out;
}

// The direction to a point of a cube's face; u, v from its top left, 0 to 1. Faces: +X, -X, +Y, -Y, +Z, -Z.
Probe toFace(u32 face, float u, float v, float level) {
    const float s = 2 * u - 1, t = 2 * v - 1;
    const float d[6][3] = {{1, -t, -s}, {-1, -t, s}, {s, 1, t}, {s, -1, -t}, {s, -t, 1}, {-s, -t, -1}};
    return {.x = d[face][0], .y = d[face][1], .z = d[face][2], .kind = 2, .level = level};
}

struct Gpu {
    std::unique_ptr<rhi::Device> device;
    rhi::DescriptorSetLayoutHandle layout;
    rhi::PipelineHandle probe, fill, place;
    TextureHandle none2D, noneArray, noneCube;

    Gpu() {
        const rhi::BackendInfo* backend = rhi::findBackend();
        if (!backend || !(device = rhi::createDevice(*backend))) return;
        rhi::Device& d = *device;
        using enum rhi::DescriptorType;
        constexpr auto fragment = rhi::ShaderStage::Fragment;
        const rhi::DescriptorBinding bindings[] = {{0, StorageBuffer, fragment}, {1, SampledTexture, fragment},
                                                   {2, SampledTexture, fragment}, {3, SampledTexture, fragment},
                                                   {4, Sampler, fragment}};
        layout = d.createDescriptorSetLayout({bindings});
        const auto shader = [&](rhi::ShaderStage stage, const char* entry) {
            return d.createShader(rhi::shaderDesc(d, shaders::texture_kinds::metalCode(), shaders::texture_kinds::spirvCode(),
                                                  stage, entry, entry));
        };
        const rhi::ShaderHandle vs = shader(rhi::ShaderStage::Vertex, "vsMain");
        const rhi::Format format[] = {rhi::Format::RGBA8Unorm};
        const rhi::BlendState add[] = {{.enable = true, .srcColor = rhi::BlendFactor::One, .dstColor = rhi::BlendFactor::One,
                                        .srcAlpha = rhi::BlendFactor::One, .dstAlpha = rhi::BlendFactor::One}};
        const auto pipeline = [&](const char* entry, std::span<const rhi::BlendState> blend) {
            return d.createGraphicsPipeline({.vertexShader = vs, .fragmentShader = shader(fragment, entry),
                                             .setLayouts = {&layout, 1}, .cullMode = rhi::CullMode::None,
                                             .colorFormats = format, .blend = blend, .debugName = entry});
        };
        probe = pipeline("fsProbe", {});
        fill = pipeline("fsFill", {});
        place = pipeline("fsPlace", add);
        none2D = texture({});
        noneArray = texture({.type = TextureType::Array2D});
        noneCube = texture({.type = TextureType::Cube, .layers = 6});
    }
    ~Gpu() {
        if (device) device->waitIdle();
    }
    Gpu(const Gpu&) = delete;
    Gpu& operator=(const Gpu&) = delete;

    // With contents(), unless it's only rendered to.
    TextureHandle texture(TextureDesc desc, bool filled = true) {
        const std::vector<Pixel> data = filled ? contents(desc) : std::vector<Pixel>{};
        desc.usage = TextureUsage::Sampled | TextureUsage::RenderTarget | TextureUsage::CopySrc | TextureUsage::CopyDst;
        desc.initialData = filled ? data.data() : nullptr;
        return device->createTexture(desc);
    }

    template <typename Record>
    void frame(Record record) {
        device->beginFrame();
        rhi::CommandList* cmd = device->beginCommandList();
        record(*cmd);
        device->submit(cmd);
        device->endFrame();
    }

    template <typename T = Pixel>
    std::vector<T> read(TextureHandle t, u32 mip = 0, u32 layer = 0) {
        const TextureDesc& desc = *device->textureDesc(t);
        const usize count = usize{rhi::mipSize(desc.width, mip)} * rhi::mipSize(desc.height, mip);
        const rhi::BufferHandle back = device->createBuffer(
            {.size = count * sizeof(T), .usage = rhi::BufferUsage::CopyDst, .memory = rhi::MemoryType::Readback});
        frame([&](rhi::CommandList& cmd) { cmd.copyTextureToBuffer(t, back, 0, mip, layer); });
        device->waitIdle();
        std::vector<T> out(count);
        std::memcpy(out.data(), device->mappedPointer(back), count * sizeof(T));
        device->destroy(back);
        return out;
    }

    // Draws one target through `pipeline` with the texture bound as its kind.
    std::vector<Pixel> draw(rhi::PipelineHandle pipeline, TextureHandle t, std::span<const Probe> probes, u32 w, u32 h,
                            rhi::Filter mipFilter = rhi::Filter::Nearest) {
        rhi::Device& d = *device;
        const TextureType type = d.textureDesc(t)->type;
        const rhi::BufferHandle buffer = d.createBuffer({.size = probes.size_bytes(), .usage = rhi::BufferUsage::Storage,
                                                         .memory = rhi::MemoryType::Upload, .initialData = probes.data()});
        const rhi::SamplerHandle sampler = d.createSampler({.minFilter = rhi::Filter::Nearest, .magFilter = rhi::Filter::Nearest,
                                                            .mipFilter = mipFilter});
        const rhi::DescriptorSetHandle set = d.createDescriptorSet(layout);
        const rhi::DescriptorWrite writes[] = {
            {.binding = 0, .buffer = buffer, .range = probes.size_bytes()},
            {.binding = 1, .texture = type == TextureType::Tex2D ? t : none2D},
            {.binding = 2, .texture = type == TextureType::Array2D ? t : noneArray},
            {.binding = 3, .texture = type == TextureType::Cube ? t : noneCube},
            {.binding = 4, .sampler = sampler}};
        d.updateDescriptorSet(set, writes);
        const TextureHandle target = texture({.width = w, .height = h}, false);
        frame([&](rhi::CommandList& cmd) {
            const rhi::ColorAttachment color{.texture = target};
            cmd.beginRenderPass({.colors = {&color, 1}, .depth = {}, .debugName = "Draw"});
            cmd.setPipeline(pipeline);
            cmd.bindDescriptorSet(0, set);
            cmd.draw(3);
            cmd.endRenderPass();
        });
        std::vector<Pixel> out = read(target);
        d.destroy(target);
        d.destroy(set);
        d.destroy(sampler);
        d.destroy(buffer);
        return out;
    }
};

bool near(const Pixel& a, const Pixel& b, int by = 1) {
    for (usize i = 0; i < 4; ++i)
        if (std::abs(int{a[i]} - int{b[i]}) > by) return false;
    return true;
}

// Every texel of every level and layer, sampled.
std::vector<Probe> everyTexel(const TextureDesc& d, std::vector<Pixel>& expected) {
    std::vector<Probe> out;
    for (u32 layer = 0; layer < d.layers; ++layer)
        for (u32 mip = 0; mip < d.mipLevels; ++mip) {
            const u32 w = rhi::mipSize(d.width, mip), h = rhi::mipSize(d.height, mip);
            for (u32 y = 0; y < h; ++y)
                for (u32 x = 0; x < w; ++x) {
                    const float u = (static_cast<float>(x) + 0.5f) / static_cast<float>(w);
                    const float v = (static_cast<float>(y) + 0.5f) / static_cast<float>(h);
                    const float level = static_cast<float>(mip);
                    if (d.type == TextureType::Cube) out.push_back(toFace(layer, u, v, level));
                    else
                        out.push_back({.x = u, .y = v, .z = static_cast<float>(layer),
                                       .kind = d.type == TextureType::Array2D ? 1u : 0u, .level = level});
                    expected.push_back(texel(layer, mip, x, y));
                }
        }
    return out;
}

const TextureDesc kKinds[] = {
    {.width = 8, .height = 4, .mipLevels = 4},
    {.type = TextureType::Array2D, .width = 4, .height = 8, .layers = 3, .mipLevels = 4},
    {.type = TextureType::Array2D, .width = 4, .height = 4, .layers = 1, .mipLevels = 1},
    {.type = TextureType::Cube, .width = 4, .height = 4, .layers = 6, .mipLevels = 3},
};

} // namespace

TEST_CASE("textures: sizes, and descriptions no backend can make") {
    CHECK(rhi::mipSize(8, 2) == 2);
    CHECK(rhi::mipSize(5, 1) == 2);
    CHECK(rhi::mipSize(4, 5) == 1);
    CHECK(rhi::maxMipLevels(8, 4) == 4);
    CHECK(rhi::maxMipLevels(5, 5) == 3);
    CHECK(rhi::maxMipLevels(1, 1) == 1);
    CHECK(rhi::textureDataSize(kKinds[0]) == (32 + 8 + 2 + 1) * 4);
    CHECK(rhi::textureDataSize(kKinds[3]) == (16 + 4 + 1) * 6 * 4);
    for (const TextureDesc& ok : kKinds) CHECK(rhi::textureError(ok) == nullptr);
    Gpu gpu;
    for (const TextureDesc& bad : {TextureDesc{.width = 0}, TextureDesc{.width = 8, .height = 8, .mipLevels = 5},
                                   TextureDesc{.mipLevels = 0}, TextureDesc{.layers = 2},
                                   TextureDesc{.type = TextureType::Array2D, .layers = 0},
                                   TextureDesc{.type = TextureType::Array2D, .layers = 257},
                                   TextureDesc{.type = TextureType::Cube, .width = 4, .height = 4, .layers = 5},
                                   TextureDesc{.type = TextureType::Cube, .width = 4, .height = 2, .layers = 6},
                                   TextureDesc{.sampleCount = 3, .usage = TextureUsage::RenderTarget},
                                   TextureDesc{.sampleCount = 4}}) { // sampled, which 4 samples can't be
        CHECK(rhi::textureError(bad) != nullptr);
        if (gpu.device) CHECK_FALSE(gpu.device->createTexture(bad).valid());
    }
}

TEST_CASE("textures: every level and layer is uploaded, sampled and read back") {
    Gpu gpu;
    if (!gpu.device) return;
    for (const TextureDesc& desc : kKinds) {
        CAPTURE(static_cast<int>(desc.type));
        CAPTURE(desc.layers);
        const TextureHandle t = gpu.texture(desc);
        REQUIRE(t.valid());
        std::vector<Pixel> expected;
        const std::vector<Probe> probes = everyTexel(desc, expected);
        const std::vector<Pixel> got = gpu.draw(gpu.probe, t, probes, static_cast<u32>(probes.size()), 1);
        usize wrong = 0;
        for (usize i = 0; i < expected.size(); ++i) wrong += near(got[i], expected[i]) ? 0 : 1;
        CHECK(wrong == 0);
        usize at = 0;
        for (u32 layer = 0; layer < desc.layers; ++layer)
            for (u32 mip = 0; mip < desc.mipLevels; ++mip)
                for (const Pixel& p : gpu.read(t, mip, layer)) CHECK(p == expected[at++]);
        gpu.device->destroy(t);
    }
}

TEST_CASE("textures: the GPU picks the mip level for the size drawn, and blends two") {
    Gpu gpu;
    if (!gpu.device) return;
    const TextureDesc desc{.width = 8, .height = 8, .mipLevels = 4};
    const TextureHandle t = gpu.texture(desc);
    const Probe nothing[1]{};
    for (u32 mip = 0; mip < 4; ++mip) {
        CAPTURE(mip);
        const u32 size = 8u >> mip;
        const std::vector<Pixel> got = gpu.draw(gpu.fill, t, nothing, size, size);
        for (u32 y = 0; y < size; ++y)
            for (u32 x = 0; x < size; ++x) CHECK(near(got[y * size + x], texel(0, mip, x, y)));
    }
    const Probe between[] = {{.x = 0.01f, .y = 0.01f, .level = 1.5f}};
    CHECK(near(gpu.draw(gpu.probe, t, between, 1, 1, rhi::Filter::Linear)[0], {0, 0, 10, 255 - 45}, 2));
}

TEST_CASE("textures: a pass renders into one level of one layer, and leaves the others") {
    Gpu gpu;
    if (!gpu.device) return;
    for (const TextureDesc& desc : kKinds) {
        CAPTURE(static_cast<int>(desc.type));
        CAPTURE(desc.layers);
        const TextureHandle t = gpu.texture(desc, false);
        // Cleared to its blue and alpha, then each pixel's place is added. Two frames, so each is drawn over content.
        const auto draw = [&](rhi::CommandList& cmd, u32 mip, u32 layer, rhi::LoadOp load, float extra) {
            const rhi::ColorAttachment color{
                .texture = t, .load = load,
                .clear = {0, 0, static_cast<float>(layer * 40 + 10) / 255.0f + extra, static_cast<float>(255 - mip * 30) / 255.0f},
                .mip = mip, .layer = layer};
            cmd.beginRenderPass({.colors = {&color, 1}, .depth = {}, .debugName = "Level"});
            if (load == rhi::LoadOp::Clear) {
                cmd.setPipeline(gpu.place);
                cmd.draw(3);
            }
            cmd.endRenderPass();
        };
        gpu.frame([&](rhi::CommandList& cmd) {
            for (u32 layer = 0; layer < desc.layers; ++layer)
                for (u32 mip = 0; mip < desc.mipLevels; ++mip) draw(cmd, mip, layer, rhi::LoadOp::Clear, 0.2f);
            for (u32 layer = desc.layers; layer-- > 0;)
                for (u32 mip = desc.mipLevels; mip-- > 0;) draw(cmd, mip, layer, rhi::LoadOp::Clear, 0.0f);
        });
        gpu.frame([&](rhi::CommandList& cmd) { draw(cmd, desc.mipLevels - 1, desc.layers - 1, rhi::LoadOp::Load, 0.0f); });
        std::vector<Pixel> expected;
        const std::vector<Probe> probes = everyTexel(desc, expected);
        const std::vector<Pixel> got = gpu.draw(gpu.probe, t, probes, static_cast<u32>(probes.size()), 1);
        usize wrong = 0;
        for (usize i = 0; i < expected.size(); ++i) wrong += near(got[i], expected[i]) ? 0 : 1;
        CHECK(wrong == 0);
        gpu.device->destroy(t);
    }
}

TEST_CASE("textures: a copy changes part of one level of one layer") {
    Gpu gpu;
    if (!gpu.device) return;
    const TextureDesc desc{.type = TextureType::Array2D, .width = 8, .height = 8, .layers = 3, .mipLevels = 3};
    const TextureHandle t = gpu.texture(desc);
    const Pixel red{255, 0, 0, 255};
    const std::array<Pixel, 2> data{red, red};
    const rhi::BufferHandle upload = gpu.device->createBuffer({.size = sizeof(data), .usage = rhi::BufferUsage::CopySrc,
                                                               .memory = rhi::MemoryType::Upload, .initialData = data.data()});
    gpu.frame([&](rhi::CommandList& cmd) {
        cmd.copyBufferToTexture(upload, 0, 8, t, {.x = 1, .y = 2, .width = 2, .height = 1}, 1, 2);
    });
    for (u32 layer = 0; layer < 3; ++layer)
        for (u32 mip = 0; mip < 3; ++mip) {
            const std::vector<Pixel> got = gpu.read(t, mip, layer);
            const u32 w = 8u >> mip;
            for (u32 i = 0; i < got.size(); ++i) {
                const bool changed = layer == 2 && mip == 1 && i / w == 2 && (i % w == 1 || i % w == 2);
                CHECK(got[i] == (changed ? red : texel(layer, mip, i % w, i / w)));
            }
        }
    gpu.device->destroy(upload);
}

TEST_CASE("textures: depth renders into the layers of an array, as shadow cascades will") {
    Gpu gpu;
    if (!gpu.device) return;
    const TextureHandle t = gpu.device->createTexture(
        {.type = TextureType::Array2D, .width = 4, .height = 4, .layers = 4, .format = rhi::Format::D32Float,
         .usage = TextureUsage::Sampled | TextureUsage::DepthStencil | TextureUsage::CopySrc});
    REQUIRE(t.valid());
    gpu.frame([&](rhi::CommandList& cmd) {
        for (u32 layer = 0; layer < 4; ++layer) {
            cmd.beginRenderPass({.colors = {},
                                 .depth = {.texture = t, .store = rhi::StoreOp::Store,
                                           .clearDepth = 0.2f * static_cast<float>(layer + 1), .layer = layer},
                                 .debugName = "Cascade"});
            cmd.endRenderPass();
        }
    });
    for (u32 layer = 0; layer < 4; ++layer)
        for (const float depth : gpu.read<float>(t, 0, layer)) CHECK(depth == doctest::Approx(0.2f * static_cast<float>(layer + 1)));
}

TEST_CASE("textures: compressed ones show what their blocks say, in every mip level") {
    Gpu gpu;
    if (!gpu.device) return;
    if (!gpu.device->supports(rhi::Format::BC7Unorm)) {
        MESSAGE("this GPU has no block compression");
        return;
    }
    assets::ImageData image{20, 12, {}}; // also levels of a part of a block
    for (int i = 0; i < 20 * 12; ++i) image.rgba.insert(image.rgba.end(), {static_cast<u8>(i % 20 * 12), static_cast<u8>(i / 20 * 20), static_cast<u8>(i), 200});
    const std::vector<u8> chain = assets::mipChain(image, false);
    for (const assets::TextureUse use : {assets::TextureUse::Data, assets::TextureUse::Normal}) {
        const assets::PackedTexture t = assets::compressTexture(chain, 20, 12, use, assets::TextureQuality::Normal);
        const bool two = t.packing == assets::TexturePacking::Bc5;
        const TextureDesc desc{.width = 20, .height = 12, .mipLevels = rhi::maxMipLevels(20, 12), .format = two ? rhi::Format::BC5Unorm : rhi::Format::BC7Unorm,
                               .usage = TextureUsage::Sampled, .initialData = t.bytes.data()};
        CHECK(rhi::textureDataSize(desc) == t.bytes.size());
        const TextureHandle texture = gpu.device->createTexture(desc);
        REQUIRE(texture);
        std::vector<Pixel> expected, ignored;
        const std::vector<Probe> probes = everyTexel(desc, ignored);
        usize at = 0;
        for (u32 mip = 0; mip < desc.mipLevels; ++mip) {
            const u32 w = rhi::mipSize(20, mip), h = rhi::mipSize(12, mip);
            const std::vector<u8> level = assets::decompressTexture(std::span(t.bytes).subspan(at), w, h, t.packing);
            for (usize i = 0; i < level.size(); i += 4) expected.push_back({level[i], level[i + 1], two ? u8{0} : level[i + 2], two ? u8{255} : level[i + 3]});
            at += rhi::imageLayout(desc.format, w, h).size();
        }
        const std::vector<Pixel> seen = gpu.draw(gpu.probe, texture, probes, static_cast<u32>(probes.size()), 1);
        usize wrong = 0;
        for (usize i = 0; i < expected.size(); ++i) wrong += !near(seen[i], expected[i], two ? 2 : 1);
        CHECK(wrong == 0);
        gpu.device->destroy(texture);
    }
    // Only with contents, and only to sample.
    CHECK(!gpu.device->createTexture({.width = 8, .height = 8, .format = rhi::Format::BC7Unorm, .usage = TextureUsage::Sampled}));
}
