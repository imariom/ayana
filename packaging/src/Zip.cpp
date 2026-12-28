// A .zip of a packaged game (D-384), the same on every system and with no other program: zip tools differ, and Windows' own forgets which files are
// programs.
#include "ayana/packaging/Package.h"

#include <ayana/core/Files.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <ctime>
#include <format>
#include <fstream>
#include <vector>

extern "C" unsigned char* stbi_zlib_compress(unsigned char* data, int size, int* out, int quality); // stb_image_write.h has it, but doesn't say so

namespace ayana::packaging {

namespace fs = std::filesystem;

namespace {
u32 crcOf(const std::vector<u8>& bytes) {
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
struct Writer {
    std::vector<u8> bytes;
    void u16le(u32 v) {
        bytes.push_back(static_cast<u8>(v));
        bytes.push_back(static_cast<u8>(v >> 8));
    }
    void u32le(u32 v) {
        u16le(v & 0xFFFF);
        u16le(v >> 16);
    }
    void text(const std::string& s) { bytes.insert(bytes.end(), s.begin(), s.end()); }
};
} // namespace

bool writeZip(const fs::path& folder, const fs::path& zip, std::string& error) {
    std::error_code ec;
    std::vector<fs::path> files;
    for (auto it = fs::recursive_directory_iterator(folder, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec))
        if (it->is_regular_file(ec)) files.push_back(it->path());
    if (ec || files.empty()) {
        error = "can't read " + folder.string();
        return false;
    }
    std::sort(files.begin(), files.end());
    const std::time_t now = std::time(nullptr);
    std::tm t{};
#if defined(_WIN32)
    localtime_s(&t, &now);
#else
    localtime_r(&now, &t);
#endif
    const u32 time = static_cast<u32>(t.tm_hour << 11 | t.tm_min << 5 | t.tm_sec / 2), date = static_cast<u32>((t.tm_year - 80) << 9 | (t.tm_mon + 1) << 5 | t.tm_mday);
    fs::path partial = zip;
    partial += ".partial";
    std::ofstream out(partial, std::ios::binary | std::ios::trunc);
    const auto put = [&](const std::vector<u8>& b) { out.write(reinterpret_cast<const char*>(b.data()), static_cast<std::streamsize>(b.size())); };
    Writer directory;
    u64 at = 0;
    const auto fail = [&](std::string why) {
        error = std::move(why);
        out.close();
        fs::remove(partial, ec);
        return false;
    };
    for (const fs::path& file : files) {
        const auto read = readFile(file);
        if (!read) return fail("can't read " + file.string());
        std::vector<u8> plain(read->begin(), read->end());
        const u32 crc = crcOf(plain);
        std::vector<u8> packed;
        if (!plain.empty() && plain.size() < (1u << 30)) {
            int size = 0;
            if (unsigned char* z = stbi_zlib_compress(plain.data(), static_cast<int>(plain.size()), &size, 8)) {
                if (size > 6) packed.assign(z + 2, z + size - 4); // without zlib's own header and sum
                std::free(z);
            }
        }
        const bool deflated = !packed.empty() && packed.size() < plain.size();
        const std::vector<u8>& data = deflated ? packed : plain;
        const std::u8string u8name = (folder.filename() / fs::relative(file, folder, ec)).generic_u8string();
        const std::string name(u8name.begin(), u8name.end());
        if (at + data.size() + 1024 > 0xFFFFFFFFu || plain.size() > 0xFFFFFFFFu || files.size() > 0xFFFE) return fail("the game is larger than a .zip can be (4 GB)");
        const auto fields = [&](Writer& w) { // what a file's own header and the directory share
            w.u16le(20);
            w.u16le(1u << 11); // the name is UTF-8
            w.u16le(deflated ? 8 : 0);
            w.u16le(time);
            w.u16le(date);
            w.u32le(crc);
            w.u32le(static_cast<u32>(data.size()));
            w.u32le(static_cast<u32>(plain.size()));
            w.u16le(static_cast<u32>(name.size()));
            w.u16le(0);
        };
        Writer header;
        header.u32le(0x04034b50);
        fields(header);
        header.text(name);
        directory.u32le(0x02014b50);
        directory.u16le(3u << 8 | 20u); // made on Unix: the permissions below count
        fields(directory);
        for (int i = 0; i < 3; ++i) directory.u16le(0);
        const bool program = (fs::status(file, ec).permissions() & fs::perms::owner_exec) != fs::perms::none;
        directory.u32le((program ? 0100755u : 0100644u) << 16);
        directory.u32le(static_cast<u32>(at));
        directory.text(name);
        put(header.bytes);
        put(data);
        at += header.bytes.size() + data.size();
    }
    Writer end;
    end.u32le(0x06054b50);
    end.u32le(0);
    end.u16le(static_cast<u32>(files.size()));
    end.u16le(static_cast<u32>(files.size()));
    end.u32le(static_cast<u32>(directory.bytes.size()));
    end.u32le(static_cast<u32>(at));
    end.u16le(0);
    put(directory.bytes);
    put(end.bytes);
    out.close();
    if (!out) return fail("can't write " + zip.string());
    fs::rename(partial, zip, ec);
    return !ec || fail("can't write " + zip.string() + ": " + ec.message());
}

} // namespace ayana::packaging
