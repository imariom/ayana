#include "Fonts.h"

#include "Theme.h"
#include "../panels/CodeLook.h"

#include <imgui_internal.h>

#include <ayana/embedded/Inter-Medium.h>
#include <ayana/embedded/Inter-Regular.h>
#include <ayana/embedded/Inter-SemiBold.h>
#include <ayana/embedded/JetBrainsMono-Medium.h>
#include <ayana/embedded/JetBrainsMono-Regular.h>
#include <ayana/embedded/SpaceGrotesk-Bold.h>
#include <ayana/embedded/lucide.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <future>
#include <iterator>
#include <map>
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

ImFont* addFontFile(const std::filesystem::path& file, int index, float size, const char* what) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return nullptr;
    const std::vector<char> data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (data.size() < 1024) return nullptr;
    void* bytes = IM_ALLOC(data.size()); // the atlas keeps and frees it
    std::memcpy(bytes, data.data(), data.size());
    ImFontConfig cfg;
    cfg.FontNo = static_cast<ImU32>(index);
    cfg.OversampleH = 2;
    cfg.OversampleV = 2;
    ImFormatString(cfg.Name, IM_ARRAYSIZE(cfg.Name), "%s (%s)", what, file.filename().string().c_str());
    return ImGui::GetIO().Fonts->AddFontFromMemoryTTF(bytes, static_cast<int>(data.size()), size, &cfg);
}

ImFont* addPathFont(float size) {
    for (const std::filesystem::path& file : systemPathFonts())
        if (ImFont* f = addFontFile(file, 0, size, "Paths")) return f;
    return nullptr;
}

std::string g_codeFamily = CodeLook::kUsualFont;
CodeFontState g_codeState = CodeFontState::Used;
std::map<std::string, ImFont*> g_codeFonts; // those that were chosen; null: its file can't be used
std::future<std::vector<FontFile>> g_looking;
std::vector<FontFile> g_choices;
} // namespace

void loadFonts() {
    const ThemeMetrics& m = metrics();
    g_fonts.regular = addFont(embedded::Inter_RegularCode(), m.fontUi, "Inter Regular");
    g_fonts.medium = addFont(embedded::Inter_MediumCode(), m.fontUi, "Inter Medium");
    g_fonts.semibold = addFont(embedded::Inter_SemiBoldCode(), m.fontUi, "Inter SemiBold");
    g_fonts.mono = addFont(embedded::JetBrainsMono_RegularCode(), m.fontMono, "JetBrains Mono");
    g_fonts.monoMedium = addFont(embedded::JetBrainsMono_MediumCode(), m.fontMono, "JetBrains Mono Medium");
    g_fonts.code = g_fonts.mono;
    g_codeFonts.clear();
    g_fonts.path = addPathFont(m.fontMono);
    if (!g_fonts.path) g_fonts.path = g_fonts.mono;
    g_fonts.heading = addFont(embedded::SpaceGrotesk_BoldCode(), m.fontHeading, "Space Grotesk Bold");
    g_fonts.icons = addFont(embedded::lucideCode(), m.iconSize, "Lucide");
    ImGui::GetIO().FontDefault = g_fonts.regular;
}

const Fonts& fonts() { return g_fonts; }

const std::vector<FontFile>& codeFontChoices() {
    if (g_choices.empty()) {
        g_choices.push_back({CodeLook::kUsualFont, {}, 0});
        g_looking = std::async(std::launch::async, [] { return fixedWidthFonts(systemFontFolders()); });
    }
    if (g_looking.valid() && g_looking.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
        for (FontFile& f : g_looking.get())
            if (f.family != CodeLook::kUsualFont) g_choices.push_back(std::move(f));
    return g_choices;
}

void setCodeFont(const std::string& family) {
    if (family == g_codeFamily && g_codeState != CodeFontState::Looking) return;
    g_codeFamily = family;
    g_codeState = CodeFontState::Used;
    g_fonts.code = g_fonts.mono;
    if (family == CodeLook::kUsualFont) return;
    const std::vector<FontFile>& choices = codeFontChoices();
    const auto file = std::ranges::find(choices, family, &FontFile::family);
    if (file == choices.end()) {
        g_codeState = g_looking.valid() ? CodeFontState::Looking : CodeFontState::Missing;
        return;
    }
    const auto [font, isNew] = g_codeFonts.try_emplace(family, nullptr);
    if (isNew) {
        font->second = addFontFile(file->file, file->index, metrics().fontMono, "Code");
        if (font->second) { // letters it doesn't have come from JetBrains Mono
            ImFontConfig cfg;
            cfg.FontDataOwnedByAtlas = false;
            cfg.MergeMode = true;
            cfg.DstFont = font->second;
            cfg.OversampleH = 2;
            cfg.OversampleV = 2;
            const auto more = embedded::JetBrainsMono_RegularCode();
            ImGui::GetIO().Fonts->AddFontFromMemoryTTF(const_cast<std::uint8_t*>(more.data()), static_cast<int>(more.size()), metrics().fontMono, &cfg);
        }
    }
    if (font->second) g_fonts.code = font->second;
    else g_codeState = CodeFontState::Missing;
}

CodeFontState codeFontState() { return g_codeState; }

} // namespace ayana::editor
