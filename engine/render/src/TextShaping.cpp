// Text that isn't one glyph for each character from left to right (D-441): Arabic and Hebrew, whose lines run the other way, scripts whose letters join, stack or
// change places, accents that are characters of their own, and text whose characters come from more than one font. SheenBidi says which way each part runs
// (Unicode's bidirectional algorithm), HarfBuzz which glyphs it becomes and where they sit. Everything else is laid out in Font.cpp, as it was before.

#include "TextShaping.h"

#include <SheenBidi/SheenBidi.h>
#include <hb-ot.h>
#include <hb.h>

#include <algorithm>
#include <memory>

namespace ayana::render {

namespace {

struct Free {
    void operator()(hb_buffer_t* b) const { hb_buffer_destroy(b); }
    void operator()(const _SBAlgorithm* a) const { SBAlgorithmRelease(a); }
    void operator()(const _SBParagraph* p) const { SBParagraphRelease(p); }
    void operator()(const _SBLine* l) const { SBLineRelease(l); }
};
template <typename T>
using Owned = std::unique_ptr<T, Free>;

hb_unicode_general_category_t category(u32 c) { return hb_unicode_general_category(hb_unicode_funcs_get_default(), c); }

} // namespace

namespace {
bool attached(u32 c) {
    switch (category(c)) {
    case HB_UNICODE_GENERAL_CATEGORY_NON_SPACING_MARK:
    case HB_UNICODE_GENERAL_CATEGORY_SPACING_MARK:
    case HB_UNICODE_GENERAL_CATEGORY_ENCLOSING_MARK: return true;
    case HB_UNICODE_GENERAL_CATEGORY_FORMAT: return c == 0x200C || c == 0x200D || (c >= 0xE0020 && c <= 0xE007F);
    case HB_UNICODE_GENERAL_CATEGORY_MODIFIER_SYMBOL: return c >= 0x1F3FB && c <= 0x1F3FF; // skin tones
    default: return false;
    }
}

template <typename T>
bool joins(std::span<const T> text, usize i) {
    if (i == 0 || i >= text.size()) return false;
    const u32 c = text[i];
    if (attached(c)) return true;
    if (text[i - 1] == 0x200D) return c >= 0x2190 && hb_unicode_script(hb_unicode_funcs_get_default(), c) == HB_SCRIPT_COMMON; // an emoji joined to another; not letters
    const auto letter = [](u32 l) { return l >= 0x1F1E6 && l <= 0x1F1FF; }; // of a country's code: two make its flag
    if (!letter(c)) return false;
    usize before = 0;
    while (before < i && letter(text[i - 1 - before])) ++before;
    return before % 2 == 1;
}
} // namespace

bool joinsPrevious(std::span<const char32_t> text, usize i) { return joins(text, i); }
bool joinsPrevious(std::span<const u32> text, usize i) { return joins(text, i); }

namespace {

// Letters of these are one stroke: room between them would tear it.
bool cursive(hb_script_t s) {
    return s == HB_SCRIPT_ARABIC || s == HB_SCRIPT_SYRIAC || s == HB_SCRIPT_MONGOLIAN || s == HB_SCRIPT_NKO || s == HB_SCRIPT_MANDAIC || s == HB_SCRIPT_ADLAM ||
           s == HB_SCRIPT_DEVANAGARI || s == HB_SCRIPT_BENGALI || s == HB_SCRIPT_GURMUKHI;
}

struct Shaper {
    std::span<const Font* const> fonts;
    const TextStyle& style;
    float px;
    std::vector<u32> text;
    std::vector<bool> tabs;
    std::vector<u32> font;           // of each character
    std::vector<hb_script_t> script; // the same
    Owned<hb_buffer_t> buffer{hb_buffer_create()};

    // What characters shaped together became, from left to right.
    struct Glyph {
        u32 glyph, index; // and the first character it stands for
        math::vec2 at;    // from the piece's start, y down
    };
    struct Cluster {
        u32 first;
        float left, right;
    };
    struct Piece {
        std::vector<Glyph> glyphs;
        std::vector<Cluster> clusters;
        float width = 0;
    };

    bool space(usize i) const { return text[i] == U' '; }

