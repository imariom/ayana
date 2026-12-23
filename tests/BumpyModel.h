#pragma once

// A bumpy ball of many triangles as a glTF model, with a color texture, a normal map and a seam where the picture's two
// sides meet: what a scanned model is like, made here as one that size doesn't belong in the repository.

#include <ayana/core/Types.h>
#include <ayana/math/Math.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace ayana::bumpy {

inline void tga(const std::filesystem::path& file, u16 size, const std::vector<std::array<u8, 4>>& rgba) {
    std::string out{0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    for (int i = 0; i < 2; ++i) out += {static_cast<char>(size & 255), static_cast<char>(size >> 8)};
    out += {32, 0x28};
    for (const auto& p : rgba) out += {static_cast<char>(p[2]), static_cast<char>(p[1]), static_cast<char>(p[0]), static_cast<char>(p[3])};
    std::ofstream(file, std::ios::binary) << out;
}

struct Options {
    u32 around = 512; // 2 * around * around / 2 triangles, but for the poles: 512 gives 261,120
    bool textured = true, colored = false;
    std::string material; // more of its JSON, from a comma on
    std::string node;
};

inline usize triangles(u32 around) { return usize{around} * (around / 2 - 1) * 2; }

// `name`.gltf and .bin, color.tga and bumps.tga.
inline void write(const std::filesystem::path& folder, const std::string& name, const Options& o = {}) {
    using math::vec3;
    const u32 rows = o.around / 2;
    const auto at = [&](float u, float v) {
        const float a = u * math::kTwoPi, b = v * math::kPi;
        const float r = 1.0f + 0.04f * std::sin(a * 9.0f) * std::sin(b * 8.0f) + 0.006f * std::sin(a * 41.0f) * std::sin(b * 37.0f);
        return vec3{std::cos(a) * std::sin(b), std::cos(b), -std::sin(a) * std::sin(b)} * r;
    };
    std::vector<vec3> positions, normals;
    std::vector<math::vec2> uvs;
    std::vector<std::array<u8, 4>> colors;
    std::vector<u32> indices;
    for (u32 j = 0; j <= rows; ++j)
        for (u32 i = 0; i <= o.around; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(o.around), v = static_cast<float>(j) / static_cast<float>(rows), e = 0.0005f;
            const vec3 p = at(i == o.around ? 0.0f : u, v);
            positions.push_back(p);
            normals.push_back(j == 0 || j == rows ? math::normalize(p) : math::normalize(math::cross(at(u + e, v) - at(u - e, v), at(u, v - e) - at(u, v + e))));
            uvs.push_back({u * 2.0f, v});
            colors.push_back({static_cast<u8>(p.x > 0 ? 255 : 40), static_cast<u8>(p.y > 0 ? 255 : 40), 128, 255});
        }
    for (u32 j = 0; j < rows; ++j)
        for (u32 i = 0; i < o.around; ++i) {
            const u32 a = j * (o.around + 1) + i, b = a + o.around + 1;
            if (j > 0) indices.insert(indices.end(), {a, b, a + 1});
            if (j + 1 < rows) indices.insert(indices.end(), {a + 1, b, b + 1});
        }
    std::string data;
    std::string views, accessors;
    const auto add = [&](const auto& v, int component, const char* type, const std::string& more) {
        const std::string n = std::to_string(v.size()), bytes = std::to_string(v.size() * sizeof(v[0])), from = std::to_string(data.size()), view = std::to_string(std::count(views.begin(), views.end(), '{'));
        views += (views.empty() ? "" : ",") + std::string(R"({"buffer":0,"byteOffset":)") + from + R"(,"byteLength":)" + bytes + "}";
        accessors += (accessors.empty() ? "" : ",") + std::string(R"({"bufferView":)") + view + R"(,"componentType":)" + std::to_string(component) + R"(,"count":)" + n + R"(,"type":")" + type + "\"" + more + "}";
        data.append(reinterpret_cast<const char*>(v.data()), v.size() * sizeof(v[0]));
    };
    add(positions, 5126, "VEC3", R"(,"min":[-1.1,-1.1,-1.1],"max":[1.1,1.1,1.1])");
    add(normals, 5126, "VEC3", "");
    add(uvs, 5126, "VEC2", "");
    add(indices, 5125, "SCALAR", "");
    if (o.colored) add(colors, 5121, "VEC4", R"(,"normalized":true)");
    std::ofstream(folder / (name + ".bin"), std::ios::binary) << data;
    std::vector<std::array<u8, 4>> color, bumps;
    for (int y = 0; y < 64; ++y)
        for (int x = 0; x < 64; ++x) {
            const int k = (x / 8 * 3 + y / 8 * 5) % 4;
            color.push_back(k == 0 ? std::array<u8, 4>{230, 60, 40, 255} : k == 1 ? std::array<u8, 4>{40, 200, 70, 255} : k == 2 ? std::array<u8, 4>{50, 80, 220, 255} : std::array<u8, 4>{235, 225, 200, 255});
            // Ridges one way and, differently, the other: so that turning it over or round shows.
            const vec3 n = math::normalize(vec3{0.6f * std::sin(static_cast<float>(x) * math::kTwoPi / 32.0f), 0.5f * std::max(std::sin(static_cast<float>(y) * math::kTwoPi / 32.0f), 0.0f), 1.0f});
            const auto part = [](float f) { return static_cast<u8>(std::lround((f * 0.5f + 0.5f) * 255.0f)); };
            bumps.push_back({part(n.x), part(n.y), part(n.z), 255});
        }
    tga(folder / "color.tga", 64, color);
    tga(folder / "bumps.tga", 64, bumps);
    const std::string look = o.textured ? R"("baseColorTexture":{"index":0},)" : R"("baseColorFactor":[0.8,0.8,0.8,1],)", mapped = o.textured ? R"(,"normalTexture":{"index":1})" : "";
    std::ofstream(folder / (name + ".gltf")) << R"({"asset":{"version":"2.0"},"scenes":[{"nodes":[0]}],"nodes":[{"name":"Ball","mesh":0)" + o.node + R"(}],
        "meshes":[{"primitives":[{"attributes":{"POSITION":0,"NORMAL":1,"TEXCOORD_0":2)" + (o.colored ? R"(,"COLOR_0":4)" : "") + R"(},"indices":3,"material":0}]}],
        "materials":[{"pbrMetallicRoughness":{)" + look + R"("metallicFactor":0,"roughnessFactor":0.6})" + mapped + o.material + R"(}],
        "textures":[{"source":0},{"source":1}],"images":[{"uri":"color.tga"},{"uri":"bumps.tga"}],
        "accessors":[)" + accessors + R"(],"bufferViews":[)" + views + R"(],"buffers":[{"byteLength":)" + std::to_string(data.size()) + R"(,"uri":")" + name + R"(.bin"}]})";
}

} // namespace ayana::bumpy
