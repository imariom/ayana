#include "ayana/packaging/Package.h"
#include "ayana/packaging/PackageSources.h"

#include "Icon.h"

#include <ayana/assets/AssetDatabase.h>
#include <ayana/assets/Project.h>
#include <ayana/core/Files.h>
#include <ayana/core/Log.h>
#include <ayana/core/Paths.h>
#include <ayana/assets/Import.h>
#include <ayana/render/Atlas.h>
#include <ayana/render/MaterialCache.h>
#include <ayana/render/Styles.h>
#include <ayana/scene/SceneFile.h>
#include <ayana/scripting/NativeModule.h>
#include <ayana/scripting/ShaderCompiler.h>
#if AYANA_HAS_DOTNET
#include <ayana/dotnet/CSharpScripts.h>
#endif

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <format>
#include <fstream>
#include <set>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace ayana::packaging {

namespace fs = std::filesystem;

namespace {

#if defined(__APPLE__)
constexpr bool kMac = true;
#else
constexpr bool kMac = false;
#endif
#if defined(_WIN32)
constexpr const char* kExe = ".exe";
#else
constexpr const char* kExe = "";
#endif

// A name every file system takes.
std::string fileName(const std::string& name) {
    std::string out;
    for (const char c : name)
        out += std::string_view("/\\:*?\"<>|").find(c) != std::string_view::npos || static_cast<unsigned char>(c) < 32 ? '-' : c;
    while (!out.empty() && (out.back() == ' ' || out.back() == '.')) out.pop_back();
    while (!out.empty() && (out.front() == ' ' || out.front() == '.')) out.erase(0, 1);
    return out.empty() ? "Game" : out;
}

std::string xml(std::string_view text) {
    std::string out;
    for (const char c : text) {
        if (c == '&') out += "&amp;";
        else if (c == '<') out += "&lt;";
        else if (c == '>') out += "&gt;";
        else out += c;
    }
    return out;
}

[[maybe_unused]] std::string infoPlist(const std::string& name, const std::string& executable, const std::string& version, bool icon) {
    std::string id;
    for (const char c : name)
        if (std::isalnum(static_cast<unsigned char>(c))) id += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return std::format(R"(<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>CFBundleName</key>
    <string>{0}</string>
    <key>CFBundleDisplayName</key>
    <string>{0}</string>
    <key>CFBundleExecutable</key>
    <string>{1}</string>
    <key>CFBundleIdentifier</key>
    <string>game.ayana.{2}</string>
    <key>CFBundleShortVersionString</key>
    <string>{3}</string>
    <key>CFBundleVersion</key>
    <string>{3}</string>{4}
    <key>CFBundlePackageType</key>
    <string>APPL</string>
    <key>LSMinimumSystemVersion</key>
    <string>14.0</string>
    <key>NSHighResolutionCapable</key>
    <true/>
    <key>NSSupportsAutomaticGraphicsSwitching</key>
    <true/>
</dict>
</plist>
)",
                       xml(name), xml(executable), id.empty() ? "untitled" : id, xml(version.empty() ? "1.0" : version),
                       icon ? "\n    <key>CFBundleIconFile</key>\n    <string>icon.icns</string>" : "");
}

// Where the pack file is in a package.
fs::path packIn(const fs::path& game) { return kMac ? game / "Contents" / "Resources" / "game.pak" : game / "game.pak"; }

// Files of the project that don't go in: C# source is compiled, a Flow graph is in its script, and unknown files can't be loaded by a game.
bool shipped(const assets::AssetInfo& a) {
    return a.type != assets::AssetType::Folder && a.type != assets::AssetType::Unknown && a.type != assets::AssetType::Flow && a.extension != "cs";
}

