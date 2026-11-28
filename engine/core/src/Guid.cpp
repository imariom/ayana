#include <ayana/core/Guid.h>

#include <chrono>
#include <random>
#include <thread>

namespace ayana {

namespace {

std::mt19937_64& generator() {
    // One generator per thread: no locking, and seeded from the OS entropy
    // source mixed with the clock and thread id (random_device may be
    // deterministic on some platforms).
    thread_local std::mt19937_64 gen = [] {
        std::random_device rd;
        const u64 a = (static_cast<u64>(rd()) << 32) ^ rd();
        const u64 b = static_cast<u64>(std::chrono::high_resolution_clock::now().time_since_epoch().count());
        const u64 c = std::hash<std::thread::id>{}(std::this_thread::get_id());
        std::seed_seq seq{static_cast<u32>(a), static_cast<u32>(a >> 32), static_cast<u32>(b),
                          static_cast<u32>(b >> 32), static_cast<u32>(c), static_cast<u32>(c >> 32)};
        return std::mt19937_64(seq);
    }();
    return gen;
}

int hexValue(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

} // namespace

Guid Guid::generate() {
    auto& gen = generator();
    Guid g{gen(), gen()};
    // RFC 4122: version 4 (random) and the variant bits.
    g.hi = (g.hi & ~0x000000000000F000ull) | 0x0000000000004000ull;
    g.lo = (g.lo & ~0xC000000000000000ull) | 0x8000000000000000ull;
    return g;
}

std::optional<Guid> Guid::parse(std::string_view text) {
    // Accept 32 hex digits, or the dashed 8-4-4-4-12 form.
    if (text.size() == 36) {
        if (text[8] != '-' || text[13] != '-' || text[18] != '-' || text[23] != '-') return std::nullopt;
    } else if (text.size() != 32) {
        return std::nullopt;
    }
    Guid g;
    int digits = 0;
    for (const char c : text) {
        if (c == '-' && text.size() == 36) continue;
        const int v = hexValue(c);
        if (v < 0) return std::nullopt;
        u64& half = digits < 16 ? g.hi : g.lo;
        half = (half << 4) | static_cast<u64>(v);
        ++digits;
    }
    if (digits != 32) return std::nullopt;
    return g;
}

std::string Guid::toString() const {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string s(32, '0');
    for (int i = 0; i < 16; ++i) {
        s[static_cast<usize>(i)] = kHex[(hi >> (60 - 4 * i)) & 0xF];
        s[static_cast<usize>(16 + i)] = kHex[(lo >> (60 - 4 * i)) & 0xF];
    }
    return s;
}

} // namespace ayana