    void describe() {
        const usize n = text.size();
        font.assign(n, 0);
        script.assign(n, HB_SCRIPT_COMMON);
        for (usize i = 0; i < n; ++i) {
            const u32 c = text[i];
            const u32 before = i ? font[i - 1] : 0;
            // A space goes with the word before it, but not with an emoji: theirs are wide.
            if (i && (attached(c) || (space(i) && fonts[before]->glyphIndex(c) && !fonts[before]->colored()))) {
                font[i] = before;
            } else {
                // U+FE0F after a character asks for it as an emoji, and U+FE0E as text.
                const u32 look = i + 1 < n ? text[i + 1] : 0;
                bool found = false;
                for (const bool any : {false, true})
                    for (u32 f = 0; !found && f < fonts.size(); ++f)
                        if (fonts[f]->glyphIndex(c) && (any || (look != 0xFE0F && look != 0xFE0E) || fonts[f]->colored() == (look == 0xFE0F))) {
                            font[i] = f;
                            found = true;
                        }
            }
            script[i] = hb_unicode_script(hb_unicode_funcs_get_default(), c);
        }
        // Spaces, digits and signs go with what's before them, or with what comes first.
        hb_script_t now = HB_SCRIPT_COMMON;
        const auto real = [](hb_script_t s) { return s != HB_SCRIPT_COMMON && s != HB_SCRIPT_INHERITED && s != HB_SCRIPT_UNKNOWN; };
        for (usize i = 0; i < n && !real(now); ++i) now = script[i];
        if (!real(now)) now = HB_SCRIPT_LATIN;
        for (hb_script_t& s : script) {
            if (real(s)) now = s;
            else s = now;
        }
    }

    Piece shape(usize first, usize count, bool rtl) {
        Piece out;
        hb_buffer_t* b = buffer.get();
        hb_buffer_clear_contents(b);
        hb_buffer_add_codepoints(b, text.data(), static_cast<int>(text.size()), static_cast<unsigned>(first), static_cast<int>(count));
        hb_buffer_set_direction(b, rtl ? HB_DIRECTION_RTL : HB_DIRECTION_LTR);
        hb_buffer_set_script(b, script[first]);
        const Font& f = *fonts[font[first]];
        hb_font_t* shaper = f.shaper();
        hb_shape(shaper, b, nullptr, 0);
        int unitsX = 1, unitsY = 1;
        hb_font_get_scale(shaper, &unitsX, &unitsY);
        const float k = px / static_cast<float>(std::max(1, unitsX));
        unsigned n = 0;
        const hb_glyph_info_t* info = hb_buffer_get_glyph_infos(b, &n);
        const hb_glyph_position_t* pos = hb_buffer_get_glyph_positions(b, &n);
        const float between = cursive(script[first]) ? 0.0f : style.letterSpacing;
        float pen = 0.0f;
        for (unsigned i = 0; i < n; ++i) {
            const u32 index = info[i].cluster;
            if (out.clusters.empty() || out.clusters.back().first != index) out.clusters.push_back({index, pen, pen});
            out.glyphs.push_back({info[i].codepoint, index, {pen + static_cast<float>(pos[i].x_offset) * k, -static_cast<float>(pos[i].y_offset) * k}});
            pen += static_cast<float>(pos[i].x_advance) * k * (tabs[index] ? 4.0f : 1.0f);
            if (i + 1 == n || info[i + 1].cluster != index) pen += between;
            out.clusters.back().right = pen;
        }
        out.width = pen;
        std::sort(out.clusters.begin(), out.clusters.end(), [](const Cluster& l, const Cluster& r) { return l.first < r.first; });
        return out;
    }

