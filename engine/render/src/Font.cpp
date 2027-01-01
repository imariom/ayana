// Fonts and text layout (D-101). See Font.h.

#include "ayana/render/Font.h"

#include "TextShaping.h"
#include "ayana/core/Files.h"

#include <hb-ot.h>
#include <hb.h>
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <tuple>
#include <cmath>
#include <fstream>
#include <iterator>
#include <mutex>

#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wsign-conversion"
#pragma clang diagnostic ignored "-Wimplicit-fallthrough"
#pragma clang diagnostic ignored "-Wcast-qual"
#pragma clang diagnostic ignored "-Wcast-align"
#pragma clang diagnostic ignored "-Wmissing-field-initializers"
#pragma clang diagnostic ignored "-Wunused-function"
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wsign-conversion"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#pragma GCC diagnostic ignored "-Wcast-qual"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wunused-function"
#elif defined(_MSC_VER)
#pragma warning(push, 0)
#endif
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
// stb_truetype asserts on some malformed input (a CFF offset past its table, a composite glyph without x/y offsets).
// Fonts are checked before stb reads them (checkFont below), and its bounded buffers clamp what's left, so these
// mustn't stop the program: a damaged font file is the user's data, not a bug (polish 6.1, D-150).
#define STBTT_assert(x) ((void)0)
#include <stb_truetype.h>
#if defined(__clang__)
#pragma clang diagnostic pop
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#elif defined(_MSC_VER)
#pragma warning(pop)
#endif

namespace ayana::render {

struct Font::Info {
    stbtt_fontinfo font{};
    u32 numGlyphs = 0;
    std::vector<u8> badGlyph; // TrueType glyphs that failed the check: drawn as nothing
    bool outlines = true;     // false: pictures only
    bool colored = false;
    std::once_flag shaping;
    hb_font_t* shaper = nullptr; // made when it's first needed
    ~Info() {
        if (shaper) hb_font_destroy(shaper);
    }
};

namespace {

u16 readU16(const u8* p) { return static_cast<u16>((p[0] << 8) | p[1]); }
u32 readU32(const u8* p) {
    return (static_cast<u32>(p[0]) << 24) | (static_cast<u32>(p[1]) << 16) | (static_cast<u32>(p[2]) << 8) | p[3];
}

// Bytes of a font: all in memory, or read from a file on demand (scanning installed fonts reads a few KB each).
struct Source {
    const std::vector<u8>* memory = nullptr;
    std::ifstream* file = nullptr;
    u64 size = 0;
    std::vector<u8> read(u64 offset, u64 length) const {
        if (offset >= size) return {};
        length = std::min(length, size - offset);
        if (memory) return {memory->begin() + static_cast<std::ptrdiff_t>(offset),
                            memory->begin() + static_cast<std::ptrdiff_t>(offset + length)};
        std::vector<u8> out(length);
        file->clear();
        file->seekg(static_cast<std::streamoff>(offset));
        file->read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(length));
        out.resize(static_cast<usize>(std::max<std::streamsize>(0, file->gcount())));
        return out;
    }
};

// A table of the face whose offset table is at `faceOffset`: its offset and length, or {0, 0}.
std::pair<u32, u32> findTable(const Source& src, u32 faceOffset, const char* tag) {
    const std::vector<u8> head = src.read(faceOffset, 12);
    if (head.size() < 12) return {0, 0};
    const u16 count = readU16(&head[4]);
    const std::vector<u8> dir = src.read(faceOffset + 12, u64{count} * 16);
    for (u32 i = 0; i + 1 <= count && (i + 1) * 16 <= dir.size(); ++i) {
        const u8* rec = &dir[i * 16];
        if (std::equal(tag, tag + 4, reinterpret_cast<const char*>(rec))) {
            const u32 off = readU32(rec + 8), len = readU32(rec + 12);
            if (static_cast<u64>(off) + len <= src.size) return {off, len};
        }
    }
    return {0, 0};
}

std::vector<u8> table(const Source& src, u32 faceOffset, const char* tag) {
    const auto [off, len] = findTable(src, faceOffset, tag);
    return off ? src.read(off, len) : std::vector<u8>{};
}

// --- Checking a font before stb_truetype reads it (polish 6.1, D-150) ----------------------------------------------
// stb_truetype trusts the file: offsets and counts are followed without range checks. Everything it will read is
// checked here once, at load, against the bytes it may read. What fails makes the font unreadable, except kerning
// (a bad `kern` or `GPOS` table is dropped) and single glyphs (drawn as nothing).

struct Span {
    u32 off = 0, len = 0;
    explicit operator bool() const { return len != 0; }
    bool has(u64 at, u64 n) const { return at + n <= len; } // `n` bytes at `at`, relative to the table
};

struct FontTables {
    Span cmap, head, hhea, hmtx, maxp, loca, glyf, kern, gpos, cff, pictures; // the last: glyphs as PNG (CBDT, sbix)
};

class FontChecker {
public:
    FontChecker(u8* data, usize size) : m_data(data), m_size(size) {}
    bool colored() const { return m_colored; } // may have emoji

    // The face's tables, each inside the file; false (with `why`) if the container itself is broken.
    bool tables(u32 fontstart, FontTables& t, std::string& why) {
        if (u64{fontstart} + 12 > m_size) return fail(why, "the font header is past the end of the file");
        const u16 count = u16at(fontstart + 4);
        if (u64{fontstart} + 12 + u64{count} * 16 > m_size) return fail(why, "the table directory is cut short");
        for (u32 i = 0; i < count; ++i) {
            const u32 rec = fontstart + 12 + i * 16;
            const u32 off = u32at(rec + 8), len = u32at(rec + 12);
            if (u64{off} + len > m_size) continue; // a table past the end: as if absent
            const Span span{off, len};
            const auto is = [&](const char* tag) { return std::memcmp(m_data + rec, tag, 4) == 0; };
            Span* slot = is("cmap") ? &t.cmap : is("head") ? &t.head : is("hhea") ? &t.hhea : is("hmtx") ? &t.hmtx
                       : is("maxp") ? &t.maxp : is("loca") ? &t.loca : is("glyf") ? &t.glyf : is("kern") ? &t.kern
                       : is("GPOS") ? &t.gpos : is("CFF ") ? &t.cff : is("CBDT") || is("sbix") ? &t.pictures : nullptr;
            if (is("COLR") || is("CBDT") || is("sbix")) m_colored = true;
            if (slot && !*slot) *slot = span; // the first of a duplicated tag, as stb's lookup finds it
        }
        return true;
    }

