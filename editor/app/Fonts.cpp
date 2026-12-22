#include "Fonts.h"

#include "Theme.h"

#include <imgui_internal.h>

#include <ayana/embedded/Inter-Medium.h>
#include <ayana/embedded/Inter-Regular.h>
#include <ayana/embedded/Inter-SemiBold.h>
#include <ayana/embedded/JetBrainsMono-Medium.h>
#include <ayana/embedded/JetBrainsMono-Regular.h>
#include <ayana/embedded/SpaceGrotesk-Bold.h>
#include <ayana/embedded/lucide.h>

#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <span>
#include <string>
#include <vector>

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

// The platform's usual monospace font for paths (D-310), read from where the system keeps it. These can't be
// shipped with Ayana, so a system without them gets JetBrains Mono.
std::vector<std::filesystem::path> systemPathFonts() {
    std::vector<std::filesystem::path> files;
#if defined(__APPLE__)
    files = {"/Library/Fonts/SF-Mono-Regular.otf",
             "/System/Applications/Utilities/Terminal.app/Contents/Resources/Fonts/SFMono-Regular.otf",
             "/System/Library/Fonts/SFNSMono.ttf"};
#elif defined(_WIN32)
    for (const char* var : {"WINDIR", "LOCALAPPDATA"}) {
        const char* root = std::getenv(var);
        if (!root) continue;
        const std::filesystem::path dir = std::string(var) == "WINDIR" ? std::filesystem::path(root) / "Fonts"
                                                                        : std::filesystem::path(root) / "Microsoft/Windows/Fonts";
        for (const char* file : {"CascadiaMono.ttf", "CascadiaCode.ttf"}) files.push_back(dir / file);
    }
#else
    for (const char* dir : {"/usr/share/fonts/truetype/dejavu", "/usr/share/fonts/TTF", "/usr/share/fonts/dejavu",
                            "/usr/share/fonts/dejavu-sans-mono-fonts"})
        files.push_back(std::filesystem::path(dir) / "DejaVuSansMono.ttf");
    for (const char* file : {"/usr/share/fonts/truetype/ubuntu/UbuntuMono-R.ttf",
                             "/usr/share/fonts/truetype/ubuntu/UbuntuMono[wght].ttf"})
        files.push_back(file);
#endif
    return files;
}

ImFont* addPathFont(float size) {
    for (const std::filesystem::path& file : systemPathFonts()) {
        std::ifstream in(file, std::ios::binary);
        if (!in) continue;
        const std::vector<char> data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        if (data.size() < 1024) continue;
        void* bytes = IM_ALLOC(data.size()); // the atlas keeps and frees it
        std::memcpy(bytes, data.data(), data.size());
        ImFontConfig cfg;
        cfg.OversampleH = 2;
        cfg.OversampleV = 2;
        ImFormatString(cfg.Name, IM_ARRAYSIZE(cfg.Name), "Paths (%s)", file.filename().string().c_str());
        if (ImFont* f = ImGui::GetIO().Fonts->AddFontFromMemoryTTF(bytes, static_cast<int>(data.size()), size, &cfg)) return f;
    }
    return nullptr;
}
} // namespace

void loadFonts() {
    const ThemeMetrics& m = metrics();
    g_fonts.regular = addFont(embedded::Inter_RegularCode(), m.fontUi, "Inter Regular");
    g_fonts.medium = addFont(embedded::Inter_MediumCode(), m.fontUi, "Inter Medium");
    g_fonts.semibold = addFont(embedded::Inter_SemiBoldCode(), m.fontUi, "Inter SemiBold");
    g_fonts.mono = addFont(embedded::JetBrainsMono_RegularCode(), m.fontMono, "JetBrains Mono");
    g_fonts.monoMedium = addFont(embedded::JetBrainsMono_MediumCode(), m.fontMono, "JetBrains Mono Medium");
    g_fonts.path = addPathFont(m.fontMono);
    if (!g_fonts.path) g_fonts.path = g_fonts.mono;
    g_fonts.heading = addFont(embedded::SpaceGrotesk_BoldCode(), m.fontHeading, "Space Grotesk Bold");
    g_fonts.icons = addFont(embedded::lucideCode(), m.iconSize, "Lucide");
    ImGui::GetIO().FontDefault = g_fonts.regular;
}

const Fonts& fonts() { return g_fonts; }

} // namespace ayana::editor
