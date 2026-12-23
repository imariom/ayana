// File operations on the project's Assets folder, offered to the panels through
// EditorContext::assetOps (Assets panel context menus, the Assets menu, Import).

#include "EditorApp.h"

#include <ayana/scene/Ui.h>
#include <ayana/core/Log.h>
#include <ayana/scene/Animation2D.h>
#include <ayana/scene/SceneFile.h>

#include <algorithm>
#include <cctype>
#include <iterator>
#include <string_view>
#include <cstdlib>
#include <filesystem>
#include <fstream>

namespace ayana::editor {

namespace fs = std::filesystem;

namespace {

// "name", "name 1", "name 2", ... that doesn't exist in `dir` (with `ext`).
fs::path uniquePath(const fs::path& dir, const std::string& stem, const std::string& ext) {
    fs::path p = dir / (stem + ext);
    for (int i = 1; fs::exists(p); ++i) p = dir / (stem + " " + std::to_string(i) + ext);
    return p;
}

std::string relativeTo(const fs::path& root, const fs::path& p) {
    std::error_code ec;
    return fs::relative(p, root, ec).generic_string();
}

} // namespace

void EditorApp::installAssetOps() {
    EditorContext::AssetOps& ops = m_ctx.assetOps;

    ops.hasCSharpProject = [this] { return projectHasCSharp(); };
    ops.openCSharpProject = [this] { openCSharpProject(); };
    ops.refresh = [this] {
        if (m_assets.isOpen()) applyAssetChanges(m_assets.refresh());
    };

    ops.importFiles = [this](const std::string& folder) {
        if (!m_assets.isOpen()) return;
        const fs::path dest = m_assets.absolutePath(folder);
        m_platform->showOpenFileDialog(m_window.get(), {}, {}, true, [this, dest](std::vector<std::string> paths) {
            int copied = 0;
            m_commands.beginStep(paths.size() == 1 ? "Import " + fs::path(paths[0]).filename().string()
                                                   : std::format("Import {} files", paths.size()));
            for (const std::string& src : paths) {
                const fs::path from(src);
                const fs::path to = uniquePath(dest, from.stem().string(), from.extension().string());
                std::error_code ec;
                fs::copy(from, to, fs::copy_options::recursive, ec);
                if (ec) log::error("Import {}: {}", src, ec.message());
                else {
                    ++copied;
                    m_commands.recordCreated(to);
                }
            }
            m_commands.endStep();
            if (copied) log::info("Imported {} file(s) into {}", copied, relativeTo(m_assets.root(), dest));
            applyAssetChanges(m_assets.refresh());
        });
    };

    ops.reveal = [this](const std::string& path) {
        if (m_assets.isOpen()) m_platform->revealInFileManager(m_assets.absolutePath(path).string());
    };

    ops.openExternally = [this](const std::string& path) {
        if (!m_assets.isOpen()) return;
        // Preferences > Scripting / External Tools: a command for scripts and images.
        std::string ext = fs::path(path).extension().string();
        for (char& ch : ext) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        const std::string& tool = ext == ".lua" || ext == ".luau" || ext == ".cs" ? m_prefs.scriptEditor
                                  : (ext == ".png" || ext == ".jpg" || ext == ".jpeg") ? m_prefs.imageEditor
                                                                                       : std::string();
        if (!tool.empty()) {
            if (!runExternalTool(tool, m_assets.absolutePath(path).string())) log::error("Couldn't run: {}", tool);
            return;
        }
        const std::string url = "file://" + m_assets.absolutePath(path).string();
        if (!m_platform->openUrl(url)) log::error("Couldn't open {}", path);
    };

    ops.rename = [this](const std::string& path, const std::string& newName) -> std::string {
        if (!m_assets.isOpen() || path.empty()) return "nothing to rename";
        if (newName.empty() || newName.find_first_of("/\\:") != std::string::npos) return "invalid name";
        const fs::path from = m_assets.absolutePath(path);
        fs::path to = from.parent_path() / newName;
        if (!fs::is_directory(from) && to.extension().empty()) to += from.extension(); // keep the extension
        if (fs::exists(to)) return "a file with that name already exists";
        std::error_code ec;
        fs::rename(from, to, ec);
        if (ec) return ec.message();
        m_commands.beginCommand(std::format("Rename {} to {}", from.filename().string(), to.filename().string()));
        m_commands.recordMove(from, to); // undo moves it (and its .meta) back (D-052)
        // The .meta sidecar moves with the file, so the asset keeps its Guid (D-034).
        if (const fs::path meta = fs::path(from) += assets::kMetaExtension; fs::exists(meta, ec)) {
            fs::rename(meta, fs::path(to) += assets::kMetaExtension, ec);
            if (ec) log::warn("Couldn't move {}: {}", meta.filename().string(), ec.message());
        }
        log::info("Renamed {} to {}", path, to.filename().string());
        if (m_scenePath == from.string()) {
            m_scenePath = to.string();
            updateWindowTitle();
        }
        applyAssetChanges(m_assets.refresh());
        return {};
    };

    ops.remove = [this](const std::string& path) -> std::string {
        if (!m_assets.isOpen() || path.empty()) return "nothing to delete";
        const fs::path p = m_assets.absolutePath(path);
        // Undoable (D-052): the file and its .meta wait in Library/Deleted, and go to the Trash when the
        // project closes.
        m_commands.beginCommand("Delete " + p.filename().string());
        if (std::string error = m_commands.removeToStaging(p); !error.empty()) return error;
        log::info("Deleted {}", path);
        applyAssetChanges(m_assets.refresh());
        return {};
    };

    ops.newFolder = [this](const std::string& folder) -> std::string {
        if (!m_assets.isOpen()) return "no project";
        const fs::path p = uniquePath(m_assets.absolutePath(folder), "New Folder", "");
        std::error_code ec;
        fs::create_directory(p, ec);
        if (ec) return ec.message();
        m_commands.beginCommand("New Folder");
        m_commands.recordCreated(p);
        applyAssetChanges(m_assets.refresh());
        return {};
    };

    ops.newScene = [this](const std::string& folder) -> std::string {
        if (!m_assets.isOpen()) return "no project";
        const fs::path p = uniquePath(m_assets.absolutePath(folder), "New Scene", ".scene");
        scene::Scene s(p.stem().string());
        const scene::EntityId cam = s.create("Main Camera");
        s.set<scene::CameraComponent>(cam);
        s.transform(cam).position = {0.0f, 1.0f, 6.0f};
        const scene::EntityId sun = s.create("Directional Light");
        s.set<scene::Light>(sun);
        std::string error;
        if (!scene::saveSceneFile(s, p, &error, &m_assets, &m_prefabs)) return error;
        m_commands.beginCommand("New Scene " + p.filename().string());
        m_commands.recordCreated(p);
        log::info("Created {}", relativeTo(m_assets.root(), p));
        applyAssetChanges(m_assets.refresh());
        return {};
    };

    // A UI document (D-104): a canvas root, opened in the UI Designer.
    ops.newUi = [this](const std::string& folder) -> std::string {
        if (!m_assets.isOpen()) return "no project";
        const fs::path p = uniquePath(m_assets.absolutePath(folder), "New UI", ".ui");
        const scene::Scene s = scene::makeUiDocument(p.stem().string());
        std::string error;
        if (!scene::saveSceneFile(s, p, &error, &m_assets, &m_prefabs)) return error;
        m_commands.beginCommand("New UI Document " + p.filename().string());
        m_commands.recordCreated(p);
        log::info("Created {}", relativeTo(m_assets.root(), p));
        applyAssetChanges(m_assets.refresh());
        return {};
    };

    // Sprite animation (D-190): a one-frame clip, and an animator with an Idle state playing it.
    const auto newText = [this](const std::string& folder, const char* base, const char* ext, const std::string& text,
                                const char* what) -> std::string {
        if (!m_assets.isOpen()) return {};
        const fs::path p = uniquePath(m_assets.absolutePath(folder), base, ext);
        std::ofstream f(p, std::ios::binary);
        f << text;
        if (!f) return {};
        f.close();
        m_commands.beginCommand(std::string("New ") + what + " " + p.filename().string());
        m_commands.recordCreated(p);
        log::info("Created {}", relativeTo(m_assets.root(), p));
        applyAssetChanges(m_assets.refresh());
        return relativeTo(m_assets.root(), p);
    };
    ops.newClip = [newText](const std::string& folder) {
        return newText(folder, "New Clip", ".anim", scene::writeClip({}), "Animation Clip");
    };
    ops.newAnimator = [newText](const std::string& folder) {
        scene::AnimatorController2D a;
        a.states.push_back({"Idle", "", 1.0f});
        a.start = "Idle";
        return newText(folder, "New Animator", ".animator", scene::writeAnimator(a), "Animator");
    };
    ops.newMaterial = [this, newText](const std::string& folder, const render::MaterialAsset& material) {
        return newText(folder, "New Material", ".material", render::writeMaterial(material, &m_assets), "Material");
    };
    ops.newModelPrefab = [this](const std::string& model) -> std::string {
        const assets::AssetInfo* a = m_assets.isOpen() ? m_assets.find(model) : nullptr;
        if (!a || a->type != assets::AssetType::Model) return {};
        std::string error;
        const std::optional<assets::ModelData> data = assets::importModel(m_assets.absolutePath(model), assets::ModelImport::from(a->settings),
                                                                          m_assets.cacheFolder(), &error, assets::ModelForm::Parts);
        std::string name = a->name;
        if (!name.empty()) name[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(name[0])));
        const fs::path p = uniquePath(m_assets.absolutePath(model).parent_path(), name, ".prefab");
        if (!data || !scene::saveSceneFile(scene::modelPrefab(*data, model, name), p, &error, &m_assets, &m_prefabs)) {
            log::error("Couldn't make a prefab of {}: {}", model, error);
            return {};
        }
        m_commands.beginCommand("Make Prefab " + p.filename().string());
        m_commands.recordCreated(p);
        log::info("Created {}", relativeTo(m_assets.root(), p));
        applyAssetChanges(m_assets.refresh());
        return relativeTo(m_assets.root(), p);
    };
    ops.writeText = [this](const std::string& path, const std::string& text, const std::string& name) -> std::string {
        if (!m_assets.isOpen()) return "no project";
        const fs::path p = m_assets.absolutePath(path);
        std::optional<std::string> before;
        if (std::ifstream in(p, std::ios::binary); in) before = std::string(std::istreambuf_iterator<char>(in), {});
        if (before == text) return {};
        {
            std::ofstream out(p, std::ios::binary | std::ios::trunc);
            out << text;
            if (!out) return "couldn't write " + path;
        }
        m_commands.markEdit(name);
        m_commands.recordWrite(p, std::move(before), text);
        applyAssetChanges(m_assets.refresh());
        return {};
    };

