// Finding in all of a project's scripts (TODO 8.3, D-423).
#include "../code/CodeSearch.h"

#include <doctest/doctest.h>

#include <fstream>
#include <ostream>
#include <string>

using namespace ayana::editor;
namespace fs = std::filesystem;

namespace {

struct Project {
    fs::path root = fs::temp_directory_path() / "ayana-code-search";
    Project() {
        fs::remove_all(root);
        fs::create_directories(root);
    }
    ~Project() {
        std::error_code ec;
        fs::remove_all(root, ec);
    }
    void write(const char* file, const std::string& text) const {
        fs::create_directories((root / file).parent_path());
        std::ofstream(root / file, std::ios::binary) << text;
    }
};
std::string shown(const CodeFound& found) { // "Assets/a.lua:3[word]"
    std::string s;
    for (const CodeHits& f : found.files)
        for (const CodeHit& h : f.all) s += f.name + ":" + std::to_string(h.range.from.line + 1) + "[" + h.line.substr(static_cast<size_t>(h.from), static_cast<size_t>(h.to - h.from)) + "] ";
    return s;
}

} // namespace

TEST_CASE("code search: every script of the project, in each language, and nothing else") {
    const Project p;
    p.write("Assets/Scripts/a.lua", "-- one\r\n\tlocal Door = 1\r\n");
    p.write("Assets/Scripts/B.cs", "class Door {}\n");
    p.write("Source/c.cpp", "int door;\n");
    p.write("Source/build/made.cpp", "int door;\n");
    p.write("Packages/some.one/Assets/d.lua", "door()\n");
    p.write("Assets/Shaders/e.slang", "float door;\n");
    p.write("Assets/.hidden/f.lua", "door\n");
    p.write("Assets/notes.txt", "door\n");
    p.write("Library/g.cs", "door\n");
    p.write("Assets/data.lua", std::string("door\0", 5));
    const std::atomic<bool> stop = false;
    CodeFound found = findInScripts(p.root, {"door"}, {}, stop);
    CHECK(shown(found) == "Assets/Scripts/B.cs:1[Door] Assets/Scripts/a.lua:2[Door] Assets/Shaders/e.slang:1[door] Packages/some.one/Assets/d.lua:1[door] Source/c.cpp:1[door] ");
    CHECK(found.hits == 5);
    CHECK(found.searched == 5);
    REQUIRE(found.files.size() == 5);
    CHECK(found.files[1].all[0].line == "local Door = 1"); // from its first letter
    CHECK(found.files[1].all[0].range == CodeRange{{1, 7}, {1, 11}});

    CHECK(shown(findInScripts(p.root, {"Door", true}, {}, stop)) == "Assets/Scripts/B.cs:1[Door] Assets/Scripts/a.lua:2[Door] ");
    CHECK(findInScripts(p.root, {"doo", false, true}, {}, stop).hits == 0);
    CHECK(findInScripts(p.root, {""}, {}, stop).searched == 0);

    // What's written in the panel, and not saved, counts.
    CHECK(shown(findInScripts(p.root, {"door"}, {{(p.root / "Source/c.cpp").lexically_normal(), "\n\nint doors;"}}, stop)).ends_with("Source/c.cpp:3[door] "));

    found = findInScripts(p.root, {"door"}, {}, stop, 3);
    CHECK(found.hits == 3);
    CHECK(found.more);
    const std::atomic<bool> stopped = true;
    CHECK(findInScripts(p.root, {"door"}, {}, stopped).hits == 0);
}

TEST_CASE("code search: a very long line is cut around what was found, between letters") {
    const Project p;
    std::string line;
    for (int i = 0; i < 2000; ++i) line += "é";
    p.write("Assets/long.lua", line + "door" + line);
    const std::atomic<bool> stop = false;
    const CodeFound found = findInScripts(p.root, {"door"}, {}, stop);
    REQUIRE(found.hits == 1);
    const CodeHit& h = found.files[0].all[0];
    CHECK(h.line.size() <= 400);
    CHECK(h.line.substr(static_cast<size_t>(h.from), 4) == "door");
    CHECK((static_cast<unsigned char>(h.line[0]) & 0xC0) != 0x80);
    CHECK(static_cast<unsigned char>(h.line.back()) == 0xA9); // the end of an "é"
}
