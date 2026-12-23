#pragma once

#include "ayana/rhi/Device.h"

#include <ayana/assets/Image.h>

#include <string>
#include <vector>

namespace ayana::render {

std::vector<u8> encodePng(const assets::ImageData& image); // empty when it can't

// Captures a texture (e.g. the swapchain image) to a PNG file.
//   1. record(): inside the frame, before submit/present
//   2. device.waitIdle()
//   3. writePng()
class ScreenshotCapture {
public:
    void record(rhi::Device& device, rhi::CommandList& cmd, rhi::TextureHandle texture);
    bool pending() const { return m_buffer.valid(); }
    // Converts BGRA/RGBA8 to RGBA and writes the file. Frees the readback buffer.
    bool writePng(rhi::Device& device, const std::string& path);

private:
    rhi::BufferHandle m_buffer;
    u32 m_width = 0, m_height = 0;
    rhi::Format m_format = rhi::Format::Unknown;
};

} // namespace ayana::render
