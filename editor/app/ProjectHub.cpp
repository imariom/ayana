// The Project Hub (mockup 02, D-038), and opening / closing / creating projects.

#include "EditorApp.h"

#include "../panels/CodePanel.h"

#include <ayana/scene/Localization.h>
#include "EditorCommands.h"
#include "Fonts.h"
#include "Icons.h"
#include "Widgets.h"

#include <ayana/embedded/Inter-OFL.h>
#include <ayana/embedded/Inter-Regular.h>
#include <ayana/embedded/logo-mark.h>
#include <ayana/embedded/logo-wordmark.h>
#include <ayana/embedded/logo-wordmark-light.h>
#include <ayana/embedded/splash-background.h>
#include <ayana/assets/Image.h>
#include <ayana/assets/Import.h>
#include <ayana/core/Paths.h>
#include <ayana/core/Log.h>
#include <ayana/scene/SceneFile.h>

#include <imgui_internal.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <format>
#include <cctype>
#include <fstream>

namespace ayana::editor {

namespace fs = std::filesystem;

namespace {

i64 unixNow() {
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

// "Just now", "5 min ago", "3 h ago", "Yesterday", "Nov 12", "Nov 12, 2025".
std::string whenOpened(i64 t) {
    const i64 d = unixNow() - t;
    if (d < 60) return "Just now";
    if (d < 3600) return std::format("{} min ago", d / 60);
    if (d < 86400) return std::format("{} h ago", d / 3600);
    if (d < 2 * 86400) return "Yesterday";
    const std::time_t tt = static_cast<std::time_t>(t), now = static_cast<std::time_t>(unixNow());
    std::tm when{}, today{};
#if defined(_WIN32)
    localtime_s(&when, &tt);
    localtime_s(&today, &now);
#else
    localtime_r(&tt, &when);
    localtime_r(&now, &today);
#endif
    static constexpr const char* kMonths[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                              "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    const char* month = kMonths[when.tm_mon % 12];
    return when.tm_year == today.tm_year ? std::format("{} {}", month, when.tm_mday)
                                         : std::format("{} {}, {}", month, when.tm_mday, when.tm_year + 1900);
}

const char* hostOs() {
#if defined(__APPLE__)
    return "macOS";
#elif defined(_WIN32)
    return "Windows";
#else
    return "Linux";
#endif
}

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return s;
}

// `text` shortened to `maxWidth` with "…" in the middle (paths keep their start and their end).
std::string fitMiddle(ImFont* font, float size, std::string text, float maxWidth) {
    if (const char* home = std::getenv("HOME"); home && *home && text.rfind(home, 0) == 0)
        text = "~" + text.substr(std::string_view(home).size());
    if (ui::textSize(font, size, text).x <= maxWidth) return text;
    usize keep = text.size();
    while (keep > 4) {
        keep -= 2;
        const std::string candidate = text.substr(0, keep / 2) + "…" + text.substr(text.size() - keep / 2);
        if (ui::textSize(font, size, candidate).x <= maxWidth) return candidate;
    }
    return "…";
}

void dashedRect(ImDrawList* dl, ImVec2 a, ImVec2 b, ImU32 color, float dash = 5.0f) {
    auto line = [&](ImVec2 p, ImVec2 q) {
        const float len = std::max(std::abs(q.x - p.x), std::abs(q.y - p.y));
        const ImVec2 dir{(q.x - p.x) / len, (q.y - p.y) / len};
        for (float t = 0.0f; t < len; t += dash * 2.0f) {
            const float e = std::min(t + dash, len);
            dl->AddLine({p.x + dir.x * t, p.y + dir.y * t}, {p.x + dir.x * e, p.y + dir.y * e}, color, 1.5f);
        }
    };
    line(a, {b.x, a.y});
    line({b.x, a.y}, b);
    line(b, {a.x, b.y});
    line({a.x, b.y}, a);
}

} // namespace

// --- Templates ----------------------------------------------------------------------------

std::vector<HubTemplate> EditorApp::hubTemplates() const {
    std::vector<HubTemplate> out;
    const fs::path root = resourceRoot(AYANA_SOURCE_DIR);
    const fs::path sandbox = root / "samples" / "Sandbox";
    const fs::path images = root / "editor" / "assets" / "templates";
    if (std::error_code ec; fs::exists(sandbox, ec)) {
#if AYANA_HAS_DOTNET
        // The engine's default sample (D-087): a small night-time action RPG in C#.
        out.push_back({"Top-Down RPG", {"2D", "C#"}, sandbox.parent_path() / "emberwood", "Scenes/Village.scene",
                       images / "top-down-rpg.png"});
        // A small 3D adventure (D-256).
        out.push_back({"3D Adventure", {"3D", "C#"}, sandbox.parent_path() / "LostGate", "Scenes/Forest.scene", images / "adventure-3d.png"});
#endif
        out.push_back({"2D Platformer", {"2D", "Lua"}, sandbox, "Scenes/Main.scene", images / "platformer-2d.png"});
        // The same game in C# (D-063): the Sandbox with the samples/PlatformerCS overlay.
        out.push_back({"2D Platformer (C#)", {"2D", "C#"}, sandbox, "Scenes/Main.scene", images / "platformer-2d.png",
                       sandbox.parent_path() / "PlatformerCS"});
        out.push_back({"3D Showcase", {"3D", "Lua"}, sandbox, "Scenes/Showcase3D.scene", images / "showcase-3d.png"});
    }
    out.push_back({"Empty Project", {"2D or 3D"}, {}, {}, {}});
    return out;
}

// --- Opening and closing projects -----------------------------------------------------------

void EditorApp::closeProject() {
    m_assist.reset(); // first: what agents' runs answer late can't reach it
    stopAgents("The project was closed");
    if (m_ctx.playing) stop();
    m_commands.clearHistory();
    m_recovery.close(true); // the project is left properly: nothing to recover
    m_foundCopies.clear();
    m_recoveryCopy = {};
    if (m_codePanel) m_codePanel->closeAll();
    m_cppModule.unload(); // the project's game code goes with it
    m_ctx.nativeClasses.clear();
    m_ctx.csharpClasses.clear();
    m_waitingPlay = WaitingPlay::No;
    // Deletes waiting for undo (Library/Deleted) can't come back now: send them to the Trash (D-052).
    m_commands.purgeStaging([this](const std::string& p) { return m_platform->moveToTrash(p); });
    m_ctx.selectOnly(scene::kNoEntity);
    m_fonts.shutdown();
    m_textures.shutdown();
    m_models.shutdown();
    m_materials.shutdown();
    m_prefabs.clear();
    m_project.reset();
    m_ctx.project = nullptr;
    m_ctx.assets = nullptr;
    m_ctx.terrains.init(nullptr);
    m_ctx.textures = nullptr;
    m_ctx.models = nullptr;
    m_ctx.materials = nullptr;
    m_ctx.projectName.clear();
    setScene(scene::Scene("Untitled"), {});
}

bool EditorApp::openProjectAt(const fs::path& dir) {
    std::optional<assets::Project> project = assets::openProject(dir);
    if (!project) return false;
    openStep("Opening " + project->name, 0.0f);
    closeProject();
    m_project = std::move(project);
    if (!m_assets.open(m_project->assetsDir(), m_project->packagesDir())) {
        m_project.reset();
        return false;
    }
    m_assets.setCacheFolder(m_project->cacheDir());
    assets::pruneImportCache(m_project->cacheDir(), 1ull << 30); // 1 GB
    // A project last saved by an older engine is upgraded when opened (the Hub flags it as "update").
    if (m_project->engineVersion != versionString()) {
        if (!m_project->engineVersion.empty())
            log::info("Project {} was made with engine {}; it now uses {}", m_project->name, m_project->engineVersion,
                      versionString());
        m_project->engineVersion = versionString();
        if (m_project->targets.empty()) m_project->targets = {hostOs()};
        assets::saveProject(*m_project);
    }
    scene::loadStrings(m_assets, m_project->language); // UI Text keys show their strings in the editor too (D-191)
    m_textures.init(*m_device, m_assets, true);
    m_fonts.init(m_device.get(), &m_assets);
    m_models.init(*m_device, m_assets);
    m_models.keepShapes = true; // the Scene view picks by triangle
    m_materials.init(*m_device, m_assets, &m_textures);
    m_materials.shaders.background = true; // the window stays quick while one compiles (D-354)
    m_preloader.init(m_assets, m_jobs, &m_textures, &m_models, &m_materials);
    const bool tried = m_soundStart.valid();
    finishSound();
    if (m_audio.initialized() || (!tried && m_audio.init())) { // there may be a device now
        if (m_options.mute || m_options.maxFrames > 0) m_audio.setMasterVolume(0.0f);
        m_ctx.audio = &m_audio;
    }
    m_audio.setAssetFinder([this](std::string_view path) { return m_assets.absolutePath(path); });
    m_ctx.project = &*m_project;
    m_recovery.open(m_project->root);
    // Before any game code builds or loads: what an earlier session didn't get to save.
    if (recoveryEnabled()) m_foundCopies = m_recovery.orphans();
    m_commands.purgeStaging([this](const std::string& p) { return m_platform->moveToTrash(p); }); // left by a crash
    m_ctx.assets = &m_assets;
    m_ctx.terrains.init(&m_assets);
    m_ctx.textures = &m_textures;
    m_ctx.models = &m_models;
    m_ctx.materials = &m_materials;
    m_ctx.projectName = m_project->name;
    m_ctx.assetsFolderRequest = m_options.assetsFolder;
    m_window->setTitle("Ayana Editor - " + m_project->name);
    log::info("Opened project {} ({})", m_project->name, m_project->root.string());
    openStep("Loading scripts", 0.1f);
    openScripts(); // C# game code (D-057) and the C++ module (D-060): built if they changed, loaded for the Inspector
    startAgents();   // Ayana MCP, if Project Settings > AI is on here (D-167)
    startAssist();   // Ayana Assist (M3-B1)
    if (!m_options.defaultLayout) { // scripted runs leave the recent list alone
        m_recent.touch(m_project->root, unixNow());
        m_hub.rowsDirty = true;
    }
    return true;
}

void EditorApp::showHub() {
    confirmDiscard([this] {
        m_showHub = true;
        m_hub.rowsDirty = true;
        m_window->setTitle("Ayana");
    });
}

void EditorApp::openProjectFromHub(const fs::path& dir) {
    if (!m_startup.allowed || !m_startup.done) openProjectNow(dir); // a scripted run finds it open when it goes on
    else m_openNext = dir; // the frame that's being drawn first: the loading screen draws its own
}

// With the time each part takes in the log; if it's long, the window shows what's being done (D-436).
void EditorApp::openProjectNow(const fs::path& dir) {
    const bool shown = m_startup.allowed && m_startup.done;
    if (shown) {
        m_startup = Startup();
        m_startup.allowed = m_startup.opening = true;
    }
    struct End {
        EditorApp* app;
        ~End() { if (app) app->endStartup(); }
    } end{shown ? this : nullptr};
    if (!openProjectAt(dir)) {
        log::error("Can't open {}: not an Ayana project", dir.string());
        return;
    }
    loadStartScene();
    loadSceneAssets();
    m_showHub = false;
    if (m_layoutBuilt) showPanel("Scene"); // another project was open before (D-389)
}

void EditorApp::openProjectDialog() {
    m_platform->showOpenFileDialog(m_window.get(), {{"Ayana project", "ayana"}}, {}, false,
                                   [this](std::vector<std::string> paths) {
                                       if (paths.empty()) return;
                                       const fs::path dir = fs::path(paths.front()).parent_path();
                                       if (m_showHub) openProjectFromHub(dir);
                                       else confirmDiscard([this, dir] { openProjectFromHub(dir); });
                                   });
}

// Where new projects go: ~/Ayana Projects, or --projects-dir / AYANA_PROJECTS_DIR. Empty without a home folder.
fs::path EditorApp::projectsFolder() const {
    if (!m_options.projectsDir.empty()) return m_options.projectsDir;
    const char* home = std::getenv("HOME");
    if (!home) home = std::getenv("USERPROFILE");
    return home ? fs::path(home) / "Ayana Projects" : fs::path();
}

// First launch: the user's own copy of Emberwood in ~/Ayana Projects (or the one already there). Without C#
// support (no .NET SDK at build time) there is no such template and the Hub stays.
void EditorApp::openDefaultSample() {
    m_openSampleOnStart = false;
    for (const HubTemplate& t : hubTemplates()) {
        if (t.name != "Top-Down RPG") continue;
        const fs::path where = projectsFolder();
        if (where.empty()) return;
        std::error_code ec;
        if (fs::exists(where / "Emberwood" / "project.ayana", ec)) {
            openProjectFromHub(where / "Emberwood");
            return;
        }
        fs::create_directories(where, ec);
        if (const std::string error = createProject(t, false, "Emberwood", where); !error.empty())
            log::warn("Couldn't create the sample project: {}", error);
        return;
    }
}

std::string EditorApp::createProject(const HubTemplate& tmpl, bool empty3D, const std::string& name, const fs::path& location,
                                     bool git, const std::string& remote) {
    if (name.empty() || name.find_first_of("/\\:*?\"<>|") != std::string::npos) return "Choose a name without / \\ : * ? \" < > |";
    if (location.empty()) return "Choose a location";
    const fs::path dir = location / name;
    std::error_code ec;
    if (fs::exists(dir, ec) && !fs::is_empty(dir, ec)) return "A folder with that name already exists there";
    if (!tmpl.source.empty()) {
        if (std::string error = assets::copyProjectFolder(tmpl.source, dir, name, versionString()); !error.empty())
            return error;
        if (!tmpl.overlay.empty())
            if (std::string error = assets::applyProjectOverlay(tmpl.overlay, dir); !error.empty()) return error;
        std::optional<assets::Project> p = assets::openProject(dir);
        if (!p) return "The copy isn't a valid project";
        if (!tmpl.startScene.empty()) p->startScene = tmpl.startScene;
        p->targets = {hostOs()};
        assets::saveProject(*p);
        if (!tmpl.thumbnail.empty()) fs::copy_file(tmpl.thumbnail, dir / "thumbnail.png", fs::copy_options::overwrite_existing, ec);
    } else { // Empty Project: folders, a camera (and a light in 3D)
        for (const char* sub : {"Assets/Scenes", "Assets/Textures", "Assets/Scripts", "Assets/Audio", "Assets/Prefabs", "Assets/Fonts"})
            fs::create_directories(dir / sub, ec);
        if (ec) return ec.message();
        // The default game font and its license (D-100): text works without setup, and the game may ship it.
        for (const auto& [file, bytes] : {std::pair{"Inter-Regular.ttf", embedded::Inter_RegularCode()},
                                          std::pair{"Inter-OFL.txt", embedded::Inter_OFLCode()}})
            std::ofstream(dir / "Assets/Fonts" / file, std::ios::binary)
                .write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        assets::Project p;
        p.root = dir;
        p.name = name;
        p.startScene = "Scenes/Main.scene";
        p.engineVersion = versionString();
        p.targets = {hostOs()};
        if (!assets::saveProject(p)) return "Can't write project.ayana";
        scene::Scene s("Main");
        const scene::EntityId cam = s.create("Main Camera");
        scene::CameraComponent camera;
        if (empty3D) {
            s.transform(cam).position = {0.0f, 1.0f, 6.0f};
            const scene::EntityId sun = s.create("Directional Light");
            s.set<scene::Light>(sun);
            s.transform(sun).rotation = math::quat::fromEuler({math::radians(-50.0f), math::radians(30.0f), 0.0f});
        } else {
            camera.mode = scene::CameraComponent::Mode::Orthographic2D;
            s.info(cam).tag = "MainCamera";
        }
        s.set(cam, camera);
        std::string error;
        if (!scene::saveSceneFile(s, dir / "Assets/Scenes/Main.scene", &error)) return error;
    }
    log::info("Created project {} in {}", name, dir.string());
    if (git) initGitRepository(dir, remote);
    openProjectFromHub(dir);
    return {};
}

// A new project's Git repository (D-308): git init, a .gitignore for the caches, a first commit, and "origin" when a
// remote is given. Nothing is pushed. A step that fails is logged; the project stays as it is.
void EditorApp::initGitRepository(const fs::path& dir, const std::string& remote) {
    std::ofstream(dir / ".gitignore") << "# Made again by the editor\nLibrary/\nBuild/\n\n# System files\n.DS_Store\nThumbs.db\n";
    const std::string where = dir.string();
    auto git = [&](std::vector<std::string> args) {
        args.insert(args.begin(), {"git", "-C", where});
        std::string out;
        const int code = m_platform->runProcess(args, &out);
        if (code != 0) log::warn("git {} failed ({}): {}", args[3], code, out);
        return code == 0;
    };
    if (!git({"init", "-b", "main"}) && !git({"init"})) {
        log::warn("Couldn't start a Git repository in {} (is Git installed?)", where);
        return;
    }
    if (git({"add", "-A"})) git({"commit", "-q", "-m", "Initial commit"});
    std::string url = remote;
    while (!url.empty() && std::isspace(static_cast<unsigned char>(url.back()))) url.pop_back();
    while (!url.empty() && std::isspace(static_cast<unsigned char>(url.front()))) url.erase(url.begin());
    if (!url.empty()) git({"remote", "add", "origin", url});
    log::info("Started a Git repository in {}{}", where, url.empty() ? std::string() : " with origin " + url);
}

const HubState::Thumb* EditorApp::hubThumbnail(const fs::path& png) {
    std::error_code ec;
    if (png.empty() || !fs::exists(png, ec)) return nullptr;
    const i64 modified = static_cast<i64>(fs::last_write_time(png, ec).time_since_epoch().count());
    HubState::Thumb& t = m_hub.thumbs[png.string()];
    if (t.texture && t.modified == modified) return &t;
    if (t.texture) m_device->destroy(t.texture);
    t = {};
    t.modified = modified;
    if (const auto image = assets::loadImage(png)) {
        t.width = image->width;
        t.height = image->height;
        t.texture = m_device->createTexture({.width = image->width,
                                             .height = image->height,
                                             .format = rhi::Format::RGBA8Unorm, // UI images: sampled as stored
                                             .usage = rhi::TextureUsage::Sampled,
                                             .initialData = image->rgba.data(),
                                             .debugName = "hub thumbnail"});
    }
    return t.texture ? &t : nullptr;
}

void EditorApp::drawLogo(ImDrawList* dl, ImVec2 pos, float size) {
    // Made once for each size in pixels: shrinking the big picture while drawing would look rough.
    const u32 pixels = static_cast<u32>(std::lround(size * ImGui::GetIO().DisplayFramebufferScale.x));
    rhi::TextureHandle& texture = m_logos[pixels];
    if (!texture) {
        static const std::optional<assets::ImageData> mark = assets::decodeImage(embedded::logo_markCode());
        if (!mark) return;
        const assets::ImageData image = assets::shrinkImage(*mark, pixels);
        texture = m_device->createTexture({.width = image.width,
                                           .height = image.height,
                                           .format = rhi::Format::RGBA8Unorm, // UI images: sampled as stored
                                           .usage = rhi::TextureUsage::Sampled,
                                           .initialData = image.rgba.data(),
                                           .debugName = "logo"});
    }
    dl->AddImage(ui::texture(texture), pos, {pos.x + size, pos.y + size});
}

void EditorApp::drawWordmark(ImDrawList* dl, ImVec2 pos, float height, float alpha, bool onDark) {
    constexpr float kAspect = 832.0f / 240.0f; // logo-wordmark.png
    const bool light = !onDark && !isDarkMode(theme().mode);
    const float width = height * kAspect;
    const u32 pixels = static_cast<u32>(std::lround(width * ImGui::GetIO().DisplayFramebufferScale.x));
    rhi::TextureHandle& texture = m_logos[0x80000000u | (pixels << 1) | (light ? 1u : 0u)];
    if (!texture) {
        static const std::optional<assets::ImageData> dark = assets::decodeImage(embedded::logo_wordmarkCode());
        static const std::optional<assets::ImageData> bright = assets::decodeImage(embedded::logo_wordmark_lightCode());
        const std::optional<assets::ImageData>& src = light ? bright : dark;
        if (!src) return;
        const assets::ImageData image = assets::shrinkImage(*src, pixels);
        texture = m_device->createTexture({.width = image.width,
                                           .height = image.height,
                                           .format = rhi::Format::RGBA8Unorm,
                                           .usage = rhi::TextureUsage::Sampled,
                                           .initialData = image.rgba.data(),
                                           .debugName = "wordmark"});
    }
    dl->AddImage(ui::texture(texture), pos, {pos.x + width, pos.y + height}, {0, 0}, {1, 1},
                 IM_COL32(255, 255, 255, static_cast<int>(std::lround(255.0f * std::clamp(alpha, 0.0f, 1.0f)))));
}

// --- Drawing (D-300: the Hub's 2026-12 design, docs/design/mockups/hub) ------------------------------------------------

namespace {

constexpr float kHubPad = 21.0f;     // the window's margin
constexpr float kHubStatusH = 30.0f; // the status bar
constexpr float kHubRound = 3.0f;    // every corner in the Hub, at most (the owner's rule)
constexpr float kHubButtonH = 28.0f; // buttons: small, like Visual Studio's dialogs (D-305)
constexpr float kHubFieldH = 30.0f;  // text fields and search (D-308: 2 px taller)
constexpr float kHubFieldInset = 8.0f; // the text's left and right padding in a field

// --- Motion (D-304): fades multiply every Hub color by g_hubAlpha; durations are kHubMotion's.
float g_hubAlpha = 1.0f;
bool g_hubMotion = true; // off: everything is instant (Reduce motion, checks, screenshots)

ImU32 col(const Color& c) {
    Color k = c;
    k.a = static_cast<u8>(std::lround(static_cast<float>(c.a) * std::clamp(g_hubAlpha, 0.0f, 1.0f)));
    return k.u32();
}
ImU32 raw(const Color& c) { return c.u32(); } // for ImGui's style, which applies its own alpha
ImU32 mix(const Color& a, const Color& b, float t) { return col(mixColors(a, b, std::clamp(t, 0.0f, 1.0f))); }

float easeOut(float t) {
    const float u = 1.0f - std::clamp(t, 0.0f, 1.0f);
    return 1.0f - u * u * u;
}
// How far along (0..1, eased) something is that started at `start` (ImGui::GetTime()) and lasts `duration`.
float progress(double start, float duration) {
    if (!g_hubMotion || duration <= 0.0f) return 1.0f;
    return easeOut(static_cast<float>(ImGui::GetTime() - start) / duration);
}
// A value that follows `target` and gets there in about `duration`, kept per id.
float follow(ImGuiID id, float target, float duration) {
    static std::unordered_map<ImGuiID, float> values;
    auto [it, fresh] = values.try_emplace(id, target);
    if (fresh || !g_hubMotion || duration <= 0.0f) return it->second = target;
    const float k = 1.0f - std::exp(-ImGui::GetIO().DeltaTime * 4.6f / duration); // 99 % of the way in `duration`
    it->second += (target - it->second) * k;
    if (std::abs(target - it->second) < 0.002f * std::max(1.0f, std::abs(target))) it->second = target;
    return it->second;
}
// 0..1: how hovered (or chosen) the last item is, eased.
float hoverAmount(bool on) { return follow(ImGui::GetItemID(), on ? 1.0f : 0.0f, kHubMotion.hover); }

// Draws what follows `a` times as opaque (ImGui's own widgets too) until the scope ends.
class AlphaScope {
public:
    explicit AlphaScope(float a) : m_saved(g_hubAlpha) {
        g_hubAlpha *= a;
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * a);
    }
    ~AlphaScope() {
        g_hubAlpha = m_saved;
        ImGui::PopStyleVar();
    }
    AlphaScope(const AlphaScope&) = delete;
    AlphaScope& operator=(const AlphaScope&) = delete;

private:
    float m_saved;
};

// A popup's opening (0..1) by its name, called just before BeginPopup.
float popupOpening(const char* name) {
    static std::unordered_map<ImGuiID, double> opened;
    const ImGuiID id = ImGui::GetID(name);
    if (!ImGui::IsPopupOpen(id, ImGuiPopupFlags_None)) {
        opened.erase(id);
        return 0.0f;
    }
    return progress(opened.try_emplace(id, ImGui::GetTime()).first->second, kHubMotion.menu);
}
// Grows the current window's drawing from kHubMotion.menuScale to full size about `pivot` (call before it ends).
void growFrom(ImVec2 pivot, float opening) {
    const float s = kHubMotion.menuScale + (1.0f - kHubMotion.menuScale) * opening;
    if (s >= 0.999f) return;
    for (ImDrawVert& v : ImGui::GetWindowDrawList()->VtxBuffer) {
        v.pos.x = pivot.x + (v.pos.x - pivot.x) * s;
        v.pos.y = pivot.y + (v.pos.y - pivot.y) * s;
    }
}

// A list item coming in after its page did: 0..1, the n-th a little after the one before.
double g_pageStart = -1e9;
float itemIn(usize n) {
    if (!g_hubMotion) return 1.0f;
    const double t = ImGui::GetTime() - g_pageStart - static_cast<double>(n) * kHubMotion.stagger;
    return easeOut(static_cast<float>(t) / kHubMotion.itemIn);
}

// A button in the Hub's colors: the accent (New Project, Use template) or a field-colored one (Open...).
bool hubButton(const char* id, const char* icon, std::string_view label, ImVec2 p, ImVec2 size, bool primary,
               bool enabled = true) {
    const HubColors& h = hubColors();
    ImGui::SetCursorScreenPos(p);
    const bool pressed = ImGui::InvisibleButton(id, size) && enabled;
    const float hover = hoverAmount(enabled && ImGui::IsItemHovered());
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 q{p.x + size.x, p.y + size.y};
    if (primary) {
        if (enabled) dl->AddRectFilled(p, q, mix(h.accent, h.accentHover, hover), kHubRound);
        else dl->AddRectFilled(p, q, col(h.accent.withAlpha(0.4f)), kHubRound); // dimmed until it can be used
    } else {
        dl->AddRectFilled(p, q, mix(h.field, h.chip, hover), kHubRound);
        dl->AddRect(p, q, col(h.fieldBorder), kHubRound);
    }
    ImFont* f = fonts().medium;
    const float fs = 13.0f;
    const ImVec2 ts = ui::textSize(f, fs, label);
    const float iconW = icon ? 20.0f : 0.0f;
    float x = IM_ROUND(p.x + (size.x - ts.x - iconW) * 0.5f);
    const ImU32 c = primary ? col(enabled ? h.onAccent : h.onAccent.withAlpha(0.55f)) : col(enabled ? h.textPrimary : h.textFaint);
    if (icon) {
        ui::drawIcon(dl, icon, {x + 6.5f, p.y + size.y * 0.5f}, 13.0f, c);
        x += iconW;
    }
    ui::drawText(dl, f, fs, {x, IM_ROUND(p.y + (size.y - ts.y) * 0.5f)}, c, label);
    return pressed;
}

// The 1 px accent line around the whole window (the Hub and the splash), over everything in it (D-305).
// It follows the window's rounded corners, or the system would cut it off there.
void hubWindowBorder(float cornerRadius) {
    ImGuiViewport* vp = ImGui::GetMainViewport();
    constexpr float kWidth = 1.5f; // D-309: was 1 px
    constexpr float in = kWidth * 0.5f;
    ImGui::GetForegroundDrawList(vp)->AddRect({vp->Pos.x + in, vp->Pos.y + in},
                                              {vp->Pos.x + vp->Size.x - in, vp->Pos.y + vp->Size.y - in},
                                              raw(hubColors().windowBorder), std::max(cornerRadius - in, 0.0f), kWidth);
}

// How focused the text field just drawn is, 0 to 1, eased (D-308).
float focusAmount(bool active) { return follow(ImGui::GetItemID() ^ 0x6f63uL, active ? 1.0f : 0.0f, kHubMotion.hover * 1.6f); }

// A text field's outline: the field border, turning into the accent with a soft glow while it's being typed in.
void focusOutline(ImDrawList* dl, ImVec2 p, ImVec2 size, float rounding, float focus) {
    const HubColors& h = hubColors();
    const ImVec2 q{p.x + size.x, p.y + size.y};
    if (focus > 0.0f)
        dl->AddRect({p.x - 1.5f, p.y - 1.5f}, {q.x + 1.5f, q.y + 1.5f}, col(h.accentLine.withAlpha(0.28f * focus)),
                    rounding + 1.5f, 3.0f);
    dl->AddRect(p, q, mix(h.fieldBorder, h.accentLine, focus), rounding, 1.0f + 0.25f * focus);
}

// A choice of a few (2D or 3D): a button each; the chosen one has a light accent tint and an
// accent border, the others the field colors (D-308).
void hubChoices(const char* const* labels, int count, int& selected, ImVec2 p, float height) {
    const HubColors& h = hubColors();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImFont* f = fonts().medium;
    const float fs = 13.5f, w = 76.0f, gap = 8.0f;
    for (int i = 0; i < count; ++i) {
        const ImVec2 a{p.x + static_cast<float>(i) * (w + gap), p.y}, b{a.x + w, a.y + height};
        ImGui::SetCursorScreenPos(a);
        ImGui::PushID(i);
        if (ImGui::InvisibleButton("##choice", {w, height})) selected = i;
        const bool hovered = ImGui::IsItemHovered();
        const float on = follow(ImGui::GetItemID() ^ 0x63uL, selected == i ? 1.0f : 0.0f, kHubMotion.segment);
        const float hover = hoverAmount(hovered);
        ImGui::PopID();
        dl->AddRectFilled(a, b, col(mixColors(mixColors(h.field, h.chip, hover * (1.0f - on)), h.selectedTint, on)), kHubRound);
        dl->AddRect(a, b, mix(h.fieldBorder, h.accentLine, on), kHubRound, 1.0f + 0.25f * on);
        const ImVec2 ts = ui::textSize(f, fs, labels[i]);
        ui::drawText(dl, f, fs, {IM_ROUND(a.x + (w - ts.x) * 0.5f), IM_ROUND(a.y + (height - ts.y) * 0.5f)},
                     mix(h.textSecondary, h.textPrimary, std::max(on, hover)), labels[i]);
    }
}

// A checkbox and its label in the Hub's colors; the box is the accent with a white check when on (D-308).
bool hubCheckbox(const char* id, const char* label, bool& value, ImVec2 p) {
    const HubColors& h = hubColors();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float box = 18.0f;
    const ImVec2 ls = ui::textSize(fonts().regular, 14.0f, label);
    ImGui::SetCursorScreenPos(p);
    const bool pressed = ImGui::InvisibleButton(id, {box + 9.0f + ls.x, box});
    if (pressed) value = !value;
    const float hover = hoverAmount(ImGui::IsItemHovered());
    const float on = follow(ImGui::GetItemID() ^ 0x63uL, value ? 1.0f : 0.0f, kHubMotion.hover);
    const ImVec2 q{p.x + box, p.y + box};
    dl->AddRectFilled(p, q, col(mixColors(mixColors(h.field, h.chip, hover), h.accent, on)), kHubRound);
    dl->AddRect(p, q, mix(h.fieldBorder, h.accent, on), kHubRound);
    if (on > 0.0f) ui::drawIcon(dl, icons::kCheck, {p.x + box * 0.5f, p.y + box * 0.5f}, 12.0f, col(h.onAccent.withAlpha(on)));
    ui::drawText(dl, fonts().regular, 14.0f, {p.x + box + 9.0f, IM_ROUND(p.y + (box - ls.y) * 0.5f)}, col(h.textPrimary), label);
    return pressed;
}

// The Hub's search box: fully rounded, a search icon, the hint and a ⌘K keycap at the right; ⌘K (Ctrl+K) focuses
// it (D-307).
void hubSearch(const char* id, char* buffer, int bufferSize, const char* hint, ImVec2 p, ImVec2 size) {
    const HubColors& h = hubColors();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float pill = size.y * 0.5f;
    dl->AddRectFilled(p, {p.x + size.x, p.y + size.y}, col(h.field), pill);
    ui::drawIcon(dl, icons::kSearch, {p.x + 18.0f, p.y + size.y * 0.5f}, 15.0f, col(h.textSecondary));
#if defined(__APPLE__)
    const char* keycap = "\xe2\x8c\x98 K";
#else
    const char* keycap = "Ctrl K";
#endif
    const ImVec2 ks = ui::textSize(fonts().regular, 12.0f, keycap);
    const float kh = size.y - 8.0f, kw = ks.x + 12.0f, kx = p.x + size.x - 6.0f - kw;
    const bool empty = buffer[0] == 0;
    if (empty) {
        const ImVec2 ka{kx, p.y + 4.0f};
        dl->AddRectFilled(ka, {ka.x + kw, ka.y + kh}, col(h.chip), kHubRound);
        ui::drawText(dl, fonts().regular, 12.0f, {IM_ROUND(ka.x + (kw - ks.x) * 0.5f), IM_ROUND(ka.y + (kh - ks.y) * 0.5f)},
                     col(h.textSecondary), keycap);
    }
    ImGui::SetCursorScreenPos({p.x + 33.0f, p.y + 1.0f});
    ImGui::PushFont(fonts().regular, 14.0f);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, 0);
    ImGui::PushStyleColor(ImGuiCol_Border, 0);
    ImGui::PushStyleColor(ImGuiCol_Text, raw(h.textPrimary));
    ImGui::PushStyleColor(ImGuiCol_TextDisabled, raw(h.textSecondary));
    ImGui::PushStyleColor(ImGuiCol_NavCursor, 0); // the box's own border shows focus
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {0.0f, (size.y - 2.0f - ImGui::GetFontSize()) * 0.5f});
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
    ImGui::SetNextItemWidth(size.x - 33.0f - (empty ? kw + 10.0f : pill));
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_K)) ImGui::SetKeyboardFocusHere();
    ImGui::InputTextWithHint(id, hint, buffer, static_cast<std::size_t>(bufferSize));
    const float focus = focusAmount(ImGui::IsItemActive());
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(5);
    ImGui::PopFont();
    focusOutline(dl, p, size, pill, focus);
}

