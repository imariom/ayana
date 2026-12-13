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
};

struct ToolResult {
    Json value;        // the answer (structuredContent)
    std::string error; // non-empty: the call failed, with a message the agent can act on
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

} // namespace ayana::editor::assist
