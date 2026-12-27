// Compiled Direct3D shaders (D-381): packs of containers, and what the backend reads out of one. Made here byte by byte, so it's tested on every system.
#include "Dxil.h"

#include <ayana/scripting/ShaderCompiler.h>

#include <doctest/doctest.h>

#include <cstring>

using namespace ayana;
using namespace ayana::rhi::d3d12;

namespace {

void number(std::vector<u8>& to, u32 v) {
    for (int shift = 0; shift < 32; shift += 8) to.push_back(static_cast<u8>(v >> shift));
}
void text(std::vector<u8>& to, std::string_view s) { to.insert(to.end(), s.begin(), s.end()); }

struct In {
    const char* name;
    u32 index, system, row;
};
struct Res {
    u32 type, low;
};

std::vector<u8> signature(const std::vector<In>& inputs) {
    std::vector<u8> out, names;
    number(out, static_cast<u32>(inputs.size()));
    number(out, 8);
    for (const In& in : inputs) {
        const u32 name = 8 + static_cast<u32>(inputs.size()) * 32 + static_cast<u32>(names.size());
        text(names, in.name);
        names.push_back(0);
        for (const u32 v : {0u, name, in.index, in.system, 3u, in.row, 0x0f0fu, 0u}) number(out, v);
    }
    out.insert(out.end(), names.begin(), names.end());
    return out;
}

std::vector<u8> resources(const std::vector<Res>& all) {
    std::vector<u8> out;
    number(out, 12); // the block before the table, of a size that newer compilers change
    for (int i = 0; i < 3; ++i) number(out, 99);
    number(out, static_cast<u32>(all.size()));
    if (!all.empty()) number(out, 24);
    for (const Res& r : all)
        for (const u32 v : {r.type, 0u, r.low, r.low, 1u, 0u}) number(out, v);
    return out;
}

std::vector<u8> container(const std::vector<std::pair<const char*, std::vector<u8>>>& parts) {
    std::vector<u8> out, body;
    text(out, "DXBC");
    out.resize(20, 7); // the digest
    number(out, 1);
    number(out, 0); // the size, which isn't looked at
    number(out, static_cast<u32>(parts.size()));
    for (const auto& [name, bytes] : parts) {
        number(out, 32 + static_cast<u32>(parts.size()) * 4 + static_cast<u32>(body.size()));
        text(body, name);
        number(body, static_cast<u32>(bytes.size()));
        body.insert(body.end(), bytes.begin(), bytes.end());
    }
    out.insert(out.end(), body.begin(), body.end());
    return out;
}

} // namespace

TEST_CASE("dxil: a pack gives each entry point its container") {
    const std::vector<u8> pack = scripting::packDxil({{"vsMain", {1, 2, 3}}, {"vsMainMapped", {4}}, {"fsMain", {5, 6}}});
    const auto is = [&](std::string_view name, std::vector<u8> want) {
        const auto got = findEntry(pack, name);
        return std::vector<u8>(got.begin(), got.end()) == want;
    };
    CHECK(is("vsMain", {1, 2, 3}));
    CHECK(is("vsMainMapped", {4}));
    CHECK(is("fsMain", {5, 6}));
    CHECK(findEntry(pack, "vs").empty());
    CHECK(findEntry(pack, "").empty());
    CHECK(findEntry({}, "vsMain").empty());
    for (usize cut = 0; cut < pack.size(); ++cut) { // cut short, nothing is read outside
        const auto got = findEntry(std::span(pack).first(cut), "fsMain");
        CHECK(got.empty());
    }
    CHECK(scripting::packDxil({{std::string(56, 'x'), {1}}}).empty()); // a name that doesn't fit
}

TEST_CASE("dxil: the vertex values and the resources a shader uses") {
    const auto bytes = container({{"SFI0", {0, 0, 0, 0}},
                                  {"ISG1", signature({{"TEXCOORD", 1, 0, 2}, {"SV_VertexID", 0, 6, 3}, {"POSITION", 0, 0, 0}, {"AYANA_INSTANCE", 0, 0, 4}, {"NORMAL", 0, 0, 1}})},
                                  {"PSV0", resources({{2, 0}, {5, 3}, {3, 7}, {8, 1}, {6, 2}, {1, 4}})}});
    const auto info = inspect(bytes);
    REQUIRE(info);
    REQUIRE(info->inputs.size() == 4); // in the shader's order, without the system's
    CHECK(info->inputs[0].semantic == "POSITION");
    CHECK(info->inputs[1].semantic == "NORMAL");
    CHECK(info->inputs[2].semantic == "TEXCOORD");
    CHECK(info->inputs[2].index == 1);
    CHECK(info->inputs[3].semantic == "AYANA_INSTANCE");
    const std::vector<DxilResource> want{{DxilRegister::Constant, 0}, {DxilRegister::Texture, 3}, {DxilRegister::Texture, 7},
                                         {DxilRegister::Write, 1},    {DxilRegister::Write, 2},   {DxilRegister::Sampler, 4}};
    CHECK(info->resources == want);

    const auto plain = inspect(container({{"PSV0", resources({})}})); // a shader that uses nothing
    REQUIRE(plain);
    CHECK(plain->resources.empty());
}

TEST_CASE("dxil: damaged code is refused, not read past its end") {
    CHECK_FALSE(inspect({}));
    const std::vector<u8> words{'n', 'o', 't', ' ', 'd', 'x', 'i', 'l'};
    CHECK_FALSE(inspect(words));
    const auto bytes = container({{"ISG1", signature({{"POSITION", 0, 0, 0}, {"NORMAL", 0, 0, 1}})}, {"PSV0", resources({{2, 0}, {5, 3}})}});
    for (usize cut = 0; cut < bytes.size(); ++cut) CHECK_FALSE(inspect(std::span(bytes).first(cut)));
    std::vector<u8> huge = bytes; // more parts than there are
    huge[28] = huge[29] = huge[30] = 0xff;
    CHECK_FALSE(inspect(huge));
}
