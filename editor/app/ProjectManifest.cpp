// The project's reflection manifest (M3-B readiness item a, D-053): <project>/Library/ayana-manifest.json.
//
// The engine's manifest (types, components, the script API, built by tools/reflect) plus the game code's script
// classes and their properties, by language. The editor rewrites it whenever the C# game code or the C++ module
// loads or hot-reloads, so tools (M3-B's AI features, language servers, Flow) see the project as it runs.

#include "EditorApp.h"

#include <ayana/core/Paths.h>
#include <ayana/core/Log.h>

#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <string>

namespace ayana::editor {
namespace fs = std::filesystem;

namespace {

std::string jsonString(std::string_view s) {
    std::string out = "\"";
    for (const char ch : s) {
        switch (ch) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (static_cast<unsigned char>(ch) < 0x20) out += std::format("\\u{:04x}", static_cast<unsigned>(ch));
            else out += ch;
        }
    }
    return out + "\"";
}

std::string propertyJson(const scripting::PropertyDecl& p) {
    using T = scene::ScriptValueType;
    std::string type, value;
    switch (p.type) {
    case T::Number: type = "number", value = std::format("{}", p.number); break;
    case T::Bool: type = "bool", value = p.flag ? "true" : "false"; break;
    case T::String: type = "string", value = jsonString(p.text); break;
    case T::Vector: type = "vector", value = std::format("[{}, {}, {}]", p.vector.x, p.vector.y, p.vector.z); break;
    }
    const std::string range = p.hasRange() ? std::format(", \"min\": {}, \"max\": {}", p.min, p.max) : std::string();
    return std::format("{{\"name\": {}, \"type\": \"{}\", \"default\": {}{}}}", jsonString(p.name), type, value, range);
}

} // namespace

std::string EditorApp::projectManifestJson() const {
    std::string engine = "null";
    const std::filesystem::path manifest =
        installedData().empty() ? std::filesystem::path(AYANA_ENGINE_MANIFEST) : installedData() / "ayana-manifest.json";
    if (std::ifstream in(manifest, std::ios::binary); in)
        engine.assign(std::istreambuf_iterator<char>(in), {});
    while (!engine.empty() && (engine.back() == '\n' || engine.back() == ' ')) engine.pop_back();
    if (engine.empty()) engine = "null";
    std::string scripts;
    const auto add = [&scripts](const char* language, const std::vector<EditorContext::ScriptClassInfo>& classes) {
        for (const EditorContext::ScriptClassInfo& c : classes) {
            std::string props;
            for (const scripting::PropertyDecl& p : c.properties) props += (props.empty() ? "" : ", ") + propertyJson(p);
            scripts += std::format("{}    {{\"language\": \"{}\", \"class\": {}, \"properties\": [{}]}}",
                                   scripts.empty() ? "" : ",\n", language, jsonString(c.name), props);
        }
    };
    add("C#", m_ctx.csharpClasses);
    add("C++", m_ctx.nativeClasses);
    return std::format("{{\n  \"format\": \"ayana-project-manifest\",\n  \"version\": 1,\n  \"project\": {},\n"
                       "  \"scripts\": [\n{}\n  ],\n  \"engine\": {}\n}}\n",
                       jsonString(m_project ? m_project->name : std::string()), scripts, engine);
}

void EditorApp::writeProjectManifest() {
    if (!m_project) return;
    const fs::path dir = m_project->root / "Library";
    const fs::path file = dir / "ayana-manifest.json";
    const std::string text = projectManifestJson();
    std::error_code ec;
    if (std::ifstream in(file, std::ios::binary); in) {
        if (std::string(std::istreambuf_iterator<char>(in), {}) == text) return; // unchanged
    }
    fs::create_directories(dir, ec);
    if (!fs::exists(dir / ".gitignore", ec))
        std::ofstream(dir / ".gitignore") << "# Ayana editor cache (per machine)\n*\n";
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out << text;
    if (!out) log::warn("Couldn't write {}", file.string());
}

} // namespace ayana::editor