    // The tables every font needs, and the glyph-count-sized ones. Fills `numGlyphs`.
    bool required(const FontTables& t, u32& numGlyphs, std::string& why) {
        if (!t.cmap || !t.head || !t.hhea || !t.hmtx || !t.maxp)
            return fail(why, "a required table (cmap, head, hhea, hmtx or maxp) is missing");
        if (!t.head.has(0, 54) || !t.hhea.has(0, 36) || !t.maxp.has(0, 6) || !t.cmap.has(0, 4))
            return fail(why, "a required table is cut short");
        const u16 unitsPerEm = u16at(t.head.off + 18);
        if (unitsPerEm < 16 || unitsPerEm > 16384) return fail(why, "the em size isn't between 16 and 16384 units");
        numGlyphs = u16at(t.maxp.off + 4);
        if (numGlyphs == 0) return fail(why, "the font has no glyphs");
        const u32 longMetrics = u16at(t.hhea.off + 34);
        if (longMetrics == 0 || longMetrics > numGlyphs) return fail(why, "the horizontal metrics count is wrong");
        if (!t.hmtx.has(0, u64{longMetrics} * 4 + u64{numGlyphs - longMetrics} * 2))
            return fail(why, "the horizontal metrics are cut short");
        if (t.glyf) {
            const u16 locFormat = u16at(t.head.off + 50);
            if (locFormat > 1) return fail(why, "the glyph location format is unknown");
            if (!t.loca || !t.loca.has(0, u64{numGlyphs + 1} * (locFormat ? 4 : 2)))
                return fail(why, "the glyph locations are missing or cut short");
            u64 previous = 0;
            for (u32 g = 0; g <= numGlyphs; ++g) {
                const u64 at = glyphStart(t, locFormat, g);
                if (at < previous || at > t.glyf.len) return fail(why, "the glyph locations are out of order");
                previous = at;
            }
        } else if (!t.cff && !t.pictures) {
            return fail(why, "the font has neither TrueType (glyf) nor CFF outlines, nor pictures");
        }
        return true;
    }

    // The character map stb will pick (the same rules as stbtt_InitFont), inside its table. Repairs a format 4
    // table's search fields, which stb follows blindly, to the values its segment count implies.
    bool characterMap(const FontTables& t, std::string& why) {
        const u32 count = u16at(t.cmap.off + 2);
        if (!t.cmap.has(4, u64{count} * 8)) return fail(why, "the character map list is cut short");
        u32 chosen = 0, symbol = 0;
        for (u32 i = 0; i < count; ++i) {
            const u32 rec = t.cmap.off + 4 + 8 * i;
            const u16 platform = u16at(rec), encoding = u16at(rec + 2);
            const u32 at = u32at(rec + 4);
            if (platform == STBTT_PLATFORM_ID_MICROSOFT) {
                if (encoding == STBTT_MS_EID_UNICODE_BMP || encoding == STBTT_MS_EID_UNICODE_FULL) chosen = at;
                else if (encoding == STBTT_MS_EID_SYMBOL) symbol = at;
            } else if (platform == STBTT_PLATFORM_ID_UNICODE) {
                chosen = at;
            }
        }
        if (!chosen) chosen = symbol;
        if (!chosen || !t.cmap.has(chosen, 4)) return fail(why, "no Unicode character map");
        const u32 sub = t.cmap.off + chosen;
        const u64 room = t.cmap.len - chosen;
        switch (u16at(sub)) {
        case 0: { // stb reads `length - 6` byte entries
            const u16 length = u16at(sub + 2);
            if (length < 6 || length > room) return fail(why, "the character map (format 0) is cut short");
            return true;
        }
        case 6: {
            if (room < 10 || 10 + u64{u16at(sub + 8)} * 2 > room) return fail(why, "the character map (format 6) is cut short");
            return true;
        }
        case 12:
        case 13: {
            if (room < 16 || 16 + u64{u32at(sub + 12)} * 12 > room) return fail(why, "the character map (format 12) is cut short");
            return true;
        }
        case 4: {
            if (room < 16) return fail(why, "the character map (format 4) is cut short");
            // Bounded by the cmap table, not the subtable's 16-bit length: large subtables overflow it, and fonts
            // in use rely on the bytes past it (macOS's Diwan Thuluth).
            const u64 length = room;
            const u32 segments = u16at(sub + 6) / 2u;
            if (segments == 0 || 16 + u64{segments} * 8 > length) return fail(why, "the character map (format 4) is cut short");
            // searchRange = 2 × the largest power of two ≤ segments; entrySelector = its log2; rangeShift = the rest.
            u32 power = 1, log = 0;
            while (power * 2 <= segments) {
                power *= 2;
                ++log;
            }
            put16(sub + 8, static_cast<u16>(power * 2));
            put16(sub + 10, static_cast<u16>(log));
            put16(sub + 12, static_cast<u16>(segments * 2 - power * 2));
            const u32 ends = sub + 14, starts = ends + segments * 2 + 2, ranges = starts + segments * 4;
            for (u32 i = 0; i < segments; ++i) {
                const u32 start = u16at(starts + i * 2), end = u16at(ends + i * 2), range = u16at(ranges + i * 2);
                if (range == 0 || start > end) continue; // stb returns 0 for a codepoint outside start..end
                const u64 first = u64{ranges} + i * 2 + range - sub; // the entry for `start`, within the subtable
                if (first + u64{end - start} * 2 + 2 > length) return fail(why, "a character map range points outside it");
            }
            return true;
        }
        default: return fail(why, "the character map's format isn't one stb_truetype reads");
        }
    }