// A tooltip in the Hub's colors, in the Hub's own window (D-300).
void hubTooltip(const std::string& text) {
    const HubColors& h = hubColors();
    ImGui::SetNextWindowViewport(ImGui::GetMainViewport()->ID);
    ImGui::PushStyleColor(ImGuiCol_PopupBg, raw(h.menu));
    ImGui::PushStyleColor(ImGuiCol_Border, raw(h.menuBorder));
    ImGui::PushStyleColor(ImGuiCol_Text, raw(h.textPrimary));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {8.0f, 5.0f});
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, kHubRound);
    // It fades in when it appears, or shows something else (D-304).
    static std::string shown;
    static int shownFrame = -10;
    static double since = 0.0;
    if (ImGui::GetFrameCount() > shownFrame + 1 || text != shown) since = ImGui::GetTime();
    shown = text;
    shownFrame = ImGui::GetFrameCount();
    const float opening = progress(since, kHubMotion.menu);
    AlphaScope fade(opening);
    if (ImGui::BeginTooltip()) {
        ImGui::PushFont(fonts().regular, 13.5f);
        ImGui::TextUnformatted(text.c_str());
        ImGui::PopFont();
        growFrom(ImGui::GetWindowPos(), opening);
        ImGui::EndTooltip();
    }
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(3);
}

