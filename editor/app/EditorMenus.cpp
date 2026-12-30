// The editor's application menus (content from mockup 04). One model drives
// the native macOS menu bar and the ImGui-drawn menus on other platforms.

#include "../panels/Panel.h"
#include "../panels/SceneGeometry.h"
#include "EditorApp.h"

#include "../panels/CodePanel.h"
#include "MenuModel.h"
#include "Fonts.h"
#include "Widgets.h"

#include <ayana/scene/ScriptList.h>
#include <ayana/core/Paths.h>
#include <ayana/core/Log.h>

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <set>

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
            item("New Project...", "Mod+Shift+N", [this] { confirmDiscard([this] { m_showHub = true; m_hub.newOpen = true; m_hub.newTemplate = -1; m_hub.rowsDirty = true; }); }),
            item("Open Project...", {}, [this] { openProjectDialog(); }),
            item("Project Hub", {}, [this] { showHub(); }),
            sep(), item("New Scene", "Mod+N", [this] { newScene(); }),
            item("Open Scene...", "Mod+O", [this] { openSceneDialog(); }),
            item("Save", "Mod+S", [this] {
                if (m_ctx.panelCommands.save) m_ctx.panelCommands.save(); // the file in the Code panel
                else saveScene();
            }, [this] { return !m_ctx.playing || m_ctx.panelCommands.save; }),
            item("Save As...", "Mod+Shift+S", [this] { saveSceneAs(); }, [this] { return !m_ctx.playing; }), sep(),
            item("Project Settings...", {}, [this] { m_projectUi.open = true; }, [this] { return m_project.has_value(); }),
            item("Build Game...", {}, [this] { m_buildUi.open = true; }, [this] { return m_project.has_value(); })};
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
    auto placeable = [this, editing] { return editing() && m_commands.canPlaceSelection(); };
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
                 item("Rename", "F2", [this] {
                     if (m_ctx.panelCommands.rename) m_ctx.panelCommands.rename();
                     else m_ctx.renameRequest = true;
                 }, [this, editing, withSelection] { return m_ctx.panelCommands.rename ? editing() : withSelection(); }),
                 item("Delete", "Del", [this] { deleteCommand(); },
                      [this, editing, withSelection] { return m_ctx.panelCommands.remove ? editing() : withSelection(); }),
                 sep(),
                 item("Select All", "Mod+A", [this] {
                     if (m_ctx.panelCommands.selectAll) m_ctx.panelCommands.selectAll();
                     else m_commands.selectAll();
                 }, [this, editing] { return editing() && (m_ctx.panelCommands.selectAll || !m_scene.all().empty()); }),
                 item("Deselect All", "Mod+Shift+A", [this] { m_commands.deselectAll(); }, withSelection),
                 item("Invert Selection", {}, [this] { m_commands.invertSelection(); }, [this] { return !m_scene.all().empty(); }),
                 item("Select Children", {}, [this] { m_commands.selectChildren(); }, withSelection), sep(),
                 item("Frame Selected", "F", [this] { frameSelected(); }, withSelection),
                 item("Move to View", "Mod+Alt+F", [this] { m_commands.moveToView(); }, placeable),
                 item("Align with View", {}, [this] { m_commands.alignWithView(); }, [this, placeable] { return placeable() && !m_ctx.is2D(); }), sep(),
                 item("Find in Scene...", "Mod+F", [this] { m_ctx.findRequest = true; }, editing),
                 item("Find in All Scripts...", "Mod+Alt+Shift+F", [this] {
                     showPanel("Code");
                     m_codePanel->openSearch();
                 }, [this] { return m_project.has_value(); }),
                 item("Search...", "Mod+K", [this] { openPalette(); })}));
    // Assets
    auto haveProject = [this] { return m_assets.isOpen(); };
    auto haveSelection = [this] { return m_assets.isOpen() && !m_ctx.selectedAsset.empty(); };
    menus.push_back(submenu(
        "Assets",
        {item("Import...", "Mod+I", [this] { m_ctx.assetOps.importFiles(m_ctx.currentAssetFolder); }, haveProject),
         item("Reimport", {}, [this] { m_ctx.assetOps.reimport(m_ctx.selectedAsset); }, haveSelection),
         item("Reimport All", {}, [this] { m_ctx.assetOps.reimport({}); }, haveProject), sep(),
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
         item(ui::revealLabel(), {},
              [this] { m_ctx.assetOps.reveal(m_ctx.selectedAsset.empty() ? m_ctx.currentAssetFolder : m_ctx.selectedAsset); },
              haveProject),
         sep(),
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
         submenu("3D View", viewSideItems()),
         submenu("Show", {item("Grid", {}, [this] { m_ctx.showGrid = !m_ctx.showGrid; }, {},
                               [this] { return m_ctx.showGrid; }),
                          item("Pixel Grid", {}, [this] { m_ctx.showPixelGrid = !m_ctx.showPixelGrid; }, {},
                               [this] { return m_ctx.showPixelGrid; }),
                          item("Rulers", {}, [this] { m_ctx.showRulers = !m_ctx.showRulers; }, {},
                               [this] { return m_ctx.showRulers; }),
                          item("All Colliders", {}, [this] { m_ctx.showColliders = !m_ctx.showColliders; }, {},
                               [this] { return m_ctx.showColliders; }),
                          item("Shadow Casters", {}, [this] { m_ctx.showShadowCasters = !m_ctx.showShadowCasters; }, {},
                               [this] { return m_ctx.showShadowCasters; }),
                          item("Colliders in Game View", {},
                               [this] { m_ctx.showGameColliders = !m_ctx.showGameColliders; }, {},
                               [this] { return m_ctx.showGameColliders; }),
                          submenu("Game View Seen With", seenAsItems()),
                          sep(),
                          item("Stats", {}, [this] { m_ctx.showStats = !m_ctx.showStats; }, {},
                               [this] { return m_ctx.showStats; }),
                          item("Cell Coordinates", {}, [this] { m_ctx.showCellCoords = !m_ctx.showCellCoords; }, {},
                               [this] { return m_ctx.showCellCoords; })}),
         item("Grid", "G", [this] { m_ctx.showGrid = !m_ctx.showGrid; }, notTyping(), [this] { return m_ctx.showGrid; }),
         item("Local Axes", "X", [this] { m_ctx.localAxes = !m_ctx.localAxes; }, [this] { return !m_ctx.is2D() && !m_ctx.playing && !ImGui::GetIO().WantTextInput; },
              [this] { return m_ctx.localAxes; }),
         submenu("Shading", {shadingItem("Lit", render::Shading::Lit), shadingItem("Unlit", render::Shading::Unlit), shadingItem("Wireframe", render::Shading::Wireframe)}),
         item("Snap Settings...", {}, [this] { openPreferences(2); }), sep(),
         submenu("Layout", layoutMenu()),
         item("Left Panels", "Mod+1", [this] { togglePanelArea(0); }, {}, [this] { return panelAreaVisible(0); }),
         item("Bottom Panels", "Mod+2", [this] { togglePanelArea(1); }, {}, [this] { return panelAreaVisible(1); }),
         item("Right Panels", "Mod+3", [this] { togglePanelArea(2); }, {}, [this] { return panelAreaVisible(2); }),
         item("Focus Mode", "Mod+Shift+F", [this] { toggleFocusMode(); }, {}, [this] { return m_focusMode; }),
         item("Fullscreen Panel", "Shift+Space", [this] { toggleFullscreenPanel(); }, notTyping(),
              [this] { return m_fullscreenRestore.has_value(); }), sep(),
         submenu("Theme", {item("Dark gray", {}, [this] { applyTheme(ThemeMode::DarkGray); }, {},
                                [] { return theme().mode == ThemeMode::DarkGray; }),
                           item("Light gray", {}, [this] { applyTheme(ThemeMode::LightGray); }, {},
                                [] { return theme().mode == ThemeMode::LightGray; })})}));
    // Run
    menus.push_back(submenu("Run", {item("Play", "Mod+P", [this] { m_ctx.playing ? stop() : play(); }, {},
                                         [this] { return m_ctx.playing; }),
                                    item("Pause", "Mod+Shift+P", [this] { togglePause(); },
                                         [this] { return m_ctx.playing; }, [this] { return m_ctx.paused; }),
                                    item("Step Frame", "Mod+Alt+P", [this] { stepFrame(); }),
                                    sep(), item("Play From Camera", {}, [this] { playFromCamera(); }, [this] { return !m_ctx.playing; }),
                                    submenu("Players", [&] {
                                        std::vector<MenuItem> n;
                                        for (int i = 1; i <= 4; ++i)
                                            n.push_back(item(std::to_string(i), {}, [this, i] { m_ctx.playWith = i; }, [this] { return !m_ctx.playing; },
                                                             [this, i] { return m_ctx.playWith == i; }));
                                        n.push_back(sep());
                                        n.push_back(item("Network...", {}, [this] { showPanel("Network"); }));
                                        return n;
                                    }()),
                                    sep(),
                                    item("Simulate Physics", {}, [this] { play(false); }, [this] { return !m_ctx.playing; }),
                                    item("Compile C# Scripts", {}, [this] { compileCSharp(true); },
                                         [this] { return !m_ctx.playing && projectHasCSharp(); }),
                                    item("Build C++ Module", {}, [this] { compileCpp(true); },
                                         [this] { return !m_ctx.playing && projectHasCpp(); }),
                                    item("Hot Reload Scripts", {}, [this] { m_scripts.reloadAll(); },
                                         [this] { return m_ctx.playing && !m_ctx.simulating; }),
                                    item("Clear Save Data", {}, [this] { clearSaveData(); },
                                         [this] { return m_project.has_value() && !m_ctx.playing; }),
                                    sep(),
                                    item("Attach Debugger", "F5", [this] { attachDebugger(); },
                                         [this] { return m_project.has_value(); }),
                                    item("Wait for Debugger", {}, [this] { m_ctx.waitForDebugger = !m_ctx.waitForDebugger; },
                                         {}, [this] { return m_ctx.waitForDebugger; })}));
    extensionMenus(menus);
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
                m_platform->openUrl("file://" + (resourceRoot(AYANA_SOURCE_DIR) / file).string());
            };
        };
        std::vector<MenuItem> help = {item("Documentation", "F1", doc("README.md")),
                                      item("Scripting API", {}, doc("docs/SCRIPTING.md")),
                                      item("First Steps", {}, [this] {
                                          m_ctx.firstSteps = 0;
                                          showPanel("Scene");
                                      }), sep(),
                                      item("Show Crash Reports", {}, [this] {
                                          const std::filesystem::path folder = std::filesystem::path(m_settingsDir) / "Crashes";
                                          std::error_code ec;
                                          if (std::filesystem::exists(folder, ec)) m_platform->revealInFileManager(folder.string());
                                          else log::info("There are no crash reports.");
                                      })};
        if (!mac) {
            help.push_back(sep());
            help.push_back(item("About Ayana", {}, [this] { showAbout(); }));
        }
        menus.push_back(submenu("Help", std::move(help)));
    }
    dropTakenKeys(menus);
    applyShortcuts(menus);
    return menus;
}

