#include "ayana/core/Log.h"
#include "ayana/rhi/Device.h"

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
    case Format::Unknown: return 0;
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
    case Format::RG32Float:
    case Format::D32FloatS8Uint: return 8;
    case Format::RGB32Float: return 12;
    case Format::RGBA32Float: return 16;
    }
    return 0;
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

} // namespace ayana::rhi
