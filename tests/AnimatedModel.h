#pragma once

// An animated .gltf for tests (TODO 3.6): a column of four rings of vertices, 3 high, on three joints one above the other ("Low", "Middle",
// "High"), and a hat without a skin, under "High". Clips: "Bend" (a second: Middle turns a quarter around Z), "Slide" (two seconds: Low moves
// along X, in a cubic curve), "Step" (half a second: High jumps up at 0.25) and "Turn" (a second: Low turns a quarter to the left).
#include <ayana/core/Types.h>
#include <ayana/math/Math.h>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

inline void writeAnimatedModel(const std::filesystem::path& file) {
    using namespace ayana;
    std::string bin, views, accessors;
    int count = 0;
    const auto add = [&](const void* data, usize bytes, usize items, int kind, const char* shape, const std::string& more = {}) {
        while (bin.size() % 4) bin += '\0';
        const std::string sep = count ? "," : "";
        views += sep + "{\"buffer\":0,\"byteOffset\":" + std::to_string(bin.size()) + ",\"byteLength\":" + std::to_string(bytes) + "}";
        accessors += sep + "{\"bufferView\":" + std::to_string(count) + ",\"componentType\":" + std::to_string(kind) + ",\"count\":" + std::to_string(items) + ",\"type\":\"" + shape + "\"" + more + "}";
        bin.append(static_cast<const char*>(data), bytes);
        return count++;
    };
    const auto floats = [&](const std::vector<float>& v, int each, const char* shape, const std::string& more = {}) { return add(v.data(), v.size() * 4, v.size() / static_cast<usize>(each), 5126, shape, more); };

    // The column: at height y it follows the joint below and the one above, by how far it is between them.
    std::vector<float> position, weight;
    std::vector<u8> joint;
    std::vector<u16> index;
    constexpr int kRings = 13, kSides = 8;
    for (int r = 0; r < kRings; ++r)
        for (int s = 0; s < kSides; ++s) {
            const float y = 3.0f * static_cast<float>(r) / (kRings - 1), a = math::kTwoPi * static_cast<float>(s) / kSides;
            for (const float v : {0.3f * std::cos(a), y, 0.3f * std::sin(a)}) position.push_back(v);
            const float at = std::min(y, 2.0f);
            const auto low = static_cast<u8>(std::min(at, 1.0f) >= 1.0f ? 1 : 0);
            const float high = at - static_cast<float>(low);
            for (const u8 j : {low, static_cast<u8>(low + 1), u8{0}, u8{0}}) joint.push_back(j);
            for (const float w : {1.0f - high, high, 0.0f, 0.0f}) weight.push_back(w);
        }
    for (int r = 0; r + 1 < kRings; ++r)
        for (int s = 0; s < kSides; ++s) {
            const int a = r * kSides + s, b = r * kSides + (s + 1) % kSides;
            for (const int i : {a, a + kSides, b, b, a + kSides, b + kSides}) index.push_back(static_cast<u16>(i));
        }
    const int pos = floats(position, 3, "VEC3", ",\"min\":[-0.3,0,-0.3],\"max\":[0.3,3,0.3]");
    const int jts = add(joint.data(), joint.size(), joint.size() / 4, 5121, "VEC4"), wts = floats(weight, 4, "VEC4");
    const int idx = add(index.data(), index.size() * 2, index.size(), 5123, "SCALAR");
    const int hat = floats({-0.5f, 0, -0.5f, -0.5f, 0, 0.5f, 0.5f, 0, 0.5f, 0.5f, 0, -0.5f, 0, 0.8f, 0}, 3, "VEC3", ",\"min\":[-0.5,0,-0.5],\"max\":[0.5,0.8,0.5]");
    const std::vector<u16> hatIndex{0, 1, 4, 1, 2, 4, 2, 3, 4, 3, 0, 4, 0, 2, 1, 0, 3, 2};
    const int hatIdx = add(hatIndex.data(), hatIndex.size() * 2, hatIndex.size(), 5123, "SCALAR");
    std::vector<float> binds;
    for (int j = 0; j < 3; ++j)
        for (const float v : {1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, static_cast<float>(-j), 0.0f, 1.0f}) binds.push_back(v);
    const int ibm = floats(binds, 16, "MAT4");
    const float h = std::sqrt(0.5f);
    const int bendT = floats({0, 1}, 1, "SCALAR"), bendV = floats({0, 0, 0, 1, 0, 0, h, h}, 4, "VEC4");
    const int slideT = floats({0, 2}, 1, "SCALAR"), slideV = floats({0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0}, 3, "VEC3"); // in, value, out
    const int stepT = floats({0, 0.25f, 0.5f}, 1, "SCALAR"), stepV = floats({0, 1, 0, 0, 1.5f, 0, 0, 1, 0}, 3, "VEC3");
    const int turnV = floats({0, 0, 0, 1, 0, h, 0, h}, 4, "VEC4");
    const auto n = [](int v) { return std::to_string(v); };
    const std::filesystem::path data = std::filesystem::path(file).replace_extension(".bin");
    std::ofstream(data, std::ios::binary) << bin;
    std::ofstream(file) << R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0,1]}],"nodes":[{"name":"Column","mesh":0,"skin":0},)"
                        << R"({"name":"Low","children":[2]},{"name":"Middle","translation":[0,1,0],"children":[3]},{"name":"High","translation":[0,1,0],"children":[4]},{"name":"Hat","translation":[0,1,0],"mesh":1}],)"
                        << R"("skins":[{"joints":[1,2,3],"inverseBindMatrices":)" << ibm << R"(}],"materials":[{"name":"Skin","pbrMetallicRoughness":{"baseColorFactor":[0.8,0.3,0.2,1],"metallicFactor":0,"roughnessFactor":0.8}}],)"
                        << R"("meshes":[{"primitives":[{"attributes":{"POSITION":)" << pos << R"(,"JOINTS_0":)" << jts << R"(,"WEIGHTS_0":)" << wts << R"(},"indices":)" << idx << R"(,"material":0}]},{"primitives":[{"attributes":{"POSITION":)" << hat
                        << R"(},"indices":)" << hatIdx << R"(,"material":0}]}],"animations":[)"
                        << R"({"name":"Bend","samplers":[{"input":)" + n(bendT) + R"(,"output":)" + n(bendV) + R"(}],"channels":[{"sampler":0,"target":{"node":2,"path":"rotation"}}]},)"
                        << R"({"name":"Slide","samplers":[{"input":)" + n(slideT) + R"(,"output":)" + n(slideV) + R"(,"interpolation":"CUBICSPLINE"}],"channels":[{"sampler":0,"target":{"node":1,"path":"translation"}}]},)"
                        << R"({"name":"Step","samplers":[{"input":)" + n(stepT) + R"(,"output":)" + n(stepV) + R"(,"interpolation":"STEP"}],"channels":[{"sampler":0,"target":{"node":3,"path":"translation"}}]},)"
                        << R"({"name":"Turn","samplers":[{"input":)" + n(bendT) + R"(,"output":)" + n(turnV) + R"(}],"channels":[{"sampler":0,"target":{"node":1,"path":"rotation"}}]}],)"
                        << R"("accessors":[)" << accessors << R"(],"bufferViews":[)" << views << R"(],"buffers":[{"byteLength":)" << bin.size() << R"(,"uri":")" << data.filename().string() << "\"}]}";
}
