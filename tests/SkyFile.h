#pragma once

// A Radiance .hdr file for tests: `look` gives the color in each direction.
#include <ayana/assets/Sky.h>

#include <algorithm>
#include <cmath>
#include <string>

inline std::string hdrFile(ayana::u32 width, auto&& look) {
    using namespace ayana;
    const u32 height = width / 2;
    std::string out = "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y " + std::to_string(height) + " +X " + std::to_string(width) + "\n";
    for (u32 y = 0; y < height; ++y)
        for (u32 x = 0; x < width; ++x) {
            const float turn = ((static_cast<float>(x) + 0.5f) / static_cast<float>(width) - 0.5f) * math::kTwoPi, down = (static_cast<float>(y) + 0.5f) / static_cast<float>(height) * math::kPi;
            const math::vec3 c = look(math::vec3{std::sin(turn) * std::sin(down), std::cos(down), -std::cos(turn) * std::sin(down)});
            const float most = std::max({c.x, c.y, c.z});
            int e = 0;
            const float scale = most > 1e-30f ? std::frexp(most, &e) * 256.0f / most : 0.0f;
            for (const float v : {c.x, c.y, c.z}) out += static_cast<char>(static_cast<u8>(v * scale));
            out += static_cast<char>(static_cast<u8>(most > 1e-30f ? e + 128 : 0));
        }
    return out;
}
