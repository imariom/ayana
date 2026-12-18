#include "ShaderReload.h"

#include <ayana/core/Log.h>
#include <ayana/scripting/NativeModule.h>

#include <algorithm>
#include <atomic>
#include <fstream>
#include <iterator>
#include <random>

namespace ayana::editor {

namespace fs = std::filesystem;

namespace {

std::string readText(const fs::path& path) {
    std::ifstream f(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

std::string quoted(const fs::path& path) { return "\"" + path.string() + "\""; }

// A name no other compile uses, also when two editors run.
fs::path scratchFile(const std::string& module, const std::string& target) {
    static std::atomic<u32> counter{0};
    static const u32 salt = std::random_device{}();
    return fs::temp_directory_path() /
           ("ayana-shader-" + module + "-" + std::to_string(salt) + "-" + std::to_string(counter++) + (target == "metal" ? ".metal" : ".spv"));
}

} // namespace

ShaderReload::~ShaderReload() {
    if (m_running) m_running->wait();
}

bool ShaderReload::start(Setup setup) {
    std::error_code ec;
    if (setup.target != "metal" && setup.target != "spirv") return false;
    if (!fs::is_directory(setup.folder, ec) || !fs::is_regular_file(setup.slangc, ec)) return false;
    m_setup = std::move(setup);
    m_active = true;
    scan(nullptr); // what's there now isn't a change
    log::info("Shaders reload live from {} when they're saved (TODO 4.4)", m_setup.folder.string());
    return true;
}

void ShaderReload::scan(std::vector<fs::path>* changed) {
    std::error_code ec;
    for (const fs::directory_entry& e : fs::directory_iterator(m_setup.folder, ec)) {
        if (e.path().extension() != ".slang") continue;
        const fs::file_time_type t = e.last_write_time(ec);
        if (ec) continue;
        auto [it, added] = m_times.try_emplace(e.path(), t);
        if (!added && it->second != t) {
            it->second = t;
            if (changed) changed->push_back(e.path());
        } else if (added && changed) {
            changed->push_back(e.path()); // a new file
        }
    }
}

std::vector<std::string> ShaderReload::modules(const fs::path& folder) {
    std::vector<std::string> out;
    std::error_code ec;
    for (const fs::directory_entry& e : fs::directory_iterator(folder, ec)) {
        if (e.path().extension() != ".slang") continue;
        const std::string name = e.path().stem().string();
        if (name == "imgui") continue;
        if (readText(e.path()).find("[shader(") != std::string::npos) out.push_back(name);
    }
    std::ranges::sort(out);
    return out;
}

std::vector<std::string> ShaderReload::touched(const fs::path& folder, const fs::path& changed) {
    const std::string name = changed.stem().string();
    const std::vector<std::string> all = modules(folder);
    if (std::ranges::find(all, name) != all.end()) return {name};
    std::vector<std::string> out;
    for (const std::string& m : all) {
        const std::string text = readText(folder / (m + ".slang"));
        if (text.find("import " + name + ";") != std::string::npos ||
            text.find("#include \"" + name + ".slang\"") != std::string::npos)
            out.push_back(m);
    }
    return out;
}

bool ShaderReload::compile(const Setup& setup, const std::string& module, std::vector<u8>& code, std::string& errors) {
    const fs::path out = scratchFile(module, setup.target);
    // The same flags as the build's (cmake/Shaders.cmake), for one target.
    std::string command = quoted(setup.slangc) + " " + quoted(setup.folder / (module + ".slang")) + " -target " + setup.target +
                          (setup.target == "spirv" ? " -fvk-use-entrypoint-name" : "") + " -I " + quoted(setup.folder) + " -o " + quoted(out);
    std::string output;
    const int status = scripting::runProcess(std::move(command), output);
    std::error_code ec;
    if (status != 0 || !fs::is_regular_file(out, ec)) {
        errors = output.empty() ? "slangc failed with status " + std::to_string(status) : output;
        fs::remove(out, ec);
        return false;
    }
    std::ifstream f(out, std::ios::binary);
    code.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    f.close();
    fs::remove(out, ec);
    if (code.empty()) {
        errors = "slangc wrote nothing for " + module;
        return false;
    }
    return true;
}

std::optional<ShaderReload::Result> ShaderReload::poll() {
    if (!m_active) return std::nullopt;
    const Clock::time_point now = Clock::now();
    if (now >= m_nextScan) {
        m_nextScan = now + std::chrono::milliseconds(250);
        std::vector<fs::path> changed;
        scan(&changed);
        for (const fs::path& path : changed)
            for (std::string& m : touched(m_setup.folder, path))
                if (std::ranges::find(m_waiting, m) == m_waiting.end()) m_waiting.push_back(std::move(m));
    }
    std::optional<Result> done;
    if (m_running && m_running->wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        done = m_running->get();
        m_running.reset();
    }
    if (!m_running && !m_waiting.empty()) {
        m_running = std::async(std::launch::async, [setup = m_setup, modules = std::move(m_waiting)] {
            const Clock::time_point began = Clock::now();
            std::vector<std::future<std::pair<bool, std::pair<std::vector<u8>, std::string>>>> jobs;
            for (const std::string& m : modules)
                jobs.push_back(std::async(std::launch::async, [&setup, m] {
                    std::vector<u8> code;
                    std::string errors;
                    const bool ok = compile(setup, m, code, errors);
                    return std::pair{ok, std::pair{std::move(code), std::move(errors)}};
                }));
            Result r;
            r.ok = true;
            r.modules = modules;
            for (usize i = 0; i < jobs.size(); ++i) {
                auto [ok, made] = jobs[i].get();
                if (ok) {
                    r.code[modules[i]] = std::move(made.first);
                } else {
                    r.ok = false;
                    r.errors += modules[i] + ".slang:\n" + made.second + "\n";
                }
            }
            if (!r.ok) r.code.clear();
            r.seconds = std::chrono::duration<f64>(Clock::now() - began).count();
            return r;
        });
        m_waiting.clear();
    }
    return done;
}

} // namespace ayana::editor