// The menu items that packages and the project add (D-407), under the names in their paths: in a menu that's there, or one of their own.
void EditorApp::extensionMenus(std::vector<MenuItem>& menus) {
    std::set<std::string, std::less<>> begun; // the editor's own menus that have a line above what's added
    for (const auto& x : m_extensions.all()) {
        Extensions::Extension* extension = x.get();
        for (usize i = 0; i < x->menus.size(); ++i) {
            const std::string& path = x->menus[i].path;
            std::vector<MenuItem>* in = &menus;
            usize from = 0;
            for (usize to = path.find('/'); to != std::string::npos; from = to + 1, to = path.find('/', from)) {
                const std::string name = path.substr(from, to - from);
                auto it = std::ranges::find_if(*in, [&](const MenuItem& m) { return m.label == name && !m.action; });
                if (it == in->end()) it = in->insert(in->end(), submenu(name, {}));
                else if (in == &menus && !begun.contains(name)) it->children.push_back(sep());
                if (in == &menus) begun.insert(name);
                in = &it->children;
            }
            in->push_back(item(path.substr(from), x->menus[i].keys, [this, extension, i] { m_extensions.runMenu(*extension, i); },
                               [this, extension, i] { return m_extensions.menuEnabled(*extension, i); }));
        }
    }
}

