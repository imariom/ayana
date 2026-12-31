#include "ayana/render/MaterialAsset.h"

#include "ayana/assets/AssetDatabase.h"

#include <array>
#include <cmath>
#include <cstdlib>
#include <format>
#include <span>
#include <utility>

namespace ayana::render {

namespace {

constexpr std::array kBlends = {std::pair{"opaque", MaterialBlend::Opaque}, std::pair{"cutout", MaterialBlend::Cutout},
                                std::pair{"transparent", MaterialBlend::Transparent}, std::pair{"additive", MaterialBlend::Additive}};

struct Texture { // a field that names one (or another asset), as opposed to other text
    std::string* path;
};

// Every setting with its name in the file, in the file's order.
template <typename F> void eachSetting(MaterialAsset& m, F&& f) {
    f("base_color", std::span<float>(&m.baseColor.x, 3), 0.0f, 1000.0f);
    f("base_color_texture", Texture{&m.baseColorTexture});
    f("metallic", std::span<float>(&m.metallic, 1), 0.0f, 1.0f);
    f("roughness", std::span<float>(&m.roughness, 1), 0.0f, 1.0f);
    f("metallic_roughness_texture", Texture{&m.metallicRoughnessTexture});
    f("normal_texture", Texture{&m.normalTexture});
    f("normal_strength", std::span<float>(&m.normalStrength, 1), 0.0f, 1000.0f);
    f("occlusion_texture", Texture{&m.occlusionTexture});
    f("occlusion_strength", std::span<float>(&m.occlusionStrength, 1), 0.0f, 1.0f);
    f("emissive", std::span<float>(&m.emissive.x, 3), 0.0f, 1000.0f);
    f("emissive_strength", std::span<float>(&m.emissiveStrength, 1), 0.0f, 100000.0f);
    f("emissive_texture", Texture{&m.emissiveTexture});
    f("clear_coat", std::span<float>(&m.clearCoat, 1), 0.0f, 1.0f);
    f("coat_roughness", std::span<float>(&m.coatRoughness, 1), 0.0f, 1.0f);
    f("sheen", std::span<float>(&m.sheen.x, 3), 0.0f, 1.0f);
    f("sheen_roughness", std::span<float>(&m.sheenRoughness, 1), 0.0f, 1.0f);
    f("light_through", std::span<float>(&m.lightThrough, 1), 0.0f, 1.0f);
    f("through_color", std::span<float>(&m.throughColor.x, 3), 0.0f, 1.0f);
    f("through_depth", std::span<float>(&m.throughDepth, 1), 0.0f, 1000.0f);
    f("rain_drops", std::span<float>(&m.rainDrops, 1), 0.0f, 1.0f);
    f("tiling", std::span<float>(&m.tiling.x, 2), -10000.0f, 10000.0f);
    f("blend", &m.blend);
    f("opacity", std::span<float>(&m.opacity, 1), 0.0f, 1.0f);
    f("cutoff", std::span<float>(&m.cutoff, 1), 0.0f, 1.0f);
    f("double_sided", &m.doubleSided);
    f("shader", Texture{&m.shader});
}

std::string_view trim(std::string_view s) {
    const usize a = s.find_first_not_of(" \t\r");
    return a == std::string_view::npos ? std::string_view() : s.substr(a, s.find_last_not_of(" \t\r") - a + 1);
}

// Reads one setting's value. Returns what's wrong with it, or nothing.
struct Reader {
    std::string_view key, value;
    const assets::AssetDatabase* assets;
    bool known = false;
    std::string error;

