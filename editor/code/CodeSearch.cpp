#include "CodeSearch.h"

#include <algorithm>
#include <fstream>
#include <iterator>

namespace ayana::editor {

namespace fs = std::filesystem;

namespace {

constexpr std::uintmax_t kLargest = 4 * 1024 * 1024; // bytes, as the panel has it
constexpr usize kLongest = 400;                      // of a line that's shown, in bytes

bool insideLetter(const std::string& s, usize i) { return i < s.size() && (static_cast<unsigned char>(s[i]) & 0xC0) == 0x80; }

} // namespace

bool isScript(const fs::path& file) {
    const CodeLanguage l = codeLanguageOf(file.filename().string());
    return l == CodeLanguage::Lua || l == CodeLanguage::CSharp || l == CodeLanguage::Cpp || l == CodeLanguage::Slang;
}

std::vector<fs::path> scriptsOf(const fs::path& project) {
    std::vector<fs::path> all;
    for (const char* folder : {"Assets", "Packages", "Source"}) {
        const auto from = all.size();
        std::error_code ec;
        for (fs::recursive_directory_iterator it(project / folder, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
            const std::string name = it->path().filename().string();
            std::error_code one;
            if (it->is_directory(one)) {
                if (name.starts_with('.') || name == "build") it.disable_recursion_pending(); // what tools leave there
            } else if (isScript(it->path()) && it->is_regular_file(one)) {
                all.push_back(it->path().lexically_normal());
            }
        }
        std::ranges::sort(all.begin() + static_cast<std::ptrdiff_t>(from), all.end());
    }
    return all;
}

CodeFound findInScripts(const fs::path& project, const CodeBuffer::Find& what, const std::map<fs::path, std::string>& open, const std::atomic<bool>& stop, usize most) {
    CodeFound found;
    if (what.text.empty()) return found;
    for (const fs::path& file : scriptsOf(project)) {
        if (stop) break;
        std::string text;
        if (const auto here = open.find(file); here != open.end()) {
            text = here->second;
        } else {
            std::error_code ec;
            if (fs::file_size(file, ec) > kLargest || ec) continue;
            std::ifstream in(file, std::ios::binary);
            text.assign(std::istreambuf_iterator<char>(in), {});
        }
        if (text.find('\0') != std::string::npos) continue;
        ++found.searched;
        CodeBuffer buffer;
        buffer.open(text, CodeLanguage::Plain);
        CodeHits hits{file, file.lexically_relative(project).generic_string(), {}};
        for (const CodeRange& r : buffer.findAll(what, most - found.hits)) {
            const std::string& line = buffer.lines()[static_cast<usize>(r.from.line)];
            const usize at = static_cast<usize>(r.from.column);
            // From the first letter; in a line that's very long, from a little before what was found.
            usize from = std::min(line.find_first_not_of(" \t"), at);
            if (at - from > kLongest / 2) from = at - kLongest / 4;
            while (insideLetter(line, from)) ++from;
            usize to = std::min(line.size(), from + kLongest);
            while (insideLetter(line, to)) --to;
            const usize until = r.to.line == r.from.line ? static_cast<usize>(r.to.column) : line.size();
            hits.all.push_back({r, line.substr(from, to - from), static_cast<int>(at - from), static_cast<int>(std::clamp(until, at, std::max(to, at)) - from)});
        }
        if (hits.all.empty()) continue;
        found.hits += hits.all.size();
        found.files.push_back(std::move(hits));
        if (found.hits >= most) {
            found.more = true;
            break;
        }
    }
    return found;
}

} // namespace ayana::editor
