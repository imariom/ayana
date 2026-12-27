#include "ayana/scripting/ShaderCompiler.h"

#include "ayana/core/Files.h"
#include "ayana/core/Paths.h"
#include "ayana/render/ShaderAsset.h"
#include "ayana/scripting/NativeModule.h"

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <format>
#include <fstream>
#include <random>
#include <system_error>
#include <thread>

namespace ayana::scripting {

namespace fs = std::filesystem;

fs::path shaderCompiler() {
#if defined(_WIN32)
    constexpr const char* kName = "slangc.exe";
#else
    constexpr const char* kName = "slangc";
#endif
    const fs::path path = installedData().empty() ? fs::path(AYANA_SLANGC) : installedData() / "slang" / "bin" / kName;
    std::error_code ec;
    return fs::is_regular_file(path, ec) ? path : fs::path();
}

namespace {

std::string quoted(const fs::path& p) { return "\"" + p.string() + "\""; }

std::vector<u8> takeFile(const fs::path& path) { // and removes it
    const std::string text = readTextFile(path).value_or(std::string());
    std::error_code ec;
    fs::remove(path, ec);
    return {text.begin(), text.end()};
}

// A name no other compile uses, also when two programs run.
fs::path scratchName() {
    static std::atomic<u32> counter{0};
    static const u32 salt = std::random_device{}();
    std::error_code ec;
    return fs::temp_directory_path(ec) / std::format("ayana-shader-{:08x}-{}", salt, counter++);
}

// The names and stages in slangc's -reflection-json, which has one value on a line.
std::vector<std::pair<std::string, std::string>> entryPoints(const std::string& json) {
    std::vector<std::pair<std::string, std::string>> out;
    const std::string name = "\n            \"name\": \"", stage = "\n            \"stage\": \"";
    for (usize at = json.find("\"entryPoints\": ["); at != std::string::npos;) {
        const usize n = json.find(name, at), s = json.find(stage, at);
        if (n == std::string::npos || s == std::string::npos) break;
        const auto value = [&](usize from) { return json.substr(from, json.find('"', from) - from); };
        out.emplace_back(value(n + name.size()), value(s + stage.size()));
        at = s + stage.size();
    }
    return out;
}

// Direct3D has a container for each entry point: each is compiled by itself, some at a time, and they're packed (as cmake/PackDxil.cmake does).
bool compileDxil(const fs::path& slangc, const fs::path& file, const fs::path& includes, std::vector<u8>& code, std::string& errors) {
    const fs::path dxc = dxcFolder(slangc);
    if (dxc.empty()) {
        errors = "Direct3D's shader compiler, dxcompiler.dll, isn't here: it comes with the Windows SDK";
        return false;
    }
    const std::string start = quoted(slangc) + " " + quoted(file) + " -I " + quoted(includes) +
                              " -profile sm_6_0 -DSV_VulkanInstanceID=AYANA_INSTANCE -DSV_VulkanVertexID=AYANA_VERTEX";
    const fs::path list = scratchName();
    std::string output;
    runProcess(start + " -target hlsl -no-codegen -reflection-json " + quoted(list), output);
    const std::vector<u8> json = takeFile(list);
    const auto entries = entryPoints({json.begin(), json.end()});
    if (entries.empty()) {
        errors = output.empty() ? "slangc found no entry points" : output;
        return false;
    }
    std::vector<std::vector<u8>> made(entries.size());
    std::vector<std::string> said(entries.size());
    std::atomic<usize> next{0};
    const auto work = [&] {
        for (usize i; (i = next.fetch_add(1)) < entries.size();) {
            const fs::path out = scratchName();
            runProcess(start + " -target dxil -dxc-path " + quoted(dxc) + " -entry " + entries[i].first + " -stage " + entries[i].second + " -o " + quoted(out), said[i]);
            made[i] = takeFile(out);
        }
    };
    {
        std::vector<std::thread> threads;
        for (usize i = 1; i < std::min<usize>(entries.size(), std::clamp(std::thread::hardware_concurrency(), 1u, 4u)); ++i) threads.emplace_back(work);
        work();
        for (std::thread& t : threads) t.join();
    }
    std::vector<std::pair<std::string, std::vector<u8>>> parts;
    for (usize i = 0; i < entries.size(); ++i) {
        if (made[i].empty()) {
            errors = said[i].empty() ? "slangc wrote nothing for " + entries[i].first : said[i];
            return false;
        }
        parts.emplace_back(entries[i].first, std::move(made[i]));
    }
    code = packDxil(parts);
    return !code.empty();
}

} // namespace

std::vector<u8> packDxil(const std::vector<std::pair<std::string, std::vector<u8>>>& entries) {
    constexpr usize kName = 56, kHead = kName + 8;
    std::vector<u8> out{'A', 'Y', 'D', 'X'};
    const auto number = [&out](usize v) {
        for (int shift = 0; shift < 32; shift += 8) out.push_back(static_cast<u8>(v >> shift));
    };
    number(entries.size());
    usize at = 8 + entries.size() * kHead;
    for (const auto& [name, code] : entries) {
        if (name.size() >= kName) return {};
        out.insert(out.end(), name.begin(), name.end());
        out.resize(out.size() + kName - name.size(), 0);
        number(at);
        number(code.size());
        at += code.size();
    }
    for (const auto& [name, code] : entries) out.insert(out.end(), code.begin(), code.end());
    return out;
}

fs::path dxcFolder([[maybe_unused]] const fs::path& slangc) {
#if defined(_WIN32)
    std::error_code ec;
    if (fs::is_regular_file(slangc.parent_path() / "dxcompiler.dll", ec)) return slangc.parent_path();
    const char* programs = std::getenv("ProgramFiles(x86)");
    const fs::path kits = fs::path(programs ? programs : "C:\\Program Files (x86)") / "Windows Kits" / "10" / "bin";
    fs::path newest;
    for (const fs::directory_entry& e : fs::directory_iterator(kits, ec)) // 10.0.22621.0, 10.0.26100.0, ...
        if (const fs::path folder = e.path() / "x64"; fs::is_regular_file(folder / "dxcompiler.dll", ec) && folder > newest) newest = folder;
    return newest;
#else
    return {};
#endif
}

bool compileShaderFile(const fs::path& slangc, const fs::path& file, const fs::path& includes, const std::string& target, std::vector<u8>& code, std::string& errors) {
    if (target == "dxil") return compileDxil(slangc, file, includes, code, errors);
    // The same flags as the build's (cmake/Shaders.cmake).
    fs::path out = scratchName();
    out += target == "metal" ? ".metal" : ".spv";
    std::string output;
    const int status = runProcess(quoted(slangc) + " " + quoted(file) + " -target " + target + (target == "spirv" ? " -fvk-use-entrypoint-name" : "") + " -I " + quoted(includes) + " -o " + quoted(out), output);
    std::vector<u8> made = takeFile(out);
    if (status != 0 || made.empty()) {
        errors = output.empty() ? std::format("slangc failed with status {}", status) : output;
        return false;
    }
    code = std::move(made);
    return true;
}

bool compileShader(const std::string& source, const std::string& target, std::vector<u8>& code, std::string& errors) {
    const fs::path slangc = shaderCompiler();
    if (slangc.empty()) {
        errors = "the shader compiler, slangc, isn't here";
        return false;
    }
    fs::path in = scratchName();
    in += ".slang";
    std::ofstream(in, std::ios::binary) << source;
    const bool ok = compileShaderFile(slangc, in, resourceRoot(AYANA_SOURCE_DIR) / "shaders", target, code, errors);
    std::error_code ec;
    fs::remove(in, ec);
    return ok;
}

bool useShaderCompiler() {
    if (shaderCompiler().empty()) return false;
    render::setShaderCompiler(compileShader);
    return true;
}

} // namespace ayana::scripting
