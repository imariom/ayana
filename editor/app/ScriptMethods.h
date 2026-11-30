#pragma once

// The methods an object's scripts have that UI events can call (polish 3.17, the Events picker): Lua
// `function name(self, ...)`, C# `public void Name()` or `Name(Entity sender)`, C++ `AYANA_METHOD(Type, name)`.
// Read from the script files (cached until a file changes), so new methods appear without building.

#include <ayana/scene/Scene.h>

#include <string>
#include <vector>

namespace ayana::editor {

struct EditorContext;

struct ScriptMethod {
    std::string script; // "PauseMenu", "menu" (the class, or the Lua file's name)
    std::string method; // as written in the script
};
std::vector<ScriptMethod> scriptMethods(const EditorContext& ctx, scene::EntityId e);

} // namespace ayana::editor
