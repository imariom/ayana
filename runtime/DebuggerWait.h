#pragma once

// ayana-player --wait-for-debugger [--debugger-timeout S] (M3 step 15, D-064): holds the game before OnStart
// until a debugger is attached (native: lldb, gdb, Visual Studio; managed: Debugger.IsAttached), so a breakpoint
// in a script's OnStart is hit. The wait is wall-clock time before the first simulated frame, so headless runs
// stay deterministic.

#include <ayana/core/Debugger.h>
#include <ayana/core/Log.h>
#include <ayana/core/Time.h>

#include <chrono>
#include <format>
#include <functional>
#include <string>
#include <thread>

namespace ayana::runtime {

// True once a debugger is attached; false when `timeoutSeconds` (> 0) passed first.
inline bool waitForDebugger(const std::function<bool()>& managedAttached, double timeoutSeconds) {
    const auto attached = [&] { return nativeDebuggerAttached() || (managedAttached && managedAttached()); };
    if (attached()) {
        log::info("Debugger attached (process {})", currentProcessId());
        return true;
    }
    log::info("Waiting for a debugger: attach to process {}{}", currentProcessId(),
              timeoutSeconds > 0.0 ? std::format(" (up to {} s)", timeoutSeconds) : std::string());
    const Stopwatch clock;
    while (!attached()) {
        if (timeoutSeconds > 0.0 && clock.elapsedSeconds() >= timeoutSeconds) {
            log::warn("No debugger attached after {} s: starting without one", timeoutSeconds);
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    log::info("Debugger attached (process {})", currentProcessId());
    return true;
}

} // namespace ayana::runtime
