#pragma once

#include "CodeBuffer.h"

#include <atomic>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

// Finding a text in all of a project's scripts (TODO 8.3, D-423): Lua, C#, C++ and shaders alike, in Assets, Source and Packages.
namespace ayana::editor {

struct CodeHit {
    CodeRange range;  // in the file
    std::string line; // the line it begins on, without what's before its first letter
    int from = 0, to = 0; // where it is in `line`
};
struct CodeHits { // those of one file
    std::filesystem::path file;
    std::string name; // from the project's folder, with "/"
    std::vector<CodeHit> all;
};
struct CodeFound {
    std::vector<CodeHits> files; // those with hits, in the order of their names
    usize hits = 0, searched = 0;
    bool more = false; // it stopped at `most`
};

bool isScript(const std::filesystem::path& file); // one that's searched, by its name
std::vector<std::filesystem::path> scriptsOf(const std::filesystem::path& project); // in the order of their names

// `open`: files whose text here isn't what's on disk; that text is searched. Gives up, with what it has, once `stop` is set.
CodeFound findInScripts(const std::filesystem::path& project, const CodeBuffer::Find& what, const std::map<std::filesystem::path, std::string>& open, const std::atomic<bool>& stop, usize most = 2000);

} // namespace ayana::editor
