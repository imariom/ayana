// The editor's application menus (content from mockup 04). One model drives
// the native macOS menu bar and the ImGui-drawn menus on other platforms.

#include "../panels/Panel.h"
#include "EditorApp.h"
#include "MenuModel.h"
#include "Fonts.h"
#include "Widgets.h"

#include <ayana/core/Log.h>

#include <imgui_internal.h>

#include <cmath>

namespace ayana::editor {

using platform::MenuItem;

namespace {

MenuItem item(std::string label, std::string shortcut = {}, std::function<void()> action = {},
              std::function<bool()> enabled = {}, std::function<bool()> checked = {}) {
    MenuItem m;
    m.label = std::move(label);
    m.shortcut = std::move(shortcut);
    m.action = std::move(action);
    m.enabled = std::move(enabled);
    m.checked = std::move(checked);
    return m;
}

// Placeholder for commands that arrive in a later milestone: shown, disabled.
MenuItem later(std::string label, std::string shortcut = {}) {
    return item(std::move(label), std::move(shortcut), {}, [] { return false; });
}

MenuItem submenu(std::string label, std::vector<MenuItem> children) {
    MenuItem m;
    m.label = std::move(label);
    m.children = std::move(children);
    return m;
}

MenuItem sep() { return MenuItem::separatorItem(); }

// Single-key shortcuts (no Mod/Ctrl/Alt) must not fire while typing in a field.
std::function<bool()> notTyping() {
    return [] { return !ImGui::GetIO().WantTextInput; };
}

} // namespace

std::vector<MenuItem> EditorApp::buildMenuModel() {
    const bool mac = m_nativeMenus;
    std::vector<MenuItem> menus;

    // File
    {
        std::vector<MenuItem> file = {
            item("New Project...", "Mod+Shift+N", [this] { confirmDiscard([this] { m_showHub = true; m_hub.newOpen = true; m_hub.rowsDirty = true; }); }),
            item("Open Project...", {}, [this] { openProjectDialog(); }),
            item("Project Hub", {}, [this] { showHub(); }),
            sep(), item("New Scene", "Mod+N", [this] { newScene(); }),
            item("Open Scene...", "Mod+O", [this] { openSceneDialog(); }),
            item("Save", "Mod+S", [this] { saveScene(); }, [this] { return !m_ctx.playing; }),
            item("Save As...", "Mod+Shift+S", [this] { saveSceneAs(); }, [this] { return !m_ctx.playing; }), sep(),
            item("Project Settings...", {}, [this] { m_openProjectSettings = true; }, [this] { return m_project.has_value(); })};
        if (!mac) {
            file.push_back(item("Preferences...", "Mod+,", [this] { openPreferences(); }));
            file.push_back(sep());
            file.push_back(item("Exit", "Alt+F4", [this] { requestQuit(); }));
        }
        menus.push_back(submenu("File", std::move(file)));
    }
    // Edit. Mod+Z/X/C/V/A stay with text fields while typing (enabled() is
    // false then, so the native menu lets the key through to ImGui).
    auto editing = [] { return !ImGui::GetIO().WantTextInput; };
    auto withSelection = [this, editing] { return editing() && m_commands.hasSelection(); };
    menus.push_back(submenu(
        "Edit", {item("Undo", "Mod+Z", [this] { m_commands.undo(); }, [this, editing] { return editing() && m_commands.canUndo(); }),
                 item("Redo", mac ? "Mod+Shift+Z" : "Mod+Y", [this] { m_commands.redo(); },
                      [this, editing] { return editing() && m_commands.canRedo(); }),
                 item("Undo History...", {}, [this] { showPanel("History"); }), sep(),
                 item("Cut", "Mod+X", [this] { m_commands.cutSelected(); }, withSelection),
                 item("Copy", "Mod+C", [this] { m_commands.copySelected(); }, withSelection),
                 item("Paste", "Mod+V", [this] { m_commands.paste(m_ctx.scene->parent(m_ctx.selected)); },
                      [this, editing] { return editing() && m_commands.canPaste(); }),
                 item("Duplicate", "Mod+D", [this] { m_commands.duplicateSelected(); }, withSelection),
                 item("Rename", "F2", [this] { m_ctx.renameRequest = true; }, withSelection),
                 item("Delete", "Del", [this] { m_commands.deleteSelected(); }, withSelection), sep(),
                 item("Select All", "Mod+A",
                      [this] {
                          const std::vector<scene::EntityId> all = m_scene.all();
                          m_ctx.setSelection(all, all.empty() ? scene::kNoEntity : all.back());
                      },
                      [this, editing] { return editing() && !ImGui::GetIO().WantTextInput && !m_scene.all().empty(); }),
                 item("Frame Selected", "F", [this] { frameSelected(); }, withSelection),
                 item("Find in Scene...", "Mod+F", [this] { m_ctx.findRequest = true; }, editing),
                 item("Search...", "Mod+K", [this] { openPalette(); })}));
    // Assets
    auto haveProject = [this] { return m_assets.isOpen(); };
    auto haveSelection = [this] { return m_assets.isOpen() && !m_ctx.selectedAsset.empty(); };
    menus.push_back(submenu(
        "Assets",
        {item("Import...", "Mod+I", [this] { m_ctx.assetOps.importFiles(m_ctx.currentAssetFolder); }, haveProject),
         item("Reimport", {}, [this] { m_ctx.assetOps.reimport(m_ctx.selectedAsset); }, haveSelection),
         item("Reimport All", {}, [this] { m_ctx.assetOps.reimport({}); }, haveProject), sep(),
         later("Create Material"),
         item("Create Prefab", {},
              [this] {
                  if (const std::string error = m_commands.createPrefab(m_ctx.selected); !error.empty())
                      log::error("Create Prefab: {}", error);
              },
              [this] { return m_assets.isOpen() && !m_ctx.playing && m_scene.exists(m_ctx.selected); }),
         item("Create Scene", {}, [this] { m_ctx.assetOps.newScene(m_ctx.currentAssetFolder); }, haveProject),
         item("Create Lua Script", {}, [this] { m_ctx.assetOps.newScript({}); }, haveProject),
         item("Create C# Script", {}, [this] { createCSharpScript("NewScript", m_ctx.currentAssetFolder); }, haveProject),
         item("Create C++ Behaviour", {}, [this] { createCppBehaviour("NewBehaviour"); }, haveProject),
         item("Open C# Project", {}, [this] { openCSharpProject(); }, [this] { return projectHasCSharp(); }),
         item("Show C++ Source", {}, [this] { if (m_project) m_platform->revealInFileManager((m_project->root / "Source").string()); },
              [this] { return projectHasCpp(); }), sep(),
         item(mac ? "Show in Finder" : "Show in Explorer", {},
              [this] { m_ctx.assetOps.reveal(m_ctx.selectedAsset.empty() ? m_ctx.currentAssetFolder : m_ctx.selectedAsset); },
              haveProject),
         later("Find References", "Shift+F12"), sep(),
         item("Refresh", "Mod+R", [this] { m_ctx.assetOps.refresh(); }, haveProject)}));
    // Create
    menus.push_back(submenu("Create", createMenuItems(false)));
    // View
    menus.push_back(submenu(
        "View",
        {item("Toggle 2D / 3D", "2",
              [this] {
                  m_ctx.dimension = 1 - m_ctx.dimension;
              },
              notTyping()),
         submenu("Shading Mode", {item("Lit", {}, [] {}, {}, [] { return true; }), later("Unlit"), later("Wireframe")}),
         submenu("Gizmos", {item("Grid", {}, [this] { m_ctx.showGrid = !m_ctx.showGrid; }, {},
                                 [this] { return m_ctx.showGrid; }),
                            item("Colliders", {}, [this] { m_ctx.showColliders = !m_ctx.showColliders; }, {},
                                 [this] { return m_ctx.showColliders; })}),
         item("Grid", "G", [this] { m_ctx.showGrid = !m_ctx.showGrid; }, notTyping(), [this] { return m_ctx.showGrid; }),
         item("Snap Settings...", {}, [this] { openPreferences(2); }), sep(),
         submenu("Layout", layoutMenu()),
         item("Left Panels", "Mod+1", [this] { togglePanelArea(0); }, {}, [this] { return panelAreaVisible(0); }),
         item("Bottom Panels", "Mod+2", [this] { togglePanelArea(1); }, {}, [this] { return panelAreaVisible(1); }),
         item("Right Panels", "Mod+3", [this] { togglePanelArea(2); }, {}, [this] { return panelAreaVisible(2); }),
         item("Focus Mode", "Mod+Shift+F", [this] { toggleFocusMode(); }, {}, [this] { return m_focusMode; }),
         item("Fullscreen Panel", "Shift+Space", [this] { toggleFullscreenPanel(); }, notTyping(),
              [this] { return m_fullscreenRestore.has_value(); }), sep(),
         submenu("Theme", {item("Dark", {}, [this] { applyTheme(ThemeMode::Dark); }, {},
                                [] { return theme().mode == ThemeMode::Dark; }),
                           item("Dark Gray", {}, [this] { applyTheme(ThemeMode::DarkGray); }, {},
                                [] { return theme().mode == ThemeMode::DarkGray; }),
                           item("Light", {}, [this] { applyTheme(ThemeMode::Light); }, {},
                                [] { return theme().mode == ThemeMode::Light; })})}));
    // Run
    menus.push_back(submenu("Run", {item("Play", "Mod+P", [this] { m_ctx.playing ? stop() : play(); }, {},
                                         [this] { return m_ctx.playing; }),
                                    item("Pause", "Mod+Shift+P", [this] { togglePause(); },
                                         [this] { return m_ctx.playing; }, [this] { return m_ctx.paused; }),
                                    item("Step Frame", "Mod+Alt+P", [this] { stepFrame(); }),
                                    sep(), item("Play From Camera", {}, [this] { playFromCamera(); }, [this] { return !m_ctx.playing; }),
                                    later("Play on Device"), sep(),
                                    item("Simulate Physics", {}, [this] { play(false); }, [this] { return !m_ctx.playing; }),
                                    item("Compile C# Scripts", {}, [this] { compileCSharp(true); },
                                         [this] { return !m_ctx.playing && projectHasCSharp(); }),
                                    item("Build C++ Module", {}, [this] { compileCpp(true); },
                                         [this] { return !m_ctx.playing && projectHasCpp(); }),
                                    item("Hot Reload Scripts", {}, [this] { m_scripts.reloadAll(); },
                                         [this] { return m_ctx.playing && !m_ctx.simulating; }),
                                    sep(),
                                    item("Attach Debugger", "F5", [this] { attachDebugger(); },
                                         [this] { return m_project.has_value(); }),
                                    item("Wait for Debugger", {}, [this] { m_ctx.waitForDebugger = !m_ctx.waitForDebugger; },
                                         {}, [this] { return m_ctx.waitForDebugger; })}));
    // Build
    menus.push_back(submenu("Build", {item("Build & Run", "Mod+B",
                                           [] { log::info("Build & Run arrives with the packaging pipeline (M5)"); }), later("Build Settings...", "Mod+Shift+B"),
                                      later("Cook Content"), sep(), later("Platform"), later("Package for Store..."), sep(),
                                      later("Clean Build Cache"), later("Open Build Folder")}));
    // Window: layouts + one toggle per panel
    {
        std::vector<MenuItem> window;
        for (auto& p : m_panels) {
            Panel* panel = p.get();
            window.push_back(item(panel->title(), {}, [panel] { panel->open = !panel->open; }, {},
                                  [panel] { return panel->open; }));
        }
        menus.push_back(submenu("Window", std::move(window)));
    }
    // Help
    {
        auto doc = [this](const char* file) {
            return [this, file] {
#ifdef AYANA_SOURCE_DIR
                m_platform->openUrl(std::string("file://") + AYANA_SOURCE_DIR + "/" + file);
#else
                (void)file;
#endif
            };
        };
        std::vector<MenuItem> help = {item("Documentation", "F1", doc("README.md")),
                                      item("Scripting API", {}, doc("docs/SCRIPTING.md")), later("Search Docs..."), sep(),
                                      later("What's New"), later("Sample Projects"), later("Report a Bug..."), sep(),
                                      later("Check for Updates")};
        if (!mac) help.push_back(item("About Ayana", {}, [this] { showAbout(); }));
        menus.push_back(submenu("Help", std::move(help)));
    }
    return menus;
}

void EditorApp::showAbout() {
    log::info("Ayana {} · MIT License · Dear ImGui {}", versionString(), ImGui::GetVersion());
}

std::vector<MenuItem> EditorApp::createMenuItems(bool asChild) {
    using C = EditorCommands::Create;
    auto make = [this, asChild](C what) {
        return [this, asChild, what] {
            m_commands.create(what, asChild ? m_ctx.selected : scene::kNoEntity);
        };
    };
    return {item("Empty Object", asChild ? "" : "Mod+Shift+E", make(C::Empty)),
            submenu("3D Object", {item("Cube", {}, make(C::Cube)), item("Sphere", {}, make(C::Sphere))}),
            submenu("2D Object", {item("Sprite", {}, make(C::Sprite)), item("Tilemap", {}, make(C::Tilemap))}),
            submenu("Light", {item("Directional Light", {}, make(C::DirectionalLight)), later("Point Light"),
                              later("Spot Light")}),
            item("Camera", {}, make(C::Camera)), item("Audio Source", {}, make(C::AudioSource)), later("Particle System"),
            submenu("UI", {later("Canvas")}), sep(),
            submenu("Script", {item("C# Script", {}, [this] { createScriptForSelection(true); },
                                    [this] { return m_assets.isOpen() && !m_ctx.playing; }),
                               item("Lua Script", {},
                                    [this] {
                                        const std::string path = createScriptAsset("NewScript");
                                        if (m_scene.exists(m_ctx.selected) && !path.empty()) {
                                            m_commands.markEdit();
                                            m_scene.set(m_ctx.selected, scene::LuaScript{path, true});
                                        }
                                    }),
                               item("C++ Behaviour", {}, [this] { createScriptForSelection(false); },
                                    [this] { return m_project.has_value() && !m_ctx.playing; }),
                               sep(), later("Shader (Slang)")})};
}

// View > Layout: the presets (Alt/Option + 1..5), the user's saved layouts, and layout commands.
std::vector<MenuItem> EditorApp::layoutMenu() {
    std::vector<MenuItem> items;
    int n = 1;
    for (const std::string& name : builtinLayoutNames()) {
        items.push_back(item(name, "Alt+" + std::to_string(n++), [this, name] { requestLayout(name); }, {},
                             [this, name] { return m_currentLayout == name; }));
    }
    const std::vector<std::string> user = m_layoutStore.userLayouts();
    if (!user.empty()) {
        items.push_back(sep());
        for (const std::string& name : user)
            items.push_back(item(name, {}, [this, name] { requestLayout(name); }, {},
                                 [this, name] { return m_currentLayout == name; }));
    }
    items.push_back(sep());
    items.push_back(item("Save Layout As...", {}, [this] { m_openSaveLayout = true; }));
    items.push_back(item("Reset Current Layout", {}, [this] { requestLayout(m_currentLayout); }));
    items.push_back(item("Manage Layouts...", {}, [this] { m_openManageLayouts = true; },
                         [this] { return !m_layoutStore.userLayouts().empty(); }));
    return items;
}

void EditorApp::rebuildMenus() {
    m_menus = buildMenuModel();
    if (m_nativeMenus) {
        platform::AppMenuInfo app;
        app.about = [this] { showAbout(); };
        app.preferences = [this] { openPreferences(); };
        m_platform->setNativeMenuBar(m_menus, app);
    }
}

void EditorApp::frameSelected() {
    if (!m_scene.exists(m_ctx.selected)) return;
    const math::vec3 target = math::transformPoint(m_scene.worldMatrix(m_ctx.selected), {0, 0, 0});
    if (m_ctx.is2D()) {
        m_camera2D.position = {target.x, target.y};
        return;
    }
    const float distance = 4.0f + math::length(m_scene.transform(m_ctx.selected).scale);
    m_camera.position = target - m_camera.forward() * distance;
}

// --- ImGui fallback (platforms without a native menu bar) ------------------------------

namespace {

std::string displayShortcut(const std::string& s) {
    std::string out = s;
    for (std::size_t pos = 0; (pos = out.find("Mod", pos)) != std::string::npos;) out.replace(pos, 3, "Ctrl");
    return out;
}

ImGuiKeyChord parseChord(const std::string& s) {
    if (s.empty()) return ImGuiKey_None;
    ImGuiKeyChord mods = 0;
    std::string key;
    std::size_t start = 0;
    while (true) {
        const std::size_t plus = s.find('+', start + 1);
        const std::string tok = s.substr(start, plus == std::string::npos ? std::string::npos : plus - start);
        if (plus == std::string::npos) {
            key = tok;
            break;
        }
        if (tok == "Mod" || tok == "Ctrl") mods |= ImGuiMod_Ctrl;
        else if (tok == "Alt") mods |= ImGuiMod_Alt;
        else if (tok == "Shift") mods |= ImGuiMod_Shift;
        start = plus + 1;
    }
    ImGuiKey k = ImGuiKey_None;
    if (key.size() == 1) {
        const char ch = key[0];
        if (ch >= 'A' && ch <= 'Z') k = static_cast<ImGuiKey>(ImGuiKey_A + (ch - 'A'));
        else if (ch >= 'a' && ch <= 'z') k = static_cast<ImGuiKey>(ImGuiKey_A + (ch - 'a'));
        else if (ch >= '0' && ch <= '9') k = static_cast<ImGuiKey>(ImGuiKey_0 + (ch - '0'));
        else if (ch == ',') k = ImGuiKey_Comma;
    } else if (key == "Del") k = ImGuiKey_Delete;
    else if (key == "Space") k = ImGuiKey_Space;
    else if (key == "Enter") k = ImGuiKey_Enter;
    else if (key.size() >= 2 && key[0] == 'F') {
        const int n = std::atoi(key.c_str() + 1);
        if (n >= 1 && n <= 12) k = static_cast<ImGuiKey>(ImGuiKey_F1 + (n - 1));
    }
    return k == ImGuiKey_None ? ImGuiKey_None : (mods | k);
}

void drawItems(const std::vector<MenuItem>& items);

bool beginStyledMenu(const char* label, bool enabled) {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {metrics().menuPadding, metrics().menuPadding});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {9.0f, metrics().menuRow - metrics().fontMenu});
    // Light theme's highlight is near-black (button.strong) and ImGui can't switch the
    // text to white on hover, so the fallback uses the neutral hover color there.
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, isDarkMode(theme().mode) ? colors().menuHighlight.u32()
                                                                                 : colors().bgHover.u32());
    ImGui::PushStyleColor(ImGuiCol_TextDisabled, colors().textMuted.u32());
    const bool open = ImGui::BeginMenu(label, enabled);
    if (!open) {
        ImGui::PopStyleColor(2);
        ImGui::PopStyleVar(2);
    }
    return open;
}

