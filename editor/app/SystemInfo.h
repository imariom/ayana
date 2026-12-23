#pragma once

#include "ayana/core/FrameStats.h"

#include <string>

namespace ayana::editor {

// Resident memory of this process in bytes (0 if unknown); in core for the player too.
using ayana::processMemoryBytes;

// Per-user settings directory for the editor (created on demand).
std::string userSettingsDir();

} // namespace ayana::editor
