#pragma once

#include <ayana/core/Types.h>

#include <array>
#include <vector>

namespace ayana::packaging {

// The sum a .zip keeps of each file.
inline u32 crcOf(const std::vector<u8>& bytes) {
    static const std::array<u32, 256> table = [] {
        std::array<u32, 256> t{};
        for (u32 i = 0; i < 256; ++i) {
            u32 c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
        return t;
    }();
    u32 crc = 0xFFFFFFFFu;
    for (const u8 b : bytes) crc = table[(crc ^ b) & 0xFF] ^ (crc >> 8);
    return ~crc;
}

} // namespace ayana::packaging