    // `kern` as stb reads it: one horizontal subtable of 6-byte pairs.
    bool kerningTable(const FontTables& t) const {
        if (!t.kern || !t.kern.has(0, 18)) return false;
        return t.kern.has(18, u64{u16at(t.kern.off + 10)} * 6);
    }

    // The parts of `GPOS` stb reads: pair adjustment lookups (type 2, and type 9 extensions of it), their coverage
    // and class tables, and the pair sets and class records it indexes.
    bool positioningTable(const FontTables& t) const {
        const Span g = t.gpos;
        if (!g || !g.has(0, 10)) return false;
        if (u16at(g.off) != 1 || u16at(g.off + 2) > 1) return true; // stb ignores other versions
        const u64 list = u16at(g.off + 8);
        if (!g.has(list, 2)) return false;
        const u32 lookups = u16at(g.off + static_cast<u32>(list));
        if (!g.has(list + 2, u64{lookups} * 2)) return false;
        for (u32 i = 0; i < lookups; ++i) {
            const u64 lookup = list + u16at(g.off + static_cast<u32>(list + 2 + 2 * i));
            if (!g.has(lookup, 6)) return false;
            const u16 type = u16at(g.off + static_cast<u32>(lookup));
            if (type != 2 && type != 9) continue;
            const u32 subtables = u16at(g.off + static_cast<u32>(lookup + 4));
            if (!g.has(lookup + 6, u64{subtables} * 2)) return false;
            for (u32 k = 0; k < subtables; ++k) {
                u64 table = lookup + u16at(g.off + static_cast<u32>(lookup + 6 + 2 * k));
                if (type == 9) {
                    if (!g.has(table, 8)) return false;
                    if (u16at(g.off + static_cast<u32>(table)) != 1 || u16at(g.off + static_cast<u32>(table + 2)) != 2) continue;
                    table += u32at(g.off + static_cast<u32>(table + 4));
                }
                if (!pairPositioning(g, table)) return false;
            }
        }
        return true;
    }

    // One glyph's outline, within its own bytes; composites only refer to good glyphs, at most 8 deep.
    void glyphs(const FontTables& t, u32 numGlyphs, std::vector<u8>& bad) {
        const u16 locFormat = u16at(t.head.off + 50);
        std::vector<u8> state(numGlyphs, 0); // 0 not yet, 1 being checked, 2 good, 3 bad
        for (u32 g = 0; g < numGlyphs; ++g) glyph(t, locFormat, g, 0, state);
        bad.assign(numGlyphs, 0);
        for (u32 g = 0; g < numGlyphs; ++g) bad[g] = state[g] == 3;
    }

private:
    u8* m_data;
    bool m_colored = false;
    usize m_size;

    u16 u16at(u64 at) const { return readU16(m_data + at); }
    u32 u32at(u64 at) const { return readU32(m_data + at); }
    void put16(u64 at, u16 v) {
        m_data[at] = static_cast<u8>(v >> 8);
        m_data[at + 1] = static_cast<u8>(v);
    }
    static bool fail(std::string& why, const char* what) {
        why = what;
        return false;
    }

    u64 glyphStart(const FontTables& t, u16 locFormat, u32 g) const {
        return locFormat ? u64{u32at(t.loca.off + g * 4)} : u64{u16at(t.loca.off + g * 2)} * 2;
    }

    // A coverage table and the largest coverage index it gives (stb indexes pair sets with it before checking).
    bool coverage(const Span& g, u64 at, u32& largest) const {
        if (!g.has(at, 4)) return false;
        const u16 format = u16at(g.off + static_cast<u32>(at));
        const u32 count = u16at(g.off + static_cast<u32>(at + 2));
        largest = 0;
        if (format == 1) {
            if (!g.has(at + 4, u64{count} * 2)) return false;
            largest = count;
            return true;
        }
        if (format == 2) {
            if (!g.has(at + 4, u64{count} * 6)) return false;
            for (u32 i = 0; i < count; ++i) {
                const u64 r = g.off + at + 4 + u64{i} * 6;
                const u32 start = u16at(r), end = u16at(r + 2), first = u16at(r + 4);
                if (end >= start) largest = std::max(largest, first + (end - start) + 1);
            }
            return true;
        }
        return true; // stb ignores other formats
    }

    bool classDefinition(const Span& g, u64 at) const {
        if (!g.has(at, 4)) return false;
        const u16 format = u16at(g.off + static_cast<u32>(at));
        if (format == 1) return g.has(at, 6) && g.has(at + 6, u64{u16at(g.off + static_cast<u32>(at + 4))} * 2);
        if (format == 2) return g.has(at + 4, u64{u16at(g.off + static_cast<u32>(at + 2))} * 6);
        return true;
    }

    bool pairPositioning(const Span& g, u64 table) const {
        if (!g.has(table, 8)) return false;
        const u32 at = g.off + static_cast<u32>(table);
        const u16 format = u16at(at);
        u32 covered = 0;
        if (!coverage(g, table + u16at(at + 2), covered)) return false;
        const u16 values1 = u16at(at + 4), values2 = u16at(at + 6);
        if (!((values1 == 4 || values1 == 68) && values2 == 0)) return true; // stb reads no further
        const u64 pair = values1 == 68 ? 4 : 2;
        if (format == 1) {
            if (!g.has(table, 10)) return false;
            const u32 sets = u16at(at + 8);
            // stb reads the pair set offset for any coverage index before comparing it with the count.
            if (!g.has(table + 10, u64{std::max(sets, covered)} * 2)) return false;
            for (u32 i = 0; i < sets; ++i) {
                const u64 set = table + u16at(at + 10 + 2 * i);
                if (!g.has(set, 2) || !g.has(set + 2, u64{u16at(g.off + static_cast<u32>(set))} * (2 + pair))) return false;
            }
            return true;
        }
        if (format == 2) {
            if (!g.has(table, 16)) return false;
            if (!classDefinition(g, table + u16at(at + 8)) || !classDefinition(g, table + u16at(at + 10))) return false;
            return g.has(table + 16, u64{u16at(at + 12)} * u16at(at + 14) * pair);
        }
        return true;
    }

