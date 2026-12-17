#pragma once

// Textures of 3D materials, compressed for the GPU (TODO 3.5, D-266): BC7 for colors and data, BC5 for normal maps, a byte for each pixel instead
// of four.

#include "ayana/core/Types.h"

#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ayana::assets {

enum class TextureUse : u8 { Color, Data, Normal };               // sRGB; numbers; directions, of which red and green are kept
enum class TexturePacking : u8 { Rgba8, Bc7, Bc5 };               // how a texture's bytes lie
enum class TextureQuality : u8 { Normal, Fast, Best, Uncompressed }; // how long to look for a close match

const char* toString(TextureQuality q);                // "normal", "fast", "best", "off"
TextureQuality textureQuality(std::string_view text);  // Normal for anything else

// A material's texture, ready for the GPU: every mip level, one after the other.
struct PackedTexture {
    u32 width = 0, height = 0;
    TexturePacking packing = TexturePacking::Rgba8;
    std::vector<u8> bytes;
    std::string kept; // the file in the import cache that it's in, relative to it; empty: none
};

// `chain`: an image and its smaller versions, as mipChain makes it. Any thread may call it.
PackedTexture compressTexture(std::span<const u8> chain, u32 width, u32 height, TextureUse use, TextureQuality quality);

// What blocks show, as RGBA: to see how close they come. Empty when they aren't blocks of this packing.
std::vector<u8> decompressTexture(std::span<const u8> blocks, u32 width, u32 height, TexturePacking packing);

} // namespace ayana::assets
