#include "ayana/render/Screenshot.h"

#include "ayana/core/Log.h"

#include <utility>
#include <vector>

#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#endif
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO_FILE_BOUNDS_CHECK
#include <stb_image_write.h>
#if defined(__clang__)
#pragma clang diagnostic pop
#endif

namespace ayana::render {

void ScreenshotCapture::record(rhi::Device& device, rhi::CommandList& cmd, rhi::TextureHandle texture) {
    const rhi::TextureDesc* td = device.textureDesc(texture);
    if (!td) return;
    m_width = td->width;
    m_height = td->height;
    m_format = td->format;
    const u64 size = u64{m_width} * m_height * rhi::formatBytesPerPixel(m_format);
    m_buffer = device.createBuffer({.size = size,
                                    .usage = rhi::BufferUsage::CopyDst,
                                    .memory = rhi::MemoryType::Readback,
                                    .debugName = "ScreenshotReadback"});
    const rhi::TextureBarrier b[] = {{texture, rhi::ResourceState::RenderTarget, rhi::ResourceState::CopySrc}};
    cmd.barrier(b);
    cmd.copyTextureToBuffer(texture, m_buffer, 0);
}

assets::ImageData neutralLook(u32 size) {
    assets::ImageData image{size * size, size, {}};
    image.rgba.reserve(usize{size} * size * size * 4);
    const auto part = [size](u32 k) { return static_cast<u8>((k * 255 + (size - 1) / 2) / (size - 1)); };
    for (u32 g = 0; g < size; ++g)
        for (u32 b = 0; b < size; ++b)
            for (u32 r = 0; r < size; ++r) image.rgba.insert(image.rgba.end(), {part(r), part(g), part(b), 255});
    return image;
}

bool ScreenshotCapture::writePng(rhi::Device& device, const std::string& path) {
    if (!m_buffer) return false;
    const auto* src = static_cast<const u8*>(device.mappedPointer(m_buffer));
    const bool bgra = m_format == rhi::Format::BGRA8Unorm || m_format == rhi::Format::BGRA8UnormSrgb;
    const bool rgba = m_format == rhi::Format::RGBA8Unorm || m_format == rhi::Format::RGBA8UnormSrgb;
    bool ok = false;
    if (src && (bgra || rgba)) {
        std::vector<u8> pixels(src, src + usize{m_width} * m_height * 4);
        for (usize i = 0; i < pixels.size(); i += 4) {
            if (bgra) std::swap(pixels[i], pixels[i + 2]);
            pixels[i + 3] = 255;
        }
        ok = stbi_write_png(path.c_str(), static_cast<int>(m_width), static_cast<int>(m_height), 4, pixels.data(),
                            static_cast<int>(m_width * 4)) != 0;
    }
    if (ok) log::info("Screenshot saved to {} ({}x{})", path, m_width, m_height);
    else log::error("Screenshot failed: {}", path);
    device.destroy(m_buffer);
    m_buffer = {};
    return ok;
}

std::vector<u8> encodePng(const assets::ImageData& image) {
    std::vector<u8> out;
    const auto append = [](void* to, void* data, int size) {
        auto& bytes = *static_cast<std::vector<u8>*>(to);
        bytes.insert(bytes.end(), static_cast<u8*>(data), static_cast<u8*>(data) + size);
    };
    if (image.width == 0 || image.height == 0) return out;
    stbi_write_png_to_func(append, &out, static_cast<int>(image.width), static_cast<int>(image.height), 4, image.rgba.data(), static_cast<int>(image.width * 4));
    return out;
}

} // namespace ayana::render