// Keys that a menu item before it has already: it's left without.
void EditorApp::dropTakenKeys(std::vector<MenuItem>& menus) {
    std::set<ImGuiKeyChord> taken;
    const std::function<void(MenuItem&)> walk = [&](MenuItem& m) {
        for (MenuItem& child : m.children) walk(child);
        if (m.shortcut.empty()) return;
        const ImGuiKeyChord keys = parseShortcut(m.shortcut);
        if (keys == ImGuiKey_None || !taken.insert(keys).second) {
            log::warn("{}: the keys {} aren't free, so it has none", m.label, m.shortcut);
            m.shortcut.clear();
        }
    };
    for (MenuItem& m : menus) walk(m);
}

// Gives each command the keys chosen in Preferences, and notes what they were (D-334).
void EditorApp::applyShortcuts(std::vector<MenuItem>& menus) {
    m_defaultKeys.clear();
    std::map<std::string, std::string, std::less<>> shown; // what the panels' own menus write -> what it is now
    const std::function<void(MenuItem&, const std::string&)> walk = [&](MenuItem& m, const std::string& path) {
        if (m.separator) return;
        for (MenuItem& child : m.children) walk(child, path + "/" + child.label);
        if (!m.children.empty() || !m.action) return;
        m_defaultKeys[path] = m.shortcut;
        const auto changed = m_prefs.shortcuts.find(path);
        if (changed != m_prefs.shortcuts.end()) {
            if (!m.shortcut.empty()) shown[m.shortcut] = changed->second;
            m.shortcut = changed->second;
            if (isTypingKey(m.shortcut)) // not while typing
                m.enabled = [was = m.enabled] { return !ImGui::GetIO().WantTextInput && (!was || was()); };
        }
        if (!m_prefsUi.capture.empty()) m.shortcut.clear(); // its keys are being chosen: none may run
    };
    for (MenuItem& top : menus) walk(top, top.label);
    for (usize i = 0; i < kToolShortcuts.size(); ++i) {
        const auto changed = m_prefs.shortcuts.find(kToolShortcuts[i].command);
        m_ctx.toolKeys[i] = changed == m_prefs.shortcuts.end() ? kToolShortcuts[i].keys : changed->second;
        m_defaultKeys[kToolShortcuts[i].command] = kToolShortcuts[i].keys;
        if (!m_prefsUi.capture.empty()) m_ctx.toolKeys[i].clear();
    }
    ui::setChangedShortcuts(std::move(shown));
}

