#pragma once

// ayana-player --headless: a deterministic, time-limited playtest with no window, GPU or audio, reporting
// as JSON (M3-B readiness item d; D-055).

#include <ayana/scripting/ScriptSystem.h>

#include <string>
#include <vector>

namespace ayana::runtime {

struct HeadlessOptions {
    std::string packagedLibraries; // a packaged game's compiled code (D-207); empty: a project
    std::string projectPath;         // --project (default: the Sandbox)
    std::string scene;               // --scene <asset path> (default: the project's start scene)
    double maxSeconds = 10.0;        // --max-seconds N (simulated)
    int seed = 0;                    // --seed S: math.random
    std::string reportFile;          // --report-file PATH; empty: --report json writes to stdout
    bool reportToStdout = false;     // --report json
    std::vector<std::string> watch;  // --watch EXPR (repeatable)
    std::vector<std::string> hold;   // --hold KEY@START[-END] (repeatable): a key held from START to END s; also
                                     // mouse_left, pad_a / pad2_a and pad_left_x=V (an axis at V), M3-G step 9
    std::vector<std::string> mouse;  // --mouse X,Y@T (repeatable): the mouse moves to screen pixels X,Y at T s
    std::vector<std::string> wheel;  // --wheel [DX,]DY@T (repeatable): one wheel step at T s
    bool buildScripts = false;       // --build-scripts: rebuild the C# game code first (needs the .NET SDK)
    int csharpMode = 0;              // --csharp auto|jit|aot (CSharpGame::Mode)
    bool waitForDebugger = false;    // --wait-for-debugger: hold OnStart until a debugger attaches (D-064)
    double debuggerTimeout = 0.0;    // --debugger-timeout S: give up waiting after S seconds (0: wait forever)
    std::vector<std::string> click;  // --click TARGET@T (repeatable): a click at T s on an element's center (its name)
                                     // or at screen pixels "X,Y" (D-107)
    int screenWidth = 1920;          // --screen WxH: the screen game UI is laid out for (D-102)
    int screenHeight = 1080;
    std::string crashDir;            // --crash-dir DIR: where crash reports go (default: <project>/Library/Crashes, D-204)
    std::string debugCrash;          // --debug-crash segv|abort|assert|exception: crash once the project is open (tests)
    scripting::ScriptSystem::OnlineStart online; // --host, --join, --server (D-401); the playtest then runs in real time
    bool endless = false;            // --server without --max-seconds: until it's stopped
    std::string modsDir;             // --mods DIR: a folder of mods to play with (D-408; default: Mods in the save folder)
    std::string saveDir;             // --save-dir DIR: where save.* writes (default: <project>/Library/SaveData, D-180)
};

// Runs the playtest and writes the report. Exit code: 0 ran without errors, 1 ran but errors were logged,
// 2 couldn't run (no project / scene, bad options).
int runHeadless(const HeadlessOptions& options);

} // namespace ayana::runtime