// A chip ("macOS", "2D"): its width.
float hubChip(ImDrawList* dl, ImVec2 p, std::string_view text, float height = 20.0f) {
    const HubColors& h = hubColors();
    const ImVec2 ts = ui::textSize(fonts().medium, 13.0f, text);
    dl->AddRectFilled(p, {p.x + ts.x + 16.0f, p.y + height}, col(h.chip), kHubRound);
    ui::drawText(dl, fonts().medium, 13.0f, {p.x + 8.0f, IM_ROUND(p.y + (height - ts.y) * 0.5f)}, col(h.textPrimary), text);
    return ts.x + 16.0f;
}

// A picture filling `a`..`b`, cropped to keep its shape.
void hubImage(ImDrawList* dl, rhi::TextureHandle texture, u32 w, u32 hgt, ImVec2 a, ImVec2 b, float rounding,
              ImDrawFlags flags) {
    const float aspect = static_cast<float>(w) / static_cast<float>(std::max(1u, hgt));
    const float areaAspect = (b.x - a.x) / std::max(1.0f, b.y - a.y);
    ImVec2 uv0{0, 0}, uv1{1, 1};
    if (aspect > areaAspect) {
        uv0.x = (1.0f - areaAspect / aspect) * 0.5f;
        uv1.x = 1.0f - uv0.x;
    } else {
        uv0.y = (1.0f - aspect / areaAspect) * 0.5f;
        uv1.y = 1.0f - uv0.y;
    }
    dl->AddImageRounded(ui::texture(texture), a, b, uv0, uv1, col(Color{255, 255, 255, 255}), rounding, flags);
}

// One line of the row menu: an icon, the label, and its shortcut at the right (a glyph, or an icon for Enter).
enum class Shortcut : u8 { None, Enter, Text };
bool hubMenuItem(const char* icon, const char* label, Shortcut kind, const char* shortcut, bool danger, bool enabled,
                 bool filledPlay = false) {
    const HubColors& h = hubColors();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec2 size{ImGui::GetContentRegionAvail().x, 32.0f};
    ImGui::PushID(label);
    const bool pressed = ImGui::InvisibleButton("##item", size) && enabled;
    const float hover = hoverAmount(enabled && ImGui::IsItemHovered());
    ImGui::PopID();
    if (hover > 0.0f) dl->AddRectFilled(p, {p.x + size.x, p.y + size.y}, mix(h.menu, h.menuHover, hover), kHubRound);
    const ImU32 c = !enabled ? col(h.textFaint) : danger ? col(h.danger) : col(h.textPrimary);
    const float cy = p.y + size.y * 0.5f;
    if (filledPlay) { // the mockup's Run: a solid triangle
        dl->AddTriangleFilled({p.x + 11.5f, cy - 5.0f}, {p.x + 11.5f, cy + 5.0f}, {p.x + 20.0f, cy}, c);
    } else {
        ui::drawIcon(dl, icon, {p.x + 15.0f, cy}, 13.0f, c);
    }
    const ImVec2 ts = ui::textSize(fonts().regular, 14.5f, label);
    ui::drawText(dl, fonts().regular, 14.5f, {p.x + 32.0f, IM_ROUND(cy - ts.y * 0.5f)}, c, label);
    const ImU32 sc = enabled ? col(h.textSecondary) : col(h.textFaint);
    if (kind == Shortcut::Enter) {
        ui::drawIcon(dl, icons::kCornerDownLeft, {p.x + size.x - 14.0f, cy}, 12.0f, sc);
    } else if (kind == Shortcut::Text) {
        const ImVec2 ss = ui::textSize(fonts().regular, 13.5f, shortcut);
        ui::drawText(dl, fonts().regular, 13.5f, {p.x + size.x - 7.0f - ss.x, IM_ROUND(cy - ss.y * 0.5f)}, sc, shortcut);
    }
    if (pressed) ImGui::CloseCurrentPopup();
    return pressed;
}

void hubMenuSeparator() {
    const HubColors& h = hubColors();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x;
    ImGui::Dummy({w, 9.0f});
    ImGui::GetWindowDrawList()->AddLine({p.x + 4.0f, p.y + 4.5f}, {p.x + w - 4.0f, p.y + 4.5f}, col(h.menuLine));
}

std::string shortcutText(const char* key) {
#if defined(__APPLE__)
    return std::string("⌘") + key;
#else
    return std::string("Ctrl+") + key;
#endif
}

