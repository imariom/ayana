#pragma once

// Where the engine's own files are (D-203): an installed copy finds them relative to its executable, a development
// build in the source and build folders it was made from.

#include <filesystem>
#include <string>
#include <string_view>

namespace ayana {

// The folder of the running executable (symbolic links resolved). The current folder when the system won't say.
const std::filesystem::path& executableDir();

// <install>/share/ayana for an executable in <install>/bin, Contents/Resources/ayana for one in Ayana.app (D-234); empty
// in a development build.
const std::filesystem::path& installedData();

// The root that samples/, docs/ and editor/assets/ are under: installedData(), else `sourceDir`.
std::filesystem::path resourceRoot(const std::filesystem::path& sourceDir);

// A build tool (cmake, dotnet, ...): `configured` (the one the engine was built with) if it's still there, else
// `name` from PATH or the usual install folders, else `name` itself.
std::string findTool(const std::string& configured, std::string_view name);

} // namespace ayana
