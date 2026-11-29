#include "Fonts.h"

#include "Theme.h"

#include <imgui_internal.h>

#include <ayana/embedded/Inter-Medium.h>
#include <ayana/embedded/Inter-Regular.h>
#include <ayana/embedded/Inter-SemiBold.h>
#include <ayana/embedded/Inter-Bold.h>
#include <ayana/embedded/JetBrainsMono-Medium.h>
#include <ayana/embedded/JetBrainsMono-Regular.h>
#include <ayana/embedded/SpaceGrotesk-Bold.h>
#include <ayana/embedded/lucide.h>

#include <span>

namespace ayana::editor {

namespace {
Fonts g_fonts;

ImFont* addFont(std::span<const std::uint8_t> data, float size, const char* name) {
    ImFontConfig cfg;
    cfg.FontDataOwnedByAtlas = false; // data lives in the binary
    cfg.OversampleH = 2;
    cfg.OversampleV = 2;
    ImFormatString(cfg.Name, IM_ARRAYSIZE(cfg.Name), "%s", name);
    // ImGui only reads the buffer, but its API takes a non-const pointer.
    void* bytes = const_cast<std::uint8_t*>(data.data());
    return ImGui::GetIO().Fonts->AddFontFromMemoryTTF(bytes, static_cast<int>(data.size()), size, &cfg);
}
} // namespace

void loadFonts() {
    const ThemeMetrics& m = metrics();
    g_fonts.regular = addFont(embedded::Inter_RegularCode(), m.fontUi, "Inter Regular");
    g_fonts.medium = addFont(embedded::Inter_MediumCode(), m.fontUi, "Inter Medium");
    g_fonts.semibold = addFont(embedded::Inter_SemiBoldCode(), m.fontUi, "Inter SemiBold");
    g_fonts.bold = addFont(embedded::Inter_BoldCode(), m.fontUi, "Inter Bold");
    g_fonts.mono = addFont(embedded::JetBrainsMono_RegularCode(), m.fontMono, "JetBrains Mono");
    g_fonts.monoMedium = addFont(embedded::JetBrainsMono_MediumCode(), m.fontMono, "JetBrains Mono Medium");
    g_fonts.heading = addFont(embedded::SpaceGrotesk_BoldCode(), m.fontHeading, "Space Grotesk Bold");
    g_fonts.icons = addFont(embedded::lucideCode(), m.iconSize, "Lucide");
    ImGui::GetIO().FontDefault = g_fonts.regular;
}

const Fonts& fonts() { return g_fonts; }

} // namespace ayana::editor
