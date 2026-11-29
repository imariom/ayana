#pragma once

#include "ayana/core/Types.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ayana {

enum class DiagnosticSeverity : u8 { Error, Warning, Info };

const char* toString(DiagnosticSeverity severity);

// A located message from a compiler, a script runtime or the hot-reload pipeline (M3-B readiness item e).
// The Console shows it on its log entry and opens `file` at `line` / `column` when the row is clicked.
struct Diagnostic {
    std::string file;  // as reported: an asset path ("Scripts/player.lua") or an absolute path
    u32 line = 0;      // 1-based; 0 = unknown
    u32 column = 0;    // 1-based; 0 = unknown
    DiagnosticSeverity severity = DiagnosticSeverity::Error;
    std::string code;  // "CS0103", "C2065", "-Wunused-variable"; empty when the tool gives none
    std::string message;

    friend bool operator==(const Diagnostic&, const Diagnostic&) = default;
};

// A Luau error ("Scripts/player.lua:12: attempt to index nil"), when it names a .lua / .luau file.
// Only the first line is parsed; `message` is the rest of that line.
std::optional<Diagnostic> parseLuaError(std::string_view text);

// One line of compiler output, in any of the formats the M3 toolchains print:
//   MSBuild / C#:   path(12,5): error CS0103: The name 'x' does not exist [project.csproj]
//   MSVC:           path(12): error C2065: 'x': undeclared identifier
//   clang / gcc:    path:12:5: error: use of undeclared identifier 'x' [-Wflag]
std::optional<Diagnostic> parseCompilerLine(std::string_view line);

// Every diagnostic in a block of compiler output, in order, without duplicates (MSBuild repeats its
// errors in the build summary).
std::vector<Diagnostic> parseCompilerOutput(std::string_view output);

} // namespace ayana