// The compressed textures of the materials (D-266) and the virtual models' clusters (D-362), made now unless the project's import cache has them: a game shouldn't spend its first minute on it.
std::vector<PackSource> importedAssets(const assets::AssetDatabase& database, const fs::path& cache, const std::function<void(const std::string&)>& step) {
    using Key = render::MaterialCache::Key;
    std::set<Key> keys;
    std::set<std::string> clusters;
    const auto add = [&](const render::MaterialAsset& m) {
        const std::optional<std::string> code = m.shader.empty() ? std::nullopt : readTextFile(database.absolutePath(m.shader));
        std::vector<std::string> unused;
        const render::ShaderAsset shader = render::parseShader(code.value_or(std::string()), unused);
        for (const Key& key : render::MaterialCache::texturesOf(m, code ? &shader : nullptr))
            if (!key.first.empty()) keys.insert(key);
    };
    std::string error;
    for (const assets::AssetInfo* a : database.all()) {
        const fs::path file = database.absolutePath(a->path);
        std::vector<std::string> ignored;
        if (a->type == assets::AssetType::Material) add(render::parseMaterial(readTextFile(file).value_or(std::string()), &database, ignored));
        else if (a->type == assets::AssetType::Model)
            if (const auto model = assets::importModel(file, assets::ModelImport::from(a->settings), cache, &error)) {
                for (const assets::ModelMaterial& m : model->materials) add(render::MaterialCache::settingsOf(a->path, m));
                clusters.insert(model->kept.begin(), model->kept.end()); // D-362: whole, and by its parts
                if (!model->kept.empty())
                    if (const auto parts = assets::importModel(file, assets::ModelImport::from(a->settings), cache, &error, assets::ModelForm::Parts)) clusters.insert(parts->kept.begin(), parts->kept.end());
            }
        if (a->type == assets::AssetType::Scene || a->type == assets::AssetType::Prefab) // a landscape's layers (D-367)
            if (const std::optional<scene::Scene> s = scene::loadSceneFile(file, &error, &database, &ignored))
                for (const scene::EntityId e : s->all())
                    if (const scene::Terrain3D* t = s->get<scene::Terrain3D>(e))
                        for (const scene::TerrainLayer& l : t->layers) {
                            if (!l.texture.empty()) keys.insert({l.texture, assets::TextureUse::Color});
                            if (!l.normalMap.empty()) keys.insert({l.normalMap, assets::TextureUse::Normal});
                        }
    }
    std::vector<PackSource> out;
    for (const std::string& file : clusters) out.push_back({"Imported/" + file, cache / file});
    if (keys.empty()) return out;
    step(std::format("Compressing {} textures", keys.size()));
    const std::vector<Key> all(keys.begin(), keys.end());
    std::vector<std::string> kept(all.size());
    std::atomic<usize> next{0};
    const auto work = [&] {
        for (usize i; (i = next.fetch_add(1)) < all.size();) {
            const auto& [path, use] = all[i];
            const usize hash = path.rfind('#');
            std::optional<assets::PackedTexture> t;
            if (const assets::AssetInfo* a = database.find(path)) t = assets::importMaterialTexture(database.absolutePath(a->path), assets::TextureImport::from(a->settings), use, true, cache);
            else if (const assets::AssetInfo* model = hash == std::string::npos ? nullptr : database.find(path.substr(0, hash)))
                t = assets::importMaterialImage(database.absolutePath(model->path), std::strtoull(path.c_str() + hash + 1, nullptr, 10), assets::ModelImport::from(model->settings), use, true, cache);
            if (t) kept[i] = t->kept; // one that can't be read is missing in the game too, which says so
        }
    };
    {
        std::vector<std::thread> threads;
        for (unsigned i = 1; i < std::clamp(std::thread::hardware_concurrency(), 1u, 8u); ++i) threads.emplace_back(work);
        work();
        for (std::thread& t : threads) t.join();
    }
    std::error_code ec;
    for (const std::string& file : std::set<std::string>(kept.begin(), kept.end()))
        if (!file.empty() && fs::is_regular_file(cache / file, ec)) out.push_back({"Imported/" + file, cache / file});
    return out;
}

