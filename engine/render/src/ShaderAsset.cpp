#include "ayana/render/ShaderAsset.h"

#include "ayana/render/Styles.h"
#include "ayana/core/Files.h"
#include "ayana/core/Log.h"

#include <ayana/shaders/mesh_pbr.h>
#include <ayana/shaders/sprite.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <format>
#include <fstream>
#include <utility>

namespace ayana::render {

namespace {

ShaderCompiler& compiler() {
    static ShaderCompiler c;
    return c;
}

std::string_view trim(std::string_view s) {
    const usize a = s.find_first_not_of(" \t\r");
    return a == std::string_view::npos ? std::string_view() : s.substr(a, s.find_last_not_of(" \t\r") - a + 1);
}

// The next word of `s`, taken off it.
std::string_view word(std::string_view& s) {
    s = trim(s);
    const usize end = std::min(s.find_first_of(" \t,="), s.size());
    const std::string_view w = s.substr(0, end);
    s = trim(s.substr(end));
    return w;
}

std::optional<float> number(std::string_view& s) {
    std::string_view rest = s;
    const std::string w(word(rest));
    char* end = nullptr;
    const float v = std::strtof(w.c_str(), &end);
    if (w.empty() || *end != '\0' || !std::isfinite(v)) return std::nullopt;
    s = rest;
    return v;
}

bool isName(std::string_view s) {
    return !s.empty() && !std::isdigit(static_cast<unsigned char>(s.front())) &&
           std::ranges::all_of(s, [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; });
}

// The code without its comments, to look for functions in.
std::string withoutComments(std::string_view text) {
    std::string out;
    for (usize i = 0; i < text.size(); ++i) {
        if (text.substr(i, 2) == "//") i = std::min(text.find('\n', i), text.size());
        else if (text.substr(i, 2) == "/*") i = std::min(text.find("*/", i), text.size() - 2) + 2;
        if (i < text.size()) out += text[i];
    }
    return out;
}

bool hasFunction(const std::string& code, std::string_view type, std::string_view name) {
    for (usize at = code.find(name); at != std::string::npos; at = code.find(name, at + 1)) {
        const std::string_view before = trim(std::string_view(code).substr(0, at)), after = trim(std::string_view(code).substr(at + name.size()));
        if (after.starts_with('(') && before.ends_with(type) && std::isspace(static_cast<unsigned char>(code[at - 1]))) return true;
    }
    return false;
}

// What slangc says, a line for each mistake: "Shaders/fire.shader:12:5: 'colour' is not a member of 'Surface'". Its own words where it can't be told.
std::string shorter(const std::string& said) {
    std::string out, title;
    bool found = false;
    i32 line = 0, column = 0;
    std::string file;
    const auto flush = [&](std::string_view what) {
        if (file.empty()) return;
        out += std::format("{}{}:{}:{}: {}", out.empty() ? "" : "\n", file, line, column, what);
        file.clear();
        found = true;
    };
    for (std::string_view rest = said; !rest.empty();) {
        const usize end = std::min(rest.find('\n'), rest.size());
        const std::string_view s = trim(rest.substr(0, end));
        rest.remove_prefix(std::min(end + 1, rest.size()));
        if (s.starts_with("error")) {
            flush(title);
            const usize colon = s.find(": ");
            title = colon == std::string_view::npos ? s : s.substr(colon + 2);
        } else if (s.starts_with("warning")) {
            flush(title);
            title.clear();
        } else if (s.starts_with("--> ") && !title.empty() && file.empty()) {
            const usize b = s.rfind(':'), a = b == std::string_view::npos ? b : s.rfind(':', b - 1);
            if (a == std::string_view::npos || a <= 4) continue;
            file = s.substr(4, a - 4);
            line = std::atoi(std::string(s.substr(a + 1, b - a - 1)).c_str());
            column = std::atoi(std::string(s.substr(b + 1)).c_str());
        } else if (const usize mark = s.rfind("^ "); mark != std::string_view::npos && !file.empty()) {
            flush(s.substr(mark + 2));
        }
    }
    flush(title);
    return found ? out : said;
}

u64 hashOf(std::string_view s, u64 h = 1469598103934665603ull) {
    for (const char c : s) h = (h ^ static_cast<unsigned char>(c)) * 1099511628211ull;
    return h;
}

} // namespace

const ShaderSetting* ShaderAsset::find(std::string_view name) const {
    const auto it = std::ranges::find(settings, name, &ShaderSetting::name);
    return it == settings.end() ? nullptr : &*it;
}

ShaderAsset parseShader(std::string_view text, std::vector<std::string>& errors) {
    ShaderAsset out;
    bool saysWhat = false;
    usize values = 0, textures = 0;
    int line = 0;
    for (std::string_view rest = text; !rest.empty();) {
        const usize end = std::min(rest.find('\n'), rest.size());
        std::string_view s = trim(rest.substr(0, end));
        rest.remove_prefix(std::min(end + 1, rest.size()));
        ++line;
        if (!s.starts_with("//@")) continue;
        s.remove_prefix(3);
        const auto wrong = [&](const std::string& what) { errors.push_back(std::format("line {}: {}", line, what)); };
        const std::string_view kind = word(s);
        if (kind == "sprite" || kind == "mesh") {
            if (!saysWhat) out.sprite = out.mesh = false;
            saysWhat = true;
            (kind == "sprite" ? out.sprite : out.mesh) = true;
            if (s.starts_with(',')) {
                s.remove_prefix(1);
                const std::string_view other = word(s);
                if (other == "sprite") out.sprite = true;
                else if (other == "mesh") out.mesh = true;
                else wrong("a shader is for sprite, mesh or both");
            }
            continue;
        }
        if (kind == "cutout" || kind == "shell") {
            (kind == "cutout" ? out.cutout : out.shell) = true;
            continue;
        }
        if (kind == "margin") {
            if (const std::optional<float> v = number(s); v && *v >= 0.0f && *v <= 256.0f) out.margin = *v;
            else wrong("margin is a number of pixels from 0 to 256");
            continue;
        }
        using Kind = ShaderSetting::Kind;
        ShaderSetting setting;
        if (kind == "float") setting.kind = Kind::Number;
        else if (kind == "vector") setting.kind = Kind::Vector;
        else if (kind == "color") setting.kind = Kind::Color;
        else if (kind == "toggle") setting.kind = Kind::Toggle;
        else if (kind == "texture") setting.kind = Kind::Texture;
        else {
            wrong(std::format("'{}' isn't one of sprite, mesh, margin, cutout, shell, float, vector, color, toggle and texture", kind));
            continue;
        }
        setting.name = word(s);
        if (!isName(setting.name)) {
            wrong(std::format("{} needs a name", kind));
            continue;
        }
        if (out.find(setting.name)) {
            wrong(std::format("there's a setting {} already", setting.name));
            continue;
        }
        if (setting.kind == Kind::Texture ? textures == ShaderAsset::kMaxTextures : values == ShaderAsset::kMaxValues) {
            wrong(std::format("a shader has at most {} textures and {} other settings", ShaderAsset::kMaxTextures, ShaderAsset::kMaxValues));
            continue;
        }
        if (setting.kind == Kind::Texture) {
            if (std::string_view hint = s; word(hint) == "raw") {
                setting.raw = true;
                s = hint;
            }
            ++textures;
        } else {
            ++values;
            const bool given = s.starts_with('=');
            if (given) s.remove_prefix(1);
            if (setting.kind == Kind::Toggle) {
                if (given) {
                    const std::string_view v = word(s);
                    if (v != "on" && v != "off") wrong("a toggle is on or off");
                    setting.value.x = v == "on" ? 1.0f : 0.0f;
                }
            } else if (given) {
                const usize most = setting.kind == Kind::Number ? 1 : setting.kind == Kind::Color ? 3 : 4;
                usize n = 0;
                for (std::optional<float> v; n < most && (v = number(s)); ++n) (&setting.value.x)[n] = *v;
                if (n < (setting.kind == Kind::Vector ? 1 : most)) wrong(std::format("{} is {}", setting.name, most == 1 ? "a number" : most == 3 ? "three numbers: red, green and blue" : "one to four numbers"));
                if (setting.kind == Kind::Number)
                    if (std::string_view limits = s; const std::optional<float> lo = number(limits))
                        if (const std::optional<float> hi = number(limits); hi && *hi > *lo) {
                            setting.min = *lo;
                            setting.max = *hi;
                            s = limits;
                        }
            }
        }
        setting.hint = trim(s);
        out.settings.push_back(std::move(setting));
    }
    const std::string code = withoutComments(text);
    out.vertex = hasFunction(code, "void", "vertex");
    out.light = hasFunction(code, "float3", "light");
    for (usize at = code.find("time"); at != std::string::npos && !out.moves; at = code.find("time", at + 4)) {
        const bool whole = at == 0 || !(std::isalnum(static_cast<unsigned char>(code[at - 1])) || code[at - 1] == '_');
        out.moves = whole && trim(std::string_view(code).substr(at + 4)).starts_with('(');
    }
    if (!hasFunction(code, "void", "surface")) errors.push_back("there's no `void surface(inout Surface s)`");
    return out;
}

std::string wrapShader(const ShaderAsset& shader, std::string_view text, ShaderUse use, std::string_view name) {
    const bool sprite = use == ShaderUse::Sprite;
    std::string out;
    if (shader.vertex) out += "#define CUSTOM_VERTEX 1\n";
    if (shader.light && !sprite) out += "#define CUSTOM_LIGHT 1\n";
    if (shader.shell && !sprite) out += "#define CUSTOM_SHELL 1\n";
    out += std::format("#define {} 1\n#define CUSTOM_SET {}\n#include \"{}\"\n", sprite ? "SPRITE" : "MESH", sprite ? 3 : 1,
                       sprite ? "sprite.slang" : "mesh_pbr.slang");
    std::string fields, reads;
    usize value = 0, texture = 0;
    for (const ShaderSetting& s : shader.settings) {
        using Kind = ShaderSetting::Kind;
        if (s.kind == Kind::Texture) {
            out += std::format("#define {} customTexture{}\n", s.name, texture++);
            continue;
        }
        const std::string from = std::format("custom.values[{}]", value++);
        const char* type = s.kind == Kind::Number ? "float" : s.kind == Kind::Vector ? "float4" : s.kind == Kind::Color ? "float3" : "bool";
        fields += std::format(" {} {};", type, s.name);
        reads += std::format(" s.{} = {};", s.name, s.kind == Kind::Number ? from + ".x" : s.kind == Kind::Vector ? from : s.kind == Kind::Color ? from + ".xyz" : from + ".x > 0.5");
    }
    if (!fields.empty()) out += std::format("struct CustomSettings {{{} }};\nCustomSettings customSettings() {{ CustomSettings s;{} return s; }}\n#define settings customSettings()\n", fields, reads);
    out += std::format("#include \"{}\"\n#line 1 \"{}\"\n", sprite ? "custom_sprite.slangh" : "custom_mesh.slangh", name);
    out += text;
    out += '\n';
    return out;
}

void setShaderCompiler(ShaderCompiler c) { compiler() = std::move(c); }

std::string compiledShaderName(std::string_view program, std::string_view target) {
    // What the engine puts around the project's code counts too: its compiled shaders, and the wrappers, whose number goes up with them.
    static const u64 engine = [] {
        constexpr std::string_view kWrapper = "7"; // custom*.slangh: raise it when they change
        const auto mix = [](std::span<const u8> code, u64 h) { return hashOf({reinterpret_cast<const char*>(code.data()), code.size()}, h); };
        return mix(shaders::mesh_pbr::spirvCode(), mix(shaders::sprite::spirvCode(), hashOf(kWrapper)));
    }();
    return std::format("shader-{:016x}.{}", hashOf(target, hashOf(program, engine)), target);
}

std::optional<std::vector<u8>> compiledShader(const std::string& program, const std::string& target, const std::filesystem::path& cache, std::string& errors) {
    const std::filesystem::path file = cache / compiledShaderName(program, target);
    if (!cache.empty())
        if (const std::optional<std::string> kept = readTextFile(file); kept && !kept->empty()) return std::vector<u8>(kept->begin(), kept->end());
    if (!compiler()) {
        errors = "it isn't compiled, and there's no shader compiler here";
        return std::nullopt;
    }
    std::vector<u8> code;
    if (!compiler()(program, target, code, errors)) {
        errors = shorter(errors);
        return std::nullopt;
    }
    if (!cache.empty()) { // a whole file or none: another program may be reading
        static std::atomic<u32> counter{0};
        std::error_code ec;
        std::filesystem::create_directories(cache, ec);
        const std::filesystem::path part = file.string() + std::format(".part{}", counter++);
        bool ok = false;
        {
            std::ofstream f(part, std::ios::binary);
            f.write(reinterpret_cast<const char*>(code.data()), static_cast<std::streamsize>(code.size()));
            ok = static_cast<bool>(f);
        }
        if (ok) std::filesystem::rename(part, file, ec);
        if (!ok || ec) std::filesystem::remove(part, ec);
    }
    return code;
}

void ShaderCache::init(const assets::AssetDatabase& database, std::string target) {
    m_database = &database;
    m_target = std::move(target);
}

void ShaderCache::shutdown() {
    m_entries.clear(); // waits for what's compiling
    m_changed.clear();
    m_database = nullptr;
}

ShaderCache::Entry* ShaderCache::entry(const std::string& path) {
    if (!m_database || path.empty()) return nullptr;
    if (const auto it = m_entries.find(path); it != m_entries.end()) return &it->second;
    if (const assets::AssetInfo* a = m_database->find(path); !findStyle(path) && (!a || a->type != assets::AssetType::Shader || a->extension != "shader")) return nullptr;
    Entry& e = m_entries[path];
    start(e, path);
    return &e;
}

void ShaderCache::start(Entry& e, const std::string& path) {
    const Style* style = findStyle(path);
    const std::string text = style ? std::string(style->text) : readTextFile(m_database->absolutePath(path)).value_or(std::string());
    std::vector<std::string> wrong;
    e.asset = parseShader(text, wrong);
    std::string errors;
    for (const std::string& w : wrong) errors += (errors.empty() ? "" : "\n") + std::format("{}: {}", path, w);
    std::array<std::string, 2> programs;
    if (errors.empty()) {
        if (e.asset.sprite) programs[0] = wrapShader(e.asset, text, ShaderUse::Sprite, path);
        if (e.asset.mesh) programs[1] = wrapShader(e.asset, text, ShaderUse::Mesh, path);
    }
    e.making = std::async(std::launch::async, [programs = std::move(programs), errors = std::move(errors), target = m_target, cache = m_database->cacheFolder()]() mutable {
        Made made;
        made.errors = std::move(errors);
        std::future<std::optional<std::vector<u8>>> second;
        std::string secondErrors;
        if (!programs[1].empty()) second = std::async(std::launch::async, [&] { return compiledShader(programs[1], target, cache, secondErrors); });
        if (!programs[0].empty()) made.code[0] = compiledShader(programs[0], target, cache, made.errors).value_or(std::vector<u8>());
        if (second.valid()) {
            made.code[1] = second.get().value_or(std::vector<u8>());
            if (made.errors.empty()) made.errors = std::move(secondErrors); // both would say much the same
        }
        return made;
    });
}

void ShaderCache::finish(Entry& e, const std::string& path) {
    static std::atomic<u64> next{1};
    Made made = e.making->get();
    e.making.reset();
    e.errors = std::move(made.errors);
    if (!e.errors.empty()) { // the last one that worked stays
        Diagnostic d{.file = path, .message = e.errors};
        if (e.errors.starts_with(path + ":")) d.line = static_cast<u32>(std::max(1, std::atoi(e.errors.c_str() + path.size() + 1))); // the Console's row opens it there
        log::diagnostic(e.errors.starts_with(path) ? e.errors : std::format("{}: {}", path, e.errors), std::move(d));
        return;
    }
    auto s = std::make_shared<GpuShader>();
    s->id = next++;
    s->asset = e.asset;
    s->path = path;
    s->code = std::move(made.code);
    e.shader = std::move(s);
    m_changed.push_back(path);
}

std::shared_ptr<const GpuShader> ShaderCache::get(const std::string& path) {
    Entry* e = entry(path);
    if (!e) return nullptr;
    if (e->making && (!background || e->making->wait_for(std::chrono::seconds(0)) == std::future_status::ready)) finish(*e, path);
    return e->shader;
}

const ShaderAsset* ShaderCache::asset(const std::string& path) {
    const Entry* e = entry(path);
    return e ? &e->asset : nullptr;
}

const std::string& ShaderCache::errors(const std::string& path) const {
    static const std::string none;
    const auto it = m_entries.find(path);
    return it == m_entries.end() ? none : it->second.errors;
}

std::vector<std::string> ShaderCache::update() {
    for (auto& [path, e] : m_entries)
        if (e.making && e.making->wait_for(std::chrono::seconds(0)) == std::future_status::ready) finish(e, path);
    return std::exchange(m_changed, {});
}

void ShaderCache::onAssetsChanged(std::span<const assets::AssetChange> changes) {
    for (const assets::AssetChange& c : changes) {
        if (c.type != assets::AssetType::Shader) continue;
        const std::string& was = c.kind == assets::AssetChange::Kind::Moved ? c.from : c.path;
        const auto it = m_entries.find(was);
        if (it == m_entries.end()) {
            m_changed.push_back(c.path); // a material may have been waiting for it
        } else if (c.kind == assets::AssetChange::Kind::Modified) {
            if (it->second.making) it->second.making->wait();
            start(it->second, was);
        } else {
            m_entries.erase(it);
            m_changed.push_back(was);
            if (was != c.path) m_changed.push_back(c.path);
        }
    }
}

} // namespace ayana::render
