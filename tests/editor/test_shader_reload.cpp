// Live shader reload's watching and compiling (TODO 4.4, D-277), with the build's own slangc.
#include "ShaderReload.h"

#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <thread>

using namespace ayana;
using ayana::editor::ShaderReload;
namespace fs = std::filesystem;

namespace {

const char* kCommon = "float twice(float x) { return x * 2.0; }\n";
const char* kModule = R"(import common;
struct VSOut { float4 pos : SV_Position; };
[shader("vertex")]
VSOut vsMain(uint id : SV_VertexID) { VSOut o; o.pos = float4(float(id), 0.0, 0.0, twice(0.5)); return o; }
[shader("fragment")]
float4 fsMain(VSOut i) : SV_Target { return float4(1.0, 0.0, 1.0, 1.0); }
)";

struct Folder {
    fs::path path = fs::temp_directory_path() / ("ayana_shader_reload-" + std::to_string(std::random_device{}()));
    Folder() { fs::create_directories(path); }
    ~Folder() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
    void write(const std::string& name, const std::string& text) const { std::ofstream(path / name, std::ios::binary) << text; }
};

} // namespace

TEST_CASE("shader reload: which modules a saved file touches") {
    Folder f;
    f.write("common.slang", kCommon);
    f.write("glow.slang", kModule);
    f.write("plain.slang", R"([shader("fragment")] float4 fsMain() : SV_Target { return 1.0; })");
    f.write("imgui.slang", R"([shader("fragment")] float4 fsMain() : SV_Target { return 1.0; })");
    CHECK(ShaderReload::modules(f.path) == std::vector<std::string>{"glow", "plain"}); // common has no entry point; imgui is the editor's
    CHECK(ShaderReload::touched(f.path, f.path / "glow.slang") == std::vector<std::string>{"glow"});
    CHECK(ShaderReload::touched(f.path, f.path / "common.slang") == std::vector<std::string>{"glow"}); // what imports it
}

TEST_CASE("shader reload: slangc compiles a module, or says why not") {
    Folder f;
    f.write("common.slang", kCommon);
    f.write("glow.slang", kModule);
    const ShaderReload::Setup setup{f.path, AYANA_SLANGC, "spirv"};
    std::vector<u8> code;
    std::string errors;
    REQUIRE(ShaderReload::compile(setup, "glow", code, errors));
    CHECK(code.size() > 100);
    CHECK(code.size() % 4 == 0);
    CHECK(code[0] == 0x03); // SPIR-V's magic number, 0x07230203, little-endian
    CHECK(code[3] == 0x07);

    f.write("glow.slang", std::string(kModule) + "this isn't Slang\n");
    code.clear();
    CHECK_FALSE(ShaderReload::compile(setup, "glow", code, errors));
    CHECK(code.empty());
    CHECK(errors.find("glow.slang") != std::string::npos); // slangc names the file and line
}

TEST_CASE("shader reload: a saved file is compiled in the background, once") {
    Folder f;
    f.write("common.slang", kCommon);
    f.write("glow.slang", kModule);
    ShaderReload reload;
    REQUIRE(reload.start({f.path, AYANA_SLANGC, "metal"}));
    CHECK_FALSE(reload.poll()); // what was there at the start isn't a change

    // A later write time, as an editor's save gives.
    fs::last_write_time(f.path / "common.slang", fs::last_write_time(f.path / "common.slang") + std::chrono::seconds(2));
    std::optional<ShaderReload::Result> r;
    for (int i = 0; i < 600 && !r; ++i) { // up to a minute on a slow machine
        r = reload.poll();
        if (!r) std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    REQUIRE(r);
    CHECK(r->ok);
    CHECK(r->modules == std::vector<std::string>{"glow"});
    CHECK(r->code.count("glow") == 1);
    CHECK(std::string(r->code["glow"].begin(), r->code["glow"].end()).find("fsMain") != std::string::npos); // Metal source
    std::this_thread::sleep_for(std::chrono::milliseconds(400));
    CHECK_FALSE(reload.poll()); // nothing new
}

TEST_CASE("shader reload: nothing happens without the folder or slangc") {
    ShaderReload reload;
    CHECK_FALSE(reload.start({fs::path("/no/such/folder"), AYANA_SLANGC, "metal"}));
    CHECK_FALSE(reload.active());
    CHECK_FALSE(reload.poll());
    Folder f;
    CHECK_FALSE(reload.start({f.path, f.path / "no-slangc", "metal"}));
}