// The engine's styles (D-355) that a project names, "engine:Outline", in its scripts, scenes, materials or any other text of its own. Each is a whole mesh
// shader, so one that nobody uses would only make the game larger. A script that puts a name together ("engine:" .. name) may mean any of them.
std::vector<render::Style> stylesUsed(const assets::AssetDatabase& database) {
    using Type = assets::AssetType;
    std::set<std::string_view> used;
    bool terrain = false, eight = false; // a landscape is drawn with one of its own (D-367), and one with more than four layers, or caves, perhaps with another (D-468)
    for (const assets::AssetInfo* a : database.all()) {
        if (a->type == Type::Terrain) {
            terrain = true;
            eight = eight || readTextFile(database.absolutePath(a->path)).value_or(std::string()).starts_with("AYTERR2");
        }
        if (a->type == Type::Terrain || a->type == Type::Folder || a->type == Type::Texture || a->type == Type::Model || a->type == Type::Audio || a->type == Type::Font || a->type == Type::Sky || a->type == Type::NavMesh) continue;
        const std::string text = readTextFile(database.absolutePath(a->path)).value_or(std::string());
        constexpr std::string_view kStart = "engine:";
        for (usize at = text.find(kStart); at != std::string::npos; at = text.find(kStart, at + kStart.size())) {
            bool whole = false;
            for (const render::Style& s : render::styles())
                if (std::string_view(text).substr(at).starts_with(s.path)) used.insert(s.path), whole = true;
            const bool code = a->type == Type::Script || a->extension == "cpp" || a->extension == "h" || a->extension == "hpp";
            if (!whole && code)
                for (const render::Style& s : render::styles()) used.insert(s.path);
        }
    }
    std::vector<render::Style> out;
    for (const render::Style& s : render::styles())
        if (used.contains(s.path)) out.push_back(s);
    if (terrain) out.push_back(render::terrainStyle());
    if (eight) out.push_back(render::terrainStyle(true));
    return out;
}

// The project's own shaders (D-354), compiled for what the player draws with: a game has no compiler. False with `error` when one doesn't compile.
bool compiledShaders(const assets::AssetDatabase& database, const fs::path& cache, std::vector<PackSource>& out, const std::function<void(const std::string&)>& step,
                     std::string& error) {
    scripting::useShaderCompiler();
    std::vector<std::pair<std::string, std::string>> all; // and the engine's styles that it uses
    for (const render::Style& s : stylesUsed(database)) all.emplace_back(s.path, s.text);
    for (const assets::AssetInfo* a : database.all())
        if (a->type == assets::AssetType::Shader && a->extension == "shader") all.emplace_back(a->path, readTextFile(database.absolutePath(a->path)).value_or(std::string()));
    struct Job {
        std::string path, program;
        const char* target;
        std::string error;
        bool ok = false;
    };
    // For every backend the player may be asked for: Metal and Vulkan on a Mac, Vulkan and Direct3D 12 on Windows.
    std::vector<const char*> targets{"spirv"};
    if (kMac) targets.push_back("metal");
#if defined(_WIN32)
    if (!scripting::dxcFolder(scripting::shaderCompiler()).empty()) targets.push_back("dxil");
    else if (!all.empty()) step("Direct3D's shader compiler isn't here, so the project's shaders are for Vulkan only");
#endif
    std::vector<Job> jobs;
    for (const auto& [path, text] : all) {
        std::vector<std::string> wrong;
        const render::ShaderAsset shader = render::parseShader(text, wrong);
        if (!wrong.empty()) {
            error = std::format("the shader {} doesn't compile: {}", path, wrong.front());
            return false;
        }
        for (const render::ShaderUse use : {render::ShaderUse::Sprite, render::ShaderUse::Mesh}) {
            if (use == render::ShaderUse::Sprite ? !shader.sprite : !shader.mesh) continue;
            for (const char* target : targets) jobs.push_back({path, render::wrapShader(shader, text, use, path), target, {}});
        }
    }
    if (jobs.empty()) return true;
    step(std::format("Compiling {} shaders", all.size()));
    std::atomic<usize> next{0};
    const auto work = [&] {
        for (usize i; (i = next.fetch_add(1)) < jobs.size();) jobs[i].ok = render::compiledShader(jobs[i].program, jobs[i].target, cache, jobs[i].error).has_value();
    };
    {
        std::vector<std::thread> threads;
        for (unsigned i = 1; i < std::clamp(std::thread::hardware_concurrency(), 1u, 8u); ++i) threads.emplace_back(work);
        work();
        for (std::thread& t : threads) t.join();
    }
    std::set<std::string> kept;
    for (const Job& job : jobs) {
        if (!job.ok) {
            error = std::format("the shader {} doesn't compile:\n{}", job.path, job.error);
            return false;
        }
        kept.insert(render::compiledShaderName(job.program, job.target));
    }
    for (const std::string& file : kept) out.push_back({"Imported/" + file, cache / file});
    return true;
}