const char* revealLabel() {
#if defined(__APPLE__)
    return "Show in Finder";
#elif defined(_WIN32)
    return "Show in Explorer";
#else
    return "Show in File Manager";
#endif
}

fs::path expandHome(const std::string& s) { // "~/x" -> "$HOME/x"
    const char* home = std::getenv("HOME");
    if (home && *home && (s == "~" || s.starts_with("~/"))) return fs::path(home) / s.substr(std::min<usize>(2, s.size()));
    return s;
}

std::string homeShort(const fs::path& p) { // "~/Ayana Projects/My Game"
    const char* home = std::getenv("HOME");
    std::string s = p.string();
    if (home && *home && s.starts_with(home)) s = "~" + s.substr(std::strlen(home));
    return s;
}


// The folder a dropped path stands for: itself, or the folder of a dropped project.ayana. Empty if neither is one.
fs::path projectFolderOf(const fs::path& dropped) {
    std::error_code ec;
    if (fs::is_directory(dropped, ec) && fs::exists(dropped / "project.ayana", ec)) return dropped;
    if (dropped.filename() == "project.ayana" && fs::exists(dropped, ec)) return dropped.parent_path();
    return {};
}

} // namespace

// The window: the editor's own size, which starts as all of the screen but its menu bar and Dock or taskbar (D-389); the splash (644 x 420, no window buttons) while a start takes long;
// the Hub, 920 x 600 points and fixed. Both are centered on the screen (D-300, D-303).
void EditorApp::syncHubWindow() {
    WindowMode want = m_showHub ? WindowMode::Hub : WindowMode::Editor;
    if (!m_startup.done && !m_startup.opening && m_startup.pictures > 0) want = WindowMode::Splash; // while the editor starts (D-434)
    if (want == m_windowMode) return;
    const WindowMode was = m_windowMode;
    m_windowMode = want;
    const float scale = m_prefs.uiScale;
    auto fixedSize = [&](float w, float h) {
        const auto wi = static_cast<i32>(std::ceil(w * scale)), hi = static_cast<i32>(std::ceil(h * scale));
        m_window->setResizable(true); // a fixed window can't be resized by the program either, on some systems
        m_window->setMinimumSize(std::min(wi, 400), std::min(hi, 300));
        m_window->setSize(wi, hi);
        m_window->setMinimumSize(wi, hi);
        m_window->setResizable(false);
        m_window->center();
    };
    if (want != WindowMode::Editor && !m_editorWindowSaved && (!m_fillScreen || was == WindowMode::Editor)) {
        m_window->sizeInPoints(m_editorWindowW, m_editorWindowH);
        m_editorWindowSaved = true;
    }
    m_window->setSystemButtonsHidden(want == WindowMode::Splash);
    if (want == WindowMode::Splash) {
        fixedSize(kSplashW, kSplashH);
    } else if (want == WindowMode::Hub) {
        fixedSize(kHubWindowW, kHubWindowH);
        m_hub.shownAt = ImGui::GetTime(); // it fades in (D-304)
    } else {
        m_window->setResizable(true);
        m_minWindowW = m_minWindowH = 0; // the editor sets its own minimum again
        m_window->setMinimumSize(1, 1);
        if (m_editorWindowSaved) m_window->setSize(m_editorWindowW, m_editorWindowH);
        if (m_fillScreen && !m_editorWindowSaved) m_window->fillScreen();
        else if (was == WindowMode::Hub || was == WindowMode::Splash) m_window->center();
        m_editorWindowSaved = false;
    }
}

bool EditorApp::hubMotionOn() const {
    if (m_platform->systemReducesMotion()) return false;
    return m_options.hubMotion || (m_options.checkName.empty() && m_options.screenshotPath.empty() && m_options.maxFrames == 0);
}

// The splash: the artwork (assets/branding/splash-background.jpg, the wallpaper with its shading already in it), the
// official logo, the tagline and the version, 644 x 420 (the design's 920 x 600 at 70%). The logo and the text are drawn live so they
// stay sharp at any scale (D-306).
void EditorApp::drawSplash() {
    const HubColors& h = hubColors();
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->Pos);
    ImGui::SetNextWindowSize(vp->Size);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, raw(h.bg));
    ImGui::Begin("###Splash", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoInputs);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (m_integratedTitle || m_customChrome) setTitleDragRegion({0.0f, 0.0f, vp->Size.x, vp->Size.y}, {}); // the whole card moves it
    // The window is the card; in the editor's own, larger one it's in the middle (D-436).
    const bool inEditor = m_windowMode == WindowMode::Editor;
    const float W = inEditor ? std::min(kSplashW * m_prefs.uiScale, vp->Size.x) : vp->Size.x;
    const float H = inEditor ? W * kSplashH / kSplashW : vp->Size.y;
    const ImVec2 o{IM_ROUND(vp->Pos.x + (vp->Size.x - W) * 0.5f), IM_ROUND(vp->Pos.y + (vp->Size.y - H) * 0.5f)};
    g_hubMotion = hubMotionOn();
    rhi::TextureHandle& art = m_logos[0x40000000u]; // made once, with the logos
    if (!art) {
        if (const std::optional<assets::ImageData> image = assets::decodeImage(embedded::splash_backgroundCode()))
            art = m_device->createTexture({.width = image->width,
                                           .height = image->height,
                                           .format = rhi::Format::RGBA8Unorm,
                                           .usage = rhi::TextureUsage::Sampled,
                                           .initialData = image->rgba.data(),
                                           .debugName = "splash"});
    }
    if (art) dl->AddImage(ui::texture(art), o, {o.x + W, o.y + H}, {0, 0}, {1, 1}, col(Color{255, 255, 255, 255}));
    // The positions of the design (920 x 600), scaled to the window.
    const float sx = W / 920.0f, sy = H / 600.0f;
    const float logoW = 350.0f * sx, logoH = logoW * 240.0f / 832.0f;
    drawWordmark(dl, {IM_ROUND(o.x + (W - logoW) * 0.5f), IM_ROUND(o.y + 212.0f * sy)}, logoH, g_hubAlpha, true);
    const std::string tag = "Game Engine";
    const float tagSize = 17.0f * sy;
    const ImVec2 ts = ui::textSize(fonts().regular, tagSize, tag);
    ui::drawText(dl, fonts().regular, tagSize, {IM_ROUND(o.x + (W - ts.x) * 0.5f), IM_ROUND(o.y + 342.0f * sy)},
                 col(h.splashText), tag);
    const std::string version = std::format("Version {}", versionString());
    const float verSize = std::max(13.0f * sy, 11.0f); // readable when small
    const ImVec2 vs = ui::textSize(fonts().regular, verSize, version);
    ui::drawText(dl, fonts().regular, verSize, {IM_ROUND(o.x + W - 24.0f * sx - vs.x), IM_ROUND(o.y + 556.0f * sy)},
                 col(h.splashVersion), version);
    // What's being done, across from the version, and under both how far it is (D-434).
    ui::drawText(dl, fonts().regular, verSize, {IM_ROUND(o.x + 24.0f * sx), IM_ROUND(o.y + 556.0f * sy)}, col(h.splashVersion), m_startup.step);
    const ImVec2 bar{IM_ROUND(o.x + 24.0f * sx), IM_ROUND(o.y + 582.0f * sy)};
    const float barW = W - 48.0f * sx;
    dl->AddRectFilled(bar, {bar.x + barW, bar.y + 2.0f}, col(h.splashVersion.withAlpha(0.2f)));
    dl->AddRectFilled(bar, {bar.x + barW * m_startup.progress, bar.y + 2.0f}, col(h.accent));
    if (inEditor) dl->AddRect(o, {o.x + W, o.y + H}, raw(h.windowBorder));
    else hubWindowBorder(m_window ? m_window->cornerRadius() : 0.0f);
    ImGui::End();
}

void EditorApp::hubFileDropped(const std::string& path) {
    if (m_hub.openOpen) { // the Open project page shows it, checked, for Open project
        std::snprintf(m_hub.openPath, sizeof(m_hub.openPath), "%s", homeShort(path).c_str());
        return;
    }
    const fs::path dir = projectFolderOf(path);
    if (dir.empty()) {
        m_hub.notice = "Not an Ayana project: " + fs::path(path).filename().string();
        return;
    }
    openProjectFromHub(dir);
}

bool EditorApp::hubRunProject(const fs::path& dir) {
    const fs::path player = executableDir() /
#if defined(_WIN32)
                            "ayana-player.exe";
#else
                            "ayana-player";
#endif
    const bool ok = m_platform->launchProcess({player.string(), "--project", dir.string()});
    m_hub.notice = ok ? "Running " + dir.filename().string() : "Couldn't start ayana-player";
    if (!ok) log::warn("Couldn't start {} for {}", player.string(), dir.string());
    return ok;
}

// A copy of the project beside it, "Name copy" (then "Name copy 2", ...), without its Library (caches, made again).
bool EditorApp::hubDuplicateProject(const fs::path& dir) {
    std::optional<assets::Project> p = assets::openProject(dir);
    if (!p) return false;
    std::error_code ec;
    fs::path to;
    for (int n = 1; n < 100; ++n) {
        to = dir.parent_path() / (dir.filename().string() + (n == 1 ? " copy" : std::format(" copy {}", n)));
        if (!fs::exists(to, ec)) break;
    }
    fs::create_directories(to, ec);
    for (const fs::directory_entry& e : fs::directory_iterator(dir, ec)) {
        const std::string name = e.path().filename().string();
        if (name == "Library" || name.starts_with(".")) continue;
        fs::copy(e.path(), to / name, fs::copy_options::recursive, ec);
        if (ec) break;
    }
    std::optional<assets::Project> copy = ec ? std::nullopt : assets::openProject(to);
    if (!copy) {
        m_hub.notice = "Couldn't duplicate " + p->name + (ec ? ": " + ec.message() : std::string());
        return false;
    }
    copy->name = p->name + " copy";
    assets::saveProject(*copy);
    m_recent.touch(to, unixNow());
    m_hub.rowsDirty = true;
    m_hub.selected = to;
    m_hub.notice = "Duplicated as " + to.filename().string();
    return true;
}

void EditorApp::hubRenameProject(const fs::path& dir, const std::string& name) {
    std::optional<assets::Project> p = assets::openProject(dir);
    if (!p || name.empty() || name == p->name) return;
    p->name = name;
    if (!assets::saveProject(*p)) {
        m_hub.notice = "Couldn't rename: can't write project.ayana";
        return;
    }
    if (m_project && m_project->root == dir) m_project->name = name;
    m_hub.rowsDirty = true;
}

