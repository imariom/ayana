#include "Icon.h"

#include <ayana/assets/Import.h>
#include <ayana/render/Screenshot.h>

#include <algorithm>
#include <cstring>
#include <format>
#include <utility>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace ayana::packaging {
namespace {

void be32(std::vector<u8>& out, u32 v) {
    for (const int shift : {24, 16, 8, 0}) out.push_back(static_cast<u8>(v >> shift));
}

[[maybe_unused]] void le16(std::vector<u8>& out, u32 v) {
    out.push_back(static_cast<u8>(v));
    out.push_back(static_cast<u8>(v >> 8));
}

[[maybe_unused]] void le32(std::vector<u8>& out, u32 v) {
    le16(out, v & 0xFFFF);
    le16(out, v >> 16);
}

} // namespace

assets::ImageData squareIcon(const assets::ImageData& from) {
    const u32 side = std::max(from.width, from.height);
    if (side == 0) return {};
    const u32 k = side >= 256 ? 1 : (256 + side - 1) / side; // pixel art keeps its pixels
    assets::ImageData out{side * k, side * k, std::vector<u8>(static_cast<usize>(side) * k * side * k * 4)};
    const u32 left = (side - from.width) / 2, top = (side - from.height) / 2;
    for (u32 y = 0; y < out.height; ++y)
        for (u32 x = 0; x < out.width; ++x) {
            const u32 sx = x / k, sy = y / k;
            if (sx < left || sy < top || sx - left >= from.width || sy - top >= from.height) continue; // clear at the sides
            std::memcpy(&out.rgba[(static_cast<usize>(y) * out.width + x) * 4], &from.rgba[(static_cast<usize>(sy - top) * from.width + (sx - left)) * 4], 4);
        }
    return out;
}

std::vector<u8> icnsFile(const assets::ImageData& icon) {
    std::vector<u8> body;
    for (const auto& [type, size] : {std::pair{"icp4", 16u}, {"icp5", 32u}, {"ic07", 128u}, {"ic08", 256u}, {"ic09", 512u}, {"ic10", 1024u}}) {
        if (size > icon.width) continue; // the system enlarges the biggest one
        const std::vector<u8> png = render::encodePng(assets::shrinkImage(icon, size));
        body.insert(body.end(), type, type + 4);
        be32(body, static_cast<u32>(png.size()) + 8);
        body.insert(body.end(), png.begin(), png.end());
    }
    std::vector<u8> out{'i', 'c', 'n', 's'};
    be32(out, static_cast<u32>(body.size()) + 8);
    out.insert(out.end(), body.begin(), body.end());
    return out;
}

std::string setProgramIcon([[maybe_unused]] const std::filesystem::path& exe, [[maybe_unused]] const assets::ImageData& icon) {
#if defined(_WIN32)
    const HANDLE update = BeginUpdateResourceW(exe.c_str(), FALSE);
    if (!update) return std::format("can't open {} for its icon (error {})", exe.string(), GetLastError());
    std::vector<u8> group; // which pictures there are: a GRPICONDIR
    constexpr u32 kSizes[] = {16, 32, 48, 256};
    le16(group, 0);
    le16(group, 1);
    le16(group, static_cast<u32>(std::size(kSizes)));
    bool ok = true;
    u32 id = 1;
    for (const u32 size : kSizes) {
        std::vector<u8> png = render::encodePng(assets::shrinkImage(icon, size));
        group.push_back(static_cast<u8>(size)); // 256 is written as 0
        group.push_back(static_cast<u8>(size));
        group.push_back(0);
        group.push_back(0);
        le16(group, 1);
        le16(group, 32);
        le32(group, static_cast<u32>(png.size()));
        le16(group, id);
        // RT_ICON and RT_GROUP_ICON are 3 and 14.
        ok &= UpdateResourceW(update, MAKEINTRESOURCEW(3), MAKEINTRESOURCEW(id), MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL), png.data(), static_cast<DWORD>(png.size())) != 0;
        ++id;
    }
    ok &= UpdateResourceW(update, MAKEINTRESOURCEW(14), MAKEINTRESOURCEW(1), MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL), group.data(), static_cast<DWORD>(group.size())) != 0;
    if (!EndUpdateResourceW(update, ok ? FALSE : TRUE) || !ok) return std::format("can't give {} its icon (error {})", exe.string(), GetLastError());
#endif
    return {};
}

} // namespace ayana::packaging