// Removes the half-made package unless everything went well.
struct Staging {
    fs::path folder;
    ~Staging() {
        std::error_code ec;
        if (!folder.empty()) fs::remove_all(folder, ec);
    }
};

// The compiled C# and C++ code, built now if it's out of date. False with `error` set if that fails.
bool buildCode(const fs::path& root, std::vector<fs::path>& libraries, const std::function<void(const std::string&)>& step,
               std::string& error) {
    if (scripting::hasNativeModule(root)) {
        if (scripting::nativeModuleStale(root)) {
            step("Compiling the C++ code");
            if (const scripting::BuildResult r = scripting::buildNativeModule(root); !r.ok) {
                error = "the C++ code doesn't compile:\n" + r.output;
                return false;
            }
        }
        libraries.push_back(scripting::nativeModuleLibrary(root));
    }
#if AYANA_HAS_DOTNET
    if (dotnet::hasCSharpScripts(root)) {
        const fs::path managed = dotnet::managedFolder();
        if (dotnet::gameAssemblyStale(root, managed)) {
            step("Compiling the C# code");
            if (const dotnet::BuildResult r = dotnet::buildGame(root, managed); !r.ok) {
                error = "the C# code doesn't compile:\n" + r.output;
                return false;
            }
        }
        if (dotnet::nativeGameStale(root, managed)) {
            step("Compiling the C# code ahead of time (the first time takes a minute or so)");
            if (const dotnet::BuildResult r = dotnet::publishNativeGame(root, managed); !r.ok) {
                error = "NativeAOT can't compile the C# code:\n" + r.output;
                return false;
            }
        }
        libraries.push_back(dotnet::nativeGameLibrary(root));
    }
#else
    assets::AssetDatabase database;
    if (database.open(root / "Assets", root / "Packages"))
        for (const assets::AssetInfo* a : database.all()) if (a->extension == "cs") {
            error = "the project has C# scripts and this build of Ayana has no .NET support";
            return false;
        }
#endif
    return true;
}

} // namespace

const char* hostSystem() {
#if defined(__APPLE__)
    return "macOS";
#elif defined(_WIN32)
    return "Windows";
#else
    return "Linux";
#endif
}

std::string programName(const std::string& game) {
    // An accented letter can be written in two ways, and codesign seals one and looks for the other: the signature would be broken. Players see the
    // name in Info.plist, not the file's.
    const bool plain = std::all_of(game.begin(), game.end(), [](char c) { return static_cast<unsigned char>(c) < 128; });
    return kMac && !plain ? "Game" : game + kExe;
}

fs::path programOf(const fs::path& game) { return kMac ? game : game / (game.filename().string() + kExe); }