void EditorApp::drawHub() {
    const HubColors& h = hubColors();
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->Pos);
    ImGui::SetNextWindowSize(vp->Size);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, raw(h.bg));
    ImGui::Begin("###Hub", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
    hubWindowBorder(m_window ? m_window->cornerRadius() : 0.0f);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 o = vp->Pos;
    const float W = vp->Size.x, H = vp->Size.y;
    const float barH = metrics().topBarHeight;

    // Motion (D-304): the Hub fades in when it opens; a new page slides in from the side it comes from, its list
    // items one after another.
    g_hubMotion = hubMotionOn();
    const int screen = m_hub.newOpen ? 2 : m_hub.openOpen ? 3 : m_hub.page == HubState::Page::Templates ? 1 : 0;
    if (screen != m_hub.screen) {
        m_hub.screenDir = m_hub.screen < 0 ? 0 : screen > m_hub.screen ? 1 : -1;
        m_hub.screen = screen;
        m_hub.screenStart = ImGui::GetTime();
    }
    g_pageStart = m_hub.screenStart;
    const float pageIn = progress(m_hub.screenStart, kHubMotion.page);
    m_hub.shift = static_cast<float>(m_hub.screenDir) * kHubMotion.pageSlide * (1.0f - pageIn);
    std::optional<AlphaScope> hubIn; // ended before ImGui::End(), which checks the style stack
    hubIn.emplace(progress(m_hub.shownAt, kHubMotion.hubFadeIn));

    if (m_hub.rowsDirty) {
        m_hub.rows.clear();
        for (const assets::RecentProjects::Entry& e : m_recent.entries()) {
            HubState::Row row{e.path, e.lastOpened, std::nullopt};
            std::error_code ec;
            if (fs::exists(e.path / "project.ayana", ec)) row.project = assets::openProject(e.path);
            m_hub.rows.push_back(std::move(row));
        }
        m_hub.rowsDirty = false;
    }

    // --- Title bar: the system's window buttons, then the wordmark; it moves the window ---
    {
        std::vector<ImRect> controls;
        if (m_customChrome) drawWindowButtons({o.x + W, o.y}, controls);
        const float x = o.x + std::max(m_window->titleBarLeftInset(), 14.0f);
        // Close to the window buttons: 14 points after the last one (D-309).
        const float lx = m_integratedTitle && m_window->titleBarLeftInset() > 0.0f ? x - 16.0f : x;
        drawWordmark(dl, {lx - 1.5f, IM_ROUND(o.y + barH * 0.5f - 10.5f)}, 21.0f, g_hubAlpha); // the official logo (D-302)
        dl->AddLine({o.x, o.y + barH + 0.5f}, {o.x + W, o.y + barH + 0.5f}, col(h.line));

        // The theme, at the right of the title bar: Dark gray or Light gray (D-301).
        float right = o.x + W - 10.0f;
        for (const ImRect& r : controls) right = std::min(right, r.Min.x - 6.0f);
        const ImVec2 tp{right - 28.0f, o.y + (barH - 28.0f) * 0.5f}, tsz{28.0f, 28.0f};
        ImGui::SetCursorScreenPos(tp);
        if (ImGui::InvisibleButton("##hubtheme", tsz)) ImGui::OpenPopup("##hubThemeMenu");
        const bool themeHovered = ImGui::IsItemHovered();
        if (themeHovered) {
            dl->AddRectFilled(tp, {tp.x + tsz.x, tp.y + tsz.y}, col(h.field), kHubRound);
            hubTooltip("Theme");
        }
        ui::drawIcon(dl, isDarkMode(theme().mode) ? icons::kMoon : icons::kSun, {tp.x + 14.0f, tp.y + 14.0f}, 16.0f,
                     col(themeHovered ? h.textPrimary : h.textSecondary));
        if (m_integratedTitle || m_customChrome) controls.push_back(ImRect(tp, {tp.x + tsz.x, tp.y + tsz.y}));
        drawHubThemeMenu({tp.x + tsz.x, tp.y + tsz.y + 6.0f});
        if (m_integratedTitle || m_customChrome) {
            std::vector<platform::RectF> rects;
            for (const ImRect& r : controls) rects.push_back({r.Min.x - o.x, r.Min.y - o.y, r.GetWidth(), r.GetHeight()});
            setTitleDragRegion({0.0f, 0.0f, W, barH}, rects);
        }
    }

    const std::vector<HubTemplate> templates = hubTemplates();
    if (m_hub.newOpen || m_hub.openOpen) { // a page of its own under the title bar
        ImGui::PushID(m_hub.newOpen ? "new" : "open");
        {
            AlphaScope pageFade(pageIn);
            if (m_hub.newOpen) drawHubNewProject(templates);
            else drawHubOpenProject();
        }
        ImGui::PopID();
        hubIn.reset();
        ImGui::End();
        return;
    }

    // --- The header: Projects | Templates, Search, Open..., New Project ---
    const float headY = o.y + barH + 19.0f, headH = kHubFieldH;
    {
        // Projects and Templates: a button each, the shown one in the accent like New Project (D-307).
        const float by = headY + (headH - kHubButtonH) * 0.5f;
        {
            struct Tab { const char* id; const char* icon; const char* label; HubState::Page page; };
            static constexpr Tab kTabs[] = {{"##tabprojects", icons::kFolder, "Projects", HubState::Page::Projects},
                                            {"##tabtemplates", icons::kLayoutGrid, "Templates", HubState::Page::Templates}};
            float tx = o.x + kHubPad;
            for (const Tab& t : kTabs) {
                const float tw = ui::textSize(fonts().medium, 13.0f, t.label).x + 20.0f + 28.0f;
                if (hubButton(t.id, t.icon, t.label, {tx, by}, {tw, kHubButtonH}, m_hub.page == t.page)) m_hub.page = t.page;
                tx += tw + 8.0f;
            }
        }
        float x = o.x + W - kHubPad - 120.0f;
        if (hubButton("##newproject", icons::kPlus, "New Project", {x, by}, {120.0f, kHubButtonH}, true)) {
            m_hub.newOpen = true;
            m_hub.newTemplate = -1; // New Project starts empty; a template is a card or a choice below
        }
        x -= 8.0f + 90.0f;
        if (hubButton("##open", icons::kFolder, "Open...", {x, by}, {90.0f, kHubButtonH}, false)) {
            m_hub.openOpen = true;
            m_hub.openScanned = false;
            m_hub.openPath[0] = 0;
        }
        x -= 12.0f + 220.0f;
        hubSearch("##hubsearch", m_hub.search, sizeof(m_hub.search),
                  m_hub.page == HubState::Page::Projects ? "Search projects..." : "Search templates...", {x, headY}, {220.0f, headH});
    }

    const float top = o.y + barH + 70.0f;
    {
        AlphaScope pageFade(pageIn);
        const float x = o.x + kHubPad + m_hub.shift;
        if (m_hub.page == HubState::Page::Projects) drawHubProjects({x, top}, W - kHubPad * 2.0f, o.y + H - kHubStatusH - 16.0f);
        else drawHubTemplates(templates, {x, top}, W - kHubPad * 2.0f, o.y + H);
    }

    // --- Status bar (Projects): how many, a notice, the engine's version; Back to the open project ---
    if (m_hub.page == HubState::Page::Projects) {
        const float sy = o.y + H - kHubStatusH;
        dl->AddLine({o.x, sy + 0.5f}, {o.x + W, sy + 0.5f}, col(h.line));
        const float ty = IM_ROUND(sy + (kHubStatusH - 15.0f) * 0.5f);
        const std::string count = m_hub.rows.size() == 1 ? "1 project" : std::format("{} projects", m_hub.rows.size());
        ui::drawText(dl, fonts().medium, 13.0f, {o.x + 17.0f, ty}, col(h.textMuted), m_hub.notice.empty() ? count : m_hub.notice);
        const std::string version = std::format("Ayana {}", versionString());
        const float vw = ui::textSize(fonts().medium, 13.0f, version).x;
        ui::drawText(dl, fonts().medium, 13.0f, {o.x + W - 17.0f - vw, ty}, col(h.textMuted), version);
        if (m_project) { // a project is open behind the Hub: go back to it
            const std::string back = "Back to " + m_project->name;
            const ImVec2 bs = ui::textSize(fonts().medium, 13.0f, back);
            const ImVec2 bp{o.x + W - 17.0f - vw - 24.0f - bs.x, ty};
            ImGui::SetCursorScreenPos(bp);
            if (ImGui::InvisibleButton("##back", bs)) {
                m_showHub = false;
                updateWindowTitle();
            }
            ui::drawText(dl, fonts().medium, 13.0f, bp, col(ImGui::IsItemHovered() ? h.textPrimary : h.accentLine), back);
        }
    }

    hubIn.reset();
    ImGui::End();
}

// The Hub's theme menu: a card for each theme, a picture of the Hub in its colors, the chosen one checked.
void EditorApp::drawHubThemeMenu(ImVec2 anchor) {
    const HubColors& h = hubColors();
    ImGui::SetNextWindowPos(anchor, ImGuiCond_Appearing, {1.0f, 0.0f});
    ImGui::SetNextWindowSize({236.0f, 0.0f});
    ImGui::PushStyleColor(ImGuiCol_PopupBg, raw(h.menu));
    ImGui::PushStyleColor(ImGuiCol_Border, raw(h.menuBorder));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {8.0f, 8.0f});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, kHubRound);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0.0f, 6.0f});
    const float opening = popupOpening("##hubThemeMenu");
    AlphaScope fade(opening);
    if (ImGui::BeginPopup("##hubThemeMenu")) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImGui::Dummy({1.0f, 16.0f});
        const ImVec2 lp = ImGui::GetItemRectMin();
        ui::drawText(dl, fonts().semibold, 12.5f, {lp.x + 4.0f, lp.y}, col(h.textSecondary), "THEME");
        std::optional<ThemeMode> pick;
        for (const ThemeMode mode : {ThemeMode::DarkGray, ThemeMode::LightGray}) {
            const ImVec2 p = ImGui::GetCursorScreenPos();
            const ImVec2 size{ImGui::GetContentRegionAvail().x, 52.0f};
            ImGui::PushID(static_cast<int>(mode));
            if (ImGui::InvisibleButton("##theme", size)) pick = mode;
            const bool hovered = ImGui::IsItemHovered();
            ImGui::PopID();
            const bool on = theme().mode == mode;
            if (hovered) dl->AddRectFilled(p, {p.x + size.x, p.y + size.y}, col(h.menuHover), kHubRound);
            // A miniature Hub: its background, the list card, a row and the accent button.
            const ThemeColors t = themeColors(mode, AccentPreset::Neutral);
            const ImVec2 a{p.x + 6.0f, p.y + 6.0f}, b{a.x + 64.0f, a.y + 40.0f};
            dl->AddRectFilled(a, b, col(t.bgPanel), kHubRound);
            dl->AddRectFilled({a.x + 5.0f, a.y + 12.0f}, {b.x - 5.0f, b.y - 5.0f}, col(t.bgRaised), 2.0f);
            dl->AddRectFilled({a.x + 5.0f, a.y + 17.0f}, {b.x - 5.0f, a.y + 23.0f}, col(t.bgSelected));
            dl->AddRectFilled({b.x - 19.0f, a.y + 4.0f}, {b.x - 5.0f, a.y + 9.0f}, col(h.accent), 1.5f);
            dl->AddRect(a, b, col(on ? h.accentLine : h.fieldBorder), kHubRound, on ? 1.5f : 1.0f);
            const char* name = displayName(mode);
            const ImVec2 ts = ui::textSize(fonts().regular, 14.5f, name);
            ui::drawText(dl, on ? fonts().semibold : fonts().regular, 14.5f, {b.x + 12.0f, IM_ROUND(p.y + (size.y - ts.y) * 0.5f)},
                         col(h.textPrimary), name);
            if (on) ui::drawIcon(dl, icons::kCheck, {p.x + size.x - 16.0f, p.y + size.y * 0.5f}, 15.0f, col(h.accentLine));
        }
        if (pick) {
            applyTheme(*pick);
            ImGui::CloseCurrentPopup();
        }
        growFrom({ImGui::GetWindowPos().x + ImGui::GetWindowWidth(), ImGui::GetWindowPos().y}, opening);
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(4);
    ImGui::PopStyleColor(2);
}

