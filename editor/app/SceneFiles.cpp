// Scene files in the editor: New / Open / Save / Save As, the start scene,
// and the "Save changes?" prompt before anything that would drop edits.

#include "../panels/SceneGeometry.h"
#include "EditorApp.h"

#include "../panels/CodePanel.h"
#include "Widgets.h"

#include "ayana/assets/MapFile.h"
#include <ayana/core/Log.h>
#include <ayana/scene/SampleScenes.h>
#include <ayana/scene/SceneFile.h>

#include <filesystem>

namespace ayana::editor {

namespace fs = std::filesystem;

std::string EditorApp::sceneAssetPath() const {
    return m_assets.assetPath(m_scenePath);
}

void EditorApp::updateWindowTitle() {
    const std::string file = m_scenePath.empty() ? std::string("Untitled.scene") : fs::path(m_scenePath).filename().string();
    m_ctx.sceneFile = file;
    m_ctx.sceneDirty = m_commands.dirty();
    m_window->setTitle(m_ctx.projectName + " - " + file + (m_ctx.sceneDirty ? " *" : "") + " - Ayana Editor");
}

void EditorApp::setScene(scene::Scene scene, std::string absolutePath) {
    if (m_ctx.playing) stop();
    m_scene = std::move(scene);
    m_scenePath = std::move(absolutePath);
    m_ctx.selected = scene::kNoEntity;
    // Scatters and Roads written without what they place (a sample's generator) place it now (D-296): not an edit.
    if (m_ctx.scene == &m_scene && scene::anyStale(m_scene)) scene::generateStale(m_scene, editorGround(m_ctx));
    m_commands.clearHistory(); // also clean
    m_sceneJustOpened = true;
    if (m_consoleLua.initialized()) m_consoleLua.shutdown();
    m_extensions.sceneChanged();
    // The first camera sets the editor's 3D view; a 2D game camera opens the Scene view in 2D.
    m_scene.applyMainCamera(m_camera);
    m_camera.level(); // the Scene view is for building: upright, and in perspective
    m_camera.orthoHeight = 0.0f;
    m_ctx.dimension = m_scene.hasCamera2D() ? 1 : 0;
    for (const scene::EntityId e : m_scene.all())
        if (const scene::CameraComponent* cam = m_scene.get<scene::CameraComponent>(e);
            cam && cam->mode == scene::CameraComponent::Mode::Orthographic2D) {
            const math::mat4 w = m_scene.worldMatrix(e);
            m_camera2D.position = {w.cols[3].x, w.cols[3].y};
            break;
        }
    updateWindowTitle();
    releaseFreedMemory(); // what reading the file and the old scene used (polish 6.5)
}

void EditorApp::loadStartScene() {
    startStep("Opening the scene", 0.92f);
    // Debug scripts were written against the built-in demo scene.
    if (m_options.debugEdit || m_options.debugPaint || m_options.debugTerrain || m_options.debugPlay || m_options.debugTimeTravel) {
        setScene(scene::Scene::makeDefault(), {});
        return;
    }
    std::string asset = !m_options.scene.empty() ? m_options.scene : (m_project ? m_project->startScene : std::string());
    if (!asset.empty() && m_assets.isOpen()) {
        const fs::path path = m_assets.absolutePath(asset);
        std::string error;
        if (auto s = scene::loadSceneFile(path, &error, &m_assets, nullptr, &m_prefabs)) {
            setScene(std::move(*s), path.string());
            log::info("Opened {}", asset);
            return;
        }
        log::error("Can't open the start scene {}: {}", asset, error);
    }
    setScene(scene::Scene::makeDefault(), {});
}

void EditorApp::openScene(const std::string& absolutePath) {
    if (assets::madeElsewhere(absolutePath)) return openFile(absolutePath); // in LDtk or Tiled: it couldn't be saved here (D-376)
    confirmDiscard([this, absolutePath] {
        std::string error;
        auto s = scene::loadSceneFile(absolutePath, &error, m_assets.isOpen() ? &m_assets : nullptr, nullptr, &m_prefabs);
        if (!s) {
            log::error("Can't open {}: {}", absolutePath, error);
            return;
        }
        setScene(std::move(*s), absolutePath);
        log::info("Opened {}", sceneAssetPath().empty() ? absolutePath : sceneAssetPath());
        // A UI document opens in the UI Designer, its canvas selected (D-105).
        if (std::filesystem::path(absolutePath).extension() == ".ui") {
            if (!m_scene.roots().empty()) m_ctx.selectOnly(m_scene.roots().front());
            m_focusPanels = {"UiDesigner"};
            m_focusFrames = 2;
        }
    }, false);
}

void EditorApp::openSceneDialog() {
    const std::string dir = m_assets.isOpen() ? m_assets.absolutePath("Scenes").string() : std::string();
    m_platform->showOpenFileDialog(m_window.get(), {{"Ayana scene", "scene"}}, dir, false,
                                   [this](std::vector<std::string> paths) {
                                       if (!paths.empty()) openScene(paths.front());
                                   });
}

bool EditorApp::saveScene() {
    if (m_ctx.playing) {
        log::warn("Stop Play mode before saving (the scene is restored on Stop)");
        return false;
    }
    if (m_scenePath.empty()) {
        saveSceneAs();
        return false; // saved later, when the dialog answers
    }
    std::string error;
    if (!scene::saveSceneFile(m_scene, m_scenePath, &error, m_assets.isOpen() ? &m_assets : nullptr, &m_prefabs)) {
        log::error("Can't save {}: {}", m_scenePath, error);
        return false;
    }
    m_commands.setClean();
    updateWindowTitle();
    if (m_assets.isOpen()) m_assets.refresh();
    log::info("Saved {}", sceneAssetPath().empty() ? m_scenePath : sceneAssetPath());
    FirstSteps::done(m_ctx, FirstSteps::Save);
    return true;
}

void EditorApp::saveSceneAs() {
    if (m_ctx.playing) {
        log::warn("Stop Play mode before saving (the scene is restored on Stop)");
        return;
    }
    std::string location;
    if (!m_scenePath.empty()) location = m_scenePath;
    else if (m_assets.isOpen()) {
        std::error_code ec;
        fs::create_directories(m_assets.absolutePath("Scenes"), ec);
        location = (m_assets.absolutePath("Scenes") / (m_scene.name() + ".scene")).string();
    }
    m_platform->showSaveFileDialog(m_window.get(), {{"Ayana scene", "scene"}}, location, [this](std::vector<std::string> paths) {
        if (paths.empty()) return;
        fs::path path = paths.front();
        if (path.extension() != ".scene") path += ".scene";
        m_scenePath = path.string();
        saveScene();
    });
}

void EditorApp::newScene() {
    confirmDiscard([this] {
        scene::Scene s("Untitled");
        const scene::EntityId cam = s.create("Main Camera");
        s.set<scene::CameraComponent>(cam);
        s.transform(cam).position = {0.0f, 1.0f, 6.0f};
        const scene::EntityId sun = s.create("Directional Light");
        s.set<scene::Light>(sun);
        s.transform(sun).rotation =
            math::quat::fromEuler({math::radians(-50.0f), math::radians(30.0f), 0.0f});
        setScene(std::move(s), {});
        log::info("New scene");
    }, false);
}

void EditorApp::confirmDiscard(std::function<void()> action, bool files) {
    m_discardFiles = files && m_codePanel && !m_codePanel->unsaved().empty();
    if ((!m_commands.dirty() && !m_discardFiles) || m_options.maxFrames > 0 || m_checks.active()) { // scripted runs never block on a dialog
        action();
        return;
    }
    m_afterDiscard = std::move(action);
    m_openDiscardDialog = true;
}

void EditorApp::requestQuit() {
    confirmDiscard([this] { m_running = false; });
}

void EditorApp::drawSceneDialogs() {
    const ThemeMetrics& m = metrics();
    if (m_openDiscardDialog) {
        ImGui::OpenPopup("Unsaved Changes");
        m_openDiscardDialog = false;
    }
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {16.0f, 14.0f});
    ImGui::SetNextWindowSize({400.0f, 0.0f});
    if (ui::beginDialog("Unsaved Changes", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings, false)) {
        std::vector<std::string> names = m_discardFiles ? m_codePanel->unsaved() : std::vector<std::string>{};
        if (m_commands.dirty()) names.insert(names.begin(), m_ctx.sceneFile);
        std::string what;
        for (usize i = 0; i < names.size() && i < 5; ++i) what += (i == 0 ? "" : i + 1 == names.size() ? " and " : ", ") + names[i];
        if (names.size() > 5) what += std::format(" and {} more", names.size() - 5);
        ImGui::TextWrapped("Save changes to %s before continuing?", what.c_str());
        ImGui::Dummy({0, 8.0f});
        auto finish = [this](bool run) {
            std::function<void()> action = std::move(m_afterDiscard);
            m_afterDiscard = nullptr;
            ImGui::CloseCurrentPopup();
            if (run && action) action();
        };
        if (ui::secondaryButton("##dontsave", nullptr, "Don't Save", {100.0f, m.inputHeight})) {
            m_commands.setClean();
            finish(true);
        }
        ImGui::SameLine();
        if (ui::secondaryButton("##cancel", nullptr, "Cancel", {80.0f, m.inputHeight})) finish(false);
        ImGui::SameLine();
        if (ui::primaryButton("##save", nullptr, "Save", {80.0f, m.inputHeight})) {
            // Unsaved files ask for a location first; continue only once saved.
            if (m_discardFiles && !m_codePanel->saveAll(m_ctx)) finish(false);
            else if (!m_commands.dirty()) finish(true);
            else if (!m_scenePath.empty()) finish(saveScene());
            else {
                finish(false);
                saveSceneAs();
            }
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();
}

} // namespace ayana::editor
