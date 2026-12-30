// Reads a .zip that someone else made (D-405), so everything in it is checked: names, sizes and sums. stb_image has the decompression.
#include "Crc.h"
#include "ayana/packaging/PackageSources.h"

#include <ayana/core/Files.h>

#include <algorithm>
#include <cctype>
#include <format>
#include <fstream>
#include <set>

extern "C" int stbi_zlib_decode_noheader_buffer(char* out, int outSize, const char* in, int inSize); // stb_image.h has it; ayana_assets compiles it

namespace ayana::packaging {

namespace fs = std::filesystem;

namespace {
constexpr u64 kLargestFile = 1u << 30, kLargestZip = 0xFFFFFFFFu, kLargestAll = u64{4} << 30;

struct Reader {
    const std::vector<u8>& bytes;
    bool has(u64 at, u64 size) const { return at <= bytes.size() && size <= bytes.size() - at; }
    u32 u16le(u64 at) const { return static_cast<u32>(bytes[at] | bytes[at + 1] << 8); }
    u32 u32le(u64 at) const { return u16le(at) | u16le(at + 2) << 16; }
};

// Whether it's UTF-8, in its one right form. Windows can't make a name of anything else: it throws.
bool isUtf8(std::string_view s) {
    for (usize i = 0; i < s.size();) {
        const auto byte = [&](usize at) { return at < s.size() ? static_cast<unsigned char>(s[at]) : 0u; };
        const u32 first = byte(i);
        const usize more = first < 0x80 ? 0 : first >= 0xC2 && first < 0xE0 ? 1 : first >= 0xE0 && first < 0xF0 ? 2 : first >= 0xF0 && first < 0xF5 ? 3 : 4;
        if (more == 4) return false;
        u32 code = more == 0 ? first : first & (0x3Fu >> more);
        for (usize k = 1; k <= more; ++k) {
            if ((byte(i + k) & 0xC0) != 0x80) return false;
            code = code << 6 | (byte(i + k) & 0x3F);
        }
        if ((more == 2 && code < 0x800) || (more == 3 && code < 0x10000) || code > 0x10FFFF || (code >= 0xD800 && code < 0xE000)) return false;
        i += more + 1;
    }
    return true;
}

// A name that means the same file, inside the folder, on every system.
bool safeName(std::string_view name) {
    if (name.empty() || name.size() > 400 || !isUtf8(name)) return false;
    while (true) {
        const usize slash = name.find('/');
        const std::string_view part = name.substr(0, slash);
        if (part.empty() || part.back() == '.' || part.back() == ' ') return false; // also "." and ".."
        for (const char c : part)
            if (static_cast<unsigned char>(c) < 32 || std::string_view("\\:*?\"<>|").find(c) != std::string_view::npos) return false;
        std::string stem;
        for (const char c : part.substr(0, part.find('.'))) stem += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        static constexpr std::string_view kDevices[] = {"con", "prn", "aux", "nul"};
        if (std::ranges::find(kDevices, stem) != std::end(kDevices)) return false;
        if (stem.size() == 4 && (stem.starts_with("com") || stem.starts_with("lpt")) && stem[3] >= '0' && stem[3] <= '9') return false;
        if (slash == std::string_view::npos) return true;
        name.remove_prefix(slash + 1);
    }
}
} // namespace

bool readZip(const fs::path& zip, const fs::path& to, std::string& error) {
    const auto fail = [&](std::string why) {
        error = std::format("{}: {}", zip.filename().string(), why);
        return false;
    };
    const auto size = fileSize(zip);
    if (!size) return fail("it can't be read");
    if (*size > kLargestZip) return fail("it's larger than 4 GB");
    const auto bytes = readFile(zip);
    if (!bytes) return fail("it can't be read");
    const Reader in{*bytes};
    // The end record is the last thing in it, before a comment of up to 64 KB.
    constexpr u64 kEnd = 22;
    if (bytes->size() < kEnd) return fail("it isn't a .zip");
    u64 end = bytes->size() - kEnd;
    const u64 stop = end > 0xFFFF ? end - 0xFFFF : 0;
    while (in.u32le(end) != 0x06054b50) {
        if (end == stop) return fail("it isn't a .zip");
        --end;
    }
    const u32 count = in.u16le(end + 10);
    u64 at = in.u32le(end + 16);
    if (count == 0xFFFF || at == 0xFFFFFFFFu) return fail("it's of a kind for more than 4 GB, which isn't read");
    if (in.u16le(end + 4) != 0 || in.u16le(end + 8) != count) return fail("it's one part of several");

    struct Entry {
        std::string name;
        u32 method, crc, packed, plain;
        u64 header;
    };
    std::vector<Entry> entries;
    std::set<std::string> seen; // lower case: "A.png" and "a.png" are one file on macOS and Windows
    u64 all = 0;
    for (u32 i = 0; i < count; ++i) {
        if (!in.has(at, 46) || in.u32le(at) != 0x02014b50) return fail("its list of files is damaged");
        const u32 nameSize = in.u16le(at + 28), rest = in.u16le(at + 30) + in.u16le(at + 32);
        if (!in.has(at + 46, u64{nameSize} + rest)) return fail("its list of files is damaged");
        Entry e{std::string(reinterpret_cast<const char*>(bytes->data() + at + 46), nameSize), in.u16le(at + 10), in.u32le(at + 16), in.u32le(at + 20), in.u32le(at + 24), in.u32le(at + 42)};
        const u32 flags = in.u16le(at + 8), mode = in.u32le(at + 38) >> 16;
        const bool unixMade = in.u16le(at + 4) >> 8 == 3;
        at += 46 + u64{nameSize} + rest;
        const bool folder = e.name.ends_with('/');
        if (folder) e.name.pop_back();
        if (!safeName(e.name)) return fail(isUtf8(e.name) ? std::format("'{}' can't be a file's name everywhere", e.name) : "a file's name in it isn't UTF-8");
        if (folder) continue; // made when a file is in it
        if (unixMade && (mode & 0170000) == 0120000) continue; // a link
        if (flags & 1) return fail("it has a password");
        if (e.method != 0 && e.method != 8) return fail(std::format("'{}' is compressed in a way that isn't read", e.name));
        if (e.plain > kLargestFile || (all += e.plain) > kLargestAll) return fail("what's in it is too large");
        std::string lower = e.name;
        for (char& c : lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (!seen.insert(lower).second) return fail(std::format("'{}' is in it twice", e.name));
        entries.push_back(std::move(e));
    }
    std::error_code ec;
    for (const Entry& e : entries) {
        if (!in.has(e.header, 30) || in.u32le(e.header) != 0x04034b50) return fail(std::format("'{}' is damaged", e.name));
        const u64 data = e.header + 30 + in.u16le(e.header + 26) + in.u16le(e.header + 28);
        if (!in.has(data, e.packed)) return fail(std::format("'{}' is damaged", e.name));
        std::vector<u8> plain(e.plain);
        const char* packed = reinterpret_cast<const char*>(bytes->data() + data);
        if (e.method == 0) {
            if (e.packed != e.plain) return fail(std::format("'{}' is damaged", e.name));
            std::copy_n(bytes->begin() + static_cast<std::ptrdiff_t>(data), e.plain, plain.begin());
        } else if (e.plain > 0) {
            if (e.packed > kLargestFile) return fail(std::format("'{}' is damaged", e.name));
            // Never more than was said: the buffer doesn't grow.
            if (stbi_zlib_decode_noheader_buffer(reinterpret_cast<char*>(plain.data()), static_cast<int>(e.plain), packed, static_cast<int>(e.packed)) != static_cast<int>(e.plain))
                return fail(std::format("'{}' is damaged", e.name));
        }
        if (crcOf(plain) != e.crc) return fail(std::format("'{}' is damaged", e.name));
        const fs::path file = to / fs::path(std::u8string(e.name.begin(), e.name.end()));
        fs::create_directories(file.parent_path(), ec);
        std::ofstream out(file, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char*>(plain.data()), static_cast<std::streamsize>(plain.size()));
        out.close();
        if (!out) return fail(std::format("can't write {}", file.string()));
    }
    return true;
}

} // namespace ayana::packaging
