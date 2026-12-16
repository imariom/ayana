#pragma once

// Crash reports (D-204): when the program crashes or fails an assertion, a text file with what happened, the stack and
// the last log lines is written to a local folder. Nothing is ever sent anywhere.

#include <filesystem>
#include <string_view>

namespace ayana {

// Starts writing reports to `folder`/crash-<date>-<process>.txt (Windows: a .dmp minidump beside it). The
// folder (and the one it's in) is made when a crash needs it. `program` names the report ("Ayana Editor"). Calling
// again changes both. The crash then goes on as it would have: the same exit code, and the system's own crash report.
// Off in sanitizer builds, which report crashes themselves.
void installCrashReports(const std::filesystem::path& folder, std::string_view program);

// The newest report in `folder` written after `since`'s last write time (a file; may not exist: every report counts).
// Empty if there's none. Keeps the newest 20 reports and deletes older ones.
std::filesystem::path newestCrashReport(const std::filesystem::path& folder, const std::filesystem::path& since);

// Crashes on purpose, for tests: "segv", "abort", "assert" or "exception". False for another name.
bool crashOnPurpose(std::string_view how);

} // namespace ayana
