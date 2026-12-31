#include "CodeTheme.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace ayana::editor {

namespace {

constexpr CodeThemeInfo kThemes[] = {{"ayana", "Same as Ayana"}, {"ayana-dark", "Ayana Dark"}, {"ayana-light", "Ayana Light"}, {"gruvbox-dark", "Gruvbox Dark"}, {"gruvbox-light", "Gruvbox Light"}};

constexpr Color H(std::uint32_t rgb) { return Color::hex(rgb); }
constexpr Color A(std::uint32_t rgba) { // as #rrggbbaa
    Color c = Color::hex(rgba >> 8);
    c.a = static_cast<std::uint8_t>(rgba);
    return c;
}

CodePalette ayana(const ThemeColors& c, bool dark) {
    CodePalette k;
    k.background = c.bgInput;
    k.text = c.textPrimary;
    k.keyword = c.codeKeyword;
    k.constant = c.codeConstant;
    k.type = c.codeType;
    k.function = c.codeFunction;
    k.string = c.codeString;
    k.number = c.codeNumber;
    k.comment = c.codeComment;
    k.directive = c.codeDirective;
    k.selection = c.codeSelection;
    k.found = c.codeFound;
    k.line = c.codeLine;
    k.indent = c.codeIndent;
    k.lineNumber = c.textFaint;
    k.lineNumberHere = c.textSecondary;
    k.cursor = c.textPrimary;
    k.bracket = c.textFaint;
    k.muted = c.textMuted;
    k.error = c.statusError;
    k.warning = c.statusWarning;
    k.tabStrip = dark ? mixColors(c.bgInput, H(0x000000), 0.4f) : c.bgHover;
    k.tabText = c.textMuted;
    k.tabHover = dark ? Color{255, 255, 255, 14} : Color{0, 0, 0, 14};
    k.tabLine = dark ? Color{255, 255, 255, 36} : Color{0, 0, 0, 44};
    return k;
}

// Gruvbox Material by sainnhe (MIT; THIRD_PARTY_NOTICES.md), medium contrast. Its tab strip is as light as its text's background: here
// it's a shade of the same palette apart, so that the files that aren't shown stay back.
CodePalette gruvbox(bool dark) {
    CodePalette k;
    k.background = dark ? H(0x292828) : H(0xFBF1C7);
    k.text = k.cursor = dark ? H(0xD4BE98) : H(0x654735);
    k.keyword = dark ? H(0xEA6962) : H(0xC14A4A);
    k.constant = k.number = dark ? H(0xD3869B) : H(0x945E80);
    k.type = dark ? H(0x7DAEA3) : H(0x45707A);
    k.function = dark ? H(0xA9B665) : H(0x6C782E);
    k.string = dark ? H(0xD8A657) : H(0xB47109);
    k.comment = H(0x928374);
    k.directive = dark ? H(0x89B482) : H(0x4C7A5D);
    k.selection = dark ? A(0x504945B0) : A(0xD5C4A190);
    k.found = dark ? A(0xBD6F3E60) : A(0xE78A4E60);
    k.line = dark ? A(0x38343290) : A(0xEEE0B770);
    k.indent = dark ? A(0xA8998420) : A(0x7C6F6420);
    k.lineNumber = dark ? H(0x7C6F64) : H(0xA89984);
    k.lineNumberHere = k.muted = H(0x928374);
    k.bracket = dark ? A(0x7C6F64C0) : A(0xA89984C0);
    k.error = dark ? H(0xEA6962) : H(0xC14A4A);
    k.warning = dark ? H(0xD8A657) : H(0xB47109);
    k.tabStrip = dark ? H(0x1D2021) : H(0xEEE0B7);
    k.tabText = dark ? H(0xA89984) : H(0x6F6353);
    k.tabHover = dark ? A(0xD4BE9814) : A(0x65473514);
    k.tabLine = dark ? A(0xA8998450) : A(0x7C6F6450);
    return k;
}

std::string g_id = kThemes[0].id;

} // namespace

std::span<const CodeThemeInfo> codeThemes() { return kThemes; }
bool isCodeTheme(std::string_view id) { return std::ranges::any_of(kThemes, [&](const CodeThemeInfo& t) { return t.id == id; }); }

float contrast(Color a, Color b) {
    const auto light = [](Color c) {
        const auto part = [](std::uint8_t v) {
            const float f = static_cast<float>(v) / 255.0f;
            return f <= 0.04045f ? f / 12.92f : std::pow((f + 0.055f) / 1.055f, 2.4f);
        };
        return 0.2126f * part(c.r) + 0.7152f * part(c.g) + 0.0722f * part(c.b);
    };
    const float x = light(a), y = light(b);
    return (std::max(x, y) + 0.05f) / (std::min(x, y) + 0.05f);
}

CodePalette codeColorsOf(std::string_view id, const Theme& ui) {
    CodePalette k;
    if (id == "gruvbox-dark" || id == "gruvbox-light") k = gruvbox(id == "gruvbox-dark");
    else {
        const ThemeMode mode = id == "ayana-dark" ? ThemeMode::DarkGray : id == "ayana-light" ? ThemeMode::LightGray : ui.mode;
        k = ayana(themeColors(mode, ui.accent), isDarkMode(mode));
    }
    // Ayana's violet (or the accent that's chosen), as much darker as white letters on it need.
    k.tabActiveText = H(0xFFFFFF);
    k.tabActive = ui.colors.brand;
    for (float t = 0.02f; contrast(k.tabActive, k.tabActiveText) < 4.5f && t < 0.6f; t += 0.02f) k.tabActive = mixColors(ui.colors.brand, H(0x000000), t);
    return k;
}

void setCodeTheme(std::string_view id) {
    if (id != g_id) g_id = isCodeTheme(id) ? id : kThemes[0].id;
}

const CodePalette& codeColors() {
    static CodePalette colors;
    static std::string made;
    static ThemeMode mode{};
    static AccentPreset accent{};
    if (made != g_id || mode != theme().mode || accent != theme().accent) {
        made = g_id;
        mode = theme().mode;
        accent = theme().accent;
        colors = codeColorsOf(g_id, theme());
    }
    return colors;
}

} // namespace ayana::editor
