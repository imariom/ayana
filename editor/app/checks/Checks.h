#pragma once

#include <ayana/core/Types.h>

#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace ayana::editor {

// The scripted editor checks (`--debug-…`, D-153): each observation is a check(condition, what). A failed check,
// or any error logged during the run, fails it: the editor prints what failed and exits with code 1.
class CheckRun {
public:
    CheckRun() = default;
    ~CheckRun();
    CheckRun(const CheckRun&) = delete;
    CheckRun& operator=(const CheckRun&) = delete;

    // Starts collecting: `name` is the check's flag without "--debug-" (for the report).
    void begin(std::string name);
    bool active() const { return m_sink != nullptr; }

    // Records one observation. Returns `ok`, so a script can stop early when a step it depends on failed.
    bool check(bool ok, std::string_view what);

    // An error the script provokes on purpose (a damaged file, say): the next `count` errors don't fail the run.
    void expectErrors(int count);
    // Errors that come in an unknown number (a compiler's output) are allowed while on. Returns how many were logged
    // since the last call, so the script can check the failure it provoked really came.
    int allowErrors(bool on);

    // Ends the run: logs a one-line summary and returns the number of failures.
    int finish();

    int passed() const { return m_passed; }
    std::vector<std::string> failures() const;

private:
    class Sink;
    std::string m_name;
    std::shared_ptr<Sink> m_sink;
    int m_passed = 0;
};

} // namespace ayana::editor
