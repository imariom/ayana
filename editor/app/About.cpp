// The About window (D-328): what this copy of Ayana is, and the licenses of what it's made with.
#include "EditorApp.h"

#include "Fonts.h"
#include "Icons.h"
#include "Theme.h"
#include "Widgets.h"

#include <ayana/core/Files.h>
#include <ayana/core/Paths.h>

#include <format>

namespace ayana::editor {
namespace {

#if defined(__APPLE__)
constexpr const char* kSystem = "macOS";
#elif defined(_WIN32)
constexpr const char* kSystem = "Windows";
#else
constexpr const char* kSystem = "Linux";
#endif

} // namespace

void EditorApp::showAbout() { m_about = {.open = true}; }

void EditorApp::drawAbout() {
    if (!m_about.open) return;
    const ScopedMetrics compact(compactMetrics());
    const ThemeColors& c = colors();
    const ThemeMetrics& m = metrics();
    ui::beginFloatingWindow("###About", {460.0f, 340.0f}, {460.0f, 340.0f});
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    if ((m_showHub || ImGui::IsWindowAppearing()) && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId)) ImGui::BringWindowToDisplayFront(window);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    bool close = ui::floatingTitle(m_about.licenses ? "Licenses" : "About Ayana");
    const ImVec2 o = window->Pos;
    const float W = window->Size.x, H = window->Size.y;
    constexpr float kPad = 24.0f, kButtons = 48.0f;

    if (m_about.licenses) {
        if (m_about.text.empty()) {
            const auto root = resourceRoot(AYANA_SOURCE_DIR);
            m_about.text = readTextFile(root / "LICENSE").value_or("") + "\n\n" + readTextFile(root / "THIRD_PARTY_NOTICES.md").value_or("");
        }
        ImGui::SetCursorScreenPos({o.x + kPad, o.y + 48.0f});
        ImGui::BeginChild("##licenses", {W - kPad - 8.0f, H - 48.0f - kButtons});
        ImGui::PushFont(fonts().mono, m.fontCaption);
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextUnformatted(m_about.text.data(), m_about.text.data() + m_about.text.size());
        ImGui::PopTextWrapPos();
        ImGui::PopFont();
        ImGui::EndChild();
    } else {
        drawWordmark(dl, {o.x + kPad - 2.0f, o.y + 60.0f}, 48.0f, 1.0f, false);
        ui::drawText(dl, fonts().regular, m.fontUi, {o.x + kPad, o.y + 114.0f}, c.textSecondary.u32(), "A 2D and 3D game engine");
        const rhi::DeviceInfo& gpu = m_device->info();
        const char* backend = gpu.backend == rhi::Backend::Metal ? "Metal" : "Vulkan";
        const std::pair<const char*, std::string> rows[] = {
            {"Version", versionString()}, {"System", kSystem}, {"Graphics", std::format("{} on {}", backend, gpu.adapterName)}, {"License", "MIT"}};
        float y = o.y + 152.0f;
        for (const auto& [label, value] : rows) {
            ui::drawText(dl, fonts().regular, m.fontUi, {o.x + kPad, y}, c.textMuted.u32(), label);
            ui::drawText(dl, fonts().regular, m.fontUi, {o.x + kPad + 80.0f, y}, c.textPrimary.u32(), value);
            y += 24.0f;
        }
        ui::drawText(dl, fonts().regular, m.fontCaption, {o.x + kPad, y + 8.0f}, c.textMuted.u32(), "Copyright (c) 2026 The Ayana Authors");
    }

    dl->AddLine({o.x + 1.0f, o.y + H - kButtons}, {o.x + W - 1.0f, o.y + H - kButtons}, c.borderPanel.u32());
    const float by = o.y + H - kButtons + (kButtons - m.fieldHeight) * 0.5f;
    ImGui::SetCursorScreenPos({o.x + kPad, by});
    if (ui::secondaryButton("##licensesButton", nullptr, m_about.licenses ? "Back" : "Licenses", {96.0f, m.fieldHeight})) m_about.licenses = !m_about.licenses;
    ui::debugRect("about.licenses");
    if (!m_about.licenses) { // for a bug report
        ImGui::SetCursorScreenPos({o.x + kPad + 104.0f, by});
        if (ui::secondaryButton("##copyVersion", icons::kCopy, "Copy Details", {124.0f, m.fieldHeight})) {
            const rhi::DeviceInfo& gpu = m_device->info();
            ImGui::SetClipboardText(std::format("Ayana {}\n{}\n{} on {}\n", versionString(), kSystem,
                                                gpu.backend == rhi::Backend::Metal ? "Metal" : "Vulkan", gpu.adapterName).c_str());
        }
        ui::debugRect("about.copy");
    }
    ImGui::SetCursorScreenPos({o.x + W - kPad - 80.0f, by});
    if (ui::primaryButton("##aboutDone", nullptr, "Close", {80.0f, m.fieldHeight})) close = true;
    ui::debugRect("about.close");
    ImGui::End();
    if (close) m_about = {};
}

} // namespace ayana::editor
