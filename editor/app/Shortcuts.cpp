#include "Shortcuts.h"

#include <format>
#include <utility>

namespace ayana::editor {
namespace {

// Keys with names of their own; letters, digits and F1 to F12 are worked out.
constexpr std::pair<const char*, ImGuiKey> kKeys[] = {
    {",", ImGuiKey_Comma},      {".", ImGuiKey_Period},        {"/", ImGuiKey_Slash},     {";", ImGuiKey_Semicolon},   {"'", ImGuiKey_Apostrophe},
    {"[", ImGuiKey_LeftBracket}, {"]", ImGuiKey_RightBracket}, {"-", ImGuiKey_Minus},     {"=", ImGuiKey_Equal},       {"`", ImGuiKey_GraveAccent},
    {"Del", ImGuiKey_Delete},   {"Space", ImGuiKey_Space},     {"Enter", ImGuiKey_Enter}, {"Up", ImGuiKey_UpArrow},    {"Down", ImGuiKey_DownArrow},
    {"Left", ImGuiKey_LeftArrow}, {"Right", ImGuiKey_RightArrow}, {"Home", ImGuiKey_Home}, {"End", ImGuiKey_End},      {"PageUp", ImGuiKey_PageUp},
    {"PageDown", ImGuiKey_PageDown},
};

ImGuiKey keyOf(std::string_view name) {
    for (const auto& [text, key] : kKeys)
        if (name == text) return key;
    if (name.size() == 1) {
        const char ch = name[0];
        if (ch >= 'A' && ch <= 'Z') return static_cast<ImGuiKey>(ImGuiKey_A + (ch - 'A'));
        if (ch >= 'a' && ch <= 'z') return static_cast<ImGuiKey>(ImGuiKey_A + (ch - 'a'));
        if (ch >= '0' && ch <= '9') return static_cast<ImGuiKey>(ImGuiKey_0 + (ch - '0'));
    }
    if ((name.size() == 2 || name.size() == 3) && name[0] == 'F') {
        int n = 0;
        for (const char ch : name.substr(1)) n = ch >= '0' && ch <= '9' ? n * 10 + (ch - '0') : 99;
        if (n >= 1 && n <= 12) return static_cast<ImGuiKey>(ImGuiKey_F1 + (n - 1));
    }
    return ImGuiKey_None;
}

} // namespace

ImGuiKeyChord parseShortcut(std::string_view s) {
    ImGuiKeyChord mods = 0;
    while (true) {
        const size_t plus = s.find('+', 1);
        if (plus == std::string_view::npos) break;
        const std::string_view mod = s.substr(0, plus);
        if (mod == "Mod" || mod == "Ctrl") mods |= ImGuiMod_Ctrl;
        else if (mod == "Alt") mods |= ImGuiMod_Alt;
        else if (mod == "Shift") mods |= ImGuiMod_Shift;
        else return ImGuiKey_None;
        s.remove_prefix(plus + 1);
    }
    const ImGuiKey key = s.empty() ? ImGuiKey_None : keyOf(s);
    return key == ImGuiKey_None ? ImGuiKey_None : (mods | key);
}

std::string pressedShortcut() {
    std::string key;
    const auto pressed = [&](ImGuiKey k, std::string name) {
        if (key.empty() && ImGui::IsKeyPressed(k, false)) key = std::move(name);
    };
    for (int i = 0; i < 26; ++i) pressed(static_cast<ImGuiKey>(ImGuiKey_A + i), std::string(1, static_cast<char>('A' + i)));
    for (int i = 0; i < 10; ++i) pressed(static_cast<ImGuiKey>(ImGuiKey_0 + i), std::string(1, static_cast<char>('0' + i)));
    for (int i = 0; i < 12; ++i) pressed(static_cast<ImGuiKey>(ImGuiKey_F1 + i), std::format("F{}", i + 1));
    for (const auto& [name, k] : kKeys) pressed(k, name);
    if (key.empty()) return {};
    const ImGuiIO& io = ImGui::GetIO(); // KeyCtrl is Cmd on macOS
    return std::string(io.KeyCtrl ? "Mod+" : "") + (io.KeyAlt ? "Alt+" : "") + (io.KeyShift ? "Shift+" : "") + key;
}

bool isTypingKey(std::string_view keys) {
    const ImGuiKeyChord chord = parseShortcut(keys);
    if (chord & (ImGuiMod_Ctrl | ImGuiMod_Alt)) return false;
    const auto key = static_cast<ImGuiKey>(chord & ~ImGuiMod_Mask_);
    return key != ImGuiKey_None && !(key >= ImGuiKey_F1 && key <= ImGuiKey_F12);
}

} // namespace ayana::editor