    void operator()(std::string_view name, std::span<float> out, float lo, float hi) {
        if (name != key) return;
        known = true;
        std::array<float, 3> read{};
        std::string text(value);
        const char* at = text.c_str();
        usize n = 0;
        for (; n < out.size(); ++n) {
            char* end = nullptr;
            read[n] = std::strtof(at, &end);
            if (end == at || !std::isfinite(read[n]) || read[n] < lo || read[n] > hi) break;
            at = end;
        }
        if (n < out.size() || !trim(at).empty()) {
            error = out.size() == 1 ? std::format("{} is a number from {} to {}", key, lo, hi)
                                    : std::format("{} is {} numbers from {} to {}", key, out.size(), lo, hi);
            return;
        }
        std::copy_n(read.begin(), out.size(), out.begin());
    }
    void operator()(std::string_view name, Texture out) {
        if (name != key) return;
        known = true;
        std::string_view path = value;
        if (path.starts_with('@')) {
            const usize space = std::min(path.find(' '), path.size());
            const Guid id = Guid::parse(path.substr(1, space - 1)).value_or(Guid{});
            path = trim(path.substr(space));
            if (const assets::AssetInfo* a = assets && id ? assets->find(id) : nullptr) path = a->path; // wherever it is now
        }
        *out.path = path;
    }
    void operator()(std::string_view name, MaterialBlend* out) {
        if (name != key) return;
        known = true;
        for (const auto& [text, blend] : kBlends)
            if (value == text) {
                *out = blend;
                return;
            }
        error = "blend is opaque, cutout, transparent or additive";
    }
    void operator()(std::string_view name, bool* out) {
        if (name != key) return;
        known = true;
        if (value == "true" || value == "false") *out = value == "true";
        else error = std::format("{} is true or false", key);
    }
};

struct Writer {
    const assets::AssetDatabase* assets;
    std::string out;

    void operator()(std::string_view name, std::span<float> v, float, float) {
        out += std::format("{} =", name);
        for (const float x : v) out += std::format(" {}", x);
        out += '\n';
    }
    void operator()(std::string_view name, Texture v) {
        if (v.path->empty()) return;
        const Guid id = assets ? assets->guidOf(*v.path) : Guid{};
        out += id ? std::format("{} = @{} {}\n", name, id.toString(), *v.path) : std::format("{} = {}\n", name, *v.path);
    }
    void operator()(std::string_view name, MaterialBlend* v) {
        for (const auto& [text, blend] : kBlends)
            if (*v == blend) out += std::format("{} = {}\n", name, text);
    }
    void operator()(std::string_view name, bool* v) { out += std::format("{} = {}\n", name, *v); }
};

} // namespace

MaterialAsset parseMaterial(std::string_view text, const assets::AssetDatabase* assets, std::vector<std::string>& errors) {
    MaterialAsset m;
    int number = 0;
    while (!text.empty()) {
        const usize end = std::min(text.find('\n'), text.size());
        const std::string_view line = trim(text.substr(0, end));
        text.remove_prefix(std::min(end + 1, text.size()));
        ++number;
        if (line.empty() || line.front() == '#') continue;
        const usize equals = std::min(line.find('='), line.size());
        Reader r{.key = trim(line.substr(0, equals)), .value = equals < line.size() ? trim(line.substr(equals + 1)) : std::string_view(), .assets = assets, .error = {}};
        eachSetting(m, r);
        if (constexpr std::string_view kSet = "set."; !r.known && r.key.starts_with(kSet) && r.key.size() > kSet.size()) { // the shader's own
            MaterialSetting s{.name = std::string(r.key.substr(kSet.size())), .texture = {}};
            const std::string value(r.value);
            const char* at = value.c_str();
            usize n = 0;
            for (char* end2 = nullptr; n < 4; ++n, at = end2) {
                const float v = std::strtof(at, &end2);
                if (end2 == at || !std::isfinite(v)) break;
                (&s.value.x)[n] = v;
            }
            r.known = true;
            if (n == 0 || !trim(at).empty()) { // not numbers: a texture
                s.value = {};
                r.key = "texture";
                r.known = false;
                r("texture", Texture{&s.texture});
            }
            std::erase_if(m.settings, [&](const MaterialSetting& other) { return other.name == s.name; });
            m.settings.push_back(std::move(s));
        }
        if (!r.known) r.error = std::format("unknown setting '{}'", r.key);
        if (!r.error.empty()) errors.push_back(std::format("line {}: {}", number, r.error));
    }
    return m;
}

std::string writeMaterial(const MaterialAsset& material, const assets::AssetDatabase* assets) {
    Writer w{assets, "# Ayana material\n"};
    MaterialAsset copy = material; // the settings are visited for writing, too
    eachSetting(copy, w);
    for (MaterialSetting& s : copy.settings) {
        if (s.texture.empty()) w("set." + s.name, std::span<float>(&s.value.x, 4), 0.0f, 0.0f);
        else w("set." + s.name, Texture{&s.texture});
    }
    return std::move(w.out);
}

} // namespace ayana::render
