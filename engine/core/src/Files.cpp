#include "ayana/core/Files.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <string_view>

namespace ayana {

namespace fs = std::filesystem;

namespace {

// The file: the header, the contents, then the list of files:
//   "AYANAPAK", version (u32), file count (u32), the list's offset (u64) and size (u64)
//   per file: path length (u32), path, offset (u64), size (u64)
// Numbers are little-endian, as on every system Ayana runs on.
constexpr std::string_view kMagic = "AYANAPAK";
constexpr u32 kVersion = 1;
constexpr u64 kHeaderSize = 8 + 4 + 4 + 8 + 8;

struct Range {
    u64 offset = 0, size = 0;
};

struct Pack {
    fs::path file;
    std::string prefix; // the pack's path and a '/'
    std::map<std::string, Range, std::less<>> files;
};

std::shared_mutex g_mutex;
std::vector<std::unique_ptr<Pack>> g_packs; // never removed: pointers stay valid

// The pack `path` is in, and its path there ("" for the pack itself).
std::pair<const Pack*, std::string> find(const fs::path& path) {
    const std::shared_lock lock(g_mutex);
    if (g_packs.empty()) return {};
    const std::string p = path.lexically_normal().generic_string() + '/';
    for (const auto& pack : g_packs)
        if (p.starts_with(pack->prefix)) {
            std::string inside = p.substr(pack->prefix.size());
            while (!inside.empty() && inside.back() == '/') inside.pop_back();
            return {pack.get(), std::move(inside)};
        }
    return {};
}

std::optional<std::vector<u8>> readRange(const fs::path& file, u64 offset, u64 size) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return std::nullopt;
    std::vector<u8> bytes(static_cast<usize>(size));
    in.seekg(static_cast<std::streamoff>(offset));
    if (size > 0 && !in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size))) return std::nullopt;
    return bytes;
}

template <typename T>
bool take(const std::vector<u8>& from, usize& at, T& out) {
    if (from.size() - at < sizeof(T)) return false;
    std::memcpy(&out, from.data() + at, sizeof(T));
    at += sizeof(T);
    return true;
}

template <typename T>
void put(std::ostream& out, T value) {
    std::array<char, sizeof(T)> bytes;
    std::memcpy(bytes.data(), &value, sizeof(T));
    out.write(bytes.data(), sizeof(T));
}

} // namespace

std::optional<std::vector<u8>> readFile(const fs::path& path) {
    if (const auto [pack, inside] = find(path); pack) {
        const auto it = pack->files.find(inside);
        if (it == pack->files.end()) return std::nullopt;
        return readRange(pack->file, it->second.offset, it->second.size);
    }
    std::error_code ec;
    if (!fs::is_regular_file(path, ec)) return std::nullopt;
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) return std::nullopt;
    const std::streamoff size = in.tellg();
    if (size < 0) return std::nullopt;
    std::vector<u8> bytes(static_cast<usize>(size));
    in.seekg(0);
    if (size > 0 && !in.read(reinterpret_cast<char*>(bytes.data()), size)) return std::nullopt;
    return bytes;
}

std::optional<std::vector<u8>> readFile(const fs::path& path, u64 from, u64 size) {
    const std::optional<u64> all = fileSize(path);
    if (!all || from > *all || size > *all - from) return std::nullopt;
    if (const auto [pack, inside] = find(path); pack) return readRange(pack->file, pack->files.find(inside)->second.offset + from, size);
    return readRange(path, from, size);
}

std::optional<u64> fileSize(const fs::path& path) {
    if (const auto [pack, inside] = find(path); pack) {
        const auto it = pack->files.find(inside);
        return it == pack->files.end() ? std::nullopt : std::optional<u64>(it->second.size);
    }
    std::error_code ec;
    const u64 size = fs::file_size(path, ec);
    return ec ? std::nullopt : std::optional<u64>(size);
}

std::optional<std::string> readTextFile(const fs::path& path) {
    const std::optional<std::vector<u8>> bytes = readFile(path);
    if (!bytes) return std::nullopt;
    return std::string(bytes->begin(), bytes->end());
}

