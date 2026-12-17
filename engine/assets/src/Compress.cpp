#include "ayana/assets/Compress.h"

#include "ayana/core/Profile.h"

#include <bc7decomp.h>
#include <bc7enc.h>
#include <rgbcx.h>

#include <algorithm>
#include <cstring>
#include <mutex>

namespace ayana::assets {

const char* toString(TextureQuality q) {
    switch (q) {
    case TextureQuality::Normal: return "normal";
    case TextureQuality::Fast: return "fast";
    case TextureQuality::Best: return "best";
    case TextureQuality::Uncompressed: return "off";
    }
    return "normal";
}

TextureQuality textureQuality(std::string_view text) {
    for (const TextureQuality q : {TextureQuality::Fast, TextureQuality::Best, TextureQuality::Uncompressed})
        if (text == toString(q)) return q;
    return TextureQuality::Normal;
}

PackedTexture compressTexture(std::span<const u8> chain, u32 width, u32 height, TextureUse use, TextureQuality quality) {
    AYANA_PROFILE_SCOPE("Compress a texture");
    PackedTexture out{.width = width, .height = height};
    if (quality == TextureQuality::Uncompressed) {
        out.bytes.assign(chain.begin(), chain.end());
        return out;
    }
    static std::once_flag once; // both keep tables of their own
    std::call_once(once, [] {
        bc7enc_compress_block_init();
        rgbcx::init();
    });
    bc7enc_compress_block_params params;
    bc7enc_compress_block_params_init(&params);
    if (use == TextureUse::Color) bc7enc_compress_block_params_init_perceptual_weights(&params);
    else bc7enc_compress_block_params_init_linear_weights(&params);
    params.m_max_partitions = quality == TextureQuality::Fast ? 0 : quality == TextureQuality::Best ? BC7ENC_MAX_PARTITIONS : 16;
    params.m_uber_level = quality == TextureQuality::Best ? 4 : quality == TextureQuality::Fast ? 0 : 1;
    out.packing = use == TextureUse::Normal ? TexturePacking::Bc5 : TexturePacking::Bc7;
    const u8* level = chain.data();
    for (u32 w = width, h = height;; w = std::max(1u, w / 2), h = std::max(1u, h / 2)) {
        for (u32 by = 0; by < h; by += 4)
            for (u32 bx = 0; bx < w; bx += 4) {
                u8 pixels[16 * 4]; // the last column and row again, past the edge
                for (u32 y = 0; y < 4; ++y)
                    for (u32 x = 0; x < 4; ++x) std::memcpy(&pixels[(y * 4 + x) * 4], level + (usize{std::min(by + y, h - 1)} * w + std::min(bx + x, w - 1)) * 4, 4);
                const usize at = out.bytes.size();
                out.bytes.resize(at + 16);
                if (use != TextureUse::Normal) bc7enc_compress_block(&out.bytes[at], pixels, &params);
                else if (quality == TextureQuality::Fast) rgbcx::encode_bc5(&out.bytes[at], pixels);
                else rgbcx::encode_bc5_hq(&out.bytes[at], pixels, 0, 1, 4, quality == TextureQuality::Best ? 5 : 2);
            }
        level += usize{w} * h * 4;
        if (w == 1 && h == 1) break;
    }
    return out;
}

std::vector<u8> decompressTexture(std::span<const u8> blocks, u32 width, u32 height, TexturePacking packing) {
    const usize across = (width + 3) / 4, down = (height + 3) / 4;
    if (packing == TexturePacking::Rgba8 || blocks.size() < across * down * 16) return {};
    std::vector<u8> out(usize{width} * height * 4, 255);
    for (usize b = 0; b < across * down; ++b) {
        u8 pixels[16 * 4];
        std::memset(pixels, 0, sizeof(pixels));
        if (packing == TexturePacking::Bc5) rgbcx::unpack_bc5(&blocks[b * 16], pixels);
        else if (bc7decomp::color_rgba c[16]; bc7decomp::unpack_bc7(&blocks[b * 16], c)) std::memcpy(pixels, c, sizeof(pixels));
        for (usize i = 0; i < 16; ++i) {
            const usize x = (b % across) * 4 + i % 4, y = (b / across) * 4 + i / 4;
            if (x < width && y < height) std::memcpy(&out[(y * width + x) * 4], &pixels[i * 4], 4);
        }
    }
    return out;
}

} // namespace ayana::assets