// `keys` for a command, taken from the one that had them. "": none. Keys as they were at first aren't kept as a change.
void EditorApp::setShortcut(const std::string& command, const std::string& keys) {
    const auto set = [this](const std::string& c, const std::string& k) {
        if (const auto usual = m_defaultKeys.find(c); usual != m_defaultKeys.end() && usual->second == k) m_prefs.shortcuts.erase(c);
        else m_prefs.shortcuts[c] = k;
    };
    m_prefsUi.shortcutNote.clear();
    if (!keys.empty())
        for (const auto& [other, usual] : m_defaultKeys)
            if (other != command && parseShortcut(shortcutOf(other)) == parseShortcut(keys)) {
                set(other, {});
                m_prefsUi.shortcutNote = std::format("{} had these keys. It has none now.", other.substr(other.rfind('/') + 1));
            }
    set(command, keys);
    saveSettings();
    rebuildMenus();
}

std::string EditorApp::shortcutOf(const std::string& command) const {
    if (const auto changed = m_prefs.shortcuts.find(command); changed != m_prefs.shortcuts.end()) return changed->second;
    const auto usual = m_defaultKeys.find(command);
    return usual == m_defaultKeys.end() ? std::string() : usual->second;
}

void EditorApp::deleteCommand() {
    if (m_ctx.panelCommands.remove) return m_ctx.panelCommands.remove();
    // A tool with something of its own selected (the Edit Shape tool's polygon point) takes it first.
    if (!(m_ctx.deleteInTool && m_ctx.deleteInTool())) m_commands.deleteSelected();
}