void EditorApp::drawHubProjects(ImVec2 p, float w, float bottom) {
    const HubColors& h = hubColors();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    // Rows that match the search, sorted.
    std::vector<const HubState::Row*> rows;
    const std::string query = lower(m_hub.search);
    for (const HubState::Row& r : m_hub.rows) {
        const std::string name = r.project ? r.project->name : r.path.filename().string();
        if (!query.empty() && lower(name).find(query) == std::string::npos &&
            lower(r.path.string()).find(query) == std::string::npos)
            continue;
        rows.push_back(&r);
    }
    if (m_hub.sortByName)
        std::stable_sort(rows.begin(), rows.end(), [](const HubState::Row* a, const HubState::Row* b) {
            return lower(a->project ? a->project->name : a->path.filename().string()) <
                   lower(b->project ? b->project->name : b->path.filename().string());
        });

    // The card: a header, then the rows (they scroll when there's no room for them all), then the drop area.
    const float headH = 41.0f, rowH = 65.0f, dropH = 97.0f, gap = 15.0f;
    const float rowsWanted = rowH * static_cast<float>(std::max<usize>(rows.size(), 1));
    const float rowsH = std::min(rowsWanted, std::max(rowH, bottom - dropH - gap - p.y - headH - 2.0f));
    const ImVec2 cq{p.x + w, p.y + headH + rowsH + 1.0f};
    dl->AddRectFilled(p, cq, col(h.card), kHubRound);
    dl->AddRectFilled({p.x, p.y}, {cq.x, p.y + headH}, col(h.cardHeader), kHubRound, ImDrawFlags_RoundTop);
    dl->AddLine({p.x, p.y + headH + 0.5f}, {cq.x, p.y + headH + 0.5f}, col(h.cardBorder));
    dl->AddRect(p, cq, col(h.cardBorder), kHubRound);
    ui::drawText(dl, fonts().semibold, 12.5f, {p.x + 15.0f, IM_ROUND(p.y + (headH - 15.0f) * 0.5f)}, col(h.textSecondary),
                 "RECENT PROJECTS");
    { // Sort: Last opened ⌄
        const ImVec2 sp{p.x + w - 9.0f - 140.0f, p.y + 6.5f}, ss{140.0f, 28.0f};
        ImGui::SetCursorScreenPos(sp);
        if (ImGui::InvisibleButton("##sort", ss)) ImGui::OpenPopup("##sortMenu");
        const bool hovered = ImGui::IsItemHovered();
        dl->AddRectFilled(sp, {sp.x + ss.x, sp.y + ss.y}, col(hovered ? h.chip : h.field), kHubRound);
        dl->AddRect(sp, {sp.x + ss.x, sp.y + ss.y}, col(h.menuLine), kHubRound);
        const char* value = m_hub.sortByName ? "Name" : "Last opened";
        const float ty = IM_ROUND(sp.y + (ss.y - 16.0f) * 0.5f);
        ui::drawText(dl, fonts().regular, 13.5f, {sp.x + 11.0f, ty}, col(h.textSecondary), "Sort:");
        ui::drawText(dl, fonts().regular, 13.5f, {sp.x + 11.0f + ui::textSize(fonts().regular, 13.5f, "Sort: ").x, ty},
                     col(h.textPrimary), value);
        ui::drawIcon(dl, icons::kChevronDown, {sp.x + ss.x - 15.0f, sp.y + ss.y * 0.5f}, 13.0f, col(h.textSecondary));
        const float sortOpening = popupOpening("##sortMenu");
        AlphaScope sortFade(sortOpening);
        if (ui::beginPopup("##sortMenu")) {
            if (ui::menuItem("Last opened", nullptr, !m_hub.sortByName)) m_hub.sortByName = false;
            if (ui::menuItem("Name", nullptr, m_hub.sortByName)) m_hub.sortByName = true;
            growFrom(ImGui::GetWindowPos(), sortOpening);
            ui::endPopup();
        }
    }

    // Rows.
    ImGui::SetCursorScreenPos({p.x + 1.0f, p.y + headH + 1.0f});
    ImGui::BeginChild("##hubrows", {w - 2.0f, rowsH}, ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground);
    ImDrawList* rdl = ImGui::GetWindowDrawList();
    const ImVec2 ro = ImGui::GetCursorScreenPos();
    const float rw = w - 2.0f - (rowsWanted > rowsH ? ImGui::GetStyle().ScrollbarSize : 0.0f);
    if (rows.empty())
        ui::drawText(rdl, fonts().regular, 14.0f, {ro.x + 15.0f, ro.y + 23.0f}, col(h.textSecondary),
                     m_hub.rows.empty() ? "No projects yet: make one with New Project, or open a project folder."
                                        : "No project matches the search.");
    std::optional<fs::path> open, run, duplicate, remove;
    float ry = ro.y;
    usize rowIndex = 0;
    for (const HubState::Row* r : rows) {
        ImGui::PushID(r->path.string().c_str());
        const float in = itemIn(rowIndex++);
        AlphaScope rowFade(in);
        const bool missing = !r->project;
        const std::string name = missing ? r->path.filename().string() : r->project->name;
        const float rise = (1.0f - in) * kHubMotion.itemRise;
        const ImVec2 a{ro.x, ry + rise}, b{ro.x + rw, ry + rise + rowH};
        const bool renaming = m_hub.renaming == r->path;
        ImGui::SetCursorScreenPos(a);
        const bool clicked = ImGui::InvisibleButton("##row", {rw - 44.0f, rowH});
        const bool hovered = ImGui::IsItemHovered();
        if (clicked) m_hub.selected = r->path;
        if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && !missing && !renaming) open = r->path;
        const bool menuOpen = ImGui::IsPopupOpen("##rowMenu");
        const bool chosen = m_hub.selected == r->path;
        if (const float lit = follow(ImGui::GetID("##lit"), chosen || hovered || menuOpen ? 1.0f : 0.0f, kHubMotion.hover); lit > 0.0f)
            rdl->AddRectFilled(a, b, mix(h.card, h.rowSelected, lit));
        if (chosen) rdl->AddRectFilled(a, {a.x + 2.0f, b.y}, col(h.rowBar));
        if (r != rows.front()) rdl->AddLine({a.x, a.y + 0.5f}, {b.x, a.y + 0.5f}, col(h.cardBorder));

        // Picture, or the name's initial on a color of its own.
        const ImVec2 ta{a.x + 14.0f, a.y + 12.5f}, tb{ta.x + 64.0f, ta.y + 40.0f};
        if (const HubState::Thumb* th = missing ? nullptr : hubThumbnail(r->project->thumbnail())) {
            hubImage(rdl, th->texture, th->width, th->height, ta, tb, kHubRound, ImDrawFlags_RoundAll);
        } else {
            const usize k = std::hash<std::string>{}(name) % 6;
            rdl->AddRectFilled(ta, tb, col(h.tileBg[k]), kHubRound);
            const std::string letter = name.empty() ? "?" : std::string(1, static_cast<char>(std::toupper(static_cast<unsigned char>(name[0]))));
            const ImVec2 ls = ui::textSize(fonts().semibold, 15.0f, letter);
            ui::drawText(rdl, fonts().semibold, 15.0f, {IM_ROUND((ta.x + tb.x - ls.x) * 0.5f), IM_ROUND((ta.y + tb.y - ls.y) * 0.5f)},
                         col(h.tileText[k]), letter);
        }
        const float chipsX = a.x + 530.0f / 878.0f * w; // the mockup's column
        const float textX = tb.x + 12.0f, textW = chipsX - textX - 16.0f;
        if (renaming) {
            ImGui::SetCursorScreenPos({textX - 4.0f, a.y + 10.0f});
            if (m_hub.renameFocus) {
                ImGui::SetKeyboardFocusHere();
                m_hub.renameFocus = false;
            }
            ImGui::PushFont(fonts().medium, 15.5f);
            ImGui::PushStyleColor(ImGuiCol_FrameBg, raw(h.field));
            ImGui::PushStyleColor(ImGuiCol_Border, raw(h.accentLine));
            ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, kHubRound);
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {4.0f, 2.0f});
            ImGui::SetNextItemWidth(textW);
            const bool enter = ImGui::InputText("##rename", m_hub.renameBuffer, sizeof(m_hub.renameBuffer),
                                                ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
            const bool done = enter || ImGui::IsItemDeactivated();
            ImGui::PopStyleVar(3);
            ImGui::PopStyleColor(2);
            ImGui::PopFont();
            if (ImGui::IsKeyPressed(ImGuiKey_Escape)) m_hub.renaming.clear();
            else if (done) {
                hubRenameProject(r->path, m_hub.renameBuffer);
                m_hub.renaming.clear();
            }
        } else {
            ui::drawText(rdl, fonts().medium, 15.5f, {textX, a.y + 13.0f}, col(missing ? h.textMuted : h.textPrimary),
                         fitMiddle(fonts().medium, 15.5f, name, textW));
        }
        ui::drawText(rdl, fonts().path, 13.0f, {textX, a.y + 35.5f}, col(h.textSecondary),
                     fitMiddle(fonts().path, 13.0f, missing ? r->path.string() + "  (missing)" : r->path.string(), textW));
        if (hovered && !renaming && !menuOpen) hubTooltip(r->path.string());

        // Targets, then when it was opened, then ⋮.
        const float moreX = b.x - 9.0f - 30.0f;
        const std::string when = whenOpened(r->lastOpened);
        const float whenW = ui::textSize(fonts().regular, 14.5f, when).x;
        const float whenX = moreX - 12.0f - whenW;
        if (!missing) {
            const std::vector<std::string> targets =
                r->project->targets.empty() ? std::vector<std::string>{hostOs()} : r->project->targets;
            float cx = chipsX;
            rdl->PushClipRect({chipsX, a.y}, {whenX - 12.0f, b.y}, true);
            for (const std::string& t : targets) cx += hubChip(rdl, {cx, a.y + rowH * 0.5f - 10.0f}, t) + 8.0f;
            rdl->PopClipRect();
        }
        ui::drawText(rdl, fonts().regular, 14.5f, {whenX, IM_ROUND(a.y + rowH * 0.5f - 9.0f)}, col(h.textSecondary), when);
        const ImVec2 mp{moreX, a.y + rowH * 0.5f - 15.0f}, ms{30.0f, 30.0f};
        ImGui::SetCursorScreenPos(mp);
        const bool morePressed = ImGui::InvisibleButton("##more", ms);
        const bool moreHovered = ImGui::IsItemHovered();
        if (morePressed) {
            m_hub.selected = r->path;
            ImGui::OpenPopup("##rowMenu");
        }
        if (moreHovered || menuOpen) rdl->AddRectFilled(mp, {mp.x + ms.x, mp.y + ms.y}, col(moreHovered ? h.buttonHover : h.button), kHubRound);
        ui::drawIcon(rdl, icons::kEllipsisVertical, {mp.x + 15.0f, mp.y + 15.0f}, 15.0f,
                     col(moreHovered || menuOpen ? h.textPrimary : h.textSecondary));

        // The row's menu, right-aligned under ⋮ (the mockup's own colors and shortcuts).
        ImGui::SetNextWindowPos({mp.x + ms.x - 2.5f, mp.y + ms.y + 12.0f}, ImGuiCond_Appearing, {1.0f, 0.0f});
        ImGui::SetNextWindowSize({225.0f, 0.0f});
        ImGui::PushStyleColor(ImGuiCol_PopupBg, raw(h.menu));
        ImGui::PushStyleColor(ImGuiCol_Border, raw(h.menuBorder));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {7.0f, 5.0f});
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, kHubRound);
        ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 1.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0.0f, 0.0f});
        const float menuOpening = popupOpening("##rowMenu");
        AlphaScope menuFade(menuOpening);
        if (ImGui::BeginPopup("##rowMenu")) {
            if (hubMenuItem(icons::kFolder, "Open", Shortcut::Enter, nullptr, false, !missing)) open = r->path;
            if (hubMenuItem(icons::kPlay, "Run", Shortcut::Text, shortcutText("R").c_str(), false, !missing, true)) run = r->path;
            hubMenuSeparator();
            if (hubMenuItem(icons::kPencil, "Rename", Shortcut::None, nullptr, false, !missing)) {
                m_hub.renaming = r->path;
                std::snprintf(m_hub.renameBuffer, sizeof(m_hub.renameBuffer), "%s", name.c_str());
                m_hub.renameFocus = true;
            }
            if (hubMenuItem(icons::kCopy, "Duplicate", Shortcut::Text, shortcutText("D").c_str(), false, !missing))
                duplicate = r->path;
            if (hubMenuItem(icons::kFolder, revealLabel(), Shortcut::None, nullptr, false, !missing))
                m_platform->revealInFileManager(r->path.string());
            hubMenuSeparator();
            if (hubMenuItem(icons::kTrash, "Remove from list", Shortcut::None, nullptr, true, true)) remove = r->path;
            growFrom({ImGui::GetWindowPos().x + ImGui::GetWindowWidth(), ImGui::GetWindowPos().y}, menuOpening);
            ImGui::EndPopup();
        }
        ImGui::PopStyleVar(4);
        ImGui::PopStyleColor(2);
        ImGui::PopID();
        ry += rowH;
    }
    ImGui::SetCursorScreenPos({ro.x, ry});
    ImGui::Dummy({1.0f, 0.0f});
    ImGui::EndChild();

    // Keys for the chosen row (not while typing in a field).
    const fs::path chosen = m_hub.selected;
    if (!chosen.empty() && !ImGui::GetIO().WantTextInput && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId) &&
        !m_hub.newOpen && projectFolderOf(chosen) == chosen) {
        if (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter)) open = chosen;
        if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_R)) run = chosen;
        if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_D)) duplicate = chosen;
    }

    // The drop area: a project folder dropped anywhere on the Hub opens (hubFileDropped).
    const ImVec2 da{p.x, cq.y + gap}, db{p.x + w, cq.y + gap + dropH};
    if (db.y <= bottom + 16.0f) {
        dashedRect(dl, da, db, col(h.dropBorder), kHubRound);
        const char* text = "Drop a project folder here to open it";
        const ImVec2 ts = ui::textSize(fonts().regular, 14.5f, text);
        const float tx = IM_ROUND((da.x + db.x - ts.x + 30.0f) * 0.5f), ty = IM_ROUND((da.y + db.y - ts.y) * 0.5f);
        ui::drawIcon(dl, icons::kFolder, {tx - 15.0f, ty + ts.y * 0.5f}, 15.0f, col(h.textSecondary));
        ui::drawText(dl, fonts().regular, 14.5f, {tx, ty}, col(h.textSecondary), text);
    }

    if (remove) {
        m_recent.remove(*remove);
        if (m_hub.selected == *remove) m_hub.selected.clear();
        m_hub.rowsDirty = true;
    }
    if (duplicate) hubDuplicateProject(*duplicate);
    if (run) hubRunProject(*run);
    if (open) openProjectFromHub(*open);
}

