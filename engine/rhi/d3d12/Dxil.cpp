#include "Dxil.h"

#include <algorithm>
#include <cstring>

namespace ayana::rhi::d3d12 {

namespace {

// Reads 32-bit numbers, and remembers when one was outside.
struct Reader {
    std::span<const u8> bytes;
    bool ok = true;
    u32 at(usize offset) {
        if (offset > bytes.size() || bytes.size() - offset < 4) {
            ok = false;
            return 0;
        }
        u32 v = 0;
        std::memcpy(&v, bytes.data() + offset, 4);
        return v;
    }
    std::span<const u8> part(usize offset, usize size) {
        if (offset > bytes.size() || bytes.size() - offset < size) {
            ok = false;
            return {};
        }
        return bytes.subspan(offset, size);
    }
};

constexpr u32 fourCC(const char (&s)[5]) {
    return static_cast<u32>(static_cast<u8>(s[0])) | static_cast<u32>(static_cast<u8>(s[1])) << 8 | static_cast<u32>(static_cast<u8>(s[2])) << 16 |
           static_cast<u32>(static_cast<u8>(s[3])) << 24;
}

std::string textAt(std::span<const u8> bytes, usize offset) {
    if (offset >= bytes.size()) return {};
    const auto rest = bytes.subspan(offset);
    return {rest.begin(), std::ranges::find(rest, u8{0})};
}

} // namespace

std::span<const u8> findEntry(std::span<const u8> pack, std::string_view entry) {
    Reader r{pack};
    if (r.at(0) != fourCC("AYDX") || entry.size() >= kDxilNameBytes) return {};
    const u32 count = r.at(4);
    for (u32 i = 0; i < count && r.ok; ++i) {
        const usize head = 8 + usize{i} * (kDxilNameBytes + 8);
        const auto name = r.part(head, kDxilNameBytes);
        if (!r.ok || textAt(name, 0) != entry) continue;
        const auto code = r.part(r.at(head + kDxilNameBytes), r.at(head + kDxilNameBytes + 4));
        return r.ok ? code : std::span<const u8>{};
    }
    return {};
}

std::optional<DxilInfo> inspect(std::span<const u8> container) {
    // "DXBC", a 16 byte digest, the version, the size, how many parts, and where each is: its name, size and content.
    Reader r{container};
    if (r.at(0) != fourCC("DXBC")) return std::nullopt;
    const u32 parts = r.at(28);
    DxilInfo info;
    for (u32 i = 0; i < parts && r.ok; ++i) {
        const u32 start = r.at(32 + usize{i} * 4), name = r.at(start);
        Reader p{r.part(usize{start} + 8, r.at(usize{start} + 4))};
        if (!r.ok) break;
        if (name == fourCC("ISG1")) { // the input signature
            constexpr usize kElement = 32;
            const u32 count = p.at(0), first = p.at(4);
            for (u32 e = 0; e < count && p.ok; ++e) {
                const usize at = first + usize{e} * kElement;
                DxilInput in{.semantic = textAt(p.bytes, p.at(at + 4)), .index = p.at(at + 8), .row = p.at(at + 20)};
                if (p.ok && p.at(at + 12) == 0 && !in.semantic.starts_with("SV_")) info.inputs.push_back(std::move(in));
            }
        } else if (name == fourCC("PSV0")) { // what the pipeline has to know: a block of a size it gives, then the resources
            const usize table = 4 + usize{p.at(0)};
            const u32 count = p.at(table);
            const u32 size = count > 0 ? p.at(table + 4) : 0;
            for (u32 e = 0; e < count && p.ok; ++e) {
                const usize at = table + 8 + usize{e} * size;
                const u32 type = p.at(at), low = p.at(at + 8);
                if (!p.ok) break;
                if (type == 1) info.resources.push_back({DxilRegister::Sampler, low});
                else if (type == 2) info.resources.push_back({DxilRegister::Constant, low});
                else if (type >= 3 && type <= 5) info.resources.push_back({DxilRegister::Texture, low});
                else if (type >= 6 && type <= 9) info.resources.push_back({DxilRegister::Write, low});
            }
        }
        if (!p.ok) return std::nullopt;
    }
    if (!r.ok) return std::nullopt;
    std::ranges::sort(info.inputs, {}, &DxilInput::row);
    return info;
}

} // namespace ayana::rhi::d3d12