    bool glyph(const FontTables& t, u16 locFormat, u32 g, int depth, std::vector<u8>& state) {
        if (state[g] == 2) return true;
        if (state[g] == 3 || state[g] == 1 || depth > 8) return false; // bad, a cycle, or too deep
        state[g] = 1;
        const bool ok = glyphOutline(t, locFormat, g, depth, state);
        state[g] = ok ? 2 : 3;
        return ok;
    }

    bool glyphOutline(const FontTables& t, u16 locFormat, u32 g, int depth, std::vector<u8>& state) {
        const u64 start = glyphStart(t, locFormat, g), end = glyphStart(t, locFormat, g + 1);
        if (start == end) return true; // empty (a space)
        const u64 len = end - start;
        const u8* p = m_data + t.glyf.off + start;
        if (len < 10) return false;
        const auto at16 = [&](u64 o) { return readU16(p + o); };
        const i16 contours = static_cast<i16>(at16(0));
        if (contours == 0) return true;
        if (contours > 0) {
            const u64 n16 = static_cast<u64>(contours);
            if (10 + n16 * 2 + 2 > len) return false;
            u32 previous = 0;
            for (u64 c = 0; c < n16; ++c) { // end points strictly increasing, as stb's contour walk assumes
                const u32 e = at16(10 + c * 2);
                if (c > 0 && e <= previous) return false;
                previous = e;
            }
            const u64 points = u64{previous} + 1;
            u64 o = 10 + n16 * 2;
            o += 2 + at16(o); // instructions
            if (o > len) return false;
            std::vector<u8> flags;
            flags.reserve(points);
            while (flags.size() < points) {
                if (o >= len) return false;
                const u8 f = p[o++];
                usize repeat = 1;
                if (f & 8) {
                    if (o >= len) return false;
                    repeat += p[o++];
                }
                for (usize r = 0; r < repeat && flags.size() < points; ++r) flags.push_back(f);
            }
            u64 coordinates = 0;
            for (const u8 f : flags) coordinates += (f & 2) ? 1 : (f & 16) ? 0 : 2;
            for (const u8 f : flags) coordinates += (f & 4) ? 1 : (f & 32) ? 0 : 2;
            return o + coordinates <= len;
        }
        // A composite: components until one says there are no more.
        u64 o = 10;
        for (bool more = true; more;) {
            if (o + 4 > len) return false;
            const u16 flags = at16(o), component = at16(o + 2);
            o += 4;
            if (!(flags & 2)) return false; // point matching: stb asserts
            o += (flags & 1) ? 4 : 2;
            o += (flags & 8) ? 2 : (flags & 64) ? 4 : (flags & 128) ? 8 : 0;
            if (o > len) return false;
            if (component >= state.size() || !glyph(t, locFormat, component, depth + 1, state)) return false;
            more = flags & 32;
        }
        return true;
    }
};

// stbtt_InitFont, with each table's real length: stb's own sets the CFF buffer to 512 MB and reads offsets
// without checks. Called on a font checkFont accepted; stb's buffers clamp every CFF read to the table.
bool initFont(stbtt_fontinfo* info, u8* data, u32 fontstart, const FontTables& t) {
    info->data = data;
    info->fontstart = static_cast<int>(fontstart);
    info->cff = stbtt__new_buf(nullptr, 0);
    info->loca = static_cast<int>(t.loca.off);
    info->head = static_cast<int>(t.head.off);
    info->glyf = static_cast<int>(t.glyf.off);
    info->hhea = static_cast<int>(t.hhea.off);
    info->hmtx = static_cast<int>(t.hmtx.off);
    info->vhea = info->vmtx = 0;
    info->kern = static_cast<int>(t.kern.off);
    info->gpos = static_cast<int>(t.gpos.off);
    if (!t.glyf && t.cff) {
        stbtt__buf b, topdict, topdictidx;
        stbtt_uint32 cstype = 2, charstrings = 0, fdarrayoff = 0, fdselectoff = 0;
        info->fontdicts = stbtt__new_buf(nullptr, 0);
        info->fdselect = stbtt__new_buf(nullptr, 0);
        info->cff = stbtt__new_buf(data + t.cff.off, t.cff.len);
        b = info->cff;
        stbtt__buf_skip(&b, 2);
        stbtt__buf_seek(&b, stbtt__buf_get8(&b));
        stbtt__cff_get_index(&b); // names
        topdictidx = stbtt__cff_get_index(&b);
        if (topdictidx.size == 0) return false;
        topdict = stbtt__cff_index_get(topdictidx, 0);
        stbtt__cff_get_index(&b); // strings
        info->gsubrs = stbtt__cff_get_index(&b);
        stbtt__dict_get_ints(&topdict, 17, 1, &charstrings);
        stbtt__dict_get_ints(&topdict, 0x100 | 6, 1, &cstype);
        stbtt__dict_get_ints(&topdict, 0x100 | 36, 1, &fdarrayoff);
        stbtt__dict_get_ints(&topdict, 0x100 | 37, 1, &fdselectoff);
        info->subrs = stbtt__get_subrs(b, topdict);
        if (cstype != 2 || charstrings == 0 || charstrings >= t.cff.len) return false;
        if (fdarrayoff) {
            if (!fdselectoff || fdarrayoff >= t.cff.len || fdselectoff >= t.cff.len) return false;
            stbtt__buf_seek(&b, static_cast<int>(fdarrayoff));
            info->fontdicts = stbtt__cff_get_index(&b);
            info->fdselect = stbtt__buf_range(&b, static_cast<int>(fdselectoff), b.size - static_cast<int>(fdselectoff));
        }
        stbtt__buf_seek(&b, static_cast<int>(charstrings));
        info->charstrings = stbtt__cff_get_index(&b);
        if (info->charstrings.size == 0) return false;
    }
    info->numGlyphs = readU16(data + t.maxp.off + 4);
    info->svg = 0; // SVG glyphs aren't used; 0 keeps stb from looking for the table
    info->index_map = 0;
    // The character map: checkFont already found it with these rules.
    const u32 count = readU16(data + t.cmap.off + 2);
    u32 symbol = 0;
    for (u32 i = 0; i < count; ++i) {
        const u8* rec = data + t.cmap.off + 4 + 8 * i;
        const u16 platform = readU16(rec), encoding = readU16(rec + 2);
        const u32 at = t.cmap.off + readU32(rec + 4);
        if (platform == STBTT_PLATFORM_ID_MICROSOFT) {
            if (encoding == STBTT_MS_EID_UNICODE_BMP || encoding == STBTT_MS_EID_UNICODE_FULL) info->index_map = static_cast<int>(at);
            else if (encoding == STBTT_MS_EID_SYMBOL) symbol = at;
        } else if (platform == STBTT_PLATFORM_ID_UNICODE) {
            info->index_map = static_cast<int>(at);
        }
    }
    if (info->index_map == 0) info->index_map = static_cast<int>(symbol);
    info->indexToLocFormat = readU16(data + t.head.off + 50);
    return info->index_map != 0;
}

// A name-table string (UTF-16 BE from Unicode / Windows records, else Mac Roman as ASCII) as UTF-8.
std::string nameString(const std::vector<u8>& t, u16 nameId) {
    const usize len = t.size();
    if (len < 6) return {};
    const u16 count = readU16(&t[2]), strings = readU16(&t[4]);
    std::string best;
    int bestRank = -1;
    for (u16 i = 0; i < count; ++i) {
        if (6u + (i + 1u) * 12u > len) break;
        const u8* r = &t[6 + i * 12];
        const u16 platform = readU16(r), encoding = readU16(r + 2), language = readU16(r + 4), id = readU16(r + 6);
        const u16 length = readU16(r + 8), offset = readU16(r + 10);
        if (id != nameId || static_cast<usize>(strings) + offset + length > len) continue;
        const u8* str = &t[strings + offset];
        const bool utf16 = platform == 0 || (platform == 3 && (encoding == 1 || encoding == 10));
        const int rank = platform == 3 && language == 0x409 ? 3 : platform == 0 ? 2 : platform == 1 ? 1 : 0;
        if (rank <= bestRank || (!utf16 && platform != 1)) continue;
        std::string out;
        if (utf16) {
            for (u16 k = 0; k + 1 < length; k += 2) {
                const u16 c = readU16(str + k);
                if (c < 0x80) out += static_cast<char>(c);
                else if (c < 0x800) {
                    out += static_cast<char>(0xC0 | (c >> 6));
                    out += static_cast<char>(0x80 | (c & 0x3F));
                } else {
                    out += static_cast<char>(0xE0 | (c >> 12));
                    out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
                    out += static_cast<char>(0x80 | (c & 0x3F));
                }
            }
        } else {
            for (u16 k = 0; k < length; ++k) out += str[k] < 0x80 ? static_cast<char>(str[k]) : '?';
        }
        best = std::move(out);
        bestRank = rank;
    }
    return best;
}

// The offset tables of every face: one for a plain font, several for a collection.
std::vector<u32> faceOffsets(const Source& src, FontFormat& format) {
    const std::vector<u8> head = src.read(0, 12);
    format = FontFormat::Unknown;
    if (head.size() < 12) return {};
    if (std::equal(head.begin(), head.begin() + 4, "ttcf")) {
        format = FontFormat::Collection;
        const u32 n = std::min<u32>(readU32(&head[8]), 256);
        const std::vector<u8> offs = src.read(12, u64{n} * 4);
        std::vector<u32> out;
        for (u32 i = 0; i * 4 + 4 <= offs.size(); ++i) out.push_back(readU32(&offs[i * 4]));
        return out;
    }
    const u32 tag = readU32(&head[0]);
    if (tag == 0x00010000 || tag == 0x74727565 /* 'true' */) format = FontFormat::TrueType;
    else if (tag == 0x4F54544F /* 'OTTO' */) format = FontFormat::OpenType;
    else return {};
    return {0};
}

FontFace describeFace(const Source& src, u32 offset, i32 index) {
    FontFace f;
    f.index = index;
    const std::vector<u8> name = table(src, offset, "name");
    f.family = nameString(name, 16);
    if (f.family.empty()) f.family = nameString(name, 1);
    f.style = nameString(name, 17);
    if (f.style.empty()) f.style = nameString(name, 2);
    const std::vector<u8> os2 = table(src, offset, "OS/2");
    if (os2.size() >= 10) f.fsType = readU16(&os2[8]);
    if (os2.size() >= 32) f.familyClass = os2[30];
    const std::vector<u8> post = table(src, offset, "post");
    if (post.size() >= 16) f.monospace = readU32(&post[12]) != 0;
    return f;
}

FontFileInfo describe(const Source& src) {
    FontFileInfo info;
    const std::vector<u32> offsets = faceOffsets(src, info.format);
    for (usize i = 0; i < offsets.size(); ++i) {
        FontFace f = describeFace(src, offsets[i], static_cast<i32>(i));
        if (!f.family.empty()) info.faces.push_back(std::move(f));
    }
    if (info.faces.empty()) info.format = FontFormat::Unknown;
    return info;
}

} // namespace