void EditorApp::drawHubTemplates(const std::vector<HubTemplate>& templates, ImVec2 p, float w, float bottom) {
    const HubColors& h = hubColors();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    // Empty project first, as the mockup has it; the list keeps it last (New Project's default).
    std::vector<usize> order;
    for (usize i = 0; i < templates.size(); ++i)
        if (templates[i].source.empty()) order.push_back(i);
    for (usize i = 0; i < templates.size(); ++i)
        if (!templates[i].source.empty()) order.push_back(i);
    const std::string query = lower(m_hub.search);
    std::erase_if(order, [&](usize i) { return !query.empty() && lower(templates[i].name).find(query) == std::string::npos; });
    m_hub.templateSelected = std::clamp(m_hub.templateSelected, 0, static_cast<int>(templates.size()) - 1);

    const float footerH = 57.5f, gapX = 14.0f, gapY = 15.0f, cols = 3.0f;
    const float cardW = std::floor((w - gapX * (cols - 1.0f)) / cols), imgH = 110.0f, cardH = 182.0f;
    const float gridH = bottom - footerH - p.y - 8.0f;
    ImGui::SetCursorScreenPos(p);
    ImGui::BeginChild("##hubtemplates", {w + 8.0f, gridH}, ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground);
    ImDrawList* gdl = ImGui::GetWindowDrawList();
    const ImVec2 go = ImGui::GetCursorScreenPos();
    bool use = false;
    for (usize n = 0; n < order.size(); ++n) {
        const usize i = order[n];
        const HubTemplate& t = templates[i];
        const float in = itemIn(n);
        AlphaScope cardFade(in);
        const float rise = (1.0f - in) * kHubMotion.itemRise;
        const ImVec2 a{go.x + static_cast<float>(n % 3) * (cardW + gapX), go.y + static_cast<float>(n / 3) * (cardH + gapY) + rise};
        const ImVec2 b{a.x + cardW, a.y + cardH};
        ImGui::SetCursorScreenPos(a);
        ImGui::PushID(static_cast<int>(i));
        if (ImGui::InvisibleButton("##card", {cardW, cardH})) m_hub.templateSelected = static_cast<int>(i);
        if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) use = true;
        const float hover = hoverAmount(ImGui::IsItemHovered());
        ImGui::PopID();
        const bool chosen = m_hub.templateSelected == static_cast<int>(i);
        gdl->AddRectFilled(a, b, col(h.field), kHubRound);
        if (const HubState::Thumb* th = hubThumbnail(t.thumbnail)) {
            hubImage(gdl, th->texture, th->width, th->height, {a.x + 1.0f, a.y + 1.0f}, {b.x - 1.0f, a.y + imgH}, kHubRound,
                     ImDrawFlags_RoundTop);
        } else {
            gdl->AddRectFilled({a.x + 1.0f, a.y + 1.0f}, {b.x - 1.0f, a.y + imgH}, col(h.imageEmpty), kHubRound, ImDrawFlags_RoundTop);
            ui::drawIcon(gdl, icons::kPlus, {(a.x + b.x) * 0.5f, a.y + imgH * 0.5f}, 24.0f, col(h.textSecondary));
        }
        gdl->AddRect(a, b, chosen ? col(h.accentLine) : mix(h.fieldBorder, h.menuBorder, hover), kHubRound, chosen ? 1.5f : 1.0f);
        ui::drawText(gdl, fonts().semibold, 16.0f, {a.x + 15.0f, a.y + imgH + 11.0f}, col(h.textPrimary),
                     t.source.empty() ? "Empty project" : t.name);
        float cx = a.x + 15.0f;
        const std::vector<std::string> tags = t.source.empty() ? std::vector<std::string>{"2D / 3D"} : t.tags;
        for (const std::string& tag : tags) cx += hubChip(gdl, {cx, a.y + imgH + 36.0f}, tag, 22.0f) + 6.0f;
    }
    ImGui::SetCursorScreenPos({go.x, go.y + std::ceil(static_cast<float>(order.size()) / 3.0f) * (cardH + gapY)});
    ImGui::Dummy({1.0f, 0.0f});
    ImGui::EndChild();

    // Footer: what's chosen, and Use template.
    const float fy = bottom - footerH;
    dl->AddLine({p.x - kHubPad, fy + 0.5f}, {p.x + w + kHubPad, fy + 0.5f}, col(h.line));
    const HubTemplate& chosen = templates[static_cast<usize>(m_hub.templateSelected)];
    const std::string label = "Selected: " + (chosen.source.empty() ? std::string("Empty project") : chosen.name);
    const ImVec2 ls = ui::textSize(fonts().medium, 13.0f, label); // like the Projects status bar (D-308)
    ui::drawText(dl, fonts().medium, 13.0f, {p.x, IM_ROUND(fy + (footerH - ls.y) * 0.5f)}, col(h.textMuted), label);
    if (hubButton("##use", nullptr, "Use template", {p.x + w - 120.0f, IM_ROUND(fy + (footerH - kHubButtonH) * 0.5f)}, {120.0f, kHubButtonH}, true)) use = true;
    if (use) {
        m_hub.newOpen = true;
        m_hub.newTemplate = m_hub.templateSelected;
    }
}

int EditorApp::hubNewTemplateIndex(const std::vector<HubTemplate>& templates) const {
    const int last = static_cast<int>(templates.size()) - 1;
    return m_hub.newTemplate < 0 || m_hub.newTemplate > last ? last : m_hub.newTemplate;
}

namespace {

void hubLabel(ImVec2 p, const char* text) {
    ui::drawText(ImGui::GetWindowDrawList(), fonts().medium, 14.0f, p, col(hubColors().textSecondary), text);
}

// A text field in the Hub's colors.
bool hubField(const char* id, char* buffer, usize bufferSize, ImVec2 p, ImVec2 size, bool mono, bool focus = false,
              ImGuiInputTextFlags flags = 0, const char* hint = nullptr) {
    const HubColors& h = hubColors();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, {p.x + size.x, p.y + size.y}, col(h.field), kHubRound);
    ImGui::SetCursorScreenPos({p.x + kHubFieldInset, p.y});
    ImFont* f = mono ? fonts().path : fonts().regular; // mono fields hold paths
    const float fs = mono ? 13.0f : 14.0f;
    ImGui::PushFont(f, fs);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, 0);
    ImGui::PushStyleColor(ImGuiCol_Border, 0);
    ImGui::PushStyleColor(ImGuiCol_Text, raw(h.textPrimary));
    ImGui::PushStyleColor(ImGuiCol_TextSelectedBg, raw(h.selectedTint));
    ImGui::PushStyleColor(ImGuiCol_NavCursor, 0); // the field's own border shows focus
    ImGui::PushStyleColor(ImGuiCol_TextDisabled, raw(h.textFaint));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {0.0f, (size.y - ImGui::GetFontSize()) * 0.5f});
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
    ImGui::SetNextItemWidth(size.x - kHubFieldInset * 2.0f);
    if (focus) ImGui::SetKeyboardFocusHere();
    const bool r = hint ? ImGui::InputTextWithHint(id, hint, buffer, bufferSize, flags) : ImGui::InputText(id, buffer, bufferSize, flags);
    const float focused = focusAmount(ImGui::IsItemActive());
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(6);
    ImGui::PopFont();
    focusOutline(dl, p, size, kHubRound, focused);
    return r;
}

// The footer of a page: a line, Back and the page's button. 1: Back, 2: the button.
int hubFooter(ImVec2 o, float W, float H, const char* action, float actionW, bool enabled) {
    const HubColors& h = hubColors();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float fy = o.y + H - 66.0f;
    dl->AddLine({o.x, fy + 0.5f}, {o.x + W, fy + 0.5f}, col(h.line));
    const float by = IM_ROUND(fy + (66.0f - kHubButtonH) * 0.5f);
    const float ax = o.x + W - kHubPad - actionW;
    int r = 0;
    if (hubButton("##action", nullptr, action, {ax, by}, {actionW, kHubButtonH}, true, enabled)) r = 2;
    if (hubButton("##back", nullptr, "Back", {ax - 8.0f - 100.0f, by}, {100.0f, kHubButtonH}, false)) r = 1;
    return r;
}

} // namespace