    ops.newScript = [this](const std::string& folder) -> std::string {
        (void)folder; // scripts go to Scripts/ (createScriptAsset)
        return createScriptAsset("NewScript").empty() ? "couldn't create the script" : "";
    };

    ops.reimport = [this](const std::string& path) {
        if (!m_assets.isOpen()) return;
        // Pretend the files changed on disk: caches reload, scripts and sounds refresh.
        std::vector<assets::AssetChange> changes;
        for (const assets::AssetInfo* a : m_assets.all())
            if (a->type != assets::AssetType::Folder && (path.empty() || a->path == path || a->path.rfind(path + "/", 0) == 0))
                changes.push_back({assets::AssetChange::Kind::Modified, a->path, a->type});
        applyAssetChanges(changes);
        log::info("Reimported {} asset(s)", changes.size());
    };
}

// `command` with {file} replaced by the quoted path (or the path appended) and {line} / {col} by the
// location (1 when unknown), started without waiting.
bool EditorApp::runExternalTool(const std::string& command, const std::string& file, u32 line, u32 column) {
    const std::string quoted = "\"" + file + "\"";
    std::string cmd = command;
    const auto replaceAll = [&cmd](std::string_view key, const std::string& value) {
        for (usize at = cmd.find(key); at != std::string::npos; at = cmd.find(key, at + value.size()))
            cmd.replace(at, key.size(), value);
    };
    replaceAll("{line}", std::to_string(std::max<u32>(line, 1)));
    replaceAll("{col}", std::to_string(std::max<u32>(column, 1)));
    if (cmd.find("{file}") != std::string::npos) replaceAll("{file}", quoted);
    else cmd += " " + quoted;
#if defined(_WIN32)
    cmd = "start \"\" " + cmd;
#else
    cmd += " >/dev/null 2>&1 &";
#endif
    log::info("Running {}", cmd);
    return std::system(cmd.c_str()) == 0;
}