std::shared_ptr<const Font> Font::load(const std::filesystem::path& file, std::string* error) {
    std::optional<std::vector<u8>> data = readFile(file);
    if (!data) {
        if (error) *error = "can't read " + file.string();
        return nullptr;
    }
    return fromMemory(std::move(*data), error);
}

std::shared_ptr<const Font> Font::fromMemory(std::vector<u8> data, std::string* error) {
    std::shared_ptr<Font> font(new Font());
    font->m_data = std::move(data);
    font->m_info = std::make_unique<Info>();
    const Source src{&font->m_data, nullptr, font->m_data.size()};
    FontFormat format = FontFormat::Unknown;
    const std::vector<u32> faces = faceOffsets(src, format);
    const auto refuse = [&](const std::string& why) {
        if (error) *error = "not a font file Ayana can read (TrueType or OpenType): " + why;
        return nullptr;
    };
    if (faces.empty()) return refuse("it doesn't start like one");
    const u32 offset = faces[0];
    // Check everything stb_truetype will read (D-150), then start it on the checked tables.
    FontChecker check(font->m_data.data(), font->m_data.size());
    FontTables tables;
    std::string why;
    if (!check.tables(offset, tables, why) || !check.required(tables, font->m_info->numGlyphs, why) ||
        !check.characterMap(tables, why))
        return refuse(why);
    if (!check.kerningTable(tables)) tables.kern = {};
    if (!check.positioningTable(tables)) tables.gpos = {};
    if (tables.glyf) check.glyphs(tables, font->m_info->numGlyphs, font->m_info->badGlyph);
    if (!initFont(&font->m_info->font, font->m_data.data(), offset, tables)) return refuse("its CFF outlines can't be read");
    font->m_info->outlines = tables.glyf || tables.cff;
    font->m_info->colored = check.colored() && hasColorGlyphs(font->shaper());
    const FontFace face = describeFace(src, offset, 0);
    font->m_fsType = face.fsType;
    font->m_family = face.family;
    font->m_style = face.style;
    return font;
}

