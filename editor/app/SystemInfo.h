#pragma once

#include <cstdint>
#include <string>

namespace ayana::editor {

// Resident memory of this process in bytes (0 if unknown).
std::uint64_t processMemoryBytes();
// Current git branch of the working directory, or empty.
std::string gitBranch();
// Per-user settings directory for the editor (created on demand).
std::string userSettingsDir();

} // namespace ayana::editor
