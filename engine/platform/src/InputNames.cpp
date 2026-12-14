#include "ayana/platform/InputNames.h"

#include <array>
#include <string>

namespace ayana::platform {

namespace {

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return out;
}

// Every key's canonical name, by Key value.
const std::array<std::string, static_cast<usize>(Key::Count)>& keyNames() {
    static const auto names = [] {
        std::array<std::string, static_cast<usize>(Key::Count)> n{};
        const auto set = [&n](Key k, std::string name) { n[static_cast<usize>(k)] = std::move(name); };
        for (int i = 0; i < 26; ++i) set(static_cast<Key>(static_cast<int>(Key::A) + i), std::string(1, static_cast<char>('a' + i)));
        for (int i = 0; i < 10; ++i) {
            set(static_cast<Key>(static_cast<int>(Key::Num0) + i), std::string(1, static_cast<char>('0' + i)));
            set(static_cast<Key>(static_cast<int>(Key::Keypad0) + i), "kp" + std::to_string(i));
        }
        for (int i = 0; i < 12; ++i) set(static_cast<Key>(static_cast<int>(Key::F1) + i), "f" + std::to_string(i + 1));
        const std::pair<Key, const char*> named[] = {
            {Key::Escape, "escape"}, {Key::Enter, "enter"}, {Key::Tab, "tab"}, {Key::Backspace, "backspace"},
            {Key::Space, "space"}, {Key::Delete, "delete"}, {Key::Insert, "insert"}, {Key::Home, "home"},
            {Key::End, "end"}, {Key::PageUp, "page_up"}, {Key::PageDown, "page_down"}, {Key::Left, "left"},
            {Key::Right, "right"}, {Key::Up, "up"}, {Key::Down, "down"}, {Key::LeftShift, "left_shift"},
            {Key::RightShift, "right_shift"}, {Key::LeftCtrl, "left_ctrl"}, {Key::RightCtrl, "right_ctrl"},
            {Key::LeftAlt, "left_alt"}, {Key::RightAlt, "right_alt"}, {Key::LeftSuper, "left_super"},
            {Key::RightSuper, "right_super"}, {Key::Minus, "minus"}, {Key::Equals, "equals"},
            {Key::LeftBracket, "left_bracket"}, {Key::RightBracket, "right_bracket"}, {Key::Backslash, "backslash"},
            {Key::Semicolon, "semicolon"}, {Key::Apostrophe, "apostrophe"}, {Key::Comma, "comma"},
            {Key::Period, "period"}, {Key::Slash, "slash"}, {Key::Grave, "grave"}, {Key::CapsLock, "caps_lock"},
            {Key::PrintScreen, "print_screen"}, {Key::ScrollLock, "scroll_lock"}, {Key::Pause, "pause"},
            {Key::KeypadPeriod, "kp_period"}, {Key::KeypadDivide, "kp_divide"}, {Key::KeypadMultiply, "kp_multiply"},
            {Key::KeypadMinus, "kp_minus"}, {Key::KeypadPlus, "kp_plus"}, {Key::KeypadEnter, "kp_enter"},
            {Key::NumLock, "num_lock"}};
        for (const auto& [k, name] : named) set(k, name);
        return n;
    }();
    return names;
}

constexpr std::array<const char*, static_cast<usize>(MouseButton::Count)> kMouseNames{"left", "right", "middle", "x1", "x2"};
constexpr std::array<const char*, static_cast<usize>(GamepadButton::Count)> kPadButtonNames{
    "a", "b", "x", "y", "back", "guide", "start", "left_stick", "right_stick", "left_shoulder", "right_shoulder",
    "dpad_up", "dpad_down", "dpad_left", "dpad_right"};
constexpr std::array<const char*, static_cast<usize>(GamepadAxis::Count)> kPadAxisNames{
    "left_x", "left_y", "right_x", "right_y", "left_trigger", "right_trigger"};

template <typename E, typename Names>
std::optional<E> find(const Names& names, std::string_view name) {
    const std::string n = lower(name);
    for (usize i = 0; i < names.size(); ++i)
        if (n == names[i]) return static_cast<E>(i);
    return std::nullopt;
}

} // namespace

std::optional<Key> keyFromName(std::string_view name) {
    const std::string n = lower(name);
    if (n == "shift") return Key::LeftShift;
    if (n == "ctrl") return Key::LeftCtrl;
    if (n == "alt") return Key::LeftAlt;
    if (n == "super") return Key::LeftSuper;
    if (n.empty()) return std::nullopt;
    const auto& names = keyNames();
    for (usize i = 1; i < names.size(); ++i)
        if (n == names[i]) return static_cast<Key>(i);
    return std::nullopt;
}

std::optional<MouseButton> mouseButtonFromName(std::string_view name) { return find<MouseButton>(kMouseNames, name); }
std::optional<GamepadButton> padButtonFromName(std::string_view name) { return find<GamepadButton>(kPadButtonNames, name); }
std::optional<GamepadAxis> padAxisFromName(std::string_view name) { return find<GamepadAxis>(kPadAxisNames, name); }

std::string_view keyName(Key key) {
    const usize i = static_cast<usize>(key);
    return i < keyNames().size() ? std::string_view(keyNames()[i]) : std::string_view();
}
std::string_view mouseButtonName(MouseButton b) {
    const usize i = static_cast<usize>(b);
    return i < kMouseNames.size() ? kMouseNames[i] : "";
}
std::string_view padButtonName(GamepadButton b) {
    const usize i = static_cast<usize>(b);
    return i < kPadButtonNames.size() ? kPadButtonNames[i] : "";
}
std::string_view padAxisName(GamepadAxis a) {
    const usize i = static_cast<usize>(a);
    return i < kPadAxisNames.size() ? kPadAxisNames[i] : "";
}

} // namespace ayana::platform