Font::~Font() = default;

Font::VMetrics Font::vmetrics(float px) const {
    int ascent = 0, descent = 0, gap = 0;
    stbtt_GetFontVMetrics(&m_info->font, &ascent, &descent, &gap);
    const float scale = stbtt_ScaleForMappingEmToPixels(&m_info->font, px);
    return {static_cast<float>(ascent) * scale, static_cast<float>(descent) * scale, static_cast<float>(gap) * scale};
}

u32 Font::glyphIndex(char32_t codepoint) const {
    const u32 g = static_cast<u32>(stbtt_FindGlyphIndex(&m_info->font, static_cast<int>(codepoint)));
    return g < m_info->numGlyphs ? g : 0; // a damaged map can name glyphs the font doesn't have
}

float Font::advance(u32 glyph, float px) const {
    if (glyph >= m_info->numGlyphs) return 0.0f;
    int adv = 0, lsb = 0;
    stbtt_GetGlyphHMetrics(&m_info->font, static_cast<int>(glyph), &adv, &lsb);
    return static_cast<float>(adv) * stbtt_ScaleForMappingEmToPixels(&m_info->font, px);
}

float Font::kerning(u32 left, u32 right, float px) const {
    if (left >= m_info->numGlyphs || right >= m_info->numGlyphs) return 0.0f;
    const int k = stbtt_GetGlyphKernAdvance(&m_info->font, static_cast<int>(left), static_cast<int>(right));
    return static_cast<float>(k) * stbtt_ScaleForMappingEmToPixels(&m_info->font, px);
}

hb_font_t* Font::shaper() const {
    std::call_once(m_info->shaping, [this] {
        hb_blob_t* blob = hb_blob_create(reinterpret_cast<const char*>(m_data.data()), static_cast<unsigned>(m_data.size()), HB_MEMORY_MODE_READONLY, nullptr, nullptr);
        hb_face_t* face = hb_face_create(blob, 0);
        m_info->shaper = hb_font_create(face); // its scale is the font's own units
        hb_font_make_immutable(m_info->shaper);
        hb_face_destroy(face);
        hb_blob_destroy(blob);
    });
    return m_info->shaper;
}

bool Font::colored() const { return m_info->colored; }

Font::Bitmap Font::rasterize(u32 glyph, float px) const {
    Bitmap b;
    if (glyph >= m_info->numGlyphs || (!m_info->badGlyph.empty() && m_info->badGlyph[glyph])) return b;
    if (m_info->colored) b = colorGlyph(shaper(), glyph, px);
    if (!b.rgba.empty() || !m_info->outlines) return b;
    const float scale = stbtt_ScaleForMappingEmToPixels(&m_info->font, px);
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    stbtt_GetGlyphBitmapBox(&m_info->font, static_cast<int>(glyph), scale, scale, &x0, &y0, &x1, &y1);
    b.width = std::max(0, x1 - x0);
    b.height = std::max(0, y1 - y0);
    // A glyph box from a damaged font can claim thousands of ems; no real glyph is more than a few.
    const int limit = std::max(64, static_cast<int>(px * 8.0f));
    if (b.width > limit || b.height > limit) return {};
    b.left = x0;
    b.top = y0;
    if (b.width == 0 || b.height == 0) return b;
    b.coverage.resize(static_cast<usize>(b.width) * static_cast<usize>(b.height));
    stbtt_MakeGlyphBitmap(&m_info->font, b.coverage.data(), b.width, b.height, b.width, scale, scale,
                          static_cast<int>(glyph));
    return b;
}

const char* toString(FontFormat f) {
    switch (f) {
    case FontFormat::TrueType: return "TTF";
    case FontFormat::OpenType: return "OTF";
    case FontFormat::Collection: return "TTC";
    case FontFormat::Unknown: break;
    }
    return "?";
}

FontFileInfo describeFont(const std::vector<u8>& data) { return describe({&data, nullptr, data.size()}); }

FontFileInfo describeFontFile(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary | std::ios::ate);
    if (!in) return {};
    const auto size = static_cast<u64>(std::max<std::streamoff>(0, in.tellg()));
    return describe({nullptr, &in, size});
}