// The New project page (docs/design/mockups/hub/new-project.png): name, location, 2D or 3D and Git at the left,
// the templates at the right (D-300).
void EditorApp::drawHubNewProject(const std::vector<HubTemplate>& templates) {
    const HubColors& h = hubColors();
    ImGuiViewport* vp = ImGui::GetMainViewport();
    const ImVec2 o{vp->Pos.x + m_hub.shift, vp->Pos.y}; // sliding in (D-304)
    const float W = vp->Size.x, H = vp->Size.y, top = o.y + metrics().topBarHeight;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (!m_hub.newName[0]) {
        std::snprintf(m_hub.newName, sizeof(m_hub.newName), "My Game");
        m_hub.newFocus = true;
    }
    if (!m_hub.newLocation[0]) {
        const fs::path folder = projectsFolder();
        const fs::path base = folder.empty() ? fs::current_path() : folder;
        std::snprintf(m_hub.newLocation, sizeof(m_hub.newLocation), "%s", homeShort(base).c_str());
    }
    bool close = false; // no header: Back in the footer and Escape leave (D-307)

    // Left: name, location, 2D or 3D (for the empty project) and Git. No scripting language: a project mixes any (D-311).
    const float lx = o.x + kHubPad, lw = 524.0f / 878.0f * (W - kHubPad * 2.0f);
    float y = top + 21.0f;
    hubLabel({lx, y}, "Project name");
    const bool enter = hubField("##name", m_hub.newName, sizeof(m_hub.newName), {lx, y + 22.0f}, {lw, kHubFieldH}, false,
                                m_hub.newFocus, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
    m_hub.newFocus = false;
    y += 64.0f;
    hubLabel({lx, y}, "Location");
    hubField("##location", m_hub.newLocation, sizeof(m_hub.newLocation), {lx, y + 22.0f}, {lw - 98.0f, kHubFieldH}, true);
    if (hubButton("##browse", nullptr, "Browse...", {lx + lw - 90.0f, y + 23.0f}, {90.0f, kHubButtonH}, false)) {
        const std::string start = expandHome(m_hub.newLocation).string();
        m_platform->showOpenFolderDialog(m_window.get(), start, [this](std::vector<std::string> paths) {
            if (!paths.empty()) std::snprintf(m_hub.newLocation, sizeof(m_hub.newLocation), "%s", homeShort(paths.front()).c_str());
        });
    }
    const fs::path location = expandHome(m_hub.newLocation);
    ui::drawText(dl, fonts().path, 13.0f, {lx, y + 58.0f}, col(h.textMuted),
                 fitMiddle(fonts().path, 13.0f, "Creates " + homeShort(location / m_hub.newName), lw));
    y += 92.0f;
    m_hub.newTemplate = hubNewTemplateIndex(templates);
    const HubTemplate& chosen = templates[static_cast<usize>(m_hub.newTemplate)];
    if (chosen.source.empty()) {
        hubLabel({lx, y}, "Start with");
        static constexpr const char* kDims[] = {"2D", "3D"};
        int dim = m_hub.newEmpty3D ? 1 : 0;
        ImGui::PushID("dims");
        hubChoices(kDims, 2, dim, {lx, y + 22.0f}, kHubFieldH);
        ImGui::PopID();
        m_hub.newEmpty3D = dim == 1;
        y += 64.0f;
    }
    // Version control: a Git repository, and its remote if there is one (D-308).
    hubLabel({lx, y}, "Version control");
    hubCheckbox("##git", "Initialize a Git repository", m_hub.newGit, {lx, y + 28.0f});
    if (m_hub.newGit) {
        y += 58.0f;
        hubLabel({lx, y}, "Remote repository (optional)");
        hubField("##remote", m_hub.newRemote, sizeof(m_hub.newRemote), {lx, y + 22.0f}, {lw, kHubFieldH}, true, false, 0,
                 "https://github.com/you/my-game.git");
    }
    if (!m_hub.newError.empty())
        ui::drawText(dl, fonts().regular, 14.0f, {lx, o.y + H - 66.0f - 30.0f}, col(h.danger), m_hub.newError);

    // Right: the templates, the empty project first.
    const float rx = lx + lw + 24.0f, rw = o.x + W - kHubPad - rx;
    hubLabel({rx, top + 21.0f}, "Template");
    std::vector<usize> order;
    for (usize i = 0; i < templates.size(); ++i)
        if (templates[i].source.empty()) order.push_back(i);
    for (usize i = 0; i < templates.size(); ++i)
        if (!templates[i].source.empty()) order.push_back(i);
    const float listTop = top + 45.0f, listBottom = o.y + H - 66.0f - 10.0f, rowH = 49.0f, gap = 7.0f;
    ImGui::SetCursorScreenPos({rx, listTop});
    ImGui::BeginChild("##newtemplates", {rw + 8.0f, listBottom - listTop}, ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground);
    ImDrawList* tdl = ImGui::GetWindowDrawList();
    const ImVec2 to = ImGui::GetCursorScreenPos();
    for (usize n = 0; n < order.size(); ++n) {
        const usize i = order[n];
        const HubTemplate& t = templates[i];
        const float in = itemIn(n);
        AlphaScope rowFade(in);
        const float rise = (1.0f - in) * kHubMotion.itemRise;
        const ImVec2 a{to.x, to.y + static_cast<float>(n) * (rowH + gap) + rise}, b{a.x + rw, a.y + rowH};
        ImGui::SetCursorScreenPos(a);
        ImGui::PushID(static_cast<int>(i));
        if (ImGui::InvisibleButton("##tmpl", {rw, rowH})) m_hub.newTemplate = static_cast<int>(i);
        const float hover = hoverAmount(ImGui::IsItemHovered());
        ImGui::PopID();
        const bool on = m_hub.newTemplate == static_cast<int>(i);
        tdl->AddRectFilled(a, b, on ? col(h.selectedTint) : mix(h.card, h.chip, hover), kHubRound);
        tdl->AddRect(a, b, col(on ? h.accentLine : h.cardBorder), kHubRound, on ? 1.5f : 1.0f);
        const ImVec2 ta{a.x + 7.0f, a.y + 6.5f}, tb{ta.x + 60.0f, ta.y + 36.0f};
        if (const HubState::Thumb* th = hubThumbnail(t.thumbnail)) {
            hubImage(tdl, th->texture, th->width, th->height, ta, tb, kHubRound, ImDrawFlags_RoundAll);
        } else {
            tdl->AddRectFilled(ta, tb, col(h.imageEmpty), kHubRound);
            ui::drawIcon(tdl, icons::kPlus, {(ta.x + tb.x) * 0.5f, (ta.y + tb.y) * 0.5f}, 15.0f, col(h.textSecondary));
        }
        const std::string name = t.source.empty() ? std::string("Empty project") : t.name;
        std::string meta = t.source.empty() ? std::string("2D / 3D") : std::string();
        for (const std::string& tag : t.tags)
            if (!t.source.empty()) meta += (meta.empty() ? "" : " · ") + tag;
        const ImVec2 ns = ui::textSize(fonts().semibold, 15.5f, name);
        ui::drawText(tdl, fonts().semibold, 15.5f, {tb.x + 13.0f, IM_ROUND((a.y + b.y - ns.y) * 0.5f)}, col(h.textPrimary), name);
        const ImVec2 ms = ui::textSize(fonts().regular, 13.5f, meta);
        ui::drawText(tdl, fonts().regular, 13.5f, {b.x - 11.0f - ms.x, IM_ROUND((a.y + b.y - ms.y) * 0.5f)}, col(h.textSecondary), meta);
    }
    ImGui::SetCursorScreenPos({to.x, to.y + static_cast<float>(order.size()) * (rowH + gap)});
    ImGui::Dummy({1.0f, 0.0f});
    ImGui::EndChild();

    const int footer = hubFooter(o, W, H, "Create & open", 120.0f, true);
    if (footer == 1 || (ImGui::IsKeyPressed(ImGuiKey_Escape) && !ImGui::GetIO().WantTextInput)) close = true;
    if (footer == 2 || enter) {
        m_hub.newError = createProject(templates[static_cast<usize>(m_hub.newTemplate)], m_hub.newEmpty3D, m_hub.newName,
                                       location, m_hub.newGit, m_hub.newRemote);
        if (m_hub.newError.empty()) close = true;
    }
    if (close) {
        m_hub.newOpen = false;
        m_hub.newError.clear();
        m_hub.newName[0] = 0; // the next New project starts from "My Game" again
        m_hub.newRemote[0] = 0;
    }
}

// The Open project page (docs/design/mockups/hub/open-project.png): a folder by drop, Browse or typing, checked for a
// project.ayana; and the projects in the projects folder and beside the recent ones (D-300).
void EditorApp::drawHubOpenProject() {
    const HubColors& h = hubColors();
    ImGuiViewport* vp = ImGui::GetMainViewport();
    const ImVec2 o{vp->Pos.x + m_hub.shift, vp->Pos.y}; // sliding in (D-304)
    const float W = vp->Size.x, H = vp->Size.y, top = o.y + metrics().topBarHeight;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (!m_hub.openScanned) { // once each time the page opens: folders one level down
        m_hub.openScanned = true;
        m_hub.openFound.clear();
        std::vector<fs::path> roots;
        if (const fs::path pf = projectsFolder(); !pf.empty()) roots.push_back(pf);
        for (const assets::RecentProjects::Entry& e : m_recent.entries()) roots.push_back(e.path.parent_path());
        std::vector<fs::path> seen;
        for (const fs::path& root : roots) {
            if (std::find(seen.begin(), seen.end(), root) != seen.end()) continue;
            seen.push_back(root);
            std::error_code ec;
            for (const fs::directory_entry& d : fs::directory_iterator(root, ec)) {
                if (m_hub.openFound.size() >= 50) break;
                if (!d.is_directory(ec) || !fs::exists(d.path() / "project.ayana", ec)) continue;
                const std::optional<assets::Project> p = assets::openProject(d.path());
                m_hub.openFound.push_back({p && !p->name.empty() ? p->name : d.path().filename().string(), d.path()});
            }
        }
    }
    bool close = false; // no header: Back in the footer and Escape leave (D-307)
    const float x = o.x + kHubPad, w = W - kHubPad * 2.0f;

    // The drop area, with Browse folders...
    const ImVec2 da{x, top + 20.0f}, db{x + w, top + 135.0f};
    dashedRect(dl, da, db, col(h.dropBorder), kHubRound);
    const float cx = (da.x + db.x) * 0.5f;
    ui::drawIcon(dl, icons::kFolderUp, {cx, da.y + 26.0f}, 17.0f, col(h.accentLine));
    const char* drop = "Drop a project folder here";
    const ImVec2 ds = ui::textSize(fonts().regular, 15.0f, drop);
    ui::drawText(dl, fonts().regular, 15.0f, {IM_ROUND(cx - ds.x * 0.5f), da.y + 47.0f}, col(h.textPrimary), drop);
    if (hubButton("##browsefolders", nullptr, "Browse folders...", {cx - 65.0f, da.y + 76.0f}, {130.0f, kHubButtonH}, false)) {
        const fs::path folder = projectsFolder();
        m_platform->showOpenFolderDialog(m_window.get(), folder.string(), [this](std::vector<std::string> paths) {
            if (!paths.empty()) std::snprintf(m_hub.openPath, sizeof(m_hub.openPath), "%s", homeShort(paths.front()).c_str());
        });
    }

    // The folder chosen (dropped, browsed or picked below), and whether it's a project.
    const bool enter = ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter);
    const fs::path folder = expandHome(m_hub.openPath);
    const fs::path project = m_hub.openPath[0] ? projectFolderOf(folder) : fs::path();
    float y = db.y + 14.0f;
    if (m_hub.openPath[0]) {
        const bool ok = !project.empty();
        const ImU32 c = col(ok ? h.ok : h.danger);
        dl->AddCircleFilled({x + 3.0f, y + 9.0f}, 3.0f, c);
        const std::string what = ok ? "Ayana project found: " : "No project.ayana in ";
        ui::drawText(dl, fonts().regular, 14.0f, {x + 12.0f, y}, c,
                     what + fitMiddle(fonts().regular, 14.0f, m_hub.openPath, w - 12.0f - ui::textSize(fonts().regular, 14.0f, what).x));
    }

    // Found in your project folders.
    y += 34.0f;
    if (!m_hub.openFound.empty()) {
        hubLabel({x, y}, "Found in your project folders");
        const float rowH = 40.0f, listTop = y + 24.0f;
        const float listH = std::min(rowH * static_cast<float>(m_hub.openFound.size()), o.y + H - 66.0f - 14.0f - listTop);
        dl->AddRectFilled({x, listTop}, {x + w, listTop + listH}, col(h.card), kHubRound);
        dl->AddRect({x, listTop}, {x + w, listTop + listH}, col(h.cardBorder), kHubRound);
        ImGui::SetCursorScreenPos({x + 1.0f, listTop + 1.0f});
        ImGui::BeginChild("##found", {w - 2.0f, listH - 2.0f}, ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground);
        ImDrawList* fdl = ImGui::GetWindowDrawList();
        const ImVec2 fo = ImGui::GetCursorScreenPos();
        const float fw = w - 2.0f;
        fs::path openNow; // double-clicked: opened once the list is done
        for (usize i = 0; i < m_hub.openFound.size(); ++i) {
            const HubState::Found& f = m_hub.openFound[i];
            const float in = itemIn(i);
            AlphaScope rowFade(in);
            const float rise = (1.0f - in) * kHubMotion.itemRise;
            const ImVec2 a{fo.x, fo.y + static_cast<float>(i) * rowH + rise}, b{a.x + fw, a.y + rowH};
            ImGui::SetCursorScreenPos(a);
            ImGui::PushID(static_cast<int>(i));
            if (ImGui::InvisibleButton("##found", {fw, rowH}))
                std::snprintf(m_hub.openPath, sizeof(m_hub.openPath), "%s", homeShort(f.path).c_str());
            const bool hovered = ImGui::IsItemHovered();
            if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) openNow = f.path;
            const bool on = !project.empty() && project == f.path;
            const float lit = hoverAmount(on || hovered);
            ImGui::PopID();
            if (lit > 0.0f) fdl->AddRectFilled(a, b, mix(h.card, h.rowSelected, lit));
            if (i > 0) fdl->AddLine({a.x, a.y + 0.5f}, {b.x, a.y + 0.5f}, col(h.cardBorder));
            ui::drawIcon(fdl, icons::kFolder, {a.x + 21.0f, a.y + rowH * 0.5f}, 14.0f, col(h.textSecondary));
            const ImVec2 ns = ui::textSize(fonts().medium, 15.0f, f.name);
            ui::drawText(fdl, fonts().medium, 15.0f, {a.x + 38.0f, IM_ROUND(a.y + (rowH - ns.y) * 0.5f)}, col(h.textPrimary), f.name);
            const std::string path = homeShort(f.path);
            const float px = a.x + 38.0f + ns.x + 10.0f;
            const ImVec2 ps = ui::textSize(fonts().path, 13.5f, path);
            ui::drawText(fdl, fonts().path, 13.5f, {px, IM_ROUND(a.y + (rowH - ps.y) * 0.5f)}, col(h.textSecondary),
                         fitMiddle(fonts().path, 13.5f, path, b.x - px - 12.0f));
        }
        ImGui::SetCursorScreenPos({fo.x, fo.y + static_cast<float>(m_hub.openFound.size()) * rowH});
        ImGui::Dummy({1.0f, 0.0f});
        ImGui::EndChild();
        if (!openNow.empty()) {
            m_hub.openOpen = false;
            openProjectFromHub(openNow);
            return;
        }
    }

    const int footer = hubFooter(o, W, H, "Open project", 120.0f, !project.empty());
    if (footer == 1 || (ImGui::IsKeyPressed(ImGuiKey_Escape) && !ImGui::GetIO().WantTextInput)) close = true;
    if ((footer == 2 || enter) && !project.empty()) {
        m_hub.openOpen = false;
        openProjectFromHub(project);
        return;
    }
    if (close) m_hub.openOpen = false;
}

// --debug-hub <folder>: New Project from each template, checked by reopening.
void EditorApp::debugHub(u64 frame) {
    const fs::path where = m_options.debugHubDir;
    const std::vector<HubTemplate> templates = hubTemplates();
    // A new project is open in the editor (the Hub closed) with its start scene loaded.
    auto report = [&](const std::string& error, std::string_view name, std::string_view scene, usize objects, bool camera2D) {
        const std::string got = std::format("project '{}', start scene '{}', {} objects, 2D camera {}, Hub shown {}",
                                            m_project ? m_project->name : std::string("none"),
                                            m_project ? m_project->startScene : std::string(), m_scene.size(),
                                            m_scene.hasCamera2D(), m_showHub);
        check(error.empty() && m_project && m_project->name == name && m_project->startScene == scene &&
                  m_scene.size() == objects && m_scene.hasCamera2D() == camera2D && !m_showHub,
              std::format("hub: New Project '{}' opens it ({}; '{}')", name, got, error));
    };
    const auto byName = [&](std::string_view name) -> const HubTemplate& {
        for (const HubTemplate& t : templates)
            if (t.name == name) return t;
        return templates.back();
    };
    switch (frame) {
    case 5:
        check(m_showHub && templates.size() == 6,
              std::format("hub: it starts in the Hub with the 6 templates (shown {}, {})", m_showHub, templates.size()));
        // New Project (the Hub's button, File > New Project) makes an empty project unless a template is chosen.
        check(templates[static_cast<usize>(hubNewTemplateIndex(templates))].name == "Empty Project" &&
                  templates[static_cast<usize>(hubNewTemplateIndex(templates))].source.empty(),
              std::format("hub: New Project starts with Empty Project selected (got '{}')",
                          templates[static_cast<usize>(hubNewTemplateIndex(templates))].name));
        break;
    case 6: report(createProject(templates.back(), false, "Empty 2D", where), "Empty 2D", "Scenes/Main.scene", 1, true); break;
    case 8:
        showHub();
        report(createProject(templates.back(), true, "Empty 3D", where), "Empty 3D", "Scenes/Main.scene", 2, false);
        break;
    case 10: {
        report(createProject(byName("3D Showcase"), false, "Showcase Copy", where), "Showcase Copy",
               "Scenes/Showcase3D.scene", 10, false);
        const std::string again = createProject(byName("3D Showcase"), false, "Showcase Copy", where);
        check(again == "A folder with that name already exists there", "hub: the same name twice is refused ('" + again + "')");
        break;
    }
    case 12: { // the C# platformer (D-063): the Sandbox with the PlatformerCS overlay
        report(createProject(byName("2D Platformer (C#)"), false, "Platformer CS", where), "Platformer CS",
               "Scenes/Main.scene", 35, true);
        if (!m_project) break;
        const fs::path scripts = m_project->root / "Assets" / "Scripts";
        usize csharp = 0;
        for (const scene::EntityId e : m_scene.all())
            if (const scene::Scripts* list = m_scene.get<scene::Scripts>(e))
                csharp += std::any_of(list->entries.begin(), list->entries.end(), [](const scene::ScriptEntry& entry) {
                    return entry.language == scene::ScriptLanguage::CSharp;
                });
        std::string classes;
        for (const auto& c : m_ctx.csharpClasses) classes += c.name + " ";
        check(!fs::exists(scripts / "player.lua") && fs::exists(scripts / "PlayerController.cs") && csharp > 0,
              std::format("hub: the C# template has C# scripts instead of Lua ({} objects with a C# Script)", csharp));
#if AYANA_HAS_DOTNET
        check(classes == "CoinPickup Goal Hud PlayerController Slime ",
              "hub: and they build when it opens [" + classes + "]");
#endif
        break;
    }
    case 14: { // New project with Git and a remote (D-308), where Git is installed
        if (m_platform->runProcess({"git", "--version"}) != 0) break;
        showHub();
        report(createProject(templates.back(), false, "With Git", where, true, " https://example.com/with-git.git "), "With Git",
               "Scenes/Main.scene", 1, true);
        std::ifstream config(where / "With Git" / ".git" / "config");
        const std::string text((std::istreambuf_iterator<char>(config)), std::istreambuf_iterator<char>());
        check(fs::exists(where / "With Git" / ".gitignore") && text.find("url = https://example.com/with-git.git") != std::string::npos,
              "hub: a project with Git has a repository, a .gitignore and origin");
        break;
    }
    case 16: endCheck(); break;
    default: break;
    }
}

} // namespace ayana::editor

