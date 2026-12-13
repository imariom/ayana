#pragma once

#include "ayana/core/FrameStats.h"

#include <cstdint>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>

namespace ayana::editor {

// Resident memory of this process in bytes (0 if unknown); in core for the player too.
using ayana::processMemoryBytes;
// Current git branch of the working directory, or empty.
std::string gitBranch();
// Polls `git status` for the working directory on a background thread
// (every few seconds) so the status bar never blocks on git.
class GitStatus {
public:
    struct Info {
        std::string branch; // empty: not a git repository / git unavailable
        int changes = -1;   // changed + untracked files, -1 until known
    };
    GitStatus();
    ~GitStatus();
    GitStatus(const GitStatus&) = delete;
    GitStatus& operator=(const GitStatus&) = delete;
    Info info() const;

private:
    void poll();
    mutable std::mutex m_mutex;
    Info m_info;
    std::condition_variable_any m_cv;
    std::jthread m_thread;
};

// Per-user settings directory for the editor (created on demand).
std::string userSettingsDir();

} // namespace ayana::editor
