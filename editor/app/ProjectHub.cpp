// The Project Hub (mockup 02, D-038), and opening / closing / creating projects.

#include "EditorApp.h"

#include <ayana/scene/Localization.h>
#include "EditorCommands.h"
#include "Fonts.h"
#include "Icons.h"
#include "Widgets.h"

#include <ayana/embedded/Inter-OFL.h>
#include <ayana/embedded/Inter-Regular.h>
#include <ayana/embedded/logo-mark.h>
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
#include <ctime>
#include <format>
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

std::string userName() {
    for (const char* var : {"USER", "USERNAME"})
        if (const char* v = std::getenv(var); v && *v) return v;
    return "You";
}

std::string initials(const std::string& name) {
    std::string out;
    bool start = true;
    for (const char ch : name) {
        if (ch == ' ' || ch == '.' || ch == '_' || ch == '-') {
            start = true;
            continue;
        }
        if (start && out.size() < 2) out += static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
        start = false;
    }
    if (out.size() == 1 && name.size() > 1) out += static_cast<char>(std::toupper(static_cast<unsigned char>(name[1])));
    return out.empty() ? std::string("?") : out;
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
    m_recoveryText.clear();
    m_cppModule.unload(); // the project's game code goes with it
    m_ctx.nativeClasses.clear();
    m_ctx.csharpClasses.clear();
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
    closeProject();
    m_project = std::move(project);
    if (!m_assets.open(m_project->assetsDir())) {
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
    m_materials.init(*m_device, m_assets);
    m_preloader.init(m_assets, m_jobs, &m_textures, &m_models, &m_materials);
    if (!m_audio.initialized() && m_audio.init()) {
        if (m_options.mute || m_options.maxFrames > 0) m_audio.setMasterVolume(0.0f);
        m_ctx.audio = &m_audio;
    }
    m_audio.setAssetRoot(m_project->assetsDir());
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
    compileCSharp(); // C# game code (D-057): built if it changed, loaded for the Inspector
    compileCpp();    // C++ gameplay module (D-060)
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
    if (!openProjectAt(dir)) {
        log::error("Can't open {}: not an Ayana project", dir.string());
        return;
    }
    loadStartScene();
    m_showHub = false;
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

std::string EditorApp::createProject(const HubTemplate& tmpl, bool empty3D, const std::string& name, const fs::path& location) {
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
    openProjectFromHub(dir);
    return {};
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

// --- Drawing ------------------------------------------------------------------------------

void EditorApp::drawHub() {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->Pos);
    ImGui::SetNextWindowSize(vp->Size);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, c.bgWindow.u32());
    ImGui::Begin("###Hub", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 o = vp->Pos;
    const float W = vp->Size.x, H = vp->Size.y;
    const float barH = m.topBarHeight;
    const float sideW = 248.0f;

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

    // --- Title strip: window controls and the drag area ---
    {
        std::vector<ImRect> controls;
        if (m_customChrome) drawWindowButtons({o.x + W, o.y}, controls);
        if (m_integratedTitle || m_customChrome) {
            std::vector<platform::RectF> rects;
            for (const ImRect& r : controls) rects.push_back({r.Min.x - o.x, r.Min.y - o.y, r.GetWidth(), r.GetHeight()});
            setTitleDragRegion({0.0f, 0.0f, W, barH}, rects);
        }
        dl->AddLine({o.x, o.y + barH - 0.5f}, {o.x + W, o.y + barH - 0.5f}, c.borderPanel.u32());
    }

    // --- Sidebar ---
    dl->AddLine({o.x + sideW - 0.5f, o.y + barH}, {o.x + sideW - 0.5f, o.y + H}, c.borderPanel.u32());
    {
        float y = o.y + barH + 28.0f;
        const float x = o.x + 24.0f;
        drawLogo(dl, {x, y - 7.0f}, 28.0f); // stands on the name's baseline
        ui::drawText(dl, fonts().heading, 24.0f, {x + 40.0f, y - 2.0f}, c.textPrimary.u32(), "Ayana");
        y += 64.0f;
        struct Nav {
            const char* icon;
            const char* label;
            int page; // -1: not a page
            const char* tip;
        };
        const Nav items[] = {{icons::kFolder, "Projects", 0, nullptr},
                             {icons::kLayoutGrid, "Templates", 1, nullptr},
                             {icons::kGraduationCap, "Learn", -1, "Opens the documentation"}};
        for (const Nav& n : items) {
            const ImVec2 p{o.x + 14.0f, y};
            const ImVec2 size{sideW - 28.0f, 38.0f};
            ImGui::SetCursorScreenPos(p);
            ImGui::PushID(n.label);
            const bool pressed = ImGui::InvisibleButton("##nav", size);
            const bool hovered = ImGui::IsItemHovered();
            const bool active = n.page >= 0 && static_cast<int>(m_hub.page) == n.page;
            if (active) dl->AddRectFilled(p, {p.x + size.x, p.y + size.y}, c.bgSelected.u32(), m.radiusButton);
            else if (hovered) dl->AddRectFilled(p, {p.x + size.x, p.y + size.y}, c.bgHover.u32(), m.radiusButton);
            const ImU32 col = active ? c.textOnSelected.u32() : c.textSecondary.u32();
            ui::drawIcon(dl, n.icon, {p.x + 22.0f, p.y + size.y * 0.5f}, 16.0f, col);
            ImFont* f = active ? fonts().semibold : fonts().regular;
            const ImVec2 ts = ui::textSize(f, 14.0f, n.label);
            ui::drawText(dl, f, 14.0f, {p.x + 44.0f, IM_ROUND(p.y + (size.y - ts.y) * 0.5f)},
                         active ? c.textOnSelected.u32() : c.textPrimary.u32(), n.label);
            if (hovered && n.tip) ImGui::SetTooltip("%s", n.tip);
            if (pressed) {
                if (n.page >= 0) m_hub.page = static_cast<HubState::Page>(n.page);
                else m_platform->openUrl("file://" + (resourceRoot(AYANA_SOURCE_DIR) / "docs").string());
            }
            ImGui::PopID();
            y += size.y + 4.0f;
        }
        if (m_project) { // a project is open behind the Hub: go back to it
            y += 12.0f;
            ImGui::SetCursorScreenPos({o.x + 14.0f, y});
            if (ui::secondaryButton("##back", icons::kArrowRight, "Back to " + m_project->name, {sideW - 28.0f, 34.0f})) {
                m_showHub = false;
                updateWindowTitle();
            }
        }

        // The local user.
        const float uy = o.y + H - 72.0f;
        dl->AddLine({o.x + 14.0f, uy}, {o.x + sideW - 14.0f, uy}, c.borderPanel.u32());
        const std::string user = userName();
        const ImVec2 ac{o.x + 38.0f, uy + 36.0f};
        dl->AddCircleFilled(ac, 18.0f, c.brand.u32());
        const std::string ini = initials(user);
        const ImVec2 is = ui::textSize(fonts().semibold, 13.0f, ini);
        ui::drawText(dl, fonts().semibold, 13.0f, {IM_ROUND(ac.x - is.x * 0.5f), IM_ROUND(ac.y - is.y * 0.5f)},
                     c.onAccent.u32(), ini);
        ui::drawText(dl, fonts().semibold, 13.5f, {ac.x + 28.0f, ac.y - 17.0f}, c.textPrimary.u32(), user);
        ui::drawText(dl, fonts().regular, 12.5f, {ac.x + 28.0f, ac.y + 1.0f}, c.textSecondary.u32(), "Local profile");
    }

    // --- Main area ---
    const float mx = o.x + sideW + 44.0f;
    const float mw = W - sideW - 88.0f;
    float y = o.y + barH + 36.0f;
    ImGui::SetCursorScreenPos({mx, y});
    ImGui::BeginChild("##hubmain", {mw + 44.0f, o.y + H - y}, ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground);
    ImDrawList* mdl = ImGui::GetWindowDrawList();
    const ImVec2 mo = ImGui::GetCursorScreenPos();
    float cy = mo.y;
    const bool projectsPage = m_hub.page == HubState::Page::Projects;
    ui::drawText(mdl, fonts().heading, 40.0f, {mo.x, cy}, c.textPrimary.u32(), projectsPage ? "Welcome back" : "Templates");
    ui::drawText(mdl, fonts().regular, 15.0f, {mo.x, cy + 54.0f}, c.textSecondary.u32(),
                 projectsPage ? "Start something new or pick up where you left off." : "Every template the engine ships with.");
    // Search, Open..., New Project (right aligned).
    {
        const float h = 40.0f;
        const float newW = 160.0f, openW = 110.0f, searchW = std::min(300.0f, mw - newW - openW - 420.0f);
        float x = mo.x + mw - newW;
        ImGui::SetCursorScreenPos({x, cy + 4.0f});
        if (ui::primaryButton("##newproject", icons::kPlus, "New Project", {newW, h})) {
            m_hub.newOpen = true;
            m_hub.newTemplate = -1; // New Project starts empty; a template is a card or a choice below
        }
        x -= openW + 12.0f;
        ImGui::SetCursorScreenPos({x, cy + 4.0f});
        if (ui::secondaryButton("##open", icons::kFolder, "Open...", {openW, h})) openProjectDialog();
        if (projectsPage && searchW > 140.0f) {
            x -= searchW + 12.0f;
            ImGui::SetCursorScreenPos({x, cy + 4.0f});
            ui::searchField("##hubsearch", m_hub.search, sizeof(m_hub.search), "Search projects", searchW, h);
        }
    }
    cy += 112.0f;

    // Template cards.
    const std::vector<HubTemplate> templates = hubTemplates();
    {
        ui::drawIcon(mdl, icons::kCuboid, {mo.x + 12.0f, cy + 12.0f}, 20.0f, c.textPrimary.u32());
        ui::drawText(mdl, fonts().heading, 22.0f, {mo.x + 34.0f, cy}, c.textPrimary.u32(), "Start from a template");
        if (projectsPage) {
            const char* all = "All templates";
            const ImVec2 ts = ui::textSize(fonts().semibold, 14.0f, all);
            const ImVec2 lp{mo.x + mw - ts.x - 20.0f, cy + 4.0f};
            ui::drawText(mdl, fonts().semibold, 14.0f, lp, c.accentText.u32(), all);
            ui::drawIcon(mdl, icons::kArrowRight, {lp.x + ts.x + 10.0f, lp.y + ts.y * 0.5f}, 14.0f, c.accentText.u32());
            ImGui::SetCursorScreenPos(lp);
            if (ImGui::InvisibleButton("##alltemplates", {ts.x + 20.0f, ts.y})) m_hub.page = HubState::Page::Templates;
            if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        }
        cy += 44.0f;
        const float gap = 22.0f;
        const float cardW = std::min(280.0f, (mw - gap * 4.0f) / 5.0f);
        const float imgH = cardW * 0.71f;
        const float cardH = imgH + 86.0f;
        float x = mo.x;
        for (usize i = 0; i < templates.size(); ++i) {
            const HubTemplate& t = templates[i];
            const ImVec2 p{x, cy}, q{x + cardW, cy + cardH};
            ImGui::SetCursorScreenPos(p);
            ImGui::PushID(static_cast<int>(i));
            if (ImGui::InvisibleButton("##template", {cardW, cardH})) {
                m_hub.newOpen = true;
                m_hub.newTemplate = static_cast<int>(i);
            }
            const bool hovered = ImGui::IsItemHovered();
            ImGui::PopID();
            mdl->AddRectFilled(p, q, c.bgRaised.u32(), m.radiusPanel);
            mdl->AddRect(p, q, hovered ? c.accent.u32() : c.borderPanel.u32(), m.radiusPanel, hovered ? 1.5f : 1.0f);
            if (const HubState::Thumb* th = hubThumbnail(t.thumbnail)) {
                // Fill the image area (cropped to its aspect).
                const float aspect = static_cast<float>(th->width) / static_cast<float>(std::max(1u, th->height));
                const float areaAspect = cardW / imgH;
                ImVec2 uv0{0, 0}, uv1{1, 1};
                if (aspect > areaAspect) {
                    const float f = areaAspect / aspect;
                    uv0.x = (1.0f - f) * 0.5f;
                    uv1.x = 1.0f - uv0.x;
                } else {
                    const float f = aspect / areaAspect;
                    uv0.y = (1.0f - f) * 0.5f;
                    uv1.y = 1.0f - uv0.y;
                }
                mdl->AddImageRounded(ui::texture(th->texture), {p.x + 1.0f, p.y + 1.0f}, {q.x - 1.0f, p.y + imgH}, uv0, uv1,
                                     IM_COL32_WHITE, m.radiusPanel, ImDrawFlags_RoundTop);
            } else {
                dashedRect(mdl, {p.x + 14.0f, p.y + 14.0f}, {q.x - 14.0f, p.y + imgH - 10.0f}, c.borderDashed.u32());
                ui::drawIcon(mdl, icons::kCuboid, {(p.x + q.x) * 0.5f, p.y + imgH * 0.5f}, 48.0f, c.textMuted.u32());
            }
            ui::drawText(mdl, fonts().semibold, 16.0f, {p.x + 16.0f, p.y + imgH + 18.0f}, c.textPrimary.u32(), t.name);
            float tx = p.x + 16.0f;
            for (const std::string& tag : t.tags) {
                const ImVec2 ts = ui::textSize(fonts().medium, 12.5f, tag);
                const ImVec2 a{tx, p.y + imgH + 48.0f}, b{tx + ts.x + 20.0f, p.y + imgH + 72.0f};
                mdl->AddRectFilled(a, b, c.bgBadge.u32(), 12.0f);
                ui::drawText(mdl, fonts().medium, 12.5f, {a.x + 10.0f, IM_ROUND(a.y + (24.0f - ts.y) * 0.5f)},
                             c.textSecondary.u32(), tag);
                tx = b.x + 8.0f;
            }
            x += cardW + gap;
        }
        cy += cardH + 52.0f;
    }

    // Recent projects.
    if (projectsPage) {
        ui::drawIcon(mdl, icons::kHistory, {mo.x + 12.0f, cy + 12.0f}, 20.0f, c.textPrimary.u32());
        ui::drawText(mdl, fonts().heading, 22.0f, {mo.x + 34.0f, cy}, c.textPrimary.u32(), "Recent projects");
        {
            const std::string sortLabel = m_hub.sortByName ? "Sorted by name" : "Sorted by last opened";
            const ImVec2 ts = ui::textSize(fonts().regular, 14.0f, sortLabel);
            const ImVec2 lp{mo.x + mw - ts.x - 22.0f, cy + 4.0f};
            ui::drawText(mdl, fonts().regular, 14.0f, lp, c.textSecondary.u32(), sortLabel);
            ui::drawIcon(mdl, icons::kChevronDown, {lp.x + ts.x + 12.0f, lp.y + ts.y * 0.5f}, 13.0f, c.textSecondary.u32());
            ImGui::SetCursorScreenPos(lp);
            if (ImGui::InvisibleButton("##sort", {ts.x + 22.0f, ts.y})) ImGui::OpenPopup("##sortMenu");
            if (ui::beginPopup("##sortMenu")) {
                if (ui::menuItem("Last opened", nullptr, !m_hub.sortByName)) m_hub.sortByName = false;
                if (ui::menuItem("Name", nullptr, m_hub.sortByName)) m_hub.sortByName = true;
                ui::endPopup();
            }
        }
        cy += 44.0f;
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
        const float headH = 46.0f, rowH = 82.0f;
        const float tableH = headH + rowH * static_cast<float>(std::max<usize>(rows.size(), 1));
        const ImVec2 tp{mo.x, cy}, tq{mo.x + mw, cy + tableH};
        mdl->AddRectFilled(tp, tq, c.bgRaised.u32(), m.radiusPanel);
        mdl->AddRect(tp, tq, c.borderPanel.u32(), m.radiusPanel);
        const float colTargets = mo.x + mw * 0.36f, colEngine = mo.x + mw * 0.64f, colOpened = mo.x + mw * 0.78f;
        for (const auto& [label, x] : {std::pair{"NAME", mo.x + 24.0f}, std::pair{"TARGETS", colTargets},
                                       std::pair{"ENGINE", colEngine}, std::pair{"OPENED", colOpened}})
            ui::drawText(mdl, fonts().medium, 12.5f, {x, cy + 15.0f}, c.textMuted.u32(), label);
        mdl->AddLine({tp.x, cy + headH}, {tq.x, cy + headH}, c.borderPanel.u32());
        float ry = cy + headH;
        if (rows.empty())
            ui::drawText(mdl, fonts().regular, 14.0f, {mo.x + 24.0f, ry + 30.0f}, c.textMuted.u32(),
                         m_hub.rows.empty() ? "No projects yet: create one from a template, or open a project folder."
                                            : "No project matches the search.");
        for (const HubState::Row* r : rows) {
            ImGui::PushID(r->path.string().c_str());
            const ImVec2 a{tp.x + 1.0f, ry}, b{tq.x - 1.0f, ry + rowH};
            ImGui::SetCursorScreenPos(a);
            const bool clicked = ImGui::InvisibleButton("##row", {b.x - a.x - 56.0f, rowH});
            const bool hovered = ImGui::IsItemHovered();
            if (hovered) {
                mdl->AddRectFilled(a, b, c.bgHover.u32(), m.radiusPanel);
                mdl->AddRect(a, b, c.accent.u32(), m.radiusPanel, 1.5f);
            }
            const bool missing = !r->project;
            const std::string name = missing ? r->path.filename().string() : r->project->name;
            // Thumbnail, or a tile with the first letter.
            const ImVec2 ta{mo.x + 24.0f, ry + 15.0f}, tb{ta.x + 72.0f, ry + rowH - 15.0f};
            if (const HubState::Thumb* th = missing ? nullptr : hubThumbnail(r->project->thumbnail())) {
                mdl->AddImageRounded(ui::texture(th->texture), ta, tb, {0.1f, 0.0f}, {0.9f, 1.0f}, IM_COL32_WHITE, m.radiusSmall);
            } else {
                mdl->AddRectFilled(ta, tb, c.bgBadge.u32(), m.radiusSmall);
                const std::string letter = name.empty() ? "?" : std::string(1, static_cast<char>(std::toupper(
                                                                                 static_cast<unsigned char>(name[0]))));
                const ImVec2 ls = ui::textSize(fonts().heading, 22.0f, letter);
                ui::drawText(mdl, fonts().heading, 22.0f, {IM_ROUND((ta.x + tb.x - ls.x) * 0.5f), IM_ROUND((ta.y + tb.y - ls.y) * 0.5f)},
                             c.textMuted.u32(), letter);
            }
            const float nameW = colTargets - (tb.x + 22.0f) - 16.0f;
            ui::drawText(mdl, fonts().semibold, 16.0f, {tb.x + 22.0f, ry + 18.0f}, missing ? c.textMuted.u32() : c.textPrimary.u32(),
                         fitMiddle(fonts().semibold, 16.0f, name, nameW));
            ui::drawText(mdl, fonts().mono, 13.0f, {tb.x + 22.0f, ry + 44.0f}, c.textMuted.u32(),
                         fitMiddle(fonts().mono, 13.0f, missing ? r->path.string() + "  (missing)" : r->path.string(), nameW));
            if (hovered) ImGui::SetTooltip("%s", r->path.string().c_str());
            // Targets.
            float tx = colTargets;
            if (!missing) {
                const std::vector<std::string> targets =
                    r->project->targets.empty() ? std::vector<std::string>{hostOs()} : r->project->targets;
                for (const std::string& t : targets) {
                    const ImVec2 ts = ui::textSize(fonts().medium, 13.0f, t);
                    const ImVec2 ca{tx, ry + rowH * 0.5f - 13.0f}, cb{tx + ts.x + 24.0f, ry + rowH * 0.5f + 13.0f};
                    if (cb.x > colEngine - 8.0f) break;
                    mdl->AddRectFilled(ca, cb, c.bgBadge.u32(), 13.0f);
                    ui::drawText(mdl, fonts().medium, 13.0f, {ca.x + 12.0f, IM_ROUND(ca.y + (26.0f - ts.y) * 0.5f)},
                                 c.textSecondary.u32(), t);
                    tx = cb.x + 8.0f;
                }
                // Engine version (older: "update").
                const std::string v = r->project->engineVersion.empty() ? "—" : r->project->engineVersion;
                const bool older = !r->project->engineVersion.empty() &&
                                   assets::compareVersions(r->project->engineVersion, versionString()) < 0;
                const ImVec2 vp2{colEngine, ry + rowH * 0.5f - 9.0f};
                ui::drawText(mdl, fonts().regular, 15.0f, vp2, older ? c.statusWarning.u32() : c.textPrimary.u32(), v);
                if (older) {
                    const float vw = ui::textSize(fonts().regular, 15.0f, v).x;
                    ui::drawText(mdl, fonts().semibold, 15.0f, {vp2.x + vw, vp2.y}, c.statusWarning.u32(), " · update");
                    if (hovered) ImGui::SetTooltip("Made with engine %s: opening it upgrades it to %s",
                                                   r->project->engineVersion.c_str(), versionString());
                }
            }
            ui::drawText(mdl, fonts().regular, 15.0f, {colOpened, ry + rowH * 0.5f - 9.0f}, c.textPrimary.u32(),
                         whenOpened(r->lastOpened));
            // ⋮ menu.
            ImGui::SetCursorScreenPos({b.x - 48.0f, ry + rowH * 0.5f - 16.0f});
            if (ui::iconButton("##more", icons::kEllipsisVertical, 32.0f, "More")) ImGui::OpenPopup("##rowMenu");
            const fs::path path = r->path;
            bool remove = false;
            if (ui::beginPopup("##rowMenu")) {
                if (ui::menuItem("Open", nullptr, false, !missing)) openProjectFromHub(path);
                if (ui::menuItem(
#if defined(__APPLE__)
                        "Show in Finder",
#else
                        "Show in File Manager",
#endif
                        nullptr, false, !missing))
                    m_platform->revealInFileManager(path.string());
                ui::menuSeparator();
                if (ui::menuItem("Remove from List")) remove = true;
                ui::endPopup();
            }
            if (clicked && !missing) openProjectFromHub(path);
            else if (clicked) log::warn("{} isn't there any more (moved or deleted?)", path.string());
            ImGui::PopID();
            if (remove) {
                m_recent.remove(path);
                m_hub.rowsDirty = true;
                break; // the list changed
            }
            if (!m_showHub) break; // a project was opened
            ry += rowH;
            if (r != rows.back()) mdl->AddLine({tp.x + 1.0f, ry}, {tq.x - 1.0f, ry}, c.borderPanel.u32());
        }
        cy += tableH + 40.0f;
    }
    ImGui::SetCursorScreenPos({mo.x, cy});
    ImGui::Dummy({1.0f, 1.0f});
    ImGui::EndChild();
    if (m_hub.newOpen) drawHubNewProject(templates);
    ImGui::End();
}

// The New Project dialog's template: the one chosen, or Empty Project (the last) when none is.
int EditorApp::hubNewTemplateIndex(const std::vector<HubTemplate>& templates) const {
    const int last = static_cast<int>(templates.size()) - 1;
    return m_hub.newTemplate < 0 || m_hub.newTemplate > last ? last : m_hub.newTemplate;
}

void EditorApp::drawHubNewProject(const std::vector<HubTemplate>& templates) {
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    if (!ImGui::IsPopupOpen("New Project")) {
        ImGui::OpenPopup("New Project");
        m_hub.newFocus = true;
        m_hub.newError.clear();
        if (!m_hub.newName[0]) std::snprintf(m_hub.newName, sizeof(m_hub.newName), "My Game");
        if (!m_hub.newLocation[0]) {
            const fs::path folder = projectsFolder();
            const fs::path base = folder.empty() ? fs::current_path() : folder;
            std::snprintf(m_hub.newLocation, sizeof(m_hub.newLocation), "%s", base.string().c_str());
        }
    }
    ImGui::SetNextWindowSize({560.0f, 0.0f});
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
    if (!ui::beginDialog("New Project", &m_hub.newOpen, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings))
        return;
    ui::text("Template", fonts().semibold, m.fontUi, c.textSecondary.u32());
    m_hub.newTemplate = hubNewTemplateIndex(templates);
    for (usize i = 0; i < templates.size(); ++i) { // one a line: a row of them doesn't fit the dialog
        const bool selected = m_hub.newTemplate == static_cast<int>(i);
        if (ImGui::RadioButton(templates[i].name.c_str(), selected)) m_hub.newTemplate = static_cast<int>(i);
    }
    const HubTemplate& t = templates[static_cast<usize>(m_hub.newTemplate)];
    if (t.source.empty()) {
        ImGui::TextDisabled("Start with");
        ImGui::SameLine();
        if (ImGui::RadioButton("2D", !m_hub.newEmpty3D)) m_hub.newEmpty3D = false;
        ImGui::SameLine();
        if (ImGui::RadioButton("3D", m_hub.newEmpty3D)) m_hub.newEmpty3D = true;
    }
    ImGui::Dummy({0, 6.0f});
    ui::text("Name", fonts().semibold, m.fontUi, c.textSecondary.u32());
    ImGui::SetNextItemWidth(-1.0f);
    if (m_hub.newFocus) {
        ImGui::SetKeyboardFocusHere();
        m_hub.newFocus = false;
    }
    const bool enter = ImGui::InputText("##name", m_hub.newName, sizeof(m_hub.newName), ImGuiInputTextFlags_EnterReturnsTrue);
    ui::text("Location", fonts().semibold, m.fontUi, c.textSecondary.u32());
    ImGui::SetNextItemWidth(-110.0f);
    ImGui::InputText("##location", m_hub.newLocation, sizeof(m_hub.newLocation));
    ImGui::SameLine();
    if (ImGui::Button("Browse...", {-1.0f, 0.0f}))
        m_platform->showOpenFolderDialog(m_window.get(), m_hub.newLocation, [this](std::vector<std::string> paths) {
            if (!paths.empty()) std::snprintf(m_hub.newLocation, sizeof(m_hub.newLocation), "%s", paths.front().c_str());
        });
    const std::string where = (fs::path(m_hub.newLocation) / m_hub.newName).string();
    ImGui::TextDisabled("Creates %s", where.c_str());
    if (!m_hub.newError.empty()) ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(c.statusError.u32()), "%s", m_hub.newError.c_str());
    ImGui::Dummy({0, 8.0f});
    const float bw = 120.0f;
    ImGui::SetCursorPosX(ImGui::GetWindowWidth() - 2.0f * bw - 28.0f);
    if (ui::secondaryButton("##cancel", nullptr, "Cancel", {bw, 32.0f}) || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
        m_hub.newOpen = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ui::primaryButton("##create", nullptr, "Create", {bw, 32.0f}) || enter) {
        m_hub.newError = createProject(t, m_hub.newEmpty3D, m_hub.newName, m_hub.newLocation);
        if (m_hub.newError.empty()) {
            m_hub.newOpen = false;
            ImGui::CloseCurrentPopup();
        }
    }
    ImGui::EndPopup();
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
    case 13: endCheck(); break;
    default: break;
    }
}

} // namespace ayana::editor