    // The parts of one direction that have one font and one script, in the text's order.
    template <typename F>
    void pieces(usize first, usize count, F each) const {
        for (usize i = first; i < first + count;) {
            usize end = i + 1;
            while (end < first + count && font[end] == font[i] && script[end] == script[i]) ++end;
            each(i, end - i);
            i = end;
        }
    }
};

} // namespace

TextLayout shapeText(std::span<const Font* const> fonts, std::string_view utf8, const TextStyle& style, math::vec2 box) {
    TextLayout out;
    const float px = std::max(1.0f, style.size);
    Shaper s{.fonts = fonts, .style = style, .px = px, .text = {}, .tabs = {}, .font = {}, .script = {}};
    for (usize i = 0; i < utf8.size();) {
        const char32_t c = nextCodepoint(utf8, i);
        s.tabs.push_back(c == U'\t');
        s.text.push_back(c == U'\t' ? U' ' : c == U'\r' ? char32_t{0x200B} : c); // a '\r' takes no room
    }
    s.describe();
    const usize n = s.text.size();
    out.cells.assign(n, {});
    out.carets.assign(n + 1, {});

    float ascent = 0.0f, descent = 0.0f, lineBox = 0.0f; // the tallest font's, so that no line runs into the next
    for (const Font* f : fonts) {
        const Font::VMetrics vm = f->vmetrics(px);
        ascent = std::max(ascent, vm.ascent);
        descent = std::min(descent, vm.descent);
        lineBox = std::max(lineBox, vm.lineHeight());
    }
    const float lineHeight = lineBox * std::max(0.1f, style.lineSpacing);
    const float limit = style.wrap && box.x > 0.0f ? box.x : 0.0f;
    const SBLevel base = style.direction == TextDirection::Auto ? SBLevelDefaultLTR : style.direction == TextDirection::RightToLeft ? 1 : 0;

    struct LineInfo {
        float left = 0, right = 0; // of what's seen, from the line's start
        bool rtl = false;
        usize first = 0, count = 0; // characters
    };
    std::vector<LineInfo> lines;
    bool rtl = style.direction == TextDirection::RightToLeft;

    const SBCodepointSequence sequence{SBStringEncodingUTF32, s.text.data(), n};
    const Owned<const _SBAlgorithm> algorithm{n ? SBAlgorithmCreate(&sequence) : nullptr};
    std::vector<float> widths(n, 0.0f);
    std::vector<bool> starts(n, false);
    bool endsWithBreak = n == 0;
    for (usize at = 0; algorithm && at < n;) {
        SBUInteger length = 0, separator = 0;
        SBAlgorithmGetParagraphBoundary(algorithm.get(), at, n - at, &length, &separator);
        if (length == 0) break;
        const Owned<const _SBParagraph> paragraph{SBAlgorithmCreateParagraph(algorithm.get(), at, length, base)};
        if (!paragraph) break;
        rtl = SBParagraphGetBaseLevel(paragraph.get()) % 2 == 1;
        const usize count = length > separator ? length - separator : 0; // without its line break
        endsWithBreak = separator > 0;

        const auto placeLine = [&](usize first, usize many) {
            LineInfo info{.rtl = rtl, .first = first, .count = many};
            TextLayout::Line line;
            line.first = out.glyphs.size();
            float pen = 0.0f;
            const Owned<const _SBLine> sorted{many ? SBParagraphCreateLine(paragraph.get(), first, many) : nullptr};
            const SBRun* runs = sorted ? SBLineGetRunsPtr(sorted.get()) : nullptr;
            const usize runCount = sorted ? SBLineGetRunCount(sorted.get()) : 0;
            for (usize r = 0; r < runCount; ++r) {
                const bool back = runs[r].level % 2 == 1;
                std::vector<std::pair<usize, usize>> parts;
                s.pieces(runs[r].offset, runs[r].length, [&](usize i, usize c) { parts.emplace_back(i, c); });
                if (back) std::reverse(parts.begin(), parts.end());
                for (const auto& [i, c] : parts) {
                    const Shaper::Piece piece = s.shape(i, c, back);
                    for (const Shaper::Glyph& g : piece.glyphs)
                        if (!s.space(g.index)) out.glyphs.push_back({g.glyph, static_cast<char32_t>(s.text[g.index]), {pen + g.at.x, g.at.y}, s.font[i]});
                    // Characters that became one glyph share its width evenly; accents have none of their own.
                    for (usize k = 0; k < piece.clusters.size(); ++k) {
                        const Shaper::Cluster& cl = piece.clusters[k];
                        const usize end = k + 1 < piece.clusters.size() ? piece.clusters[k + 1].first : i + c;
                        usize shares = 1;
                        for (usize ch = cl.first + 1; ch < end; ++ch) shares += joinsPrevious(std::span<const u32>(s.text), ch) ? 0 : 1;
                        const float step = (cl.right - cl.left) / static_cast<float>(shares) * (back ? -1.0f : 1.0f);
                        float from = pen + (back ? cl.right : cl.left);
                        for (usize ch = cl.first; ch < end; ++ch) {
                            const bool joined = ch > first && joinsPrevious(std::span<const u32>(s.text), ch);
                            const float to = joined ? from : from + step;
                            out.cells[ch] = {std::min(from, to), std::max(from, to), static_cast<u32>(lines.size()), back, joined};
                            from = to;
                        }
                    }
                    pen += piece.width;
                }
            }
            line.count = out.glyphs.size() - line.first;
            usize seen = many;
            while (seen > 0 && s.space(first + seen - 1)) --seen; // spaces at the end of a line don't count
            bool any = false;
            for (usize i = first; i < first + seen; ++i) {
                info.left = any ? std::min(info.left, out.cells[i].left) : out.cells[i].left;
                info.right = any ? std::max(info.right, out.cells[i].right) : out.cells[i].right;
                any = true;
            }
            line.width = info.right - info.left;
            lines.push_back(info);
            out.lines.push_back(line);
        };

        if (limit <= 0.0f || count == 0) {
            placeLine(at, count);
        } else {
            // How wide each group of characters is, shaped as if the paragraph were one line.
            const SBLevel* levels = SBParagraphGetLevelsPtr(paragraph.get());
            for (usize i = at; i < at + count;) {
                usize end = i + 1;
                while (end < at + count && levels[end - at] == levels[i - at]) ++end;
                s.pieces(i, end - i, [&](usize first, usize many) {
                    for (const Shaper::Cluster& cl : s.shape(first, many, levels[first - at] % 2 == 1).clusters) {
                        widths[cl.first] = cl.right - cl.left;
                        starts[cl.first] = true;
                    }
                });
                i = end;
            }
            usize first = at, after = at; // the line, and where the last word on it began
            float width = 0.0f;
            for (usize i = at; i < at + count; ++i) {
                if (!starts[i]) continue;
                if (!s.space(i) && i > first && width + widths[i] > limit + 0.01f) {
                    const usize cut = after > first ? after : i; // before the word, or in it if it's longer than the line
                    placeLine(first, cut - first);
                    first = after = cut;
                    width = 0.0f;
                    for (usize k = cut; k < i; ++k) width += starts[k] ? widths[k] : 0.0f;
                }
                width += widths[i];
                if (s.space(i) || s.text[i] == 0x200B) after = i + 1; // U+200B: a line may end here
            }
            placeLine(first, at + count - first);
        }
        for (usize i = at + count; i < at + length; ++i) out.cells[i] = {0.0f, 0.0f, static_cast<u32>(lines.size() - 1), rtl, false}; // the break itself: placed below
        at += length;
    }
    if (endsWithBreak) {
        lines.push_back({.rtl = rtl, .first = n});
        out.lines.push_back({.first = out.glyphs.size()});
    }

    float widest = 0.0f;
    for (const TextLayout::Line& l : out.lines) widest = std::max(widest, l.width);
    const float room = box.x > 0.0f ? box.x : widest;
    out.size = {widest, lineHeight * static_cast<float>(out.lines.size())};
    float top = 0.0f;
    if (box.y > 0.0f && style.valign == TextVAlign::Middle) top = (box.y - out.size.y) * 0.5f;
    if (box.y > 0.0f && style.valign == TextVAlign::Bottom) top = box.y - out.size.y;
    const float firstBaseline = top + (lineHeight - (ascent - descent)) * 0.5f + ascent;
    for (usize l = 0; l < lines.size(); ++l) {
        TextLayout::Line& line = out.lines[l];
        const LineInfo& info = lines[l];
        line.rtl = info.rtl;
        line.baseline = firstBaseline + lineHeight * static_cast<float>(l);
        // Left is where reading begins, and so the right side here; Right is where it ends.
        const TextAlign align = !info.rtl || style.align == TextAlign::Center ? style.align : style.align == TextAlign::Left ? TextAlign::Right : TextAlign::Left;
        const float x0 = (align == TextAlign::Center ? (room - line.width) * 0.5f : align == TextAlign::Right ? room - line.width : 0.0f) - info.left;
        for (usize g = line.first; g < line.first + line.count; ++g) out.glyphs[g].pen += math::vec2{x0, line.baseline};
        // A caret goes before its character: on its left, or its right when it's read the other way.
        for (usize i = info.first; i < info.first + info.count; ++i) {
            out.cells[i].left += x0;
            out.cells[i].right += x0;
            out.carets[i] = {out.cells[i].before(), static_cast<u32>(l)};
        }
        // After the line's last one: a break's, or the end of the text.
        const usize end = info.first + info.count;
        const float after = info.count ? out.cells[end - 1].after() : x0;
        const usize next = l + 1 < lines.size() ? lines[l + 1].first : n + 1;
        for (usize i = end; i < next; ++i) {
            if (i < n) out.cells[i] = {after, after, static_cast<u32>(l), info.rtl, false};
            out.carets[i] = {after, static_cast<u32>(l)};
        }
    }
    return out;
}

} // namespace ayana::render