Result packageGame(const Options& options) {
    const auto started = std::chrono::steady_clock::now();
    Result result;
    const auto fail = [&](std::string why) {
        result.error = std::move(why);
        return result;
    };
    const auto step = [&](const std::string& text) {
        if (options.progress) options.progress(text);
    };

    std::optional<assets::Project> project = assets::openProject(options.project);
    if (!project) return fail("no project at " + options.project.string());
    for (const char c : options.version)
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '.' && c != '-' && c != '+') return fail("'" + options.version + "' isn't a version: use letters, digits, '.', '-' and '+'");
    if (!options.version.empty()) project->gameVersion = options.version;
    assets::AssetDatabase database;
    if (!database.open(project->assetsDir(), project->packagesDir())) return fail("can't read " + project->assetsDir().string());
    std::string lockError;
    const auto lock = readPackageLock(options.project, lockError);
    if (!lock) return fail(lockError);
    if (const auto missing = missingPackages(options.project, *lock); !missing.empty())
        return fail(std::format("the package {} isn't in the project's Packages folder: ayana-build PROJECT --restore-packages gets what's missing", missing.front()));
    if (project->startScene.empty()) return fail("the project has no start scene (Project Settings)");
    if (!database.find(project->startScene)) return fail("the start scene " + project->startScene + " doesn't exist");
    const fs::path player = options.player.empty() ? executableDir() / (std::string("ayana-player") + kExe) : options.player;
    std::error_code ec;
    if (!fs::is_regular_file(player, ec)) return fail("there's no player at " + player.string());

    const std::string name = fileName(project->name);
    const bool ownFolder = options.output.empty();
    const fs::path output = ownFolder ? project->root / "Builds" / hostSystem() : fs::absolute(options.output);
    const std::string program = programName(name);
    result.game = output / (kMac ? name + ".app" : name);
    if (fs::exists(result.game, ec) && !fs::is_regular_file(packIn(result.game), ec))
        return fail(result.game.string() + " is in the way, and isn't a packaged game: move it, or package somewhere else");

    std::vector<fs::path> libraries;
    std::string error;
    if (!buildCode(project->root, libraries, step, error)) return fail(error);

    fs::create_directories(output, ec);
    if (ec) return fail("can't make " + output.string() + ": " + ec.message());
    if (ownFolder)
        if (const fs::path ignore = project->root / "Builds" / ".gitignore"; !fs::exists(ignore, ec))
            std::ofstream(ignore) << "# Games packaged by Ayana\n*\n";
    const Staging staging{output / ("." + name + ".partial")};
    fs::remove_all(staging.folder, ec);
    const fs::path programs = kMac ? staging.folder / "Contents" / "MacOS" : staging.folder;
    const fs::path libs = kMac ? staging.folder / "Contents" / "Frameworks" : staging.folder;
    const fs::path resources = packIn(staging.folder).parent_path();
    for (const fs::path& folder : {programs, libs, resources}) fs::create_directories(folder, ec);

    // Its settings go in as they are, unless another version was asked for.
    const Staging settings{output / ("." + name + ".settings")};
    fs::path settingsFile = project->root / "project.ayana";
    if (!options.version.empty()) {
        assets::Project changed = *project;
        changed.root = settings.folder;
        fs::create_directories(settings.folder, ec);
        if (!assets::saveProject(changed)) return fail("can't write to " + output.string());
        settingsFile = settings.folder / "project.ayana";
    }
    std::vector<PackSource> files{{"project.ayana", settingsFile}};
    for (const assets::AssetInfo* a : database.all()) {
        if (!shipped(*a)) continue;
        const fs::path file = database.absolutePath(a->path);
        const std::string inPack = file.lexically_relative(database.root().parent_path()).generic_string(); // "Assets/...", "Packages/<id>/Assets/..."
        files.push_back({inPack, file});
        files.push_back({inPack + ".meta", fs::path(file) += ".meta"}); // its id and import settings
        ++result.assets;
    }
    for (const assets::Package& p : database.packages()) files.push_back({std::format("Packages/{}/{}", p.id, assets::kPackageFile), p.root / assets::kPackageFile});
    for (PackSource& texture : importedAssets(database, project->cacheDir(), step)) files.push_back(std::move(texture));
    if (!compiledShaders(database, project->cacheDir(), files, step, error)) return fail(error);
    // Small textures packed together now, as other engines do, not while the game runs (D-274).
    step("Packing small textures together");
    const Staging atlases{output / ("." + name + ".atlases")};
    fs::remove_all(atlases.folder, ec);
    std::vector<std::string> atlasFiles;
    if (!render::buildAtlases(database, project->cacheDir(), atlases.folder, atlasFiles, error)) return fail(error);
    for (const std::string& file : atlasFiles) files.push_back({"Imported/" + file, atlases.folder / file});
    step(std::format("Packing {} assets", result.assets));
    if (!writePack(packIn(staging.folder), std::move(files), error)) return fail(error);

    step("Copying the player");
    const auto copy = [&](const fs::path& from, const fs::path& to) {
        fs::copy_file(from, to, fs::copy_options::overwrite_existing, ec);
        if (ec) error = std::format("can't copy {} to {}: {}", from.string(), to.string(), ec.message());
        return !ec;
    };
    if (!copy(player, programs / program)) return fail(error);
    for (const fs::path& library : libraries)
        if (!copy(library, libs / library.filename())) return fail(error);
    // The licenses of the libraries in the player ask for their notices to go with it.
    const fs::path root = resourceRoot(AYANA_SOURCE_DIR);
    if (!copy(root / "THIRD_PARTY_NOTICES.md", resources / "THIRD_PARTY_NOTICES.md")) return fail(error);
