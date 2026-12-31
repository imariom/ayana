#include "FontFiles.h"

#include <ayana/core/Types.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <map>

namespace ayana::editor {

namespace fs = std::filesystem;

namespace {

constexpr u32 tag(const char (&t)[5]) {
    return static_cast<u32>(static_cast<u8>(t[0])) << 24 | static_cast<u32>(static_cast<u8>(t[1])) << 16 | static_cast<u32>(static_cast<u8>(t[2])) << 8 | static_cast<u8>(t[3]);
}

// A few numbers from places in the file. Every read says whether it was inside.
class Reader {
public:
    explicit Reader(const fs::path& file) : m_in(file, std::ios::binary) {}
    std::string bytes(u64 at, usize count) {
        std::string s(count, '\0');
        m_in.clear();
        if (!m_in.seekg(static_cast<std::streamoff>(at)) || !m_in.read(s.data(), static_cast<std::streamsize>(count))) return m_good = false, std::string(count, '\0');
        return s;
    }
    u32 number(u64 at, usize count) {
        u32 n = 0;
        for (const char c : bytes(at, count)) n = n << 8 | static_cast<u8>(c);
        return n;
    }
    bool good() const { return m_good; }

private:
    std::ifstream m_in;
    bool m_good = true;
};

std::string latin(std::string_view utf16) { // big endian; the names here are plain letters
    std::string s;
    for (usize i = 0; i + 1 < utf16.size(); i += 2) {
        if (utf16[i] != 0 || static_cast<u8>(utf16[i + 1]) >= 0x80) return {};
        s += utf16[i + 1];
    }
    return s;
}

// Which picture a letter has, from the font's table for Unicode's first letters (format 4, which every one has); 0: none.
u32 glyphOf(Reader& in, u64 cmap, u32 letter) {
    const u32 tables = std::min(in.number(cmap + 2, 2), 40u);
    for (u32 i = 0; i < tables; ++i) {
        const u32 platform = in.number(cmap + 4 + u64{i} * 8, 2);
        const u64 t = cmap + in.number(cmap + 8 + u64{i} * 8, 4);
        if ((platform != 0 && platform != 3) || in.number(t, 2) != 4) continue;
        const u32 twice = in.number(t + 6, 2);
        for (u32 k = 0; k < twice && in.good(); k += 2) {
            if (in.number(t + 14 + k, 2) < letter) continue; // the first part that ends at it or after
            const u32 from = in.number(t + 16 + twice + k, 2), delta = in.number(t + 16 + u64{twice} * 2 + k, 2);
            const u64 at = t + 16 + u64{twice} * 3 + k;
            const u32 offset = in.number(at, 2);
            if (letter < from) return 0;
            const u32 glyph = offset ? in.number(at + offset + u64{letter - from} * 2, 2) : letter;
            return glyph ? (glyph + delta) & 0xFFFFu : 0;
        }
    }
    return 0;
}

std::optional<std::string> familyOf(Reader& in, u64 font) {
    const u32 kind = in.number(font, 4), count = in.number(font + 4, 2);
    if (!in.good() || (kind != 0x00010000 && kind != tag("true") && kind != tag("OTTO")) || count > 200) return std::nullopt;
    std::map<u32, u64> tables;
    for (u32 i = 0; i < count; ++i) tables[in.number(font + 12 + u64{i} * 16, 4)] = in.number(font + 12 + u64{i} * 16 + 8, 4);
    for (const u32 needed : {tag("OS/2"), tag("name"), tag("cmap"), tag("hmtx"), tag("hhea")})
        if (!tables.contains(needed)) return std::nullopt;
    if (!tables.contains(tag("glyf")) && !tables.contains(tag("CFF "))) return std::nullopt; // pictures, or outlines that aren't drawn here

    const u64 os2 = tables[tag("OS/2")];
    const u32 weight = in.number(os2 + 4, 2), width = in.number(os2 + 6, 2), style = in.number(os2 + 62, 2);
    // Its letters are there and as wide as each other, whatever it says: Monaco says nothing, and fonts of symbols say all sorts of things.
    const u32 widths = in.number(tables[tag("hhea")] + 34, 2);
    const auto wide = [&](char letter) {
        const u32 glyph = glyphOf(in, tables[tag("cmap")], static_cast<u8>(letter));
        return glyph && widths ? in.number(tables[tag("hmtx")] + u64{std::min(glyph, widths - 1)} * 4, 2) : 0u;
    };
    const u32 usual = wide('M');
    const bool fixed = usual != 0 && std::ranges::all_of(std::string_view("iW.m0{a"), [&](char c) { return wide(c) == usual; });
    const bool variable = tables.contains(tag("fvar")); // it can begin with a lighter weight than its name says (SF Mono)
    const bool plain = !(style & 0x0221u) && weight >= (variable ? 250u : 350u) && weight <= 450 && width == 5; // not italic, bold or oblique
    if (!in.good() || !fixed || !plain) return std::nullopt;

    const u64 names = tables[tag("name")];
    const u32 many = in.number(names + 2, 2);
    const u64 text = names + in.number(names + 4, 2);
    std::string family;
    u32 best = 0;
    for (u32 i = 0; i < std::min(many, 500u); ++i) {
        const u64 at = names + 6 + u64{i} * 12;
        const u32 platform = in.number(at, 2), language = in.number(at + 4, 2), name = in.number(at + 6, 2), size = in.number(at + 8, 2);
        if ((name != 1 && name != 16) || size > 200 || !(platform == 3 || platform == 1 || platform == 0)) continue;
        if (platform == 3 ? language != 0x0409 : language != 0) continue;
        const std::string raw = in.bytes(text + in.number(at + 10, 2), size), s = platform == 1 ? raw : latin(raw);
        const u32 good = (name == 16 ? 10u : 0u) + (platform == 3 ? 3u : platform == 0 ? 2u : 1u); // 16: the family's own, when 1 has the weight in it
        if (!s.empty() && good > best) {
            best = good;
            family = s;
        }
    }
    if (!in.good() || family.empty()) return std::nullopt;
    if (family == ".SF NS Mono") return "SF Mono"; // the system's own, under the name one knows it by
    const bool readable = std::ranges::all_of(family, [](char c) { return c >= 32 && c < 127 && c != '='; });
    return family.front() == '.' || !readable ? std::nullopt : std::optional(family);
}

} // namespace

std::vector<FontFile> readFontFile(const fs::path& file) {
    Reader in(file);
    std::vector<FontFile> out;
    if (in.number(0, 4) != tag("ttcf")) {
        if (const auto family = familyOf(in, 0)) out.push_back({*family, file, 0});
        return out;
    }
    const u32 count = in.number(8, 4);
    for (u32 i = 0; in.good() && i < std::min(count, 64u); ++i)
        if (const auto family = familyOf(in, in.number(12 + u64{i} * 4, 4))) out.push_back({*family, file, static_cast<int>(i)});
    return out;
}

std::vector<fs::path> systemFontFolders() {
    std::vector<fs::path> out;
    const auto under = [&](const char* variable, const char* rest) {
        if (const char* root = std::getenv(variable); root && *root) out.push_back(fs::path(root) / rest);
    };
#if defined(__APPLE__)
    under("HOME", "Library/Fonts"); // one's own first: it's the one that's meant
    out.insert(out.end(), {"/Library/Fonts", "/System/Library/Fonts"});
#elif defined(_WIN32)
    under("LOCALAPPDATA", "Microsoft/Windows/Fonts");
    under("WINDIR", "Fonts");
#else
    under("HOME", ".local/share/fonts");
    under("HOME", ".fonts");
    out.insert(out.end(), {"/usr/local/share/fonts", "/usr/share/fonts"});
#endif
    return out;
}

std::vector<FontFile> fixedWidthFonts(const std::vector<fs::path>& folders) {
    std::vector<FontFile> out;
    usize seen = 0;
    for (const fs::path& folder : folders) {
        std::vector<fs::path> files;
        std::error_code ec;
        for (fs::recursive_directory_iterator it(folder, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end && ++seen < 20000; it.increment(ec)) {
            std::string kind = it->path().extension().string();
            std::ranges::transform(kind, kind.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (kind == ".ttf" || kind == ".otf" || kind == ".ttc" || kind == ".otc") files.push_back(it->path());
        }
        std::ranges::sort(files); // the same each time
        for (const fs::path& file : files)
            for (FontFile& f : readFontFile(file))
                if (std::ranges::find(out, f.family, &FontFile::family) == out.end()) out.push_back(std::move(f));
    }
    std::ranges::sort(out, {}, &FontFile::family);
    return out;
}

} // namespace ayana::editor