std::vector<MenuItem> EditorApp::createMenuItems(bool asChild) {
    using C = EditorCommands::Create;
    auto make = [this, asChild](C what) {
        return [this, asChild, what] {
            m_commands.create(what, asChild ? m_ctx.selected : scene::kNoEntity);
        };
    };
    return {item(asChild ? "Empty Child" : "Empty Object", asChild ? "" : "Mod+Shift+E", make(C::Empty)),
            submenu("3D Object", {item("Plane", {}, make(C::Plane)), item("Cube", {}, make(C::Cube)), item("Sphere", {}, make(C::Sphere)),
                                  item("Capsule", {}, make(C::Capsule)), item("Cylinder", {}, make(C::Cylinder)), item("Cone", {}, make(C::Cone)),
                                  item("Rock", {}, make(C::Rock)), item("Terrain", {}, make(C::Terrain)), sep(),
                                  item("Water", {}, make(C::Water)), item("Fluid", {}, make(C::Fluid)), item("Cloth", {}, make(C::Cloth)),
                                  item("Hair", {}, make(C::Hair)), item("Decal", {}, make(C::Decal)), sep(),
                                  item("Physics Cube", {}, make(C::PhysicsCube)), item("Character", {}, make(C::Character)),
                                  item("Breakable Wall", {}, make(C::BreakableWall))}),
            submenu("2D Object", {item("Sprite", {}, make(C::Sprite)), item("Tilemap", {}, make(C::Tilemap)), item("Shape", {}, make(C::Shape2D)), item("Ground", {}, make(C::Ground2D)), sep(),
                                  item("Water 2D", {}, make(C::Water2D)), item("Haze 2D", {}, make(C::Haze2D)), item("Pixel World", {}, make(C::PixelWorld))}),
            submenu("Level", {item("Road", {}, make(C::Road)), item("Scatter", {}, make(C::Scatter)),
                              item("Navigation Mesh", {}, make(C::NavigationMesh)), item("World Streamer", {}, make(C::WorldStreamer))}),
            submenu("Light", {item("Directional Light", {}, make(C::DirectionalLight)), item("Point Light", {}, make(C::PointLight)),
                              item("Spot Light", {}, make(C::SpotLight)), item("2D Light", {}, make(C::Light2D)), sep(),
                              item("Global Illumination", {}, make(C::GlobalIllumination)), item("Reflection Probe", {}, make(C::ReflectionProbe)), item("Global Illumination 2D", {}, make(C::GlobalIllumination2D)), sep(),
                              item("Sky and Fog", {}, make(C::Environment)), item("Weather and Time", {}, make(C::Weather)), item("Post Processing", {}, make(C::PostProcessing))}),
            submenu("Effects", [this, asChild, make] {
                std::vector<MenuItem> effects{item("Particle Emitter 2D", {}, make(C::ParticleEmitter)), item("Particle Emitter 3D", {}, make(C::ParticleEmitter3D)), sep()};
                for (const ParticlePreset p : particlePresets())
                    effects.push_back(item(particlePresetName(p), {}, [this, asChild, p] {
                        m_commands.createEffect(p, asChild ? m_ctx.selected : scene::kNoEntity);
                    }));
                return effects;
            }()),
            item("Camera", {}, make(C::Camera)), item("Audio Source", {}, make(C::AudioSource)), item("Audio Zone", {}, make(C::AudioZone)),
            submenu("UI", {item("Canvas", {}, make(C::UiCanvas)), item("Panel", {}, make(C::UiPanel)),
                           item("Image", {}, make(C::UiImage)), item("Text", {}, make(C::UiText)),
                           item("Button", {}, make(C::UiButton)), item("Toggle", {}, make(C::UiToggle)),
                           item("Slider", {}, make(C::UiSlider)), item("Progress Bar", {}, make(C::UiProgressBar)),
                           item("Text Input", {}, make(C::UiTextInput)), item("Scroll View", {}, make(C::UiScrollView)),
                           item("Scrollbar", {}, make(C::UiScrollbar)), item("On-Screen Keyboard", {}, make(C::UiKeyboard)), sep(),
                           item("Row", {}, make(C::UiRow)), item("Column", {}, make(C::UiColumn)),
                           item("Grid", {}, make(C::UiGrid))}),
            sep(),
            submenu("Script", {item("C# Script", {}, [this] { createScriptForSelection(true); },
                                    [this] { return m_assets.isOpen() && !m_ctx.playing; }),
                               item("Lua Script", {},
                                    [this] {
                                        const std::string path = createScriptAsset("NewScript");
                                        if (m_scene.exists(m_ctx.selected) && !path.empty()) {
                                            m_commands.markEdit();
                                            scene::addScript(m_scene, m_ctx.selected, scene::ScriptLanguage::Lua, path);
                                        }
                                    }),
                               item("C++ Behaviour", {}, [this] { createScriptForSelection(false); },
                                    [this] { return m_project.has_value() && !m_ctx.playing; })})};
}