#if AYANA_HAS_DOTNET
    // Compiled C# has the .NET runtime in it, which has notices of its own (D-373).
    if (dotnet::hasCSharpScripts(project->root) &&
        !copy(root / "licenses" / "dotnet-third-party-notices.txt", resources / "dotnet-third-party-notices.txt"))
        return fail(error);
#endif

    std::optional<assets::ImageData> icon;
    if (!project->icon.empty()) {
        if (const assets::AssetInfo* a = database.find(project->icon)) icon = assets::loadImage(database.absolutePath(a->path));
        if (!icon) return fail("the game's icon " + project->icon + " can't be read (Build Game, Icon)");
        icon = squareIcon(*icon);
        if constexpr (kMac) {
            const std::vector<u8> file = icnsFile(*icon);
            std::ofstream(resources / "icon.icns", std::ios::binary).write(reinterpret_cast<const char*>(file.data()), static_cast<std::streamsize>(file.size()));
        }
        if (const std::string why = setProgramIcon(programs / program, *icon); !why.empty()) return fail(why);
    }

    if constexpr (kMac) {
        std::ofstream(staging.folder / "Contents" / "Info.plist", std::ios::binary) << infoPlist(project->name, program, project->gameVersion, icon.has_value());
        // An ad-hoc signature over the whole bundle: without a valid one, macOS won't start it on Apple silicon.
        // Distribution needs the developer's own certificate and notarization.
        step("Signing");
        std::string said;
        const auto quoted = [](const fs::path& p) { // for the shell
            std::string out = "'";
            for (const char c : p.string()) out += c == '\'' ? std::string("'\\''") : std::string(1, c);
            return out + "'";
        };
        for (const fs::path& library : libraries)
            if (scripting::runProcess("/usr/bin/codesign --force -s - " + quoted(libs / library.filename()), said) != 0)
                return fail("codesign failed:\n" + said);
        if (scripting::runProcess("/usr/bin/codesign --force -s - " + quoted(staging.folder), said) != 0)
            return fail("codesign failed:\n" + said);
    }

    fs::remove_all(result.game, ec);
    if (!ec) fs::rename(staging.folder, result.game, ec);
    if (ec) return fail("can't write " + result.game.string() + ": " + ec.message());
    for (auto it = fs::recursive_directory_iterator(result.game, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec))
        if (it->is_regular_file(ec)) result.bytes += it->file_size(ec);
    result.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
    result.name = name;
    result.version = project->gameVersion;
    result.ok = true;
    return result;
}

} // namespace ayana::packaging
