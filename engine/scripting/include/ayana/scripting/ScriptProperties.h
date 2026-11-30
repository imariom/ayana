#pragma once

#include "ayana/scene/Components.h"

#include <string>
#include <string_view>
#include <vector>

namespace ayana::scripting {

// The properties a script declares, read without running it (D-035): a
// top-level table literal named `properties`,
//
//   properties = {
//       speed = 6,             -- number
//       jump_height = 2.5,
//       can_double_jump = true,
//       greeting = "hi",
//       spawn_offset = vec(0, 1, 0),
//   }
//
// (`local properties = { ... }` works too). Values must be literals (numbers,
// booleans, strings, or vec(x, y, z) with number arguments); other entries are
// skipped with a message in `problems`. Declaration order is kept. When the
// script runs, the entity's overrides (ScriptEntry::properties) replace the
// defaults in that table before on_start.
std::vector<scene::ScriptProperty> parseScriptProperties(std::string_view source,
                                                         std::vector<std::string>* problems = nullptr);

} // namespace ayana::scripting