// View > Layout: the presets (Alt/Option + 1..7), the user's saved layouts, and layout commands.
std::vector<MenuItem> EditorApp::viewSideItems() {
    std::vector<MenuItem> out;
    for (int i = 0; i < 7; ++i) {
        if (i == 1) out.push_back(sep());
        const auto side = static_cast<SceneViewSide>(i);
        out.push_back(item(kSceneViewSides[i], {}, [this, side] {
            m_ctx.dimension = 0;
            setViewSide(side);
        }, {}, [this, side] { return !m_ctx.is2D() && m_ctx.viewSide == side; }));
    }
    return out;
}

std::vector<MenuItem> EditorApp::seenAsItems() { // D-382
    using enum scene::ColorVision;
    std::vector<MenuItem> out;
    for (const auto& [label, vision] : {std::pair{"Full Color Vision", Normal}, std::pair{"No Red Cones (Protanopia)", Protanopia},
                                        std::pair{"No Green Cones (Deuteranopia)", Deuteranopia}, std::pair{"No Blue Cones (Tritanopia)", Tritanopia}}) {
        out.push_back(item(label, {}, [this, v = vision] { m_ctx.seenAs = v; }, {}, [this, v = vision] { return m_ctx.seenAs == v; }));
        if (vision == Normal) out.push_back(sep());
    }
    return out;
}

MenuItem EditorApp::shadingItem(const char* label, render::Shading shading) {
    return item(label, {}, [this, shading] {
        if (m_ctx.is2D()) m_ctx.sceneLighting2D = shading == render::Shading::Lit;
        else m_ctx.shading3D = shading;
    }, [this, shading] { return shading != render::Shading::Wireframe || (!m_ctx.is2D() && m_device->info().wireframe); },
       [this, shading] { return m_ctx.is2D() ? m_ctx.sceneLighting2D == (shading == render::Shading::Lit) && shading != render::Shading::Wireframe : m_ctx.shading3D == shading; });
}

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
    items.push_back(item("Save Layout...", {}, [this] { m_openSaveLayout = true; }));
    items.push_back(item("Save Layout to File...", {}, [this] { saveLayoutToFile(); }));
    items.push_back(item("Load Layout from File...", {}, [this] { loadLayoutFromFile(); }));
    items.push_back(item("Reset Current Layout", {}, [this] { requestLayout(m_currentLayout); }));
    items.push_back(item("Manage Layouts...", {}, [this] { m_openManageLayouts = true; },
                         [this] { return !m_layoutStore.userLayouts().empty(); }));
    items.push_back(item("Reset All Layouts...", {}, [this] { m_resetAllLayouts = true; }));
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

constexpr float kFlatViewDistance = 500.0f; // how far back the camera of a flat view stands

void EditorApp::frameSelected() {
    if (!m_scene.exists(m_ctx.selected)) return;
    const math::vec3 target = math::transformPoint(m_scene.worldMatrix(m_ctx.selected), {0, 0, 0});
    if (m_ctx.is2D()) {
        m_camera2D.position = {target.x, target.y};
        return;
    }
    const std::optional<Bounds> bounds = selectionBounds(m_ctx);
    if (!bounds) return;
    // Far enough for a ball around all of it to fit the view's shorter side.
    const float aspect = m_ctx.viewportSize.y > 0.0f ? m_ctx.viewportSize.x / m_ctx.viewportSize.y : 1.0f;
    const float half = std::atan(std::tan(m_camera.fovY * 0.5f) * std::min(1.0f, aspect)), radius = std::max(bounds->radius(), 0.05f);
    m_viewDistance = radius / std::sin(half) * 1.1f;
    if (m_camera.orthoHeight > 0.0f) {
        m_camera.orthoHeight = 2.2f * radius / std::min(1.0f, aspect);
        m_camera.position = bounds->center() - m_camera.forward() * kFlatViewDistance;
        return;
    }
    m_camera.position = bounds->center() - m_camera.forward() * m_viewDistance;
}