bool mountPack(const fs::path& file, std::string& error) {
    const auto damaged = [&] {
        error = file.string() + " is damaged";
        return false;
    };
    std::error_code ec;
    const u64 total = fs::file_size(file, ec);
    if (ec) {
        error = "can't open " + file.string();
        return false;
    }
    if (total < kHeaderSize) return damaged();
    const std::optional<std::vector<u8>> head = readRange(file, 0, kHeaderSize);
    if (!head || std::memcmp(head->data(), kMagic.data(), kMagic.size()) != 0) {
        error = file.string() + " isn't an Ayana pack file";
        return false;
    }
    usize at = kMagic.size();
    u32 version = 0, count = 0;
    u64 listOffset = 0, listSize = 0;
    take(*head, at, version);
    take(*head, at, count);
    take(*head, at, listOffset);
    take(*head, at, listSize);
    if (version != kVersion) {
        error = std::format("{} has pack version {}, not {}", file.string(), version, kVersion);
        return false;
    }
    if (listOffset > total || listSize > total - listOffset) return damaged();
    const std::optional<std::vector<u8>> list = readRange(file, listOffset, listSize);
    if (!list) return damaged();
    auto pack = std::make_unique<Pack>();
    pack->file = file.lexically_normal();
    pack->prefix = pack->file.generic_string() + '/';
    at = 0;
    for (u32 i = 0; i < count; ++i) {
        u32 length = 0;
        if (!take(*list, at, length) || list->size() - at < length) return damaged();
        std::string path(reinterpret_cast<const char*>(list->data()) + at, length);
        at += length;
        Range r;
        if (!take(*list, at, r.offset) || !take(*list, at, r.size)) return damaged();
        if (r.offset > total || r.size > total - r.offset) return damaged();
        pack->files.emplace(std::move(path), r);
    }
    const std::unique_lock lock(g_mutex);
    g_packs.push_back(std::move(pack));
    return true;
}

std::optional<std::vector<PackedFile>> packedFiles(const fs::path& folder) {
    const auto [pack, inside] = find(folder);
    if (!pack) return std::nullopt;
    const std::string prefix = inside.empty() ? std::string() : inside + '/';
    std::vector<PackedFile> out;
    for (const auto& [path, range] : pack->files)
        if (path.starts_with(prefix)) out.push_back({path.substr(prefix.size()), range.size});
    return out;
}

bool inPack(const fs::path& path) { return find(path).first != nullptr; }

bool writePack(const fs::path& pack, std::vector<PackSource> files, std::string& error) {
    std::sort(files.begin(), files.end(), [](const PackSource& a, const PackSource& b) { return a.path < b.path; });
    std::ofstream out(pack, std::ios::binary | std::ios::trunc);
    const auto header = [&](u64 listOffset, u64 listSize) {
        out.write(kMagic.data(), static_cast<std::streamsize>(kMagic.size()));
        put(out, kVersion);
        put(out, static_cast<u32>(files.size()));
        put(out, listOffset);
        put(out, listSize);
    };
    header(0, 0);
    std::vector<Range> ranges;
    u64 at = kHeaderSize;
    for (const PackSource& f : files) {
        const std::optional<std::vector<u8>> bytes = readFile(f.file);
        if (!bytes) {
            error = "can't read " + f.file.string();
            return false;
        }
        out.write(reinterpret_cast<const char*>(bytes->data()), static_cast<std::streamsize>(bytes->size()));
        ranges.push_back({at, bytes->size()});
        at += bytes->size();
    }
    u64 listSize = 0;
    for (usize i = 0; i < files.size(); ++i) {
        put(out, static_cast<u32>(files[i].path.size()));
        out.write(files[i].path.data(), static_cast<std::streamsize>(files[i].path.size()));
        put(out, ranges[i].offset);
        put(out, ranges[i].size);
        listSize += 4 + files[i].path.size() + 16;
    }
    out.seekp(0);
    header(at, listSize);
    out.close();
    if (!out) {
        error = "can't write " + pack.string();
        return false;
    }
    return true;
}

} // namespace ayana
