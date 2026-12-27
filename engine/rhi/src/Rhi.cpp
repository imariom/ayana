#include "ayana/core/Log.h"
#include "ayana/rhi/Device.h"

#include <algorithm>
#include <bit>
#include <cstdlib>

namespace ayana::rhi {

const char* toString(Backend b) {
    switch (b) {
    case Backend::Metal: return "Metal";
    case Backend::D3D12: return "D3D12";
    case Backend::Vulkan: return "Vulkan";
    case Backend::WebGPU: return "WebGPU";
    case Backend::Custom: return "Custom";
    }
    return "?";
}

u32 formatBytesPerPixel(Format f) {
    switch (f) {
    case Format::Unknown:
    case Format::BC7Unorm:
    case Format::BC7UnormSrgb:
    case Format::BC5Unorm: return 0;
    case Format::R8Unorm: return 1;
    case Format::RG8Unorm: return 2;
    case Format::R16Float: return 2;
    case Format::RGBA8Unorm:
    case Format::RGBA8UnormSrgb:
    case Format::BGRA8Unorm:
    case Format::BGRA8UnormSrgb:
    case Format::R32Float:
    case Format::R32Uint:
    case Format::D32Float: return 4;
    case Format::RGBA16Float:
    case Format::RGBA16Uint:
    case Format::RGBA16Unorm:
    case Format::RG32Float:
    case Format::D32FloatS8Uint: return 8;
    case Format::RGB32Float: return 12;
    case Format::RGBA32Float: return 16;
    }
    return 0;
}

bool isCompressedFormat(Format f) { return f == Format::BC7Unorm || f == Format::BC7UnormSrgb || f == Format::BC5Unorm; }

ImageLayout imageLayout(Format f, u32 width, u32 height) {
    if (isCompressedFormat(f)) return {u64{(width + 3) / 4} * 16, (height + 3) / 4};
    return {u64{width} * formatBytesPerPixel(f), height};
}

u32 maxMipLevels(u32 width, u32 height) { return static_cast<u32>(std::bit_width(std::max({width, height, 1u}))); }

u64 textureDataSize(const TextureDesc& desc) {
    u64 bytes = 0;
    for (u32 mip = 0; mip < desc.mipLevels; ++mip) bytes += imageLayout(desc.format, mipSize(desc.width, mip), mipSize(desc.height, mip)).size();
    return bytes * desc.layers;
}

const char* textureError(const TextureDesc& desc) {
    if (desc.width == 0 || desc.height == 0) return "it has no size";
    if (desc.mipLevels == 0 || desc.mipLevels > maxMipLevels(desc.width, desc.height))
        return "it can't have that many mip levels";
    if (isCompressedFormat(desc.format) && (desc.usage != TextureUsage::Sampled || !desc.initialData || desc.sampleCount != 1)) return "a compressed one is made with its contents, and only sampled";
    if (desc.sampleCount != 1 && desc.sampleCount != 4) return "it has 1 or 4 samples";
    if (desc.sampleCount > 1 && (desc.type != TextureType::Tex2D || desc.mipLevels > 1 || desc.initialData ||
                                 any(desc.usage & (TextureUsage::Sampled | TextureUsage::Storage | TextureUsage::CopySrc | TextureUsage::CopyDst))))
        return "with 4 samples it's one 2D level that is only drawn into";
    switch (desc.type) {
    case TextureType::Tex2D: return desc.layers == 1 ? nullptr : "only an array or a cube has more than one layer";
    case TextureType::Array2D:
        return desc.layers >= 1 && desc.layers <= kMaxTextureLayers ? nullptr : "an array has 1 to 256 layers";
    case TextureType::Cube:
        return desc.layers == 6 && desc.width == desc.height ? nullptr : "a cube has 6 layers, as wide as they're high";
    }
    return "its type is unknown";
}

bool isDepthFormat(Format f) { return f == Format::D32Float || f == Format::D32FloatS8Uint; }

namespace {
std::vector<BackendInfo>& backends() {
    static std::vector<BackendInfo> list;
    return list;
}
} // namespace

void registerBackend(const BackendInfo& info) { backends().push_back(info); }

const std::vector<BackendInfo>& registeredBackends() { return backends(); }

const BackendInfo* findBackend(std::string_view name) {
    if (name.empty())
        if (const char* env = std::getenv("AYANA_RHI"); env && *env) name = env;
    for (const BackendInfo& b : backends())
        if (name.empty() || b.name == name) return &b;
    log::error("No RHI backend named '{}' is registered", name);
    return nullptr;
}

std::unique_ptr<Device> createDevice(const BackendInfo& backend, const DeviceDesc& desc) {
    return backend.factory(desc);
}

std::unique_ptr<Device> createDeviceOrAnother(const BackendInfo& backend, const DeviceDesc& desc) {
    if (auto device = createDevice(backend, desc)) return device;
    for (const BackendInfo& b : backends()) {
        if (&b == &backend || b.surface != backend.surface) continue;
        log::warn("{} can't be used here, so {} is tried", backend.name, b.name);
        if (auto device = createDevice(b, desc)) return device;
    }
    return nullptr;
}

ShaderDesc shaderDesc(const Device& device, const shaders::ShaderCodes& codes, ShaderStage stage, std::string_view entryPoint, std::string_view debugName) {
    const ShaderCodeFormat format = device.info().shaderFormat;
    return {.stage = stage,
            .format = format,
            .code = format == ShaderCodeFormat::SpirV ? codes.spirv : format == ShaderCodeFormat::Dxil ? codes.dxil : codes.metal,
            .entryPoint = entryPoint,
            .debugName = debugName};
}

const char* shaderTarget(const Device& device) {
    const ShaderCodeFormat format = device.info().shaderFormat;
    return format == ShaderCodeFormat::SpirV ? "spirv" : format == ShaderCodeFormat::Dxil ? "dxil" : "metal";
}

} // namespace ayana::rhi