// A Console diagnostic: asset paths ("Scripts/player.lua") resolve against the Assets folder, absolute
// paths (compiler output) are used as they are. The script editor command gets the line and column
// (Preferences > External Tools: "code -g {file}:{line}:{col}"); without one the system opens the file.
void EditorApp::openDiagnostic(const Diagnostic& d) {
    fs::path file = d.file;
    if (file.is_relative() && m_assets.isOpen()) file = m_assets.absolutePath(d.file);
    std::error_code ec;
    if (!fs::exists(file, ec)) {
        log::warn("Can't open {}: the file doesn't exist", file.string());
        return;
    }
    if (!m_prefs.scriptEditor.empty()) {
        if (!runExternalTool(m_prefs.scriptEditor, file.string(), d.line, d.column))
            log::error("Couldn't run: {}", m_prefs.scriptEditor);
        return;
    }
    if (!m_platform->openUrl("file://" + file.string())) log::error("Couldn't open {}", file.string());
}

// The FileSystem panel's double-click. Scenes and prefabs under Assets/ open in the editor; code, text and
// build files go to the script editor (Preferences > External Tools), images to the image editor; anything
// else (and everything without a configured tool) to the system's default app.
// What a double click on an asset does: it opens in the editor when that has a place for it, or else in the app for such
// files (D-326).
void EditorApp::openAsset(const std::string& path) {
    using assets::AssetType;
    const assets::AssetInfo* a = m_assets.find(path);
    if (!a) return;
    switch (a->type) {
    case AssetType::Scene:
    case AssetType::Prefab:
    case AssetType::Ui: openScene(m_assets.absolutePath(path).string()); return;
    case AssetType::Animation:
    case AssetType::Animator: // the panel shows the asset that's selected
        m_ctx.selectedAsset = path;
        showPanel("Animator");
        return;
    case AssetType::Material: // its settings are in the Inspector
    case AssetType::NavMesh:  // and nothing else can read this one
        m_ctx.selectedAsset = path;
        m_ctx.inspectorRequest = true;
        return;
    case AssetType::Audio: playPreview(path); return;
    default: m_ctx.openFile(m_assets.absolutePath(path).string());
    }
}

