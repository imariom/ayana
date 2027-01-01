#pragma once

#include "ayana/assets/AssetDatabase.h"
#include "ayana/core/Types.h"
#include "ayana/math/Math.h"
#include "ayana/render/MaterialAsset.h"

#include <array>
#include <filesystem>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ayana::render {

// A setting of a project's shader, which its materials give a value.
struct ShaderSetting {
    enum class Kind : u8 { Number, Vector, Color, Toggle, Texture };
    std::string name;
    Kind kind = Kind::Number;
    math::vec4 value{};         // what it is when a material doesn't say; a color as it's picked (sRGB)
    float min = 0.0f, max = 0.0f; // of a number; the same: no limits
    bool raw = false;           // a texture that holds data, not colors
    std::string hint;
};

// What a .shader file says about itself (TODO 5.3, D-354). It's Slang code: `void surface(inout Surface s)`, and what it can use is in
// shaders/custom.slangh. Lines that start with //@ say what it draws and which settings it has:
//   //@ sprite, mesh
//   //@ float amount = 0.3 0 1  How much of it is gone
//   //@ color edge = 1 0.5 0.1
//   //@ vector drift = 0.1 0
//   //@ toggle hard = off
//   //@ texture noise raw
//   //@ margin 4
//   //@ cutout          an opaque material is drawn as Cutout: where alpha is low there's a hole
//   //@ shell           a mesh is drawn once more, inside out, where shell() is true
struct ShaderAsset {
    static constexpr usize kMaxValues = 15, kMaxTextures = 12;
    bool sprite = true, mesh = true;
    bool vertex = false, light = false; // whether it has those functions
    bool moves = false;                 // it asks for the time, so it's another picture each frame
    bool cutout = false, shell = false;
    float margin = 0.0f;                // around a sprite, in its picture's pixels
    std::vector<ShaderSetting> settings;

    const ShaderSetting* find(std::string_view name) const;
};
ShaderAsset parseShader(std::string_view text, std::vector<std::string>& errors);

enum class ShaderUse : u8 { Sprite, Mesh };
// The whole program, for slangc: the engine's code around the project's, whose own lines keep their numbers under `name`.
std::string wrapShader(const ShaderAsset& shader, std::string_view text, ShaderUse use, std::string_view name);

// Makes a program (Slang source) into what a device takes, "metal", "spirv" or "dxil". False with the compiler's words. Null: none here, as in a game,
// which has its shaders compiled already.
using ShaderCompiler = std::function<bool(const std::string& source, const std::string& target, std::vector<u8>& code, std::string& errors)>;
void setShaderCompiler(ShaderCompiler compiler);

// The compiled code's file in the import cache (AssetDatabase::cacheFolder): it says what it's made of, so an old one is never used.
std::string compiledShaderName(std::string_view program, std::string_view target);
// From the cache, else compiled and kept there. Null with `errors`.
std::optional<std::vector<u8>> compiledShader(const std::string& program, const std::string& target, const std::filesystem::path& cache, std::string& errors);

// A project's shader as the renderer takes it. A changed file makes a new one with another id.
struct GpuShader {
    u64 id = 0;
    ShaderAsset asset;
    std::string path;
    std::array<std::vector<u8>, 2> code; // by ShaderUse; empty: it isn't for those, or it doesn't compile
    bool draws(ShaderUse use) const { return !code[static_cast<usize>(use)].empty(); }
};

// The project's shaders, compiled on first use and again when their file is saved. Until one is ready, or when it doesn't compile, the last
// version that did is used, or else none.
class ShaderCache {
public:
    void init(const assets::AssetDatabase& database, std::string target);
    void shutdown();

    std::shared_ptr<const GpuShader> get(const std::string& path); // null: not there, not ready or broken
    const ShaderAsset* asset(const std::string& path);              // its settings, also when it doesn't compile
    bool background = false; // compile in the background (the editor); else get() waits
    // The files whose get() has changed since the last call.
    std::vector<std::string> update();
    void onAssetsChanged(std::span<const assets::AssetChange> changes);
    // What's wrong with a shader, as the compiler says; empty: nothing.
    const std::string& errors(const std::string& path) const;

private:
    struct Made {
        std::array<std::vector<u8>, 2> code;
        std::string errors;
    };
    struct Entry {
        ShaderAsset asset;
        std::shared_ptr<const GpuShader> shader;
        std::optional<std::future<Made>> making;
        std::string errors;
    };
    Entry* entry(const std::string& path);
    void start(Entry& e, const std::string& path);
    void finish(Entry& e, const std::string& path);

    const assets::AssetDatabase* m_database = nullptr;
    std::string m_target;
    std::map<std::string, Entry, std::less<>> m_entries;
    std::vector<std::string> m_changed;
};

} // namespace ayana::render
