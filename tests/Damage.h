// Polish phase 6 (D-149): damaging files the way real ones get damaged, for the fragile-input tests. Deterministic for a
// given generator seed.
#pragma once

#include <ayana/core/Types.h>

#include <algorithm>
#include <cctype>
#include <iterator>
#include <random>
#include <string>
#include <vector>

namespace ayana::testing {

// Text: bytes changed, ranges cut, repeated or truncated, stray brackets, quotes and keywords; or, with `numbersOnly`,
// numbers swapped for extremes (NaN, infinity, 1e30, the integer limits), so more versions still parse.
inline std::string mutate(const std::string& in, std::mt19937& rng, bool numbersOnly) {
    std::string s = in;
    const auto pick = [&](usize n) { return n ? std::uniform_int_distribution<usize>(0, n - 1)(rng) : usize{0}; };
    static const char* kTokens[] = {"(", ")", "{", "}", "[", "]", "\"", "@", "#", "entity", "-", "1e999", "-1e999",
                                    "nan", "inf", "-0", "99999999999999999999", "2147483648", "-2147483649", "\n",
                                    "parent 00000000000000000000000000000000", "\\"};
    static const char* kNumbers[] = {"0", "-1", "1e9", "-1e9", "nan", "inf", "-inf", "1e-40", "2147483647",
                                     "-2147483648", "4294967295", "1e30"};
    const int edits = numbersOnly ? 6 : 1 + static_cast<int>(pick(4));
    for (int e = 0; e < edits && !s.empty(); ++e) {
        switch (numbersOnly ? 6 : pick(7)) {
        case 0: s[pick(s.size())] = static_cast<char>(pick(256)); break;
        case 1: { const usize at = pick(s.size()); s.erase(at, std::min<usize>(pick(200) + 1, s.size() - at)); break; }
        case 2: { const usize at = pick(s.size()), n = std::min<usize>(pick(400) + 1, s.size() - at); s.insert(pick(s.size()), s.substr(at, n)); break; }
        case 3: s.insert(pick(s.size()), kTokens[pick(std::size(kTokens))]); break;
        case 4: s.resize(pick(s.size())); break;
        default: { // a number swapped for an extreme
            for (int tries = 0; tries < 50; ++tries) {
                const usize at = pick(s.size());
                if ((s[at] >= '0' && s[at] <= '9') && (at == 0 || s[at - 1] == ' ' || s[at - 1] == '(')) {
                    usize end = at;
                    while (end < s.size() && (std::isdigit(static_cast<unsigned char>(s[end])) || s[end] == '.' || s[end] == 'e' || s[end] == '-')) ++end;
                    s.replace(at, end - at, kNumbers[pick(std::size(kNumbers))]);
                    break;
                }
            }
        }
        }
    }
    return s;
}

// Damage a binary file the ways real ones get damaged (cut short, bits flipped) and the ways that break readers (size
// and offset fields set to extremes).
inline std::vector<u8> mutateBytes(const std::vector<u8>& in, std::mt19937& rng) {
    std::vector<u8> s = in;
    const auto pick = [&](usize n) { return n ? std::uniform_int_distribution<usize>(0, n - 1)(rng) : usize{0}; };
    static const u32 kWords[] = {0, 1, 0x7FFFFFFF, 0x80000000, 0xFFFFFFFF, 0xFFFF, 0x10000, 0xFFFFFFF0};
    const int edits = 1 + static_cast<int>(pick(6));
    for (int e = 0; e < edits && s.size() > 4; ++e) {
        switch (pick(6)) {
        case 0: s[pick(s.size())] ^= static_cast<u8>(1u << pick(8)); break;
        case 1: s[pick(s.size())] = static_cast<u8>(pick(256)); break;
        case 2: s.resize(pick(s.size())); break;
        case 3: { const usize at = pick(s.size()); s.erase(s.begin() + static_cast<std::ptrdiff_t>(at), s.begin() + static_cast<std::ptrdiff_t>(std::min(s.size(), at + pick(64) + 1))); break; }
        default: { // a 16- or 32-bit field, either byte order, set to an extreme
            const usize at = pick(s.size() - 4);
            const u32 w = kWords[pick(std::size(kWords))];
            const bool big = pick(2) == 0, wide = pick(2) == 0;
            for (usize b = 0; b < (wide ? 4u : 2u); ++b)
                s[at + b] = static_cast<u8>(w >> (8 * (big ? (wide ? 3 - b : 1 - b) : b)));
        }
        }
    }
    return s;
}

} // namespace ayana::testing
