// How the Code panel looks (D-433): its themes, its cursor, and the fonts of this computer.
#include "../../editor/panels/CodeLook.h"

#include <CodeTheme.h>
#include <FontFiles.h>
#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <random>
#include <string>

using namespace ayana::editor;

TEST_CASE("code themes: every color is there, and can be read") {
    for (const ThemeMode mode : {ThemeMode::DarkGray, ThemeMode::LightGray})
        for (const AccentPreset accent : {AccentPreset::Neutral, AccentPreset::Violet, AccentPreset::Blue, AccentPreset::Teal, AccentPreset::Orange}) {
            Theme ui;
            ui.mode = mode;
            ui.accent = accent;
            ui.colors = themeColors(mode, accent);
            for (const CodeThemeInfo& t : codeThemes()) {
                CAPTURE(t.id);
                const CodePalette k = codeColorsOf(t.id, ui);
                CHECK(contrast(k.text, k.background) >= 6.0f);
                CHECK(contrast(k.cursor, k.background) >= 6.0f);
                for (const Color c : {k.keyword, k.constant, k.type, k.function, k.string, k.number, k.directive, k.error, k.warning}) CHECK(contrast(c, k.background) >= 3.0f);
                CHECK(contrast(k.comment, k.background) >= 2.8f); // Gruvbox Light's own is faint
                CHECK(contrast(k.tabText, k.tabStrip) >= 4.0f);
                CHECK(k.tabStrip.u32() != k.background.u32()); // so that the shown file's tab stands out
                for (const Color c : {k.selection, k.found, k.line, k.indent, k.tabHover, k.tabLine}) CHECK((c.a > 0 && c.a < 255)); // the text shows through
            }
        }
}

TEST_CASE("code themes: apart from the interface's, or with it") {
    Theme dark, light;
    dark.colors = themeColors(ThemeMode::DarkGray, AccentPreset::Neutral);
    light.mode = ThemeMode::LightGray;
    light.colors = themeColors(ThemeMode::LightGray, AccentPreset::Neutral);
    const auto same = [](Color a, Color b) { return a.u32() == b.u32(); };
    CHECK(same(codeColorsOf("ayana", dark).background, codeColorsOf("ayana-dark", light).background));
    CHECK(same(codeColorsOf("ayana", light).background, codeColorsOf("ayana-light", dark).background));
    CHECK(same(codeColorsOf("gruvbox-dark", dark).text, codeColorsOf("gruvbox-dark", light).text));
    CHECK(same(codeColorsOf("gruvbox-dark", dark).background, Color::hex(0x292828)));
    CHECK(same(codeColorsOf("gruvbox-light", dark).background, Color::hex(0xFBF1C7)));
    CHECK(same(codeColorsOf("no such theme", dark).background, codeColorsOf("ayana", dark).background));
    CHECK(isCodeTheme("gruvbox-light"));
    CHECK_FALSE(isCodeTheme("gruvbox"));
}

TEST_CASE("code cursor: comes and goes as in Visual Studio Code") {
    using M = CodeCursorMotion;
    CHECK(codeCursorAt(M::Solid, 0.75).alpha == 1.0f);
    CHECK(codeCursorAt(M::Blink, 0.2).alpha == 1.0f);
    CHECK(codeCursorAt(M::Blink, 0.7).alpha == 0.0f);
    CHECK(codeCursorAt(M::Blink, 60.2).alpha == 1.0f); // it doesn't stop
    CHECK(codeCursorAt(M::Blink, 60.7).alpha == 0.0f);
    for (const M m : {M::Smooth, M::Phase}) {
        CHECK(codeCursorAt(m, 0.05).alpha == 1.0f);
        CHECK(codeCursorAt(m, 0.2).alpha < 1.0f);
        CHECK(codeCursorAt(m, 0.2).alpha > 0.0f);
        CHECK(codeCursorAt(m, 0.499).alpha == doctest::Approx(0.0f));
        CHECK(codeCursorAt(m, 0.95).alpha == 1.0f); // and back
        CHECK(codeCursorAt(m, 10.4).alpha == 1.0f); // it stays, without a key
        CHECK(codeCursorAt(m, 0.2).high == 1.0f);
    }
    CHECK(codeCursorAt(M::Smooth, 0.25).alpha < codeCursorAt(M::Phase, 0.25).alpha);
    CHECK(codeCursorAt(M::Expand, 0.25).alpha == 1.0f);
    CHECK(codeCursorAt(M::Expand, 0.25).high < 1.0f);
    CHECK(codeCursorAt(M::Expand, 0.45).high == doctest::Approx(0.0f));
}

TEST_CASE("code font files: what's no font, or a damaged one, isn't offered") {
    const std::filesystem::path fonts = std::filesystem::path(AYANA_SAMPLES).parent_path() / "editor";
    std::filesystem::path mono, inter;
    for (const auto& e : std::filesystem::recursive_directory_iterator(fonts)) {
        if (e.path().filename() == "JetBrainsMono-Regular.ttf") mono = e.path();
        if (e.path().filename() == "Inter-Regular.ttf") inter = e.path();
    }
    REQUIRE_FALSE(mono.empty());
    const auto found = readFontFile(mono);
    REQUIRE(found.size() == 1);
    CHECK(found[0].family == "JetBrains Mono");
    if (!inter.empty()) CHECK(readFontFile(inter).empty()); // its letters aren't all as wide
    CHECK(readFontFile("no such file.ttf").empty());

    std::ifstream in(mono, std::ios::binary);
    const std::string whole((std::istreambuf_iterator<char>(in)), {});
    const std::filesystem::path broken = std::filesystem::temp_directory_path() / "ayana-broken-font.ttf";
    std::mt19937 random(7);
    for (int i = 0; i < 300; ++i) { // cut short, or with other bytes in its tables: whatever it says, nothing outside is read
        std::string s = whole.substr(0, i % 3 ? whole.size() : random() % whole.size());
        for (int k = 0; k < 20 && !s.empty(); ++k) s[random() % std::min<std::size_t>(s.size(), 2000)] = static_cast<char>(random());
        std::ofstream(broken, std::ios::binary) << s;
        for (const FontFile& f : readFontFile(broken)) CHECK(f.family.size() <= 200);
    }
    std::filesystem::remove(broken);
}

TEST_CASE("code fonts of this computer") {
    const auto all = fixedWidthFonts(systemFontFolders()); // there may be none, on a server
    for (std::size_t i = 0; i < all.size(); ++i) {
        CHECK_FALSE(all[i].family.empty());
        if (i) CHECK(all[i - 1].family < all[i].family); // each once
        MESSAGE(all[i].family << "  " << all[i].file.filename().string() << " " << all[i].index);
    }
}