void EditorApp::playPreview(const std::string& path) {
    const bool same = m_ctx.previewing == path;
    m_audio.stop(m_previewVoice);
    m_previewVoice = {};
    m_ctx.previewing.clear();
    if (same) return;
    m_previewVoice = m_audio.play(path);
    if (m_previewVoice.valid()) m_ctx.previewing = path;
}

void EditorApp::openFile(const std::string& absolutePath) {
    const fs::path file = absolutePath;
    std::string ext = file.extension().string();
    for (char& ch : ext) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    if ((ext == ".scene" || ext == ".prefab" || ext == ".ui") && m_assets.isOpen()) {
        std::error_code ec;
        const fs::path rel = fs::relative(file, m_assets.root(), ec);
        if (!ec && !rel.empty() && *rel.begin() != "..") {
            openScene(file.string());
            return;
        }
    }
    static constexpr std::string_view kText[] = {".cs", ".lua", ".luau", ".cpp", ".cc", ".cxx", ".c", ".h", ".hpp",
                                                 ".hh", ".hxx", ".inl", ".mm", ".json", ".txt", ".md", ".cmake",
                                                 ".csproj", ".props", ".targets", ".sln", ".ayana", ".slang", ".hlsl",
                                                 ".glsl", ".metal", ".xml", ".yaml", ".yml", ".toml", ".log", ".csv",
                                                 ".gitignore", ".editorconfig", ".strings"};
    const bool text = std::find(std::begin(kText), std::end(kText), ext) != std::end(kText) ||
                      file.filename() == "CMakeLists.txt" || file.filename().string().front() == '.';
    const bool image = ext == ".png" || ext == ".jpg" || ext == ".jpeg";
    const std::string& tool = text ? m_prefs.scriptEditor : image ? m_prefs.imageEditor : std::string();
    if (!tool.empty()) {
        if (!runExternalTool(tool, file.string(), 1, 1)) log::error("Couldn't run: {}", tool);
        return;
    }
    if (!m_platform->openUrl("file://" + file.string())) log::error("Couldn't open {}", file.string());
}

} // namespace ayana::editor
