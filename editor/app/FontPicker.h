#pragma once

// The font picker (polish 3.3, D-103; mockup docs/design/mockups/dark/10-ui-fonts.png): the project's fonts, the
// fonts installed on this computer and imported files. A font from outside the project is copied into
// Assets/Fonts (one face of a collection becomes a file of its own), with its embedding setting shown, a warning
// for installed fonts, and the user's confirmation that they may ship it.

#include "EditorContext.h"

#include <ayana/render/Font.h>

#include <imgui.h>

#include <filesystem>
#include <functional>
#include <future>
#include <string>
#include <unordered_map>
#include <vector>

namespace ayana::editor {

class FontPicker {
public:
    struct Target {
        std::string current;  // the font asset now used ("" = the default)
        std::string forWhat;  // "Quest Text": shown in the title
        bool crisp = false;   // the text's "no smoothing" setting
        std::function<void(const std::string& asset, bool crisp)> apply; // the chosen asset ("" = the default)
    };
    void open(Target target);
    bool isOpen() const { return m_open; }
    void close() { m_open = false; }
    // Loads the fonts previews asked for. Call before ImGui::NewFrame (fonts can't be added mid-frame).
    void loadPendingFonts();
    void draw(EditorContext& ctx);

    // The native open-file dialog (set by the app).
    std::function<void(std::function<void(std::vector<std::string>)>)> browse;
    // Where installed fonts are looked for (scripted checks point it at known files).
    std::vector<std::filesystem::path> systemFolders = render::systemFontFolders();
    // The default font's file and license, for a project that has none (set by the app: embedded in the editor).
    std::span<const std::uint8_t> defaultFontData, defaultFontLicense;

    // --- For scripted checks (--debug-fonts) ---
    enum Tab : int { kProject = 0, kSystem = 1, kImport = 2 };
    int tab = kProject;
    bool confirmed = false;
    usize familyCount(); // in the current tab, after the search and filter
    bool systemScanned() const { return m_systemReady; }
    bool select(std::string_view family, std::string_view style = {}); // in the current tab
    // Adds the selection (copying it into the project when needed) and applies it. "" on success, else why not.
    std::string commit(EditorContext& ctx);
    void addImported(const std::vector<std::string>& files);
    std::string addDefaultFont(EditorContext& ctx); // Fonts/Inter-Regular.ttf and its license

    ImFont* preview(const std::filesystem::path& file); // a file's first font; null while loading, or if it can't be shown

private:
    struct Option {
        std::filesystem::path file;
        std::string asset; // a project font's asset path; "" for others
        render::FontFormat format = render::FontFormat::Unknown;
        render::FontFace face;
    };
    struct Family {
        std::string name;
        std::vector<Option> styles;
    };
    std::vector<Family>& families(EditorContext& ctx, int which);
    std::vector<const Family*> shown(EditorContext& ctx);
    const Option* selection(EditorContext& ctx);
    ImFont* preview(const Option& o); // null while loading, or if it can't be shown
    static std::vector<Family> group(std::vector<Option> options);
    void drawList(EditorContext& ctx, ImVec2 size);
    void drawDetail(EditorContext& ctx, ImVec2 size);

    bool m_open = false;
    bool m_appearing = false;
    Target m_target;
    char m_search[128] = {};
    char m_sample[128] = {};
    int m_filter = 0; // All, Serif, Sans, Monospace, Display
    std::string m_selFamily;
    int m_selStyle = 0;
    std::vector<Family> m_project, m_system, m_import;
    u64 m_projectVersion = ~u64{0};
    std::future<std::vector<render::InstalledFont>> m_scan;
    bool m_systemReady = false;
    std::unordered_map<std::string, ImFont*> m_fonts; // file#face -> loaded preview font (null: failed)
    std::vector<std::pair<std::string, Option>> m_pending;
    std::string m_error;
};

} // namespace ayana::editor
