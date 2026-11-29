#pragma once

#include "ayana/core/Types.h"

#include <cctype>
#include <optional>
#include <string_view>
#include <vector>

namespace ayana {

// Fuzzy subsequence match for search boxes (the command palette, D-039): every
// character of `pattern` must appear in `text` in order (case-insensitive;
// spaces in the pattern are ignored). Returns a score (higher is better) or
// nullopt, and the matched character positions for highlighting.
//
// Scoring favours what people type: a prefix match, matches at word starts
// ("pc" -> "Player Camera"), consecutive runs, and shorter texts.
inline std::optional<int> fuzzyMatch(std::string_view pattern, std::string_view text,
                                     std::vector<usize>* positions = nullptr) {
    auto lower = [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); };
    auto wordStart = [&](usize i) {
        if (i == 0) return true;
        const char prev = text[i - 1], cur = text[i];
        if (prev == ' ' || prev == '_' || prev == '-' || prev == '/' || prev == '.' || prev == '(') return true;
        return std::islower(static_cast<unsigned char>(prev)) && std::isupper(static_cast<unsigned char>(cur));
    };
    if (positions) positions->clear();
    int score = 0;
    usize t = 0;
    usize last = static_cast<usize>(-1);
    bool any = false;
    for (const char pc : pattern) {
        if (pc == ' ') continue;
        const char p = lower(pc);
        // Prefer the next occurrence at a word start; otherwise the next occurrence.
        usize found = text.size(), firstAny = text.size();
        for (usize i = t; i < text.size(); ++i) {
            if (lower(text[i]) != p) continue;
            if (firstAny == text.size()) firstAny = i;
            if (wordStart(i) && !(last != static_cast<usize>(-1) && i == last + 1)) {
                found = i;
                break;
            }
            if (last != static_cast<usize>(-1) && i == last + 1) { // continuing a run beats a later word start
                found = i;
                break;
            }
        }
        if (found == text.size()) found = firstAny;
        if (found == text.size()) return std::nullopt;
        int s = 1;
        if (found == 0) s += 12;                                              // prefix
        else if (wordStart(found)) s += 8;                                    // word start
        if (last != static_cast<usize>(-1) && found == last + 1) s += 6;      // consecutive
        if (last != static_cast<usize>(-1)) s -= static_cast<int>(std::min<usize>(found - last - 1, 5)); // gaps
        if (text[found] == pc) s += 1;                                        // same case
        score += s;
        if (positions) positions->push_back(found);
        last = found;
        t = found + 1;
        any = true;
    }
    if (!any) return 0; // empty pattern: everything matches
    return score - static_cast<int>(std::min<usize>(text.size(), 40) / 4); // shorter texts first
}

} // namespace ayana
