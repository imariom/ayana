#pragma once

#include <ayana/core/Diagnostic.h>
#include <ayana/core/Types.h>

#include <string>
#include <vector>

namespace ayana::editor {

// Events on the editor's EventBus (EditorContext::events; M3-B readiness item f, D-051). Plain structs:
// subscribers copy what they keep.

// A script language's code is being rebuilt / was reloaded / failed. Lua reloads publish Compiling and
// then Reloaded or Failed in the same frame; C# and C++ builds (M3 steps 9, 12) post them from their
// build threads.
struct ScriptReloadEvent {
    enum class State : u8 { Compiling, Reloaded, Failed };
    State state = State::Compiling;
    std::string language;              // "Lua", "C#", "C++"
    std::vector<std::string> files;    // asset paths that changed
    double milliseconds = 0.0;         // Reloaded / Failed: build + reload time
    usize instances = 0;               // objects running the reloaded code (0 in edit mode)
    std::vector<Diagnostic> diagnostics; // Failed: why
};

} // namespace ayana::editor