void endStyledMenu() {
    ImGui::EndMenu();
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(2);
}

void drawItems(const std::vector<MenuItem>& items) {
    for (const MenuItem& m : items) {
        if (m.separator) {
            ImGui::Separator();
            continue;
        }
        if (!m.children.empty()) {
            if (beginStyledMenu(m.label.c_str(), m.isEnabled())) {
                drawItems(m.children);
                endStyledMenu();
            }
            continue;
        }
        const std::string sc = displayShortcut(m.shortcut);
        if (ImGui::MenuItem(m.label.c_str(), sc.empty() ? nullptr : sc.c_str(), m.isChecked(), m.isEnabled()) && m.action)
            m.action();
    }
}

void dispatch(const std::vector<MenuItem>& items) {
    for (const MenuItem& m : items) {
        if (!m.children.empty()) dispatch(m.children);
        if (m.separator || !m.action || m.shortcut.empty() || !m.isEnabled()) continue;
        const ImGuiKeyChord chord = parseChord(m.shortcut);
        if (chord != ImGuiKey_None && ImGui::IsKeyChordPressed(chord)) m.action();
    }
}

} // namespace

void drawMenuItems(const std::vector<MenuItem>& items) { drawItems(items); }

void EditorApp::drawImGuiMenus() {
    for (const MenuItem& top : m_menus) {
        if (beginStyledMenu(top.label.c_str(), true)) {
            drawItems(top.children);
            endStyledMenu();
        }
    }
}

void EditorApp::dispatchMenuShortcuts() {
    if (m_nativeMenus) return; // the OS menu bar handles key equivalents
    dispatch(m_menus);
}

} // namespace ayana::editor
