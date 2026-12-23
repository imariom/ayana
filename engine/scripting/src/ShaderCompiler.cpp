#include "ayana/scripting/ShaderCompiler.h"

#include "ayana/core/Files.h"
#include "ayana/core/Paths.h"
#include "ayana/render/ShaderAsset.h"
#include "ayana/scripting/NativeModule.h"

#include <atomic>
#include <format>
#include <fstream>
#include <random>
#include <system_error>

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

bool compileShader(const std::string& source, const std::string& target, std::vector<u8>& code, std::string& errors) {
    const fs::path slangc = shaderCompiler(), shaders = resourceRoot(AYANA_SOURCE_DIR) / "shaders";
    if (slangc.empty()) {
        errors = "the shader compiler, slangc, isn't here";
        return false;
    }
    // Names no other compile uses, also when two programs run.
    static std::atomic<u32> counter{0};
    static const u32 salt = std::random_device{}();
    std::error_code ec;
    const fs::path base = fs::temp_directory_path(ec) / std::format("ayana-shader-{:08x}-{}", salt, counter++);
    const fs::path in = base.string() + ".slang", out = base.string() + (target == "metal" ? ".metal" : ".spv");
    std::ofstream(in, std::ios::binary) << source;
    const auto quoted = [](const fs::path& p) { return "\"" + p.string() + "\""; };
    std::string output;
    const int status = runProcess(quoted(slangc) + " " + quoted(in) + " -target " + target + (target == "spirv" ? " -fvk-use-entrypoint-name" : "") + " -I " + quoted(shaders) + " -o " + quoted(out), output);
    const std::string made = readTextFile(out).value_or(std::string());
    fs::remove(in, ec);
    fs::remove(out, ec);
    if (status != 0 || made.empty()) {
        errors = output.empty() ? std::format("slangc failed with status {}", status) : output;
        return false;
    }
    code.assign(made.begin(), made.end());
    return true;
}

bool useShaderCompiler() {
    if (shaderCompiler().empty()) return false;
    render::setShaderCompiler(compileShader);
    return true;
}

} // namespace ayana::scripting