std::vector<u8> extractFontFace(const std::vector<u8>& data, i32 index) {
    const Source src{&data, nullptr, data.size()};
    FontFormat format = FontFormat::Unknown;
    const std::vector<u32> offsets = faceOffsets(src, format);
    if (index < 0 || static_cast<usize>(index) >= offsets.size()) return {};
    if (format != FontFormat::Collection) return data;
    // The face's offset table and table records, then each table, 4-byte aligned, with the records' offsets made
    // relative to the new file.
    const u32 at = offsets[static_cast<usize>(index)];
    if (at + 12 > data.size()) return {};
    const u16 count = readU16(&data[at + 4]);
    const usize headerSize = 12 + usize{count} * 16;
    if (at + headerSize > data.size()) return {};
    std::vector<u8> out(data.begin() + at, data.begin() + static_cast<std::ptrdiff_t>(at + headerSize));
    for (u16 i = 0; i < count; ++i) {
        // An index, not a pointer: `out` grows below, which moves its bytes.
        const usize rec = 12 + usize{i} * 16;
        const u32 off = readU32(&out[rec + 8]), len = readU32(&out[rec + 12]);
        if (static_cast<u64>(off) + len > data.size()) return {};
        while (out.size() % 4) out.push_back(0);
        const u32 now = static_cast<u32>(out.size());
        out[rec + 8] = static_cast<u8>(now >> 24);
        out[rec + 9] = static_cast<u8>(now >> 16);
        out[rec + 10] = static_cast<u8>(now >> 8);
        out[rec + 11] = static_cast<u8>(now);
        out.insert(out.end(), data.begin() + off, data.begin() + static_cast<std::ptrdiff_t>(u64{off} + len));
    }
    while (out.size() % 4) out.push_back(0);
    return out;
}

std::vector<std::filesystem::path> systemFontFolders() {
    namespace fs = std::filesystem;
    std::vector<fs::path> out;
#if defined(_WIN32)
    if (const char* windir = std::getenv("WINDIR")) out.push_back(fs::path(windir) / "Fonts");
    else out.emplace_back("C:/Windows/Fonts");
    if (const char* local = std::getenv("LOCALAPPDATA")) out.push_back(fs::path(local) / "Microsoft/Windows/Fonts");
#elif defined(__APPLE__)
    const char* home = std::getenv("HOME");
    out = {"/System/Library/Fonts", "/Library/Fonts"};
    if (home) out.push_back(fs::path(home) / "Library/Fonts");
#else
    const char* home = std::getenv("HOME");
    out = {"/usr/share/fonts", "/usr/local/share/fonts"};
    if (home) {
        out.push_back(fs::path(home) / ".local/share/fonts");
        out.push_back(fs::path(home) / ".fonts");
    }
#endif
    return out;
}

std::vector<InstalledFont> findInstalledFonts(const std::vector<std::filesystem::path>& folders) {
    namespace fs = std::filesystem;
    std::vector<InstalledFont> out;
    for (const fs::path& folder : folders) {
        std::error_code ec;
        for (fs::recursive_directory_iterator it(folder, fs::directory_options::skip_permission_denied, ec), end;
             !ec && it != end; it.increment(ec)) {
            if (!it->is_regular_file(ec)) continue;
            std::string ext = it->path().extension().string();
            std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (ext != ".ttf" && ext != ".otf" && ext != ".ttc") continue;
            const FontFileInfo info = describeFontFile(it->path());
            for (const FontFace& face : info.faces) out.push_back({it->path(), info.format, face});
        }
    }
    std::sort(out.begin(), out.end(), [](const InstalledFont& a, const InstalledFont& b) {
        return std::tie(a.face.family, a.face.style, a.file) < std::tie(b.face.family, b.face.style, b.file);
    });
    return out;
}

Embedding embeddingOf(u16 fsType) {
    if (fsType & 0x0002) return Embedding::Restricted;
    if (fsType & 0x0004) return Embedding::PreviewAndPrint;
    if (fsType & 0x0008) return Embedding::Editable;
    return Embedding::Installable;
}

const char* toString(Embedding e) {
    switch (e) {
    case Embedding::Installable: return "Installable";
    case Embedding::Editable: return "Editable";
    case Embedding::PreviewAndPrint: return "Preview & Print";
    case Embedding::Restricted: return "Restricted";
    }
    return "Installable";
}

char32_t nextCodepoint(std::string_view text, usize& i) {
    const auto byte = [&](usize k) { return static_cast<u8>(text[k]); };
    const u8 c = byte(i++);
    if (c < 0x80) return c;
    int more = c >= 0xF0 && c < 0xF8 ? 3 : c >= 0xE0 ? 2 : c >= 0xC2 && c < 0xE0 ? 1 : -1;
    if (more < 0) return 0xFFFD;
    char32_t cp = c & (0x3F >> more);
    for (; more > 0; --more) {
        if (i >= text.size() || (byte(i) & 0xC0) != 0x80) return 0xFFFD;
        cp = (cp << 6) | (byte(i++) & 0x3F);
    }
    return cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF) ? 0xFFFD : cp;
}

namespace {

// One glyph each, from left to right, whatever stands beside it: nothing for D-441's shaping to do.
bool isPlain(char32_t c) {
    return c < 0x0300 || (c >= 0x0370 && c < 0x0483) || (c >= 0x048A && c < 0x0590) || (c >= 0x1E00 && c < 0x200B) || (c >= 0x2010 && c < 0x202A) || (c >= 0x202F && c < 0x2060) ||
           (c >= 0x2070 && c < 0x20D0) || (c >= 0x2100 && c < 0x2C00) || (c >= 0x2E80 && c < 0x302A) || (c >= 0x3030 && c < 0x3099) || (c >= 0x309B && c < 0xA000) || (c >= 0xAC00 && c < 0xD7A4) ||
           (c >= 0xE000 && c < 0xFB00) || (c >= 0xFF00 && c < 0xFFFE) || (c >= 0x1D400 && c < 0x1D800) || (c >= 0x20000 && c < 0x32000);
}

} // namespace

TextLayout layoutText(std::span<const Font* const> fonts, std::string_view utf8, const TextStyle& style, math::vec2 box) {
    return fonts.size() == 1 ? layoutText(*fonts[0], utf8, style, box) : shapeText(fonts, utf8, style, box);
}

