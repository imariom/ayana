#pragma once

// The tools outside AI agents call (M3-B0, D-163): names, descriptions and JSON Schemas for MCP's tools/list, and
// the read tools themselves. Read tools only look at the state they're given; `propose` and the run tools need the
// editor's UI and are carried out by the server (Tool::Kind says which).

#include "ValueJson.h"

#include <ayana/assets/AssetDatabase.h>
#include <ayana/assets/Project.h>
#include <ayana/scene/Scene.h>

#include <filesystem>
#include <string>
#include <vector>

namespace ayana::flow {
class Catalog;
}

namespace ayana::editor::assist {

// What the read tools look at. Pointers may be null when there is no project.
struct ToolContext {
    const scene::Scene* scene = nullptr;
    std::string scenePath; // the open scene's asset path; "" if it was never saved
    bool sceneDirty = false;
    const assets::Project* project = nullptr;
    const assets::AssetDatabase* assets = nullptr;
    std::vector<scene::EntityId> selection; // the primary last
    std::filesystem::path manifest;         // <project>/Library/ayana-manifest.json
    bool playing = false;                   // Play mode is on
    const flow::Catalog* nodes = nullptr;   // Flow's (get_api)
    Json hotReload;                         // the last script reload (get_hot_reload); null: none yet
};

struct ToolResult {
    Json value;        // the answer (structuredContent)
    std::string error; // non-empty: the call failed, with a message the agent can act on
    std::string imagePng; // a picture to send with the answer (screenshot), as PNG bytes
};

struct Tool {
    enum class Kind { Read, Propose, Run };
    std::string name;
    std::string title;
    std::string description;
    Json inputSchema;
    Kind kind = Kind::Read;
};

// Every tool, in a fixed order (MCP asks for a deterministic tools/list).
const std::vector<Tool>& tools();
const Tool* findTool(std::string_view name);

// Runs a Read tool. Arguments are checked here: unknown or wrong ones are an error result, not an exception.
ToolResult runReadTool(const Tool& tool, const Json& arguments, const ToolContext& ctx);

// Checks a Run tool's arguments ("" when they're right). The editor carries the tool out.
std::string checkRunArguments(const Tool& tool, const Json& arguments);

// playtest's options as ayana-player arguments (after --headless --project ...): --max-seconds, --seed, --scene,
// --watch, --hold, --click. They go through a shell, so every string is limited to characters that are plain inside
// double quotes on every OS (no ", %, !, ^, $, `, \ or control characters); `error` says which one isn't.
std::vector<std::string> playtestArguments(const Json& arguments, std::string& error);
inline constexpr double kPlaytestDefaultSeconds = 5.0;
inline constexpr double kPlaytestMaxSeconds = 60.0;

} // namespace ayana::editor::assist
