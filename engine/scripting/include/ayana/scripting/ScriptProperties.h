#pragma once

#include "ayana/scene/Components.h"

#include <string>
#include <string_view>
#include <vector>

namespace ayana::scripting {

// A property as a script declares it: its name, its default value and, for a number, the range the Inspector's slider
// covers (D-317). Scenes save only values (scene::ScriptProperty), so a range can change in the script alone.
struct PropertyDecl : scene::ScriptProperty {
    double min = 0.0, max = 0.0; // no range unless min < max
    double step = 0.0;           // 0: any value
    bool hasRange() const { return min < max; }
};

// The properties a script declares, read without running it (D-035): a
// top-level table literal named `properties`,
//
//   properties = {
//       speed = 6,             -- number
//       jump_height = 2.5,
//       can_double_jump = true,
//       greeting = "hi",
//       spawn_offset = vec(0, 1, 0),
//       volume = range(0.8, 0, 1),     -- a number from 0 to 1: a slider; a fourth number is its step
//   }
//
// (`local properties = { ... }` works too). Values must be literals (numbers,
// booleans, strings, or vec(x, y, z) and range(value, min, max) with number arguments); other entries are
// skipped with a message in `problems`. Declaration order is kept. When the
// script runs, the entity's overrides (ScriptEntry::properties) replace the
// defaults in that table before on_start.
std::vector<PropertyDecl> parseScriptProperties(std::string_view source,
                                                std::vector<std::string>* problems = nullptr);

} // namespace ayana::scripting
