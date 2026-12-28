#pragma once

#include <ayana/core/Types.h>

#include <chrono>
#include <filesystem>
#include <future>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace ayana::editor {

// Live shader reload (TODO 4.4, D-277). In a development editor, saving a .slang file in the engine's shaders/ folder
// recompiles the modules it touches with slangc, in the background, for the backend in use. The editor then gives
// the new code to shaders::replace() and makes its renderers' pipelines again; errors keep the old code.
class ShaderReload {
public:
    struct Setup {
        std::filesystem::path folder; // the engine's shaders/
        std::filesystem::path slangc;
        std::string target; // "metal", "spirv" or "dxil": what the device takes (and the name shaders::code() is asked by)
    };

    // A finished compile.
    struct Result {
        bool ok = false;
        std::vector<std::string> modules;           // the ones compiled
        std::map<std::string, std::vector<u8>> code; // module -> new code, when ok
        std::string errors;                         // slangc's, when not
        f64 seconds = 0.0;
    };

    ShaderReload() = default;
    ~ShaderReload(); // waits for a compile that's running
    ShaderReload(const ShaderReload&) = delete;
    ShaderReload& operator=(const ShaderReload&) = delete;

    // Starts watching. False, and nothing happens, without the folder or slangc (an installed editor, a game).
    bool start(Setup setup);
    bool active() const { return m_active; }
    const Setup& setup() const { return m_setup; }

    // Once a frame: notices saved files (a few times a second) and returns a compile that has finished.
    std::optional<Result> poll();

    // The modules in a folder: .slang files with an entry point ([shader(...)]). imgui.slang is the editor's own
    // window drawing, made once, so it isn't one of them.
    static std::vector<std::string> modules(const std::filesystem::path& folder);
    // The modules a changed file touches: itself if it's one, else every module that imports it.
    static std::vector<std::string> touched(const std::filesystem::path& folder, const std::filesystem::path& changed);
    // Compiles one module for a target. False with slangc's errors.
    static bool compile(const Setup& setup, const std::string& module, std::vector<u8>& code, std::string& errors);

private:
    using Clock = std::chrono::steady_clock;
    void scan(std::vector<std::filesystem::path>* changed);

    Setup m_setup;
    bool m_active = false;
    std::map<std::filesystem::path, std::filesystem::file_time_type> m_times;
    Clock::time_point m_nextScan{};
    std::vector<std::string> m_waiting; // touched while a compile ran: compiled next
    std::optional<std::future<Result>> m_running;
};

} // namespace ayana::editor
