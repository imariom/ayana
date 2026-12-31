// Starting up and opening a project: the steps, how long each takes, and the picture that shows them (D-434, D-436).
#include "EditorApp.h"

#include "Theme.h"

#include <ayana/core/FrameStats.h>
#include <ayana/core/Log.h>

#include <imgui.h>

#include <algorithm>
#include <format>
#include <thread>

namespace ayana::editor {

namespace {
double since(std::chrono::steady_clock::time_point t) { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count(); }
} // namespace

// It takes long already, and there's much left: a splash that comes for the end of it would only flash by.
bool EditorApp::splashNeeded() const {
    const Startup& s = m_startup;
    if (!s.allowed || m_options.splash) return s.allowed;
    if (since(s.began) <= kSplashAfter * 1000.0) return false;
    // While files load, how many are left says little: one large model can take longer than all the others.
    return s.loading ? since(s.stepBegan) > kSplashAfter * 500.0 : s.progress <= 0.7f;
}

// The next step begins, and so the one before it has ended. `progress`: how much of the start is behind it.
void EditorApp::startStep(std::string step, float progress) {
    Startup& s = m_startup;
    if (s.done) return;
    if (!s.step.empty()) s.times.emplace_back(s.step, since(s.stepBegan));
    s.stepBegan = Startup::Clock::now();
    s.step = std::move(step);
    s.progress = progress;
    if (s.pictures > 0 || splashNeeded()) drawStartup();
}

void EditorApp::startProgress(float progress) {
    Startup& s = m_startup;
    if (s.done || !s.allowed) return;
    s.progress = std::max(s.progress, std::min(progress, 1.0f));
    if (s.pictures == 0 ? !splashNeeded() : since(s.drawn) < 40.0) return; // drawing takes time from the work
    drawStartup();
}

// A frame with nothing but the splash, in the middle of init(). The system hears from the window, which stays alive.
void EditorApp::drawStartup() {
    Startup& s = m_startup;
    if (!m_imgui) return; // there's no window yet
    ++s.pictures;
    std::vector<platform::Event> events;
    if (!m_platform->pollEvents(events)) s.quit = true;
    for (platform::Event& e : events) {
        using enum platform::EventType;
        if (e.type == WindowCloseRequested) s.quit = true;
        // What's pressed now isn't meant for the editor that comes; what's let go of, it has to know.
        else if (e.type != Quit && e.type != KeyDown && e.type != MouseButtonDown && e.type != MouseWheel && e.type != GamepadButtonDown && e.type != TextInput && e.type != FileDropped)
            m_heldEvents.push_back(std::move(e));
    }
    syncHubWindow();
    i32 w = 0, h = 0;
    m_window->sizeInPixels(w, h);
    if (w <= 0 || h <= 0) return;
    m_swapchain->resize(static_cast<u32>(w), static_cast<u32>(h));
    m_imgui->newFrame();
    ImGui::NewFrame();
    drawSplash();
    ImGui::Render();
    m_imgui->updateWindows();
    m_device->beginFrame();
    rhi::CommandList* cmd = m_device->beginCommandList();
    m_imgui->prepare(*cmd, ImGui::GetDrawData());
    const rhi::TextureHandle picture = m_swapchain->acquireNextImage();
    const bool shot = picture && !m_options.splashPath.empty() && s.progress >= (s.opening ? 0.2f : 0.5f);
    if (picture) {
        const ImVec4 bg = colors().bgWindow.vec4();
        const rhi::ColorAttachment color{picture, rhi::LoadOp::Clear, rhi::StoreOp::Store, {bg.x, bg.y, bg.z, 1.0f}};
        cmd->beginRenderPass({.colors = {&color, 1}, .depth = {}, .debugName = "Splash"});
        m_imgui->render(*cmd, ImGui::GetDrawData());
        cmd->endRenderPass();
        if (shot) m_screenshot.record(*m_device, *cmd, picture);
        const rhi::TextureBarrier p[] = {{picture, rhi::ResourceState::RenderTarget, rhi::ResourceState::Present}};
        cmd->barrier(p);
        m_device->submit(cmd, {.present = m_swapchain.get()});
    } else {
        m_device->submit(cmd);
    }
    m_device->endFrame();
    if (shot) {
        m_device->waitIdle();
        if (!m_screenshot.writePng(*m_device, m_options.splashPath)) log::error("Couldn't write {}", m_options.splashPath);
        m_options.splashPath.clear();
    }
    s.drawn = Startup::Clock::now();
}

// The pictures and models of the scene that opens, on all cores, so that the editor comes with it complete.
void EditorApp::loadSceneAssets() {
    Startup& s = m_startup;
    if (!s.allowed || s.done || !m_assets.isOpen() || m_scenePath.empty()) return;
    using namespace std::chrono_literals;
    const std::string scene = m_assets.assetPath(m_scenePath);
    std::string error;
    if (!m_preloader.start(scene, error, &m_scene)) return;
    const auto began = Startup::Clock::now();
    const float from = s.from + (1.0f - s.from) * 0.2f, to = 0.95f;
    s.loading = true; // most are quick: nothing should flash by
    startStep("Loading pictures and models", from);
    // One that takes very long doesn't keep the editor away: it comes when it's ready, as in a game.
    while (!s.quit && Startup::Clock::now() - began < 15s) {
        m_preloader.update();
        const float done = m_preloader.progress(scene);
        startProgress(from + (to - from) * done);
        if (done >= 1.0f) break;
        std::this_thread::sleep_for(1ms);
    }
    s.loading = false;
}

// The first real frame has been shown. One line in the log says where the time went.
void EditorApp::endStartup() {
    Startup& s = m_startup;
    if (s.done) return;
    if (!s.step.empty()) s.times.emplace_back(s.step, since(s.stepBegan));
    s.done = true;
    const double all = since(s.began), process = processAgeMs();
    std::string steps;
    for (const auto& [name, ms] : s.times) steps += std::format("{}{} {:.0f}", steps.empty() ? "" : ", ", name, ms);
    const std::string pictures = s.pictures > 0 ? std::format("; the splash was drawn {} times", s.pictures) : "";
    if (s.opening && s.times.empty()) return; // it wasn't a project
    if (s.opening) log::info("The project opened in {:.0f} ms: {}{}", all, steps, pictures);
    else log::info("Started in {:.0f} ms{}: {}{}", std::max(all, process), process > all ? std::format(" ({:.0f} before Ayana's own code)", process - all) : "", steps, pictures);
    if (s.quit) requestQuit();
}

} // namespace ayana::editor