TextLayout layoutText(const Font& font, std::string_view utf8, const TextStyle& style, math::vec2 box) {
    bool plain = style.direction != TextDirection::RightToLeft;
    for (usize i = 0; plain && i < utf8.size();) plain = isPlain(nextCodepoint(utf8, i));
    if (!plain) {
        const Font* only = &font;
        return shapeText({&only, 1}, utf8, style, box);
    }
    TextLayout out;
    const float px = std::max(1.0f, style.size);
    const Font::VMetrics vm = font.vmetrics(px);
    const float lineHeight = vm.lineHeight() * std::max(0.1f, style.lineSpacing);
    const float limit = style.wrap && box.x > 0.0f ? box.x : 0.0f;

    // Characters of the current line: positions relative to the line's start.
    struct Item {
        u32 glyph;
        char32_t cp;
        float x;   // pen
        float end; // x + advance
        u32 index; // which code point of the text
    };
    std::vector<std::pair<u32, usize>> breaks; // line breaks: the code point, the line it ends
    std::vector<u32> returns;                  // '\r' code points: their caret is the next character's
    u32 index = 0;
    std::vector<Item> line;
    float pen = 0.0f;
    u32 previous = 0;
    std::vector<std::vector<Item>> lines;

    const auto newLine = [&] {
        lines.push_back(std::move(line));
        line.clear();
        pen = 0.0f;
        previous = 0;
    };
    // Breaks the line before the last word that doesn't fit (or before the character, for a word longer than
    // the line), carrying it to the next line.
    const auto wrapIfNeeded = [&] {
        if (limit <= 0.0f || line.empty() || line.back().end <= limit + 0.01f) return;
        usize cut = line.size();
        for (usize k = line.size(); k-- > 1;)
            if (line[k - 1].cp == U' ') {
                cut = k;
                break;
            }
        if (cut == line.size()) cut = line.size() - 1; // no space: break inside the word
        if (cut == 0) return;                           // one character wider than the line: leave it
        std::vector<Item> rest(line.begin() + static_cast<std::ptrdiff_t>(cut), line.end());
        line.resize(cut);
        newLine();
        const float shift = rest.front().x;
        for (Item& it : rest) {
            it.x -= shift;
            it.end -= shift;
        }
        pen = rest.back().end;
        previous = rest.back().glyph;
        line = std::move(rest);
    };

    for (usize i = 0; i < utf8.size(); ++index) {
        const char32_t cp = nextCodepoint(utf8, i);
        if (cp == U'\r') {
            returns.push_back(index);
            continue;
        }
        if (cp == U'\n') {
            breaks.emplace_back(index, lines.size());
            newLine();
            continue;
        }
        const char32_t shown = cp == U'\t' ? U' ' : cp;
        const u32 glyph = font.glyphIndex(shown);
        if (previous && glyph) pen += font.kerning(previous, glyph, px);
        const float adv = font.advance(glyph, px) * (cp == U'\t' ? 4.0f : 1.0f) + style.letterSpacing;
        line.push_back({glyph, shown, pen, pen + adv, index});
        pen += adv;
        previous = glyph;
        if (shown != U' ') wrapIfNeeded();
    }
    lines.push_back(std::move(line));

    // Widths without trailing spaces; then placement.
    std::vector<float> widths;
    float widest = 0.0f;
    for (const std::vector<Item>& l : lines) {
        float w = 0.0f;
        for (const Item& it : l)
            if (it.cp != U' ') w = it.end;
        widths.push_back(w);
        widest = std::max(widest, w);
    }
    const float alignWidth = box.x > 0.0f ? box.x : widest;
    out.size = {widest, lineHeight * static_cast<float>(lines.size())};
    float top = 0.0f;
    if (box.y > 0.0f && style.valign == TextVAlign::Middle) top = (box.y - out.size.y) * 0.5f;
    if (box.y > 0.0f && style.valign == TextVAlign::Bottom) top = box.y - out.size.y;
    // The line's own gap is split above and below, so one line of text is centered in its line box.
    const float firstBaseline = top + (lineHeight - (vm.ascent - vm.descent)) * 0.5f + vm.ascent;
    for (usize n = 0; n < lines.size(); ++n) {
        TextLayout::Line l;
        l.first = out.glyphs.size();
        l.width = widths[n];
        l.baseline = firstBaseline + lineHeight * static_cast<float>(n);
        const float x0 = style.align == TextAlign::Center ? (alignWidth - l.width) * 0.5f
                         : style.align == TextAlign::Right ? alignWidth - l.width
                                                            : 0.0f;
        for (const Item& it : lines[n])
            if (it.cp != U' ') out.glyphs.push_back({it.glyph, it.cp, {x0 + it.x, l.baseline}, 0});
        l.count = out.glyphs.size() - l.first;
        out.lines.push_back(l);
    }
    // Carets: before each character on its line; a line break's at the end of the line it ends; the last after
    // the last character.
    out.carets.assign(static_cast<usize>(index) + 1, {});
    out.cells.assign(index, {});
    std::vector<float> lineStart(lines.size()), lineEnd(lines.size());
    for (usize n = 0; n < lines.size(); ++n) {
        const float x0 = style.align == TextAlign::Center ? (alignWidth - widths[n]) * 0.5f
                         : style.align == TextAlign::Right ? alignWidth - widths[n]
                                                            : 0.0f;
        lineStart[n] = x0;
        lineEnd[n] = x0 + (lines[n].empty() ? 0.0f : lines[n].back().end);
        for (const Item& it : lines[n]) {
            out.carets[it.index] = {x0 + it.x, static_cast<u32>(n)};
            out.cells[it.index] = {x0 + it.x, x0 + it.end, static_cast<u32>(n), false, false};
        }
    }
    for (const auto& [at, n] : breaks) {
        out.carets[at] = {lineEnd[n], static_cast<u32>(n)};
        out.cells[at] = {lineEnd[n], lineEnd[n], static_cast<u32>(n), false, false};
    }
    out.carets[index] = {lineEnd.back(), static_cast<u32>(lines.size() - 1)};
    for (auto it = returns.rbegin(); it != returns.rend(); ++it) {
        out.carets[*it] = out.carets[*it + 1];
        out.cells[*it] = {out.carets[*it].x, out.carets[*it].x, out.carets[*it].line, false, false};
    }
    return out;
}

} // namespace ayana::render