// A flat view shows as much as the perspective did at the place that it turns around, and the other way round.
void EditorApp::setViewSide(SceneViewSide side) {
    if (side == m_ctx.viewSide) return;
    const float slope = std::tan(m_camera.fovY * 0.5f);
    const bool wasFlat = m_ctx.viewSide != SceneViewSide::Perspective;
    const math::vec3 ahead = m_camera.forward();
    const float depth = math::dot(orbitPivot() - m_camera.position, ahead);
    // The middle of the picture, as far away as what's selected; behind the camera, or with nothing, as far as what it last showed.
    const math::vec3 middle = m_camera.position + ahead * (depth > 0.1f ? depth : wasFlat ? kFlatViewDistance : m_viewDistance);
    const float distance = wasFlat ? m_camera.orthoHeight * 0.5f / slope : math::dot(middle - m_camera.position, ahead);
    m_ctx.viewSide = side;
    if (side == SceneViewSide::Perspective) {
        const math::vec3 angles = math::toEuler(m_camera.rotation);
        const bool steep = std::abs(ahead.y) > 0.999f; // straight up or down: a little less, so that it can be turned from there
        m_camera.turnTo(steep ? 0.0f : angles.y, steep ? std::copysign(math::kHalfPi - 0.01f, ahead.y) : angles.x);
        m_camera.orthoHeight = 0.0f;
        m_camera.farPlane = render::Camera{}.farPlane;
        m_camera.position = middle - m_camera.forward() * distance;
        m_viewDistance = distance;
        return;
    }
    constexpr float kQuarter = math::kHalfPi;
    const math::vec2 turns[] = {{}, {0, -kQuarter}, {0, kQuarter}, {0, 0}, {2.0f * kQuarter, 0}, {kQuarter, 0}, {-kQuarter, 0}}; // left, up
    const math::vec2 turn = turns[static_cast<int>(side)];
    m_camera.turnTo(turn.x, turn.y);
    m_camera.orthoHeight = 2.0f * slope * distance;
    m_camera.farPlane = kFlatViewDistance * 2.0f;
    m_camera.position = middle - m_camera.forward() * kFlatViewDistance;
}

math::vec3 EditorApp::orbitPivot() const {
    if (const std::optional<Bounds> b = selectionBounds(m_ctx)) return b->center();
    return m_camera.position + m_camera.forward() * (m_camera.orthoHeight > 0.0f ? kFlatViewDistance : m_viewDistance);
}

// --- ImGui fallback (platforms without a native menu bar) ------------------------------

namespace {

void drawItems(const std::vector<MenuItem>& items) {
    for (const MenuItem& m : items) {
        if (m.separator) {
            ui::menuSeparator();
            continue;
        }
        if (!m.children.empty()) {
            if (ui::beginMenu(m.label.c_str(), m.isEnabled())) {
                drawItems(m.children);
                ui::endMenu();
            }
            continue;
        }
        if (ui::menuItem(m.label.c_str(), m.shortcut.empty() ? nullptr : ("=" + m.shortcut).c_str(), m.isChecked(), m.isEnabled()) && m.action)
            m.action();
    }
}

void dispatch(const std::vector<MenuItem>& items) {
    for (const MenuItem& m : items) {
        if (!m.children.empty()) dispatch(m.children);
        if (m.separator || !m.action || m.shortcut.empty() || !m.isEnabled()) continue;
        const ImGuiKeyChord chord = parseShortcut(m.shortcut);
        if (chord != ImGuiKey_None && ImGui::IsKeyChordPressed(chord)) m.action();
    }
}

} // namespace

void drawMenuItems(const std::vector<MenuItem>& items) { drawItems(items); }

// The main menus inside Ayana's window (Windows / Linux): in the top bar's menu bar, or as submenus of the
// ☰ button's menu when the bar is too narrow (inPopup).
void EditorApp::drawImGuiMenus(bool inPopup) {
    for (const MenuItem& top : m_menus) {
        if (inPopup) {
            if (ui::beginMenu(top.label.c_str())) {
                drawItems(top.children);
                ui::endMenu();
            }
        } else if (ui::beginMenuBarMenu(top.label.c_str())) {
            drawItems(top.children);
            ui::endMenuBarMenu();
        }
    }
}

void EditorApp::dispatchMenuShortcuts() {
    if (m_nativeMenus) return; // the OS menu bar handles key equivalents
    dispatch(m_menus);
}

} // namespace ayana::editor
