#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <string_view>

namespace ayana::editor {

enum class CodeCursorStyle : unsigned char { Line, Block, Underline, LineThin, BlockOutline, UnderlineThin };
enum class CodeCursorMotion : unsigned char { Blink, Smooth, Phase, Expand, Solid };
inline constexpr std::array<const char*, 6> kCodeCursorStyles{"line", "block", "underline", "line-thin", "block-outline", "underline-thin"};
inline constexpr std::array<const char*, 5> kCodeCursorMotions{"blink", "smooth", "phase", "expand", "solid"};

// How the Code panel shows a file (TODO 8.9, D-422, D-433); kept with the preferences.
struct CodeLook {
    static constexpr float kSmallest = 8.0f, kLargest = 32.0f, kUsual = 13.0f;
    static constexpr float kLowest = 1.0f, kHighest = 3.0f, kUsualHeight = 1.55f; // of a line, in letters' sizes
    static constexpr int kNarrow = 70, kMedium = 110, kWide = 160;
    static constexpr const char* kUsualFont = "JetBrains Mono"; // Ayana's own, so it's always there
    std::string font = kUsualFont;
    float size = kUsual; // of the letters
    float lineHeight = kUsualHeight;
    CodeCursorStyle cursor = CodeCursorStyle::Line;
    CodeCursorMotion motion = CodeCursorMotion::Blink;
    std::string theme = "ayana"; // CodeTheme.h
    bool map = true;     // the whole file, small, beside the text
    bool mapLeft = false;
    int mapWidth = kMedium;
    bool mapBlocks = false;   // plain blocks in place of small letters
    bool mapViewAlways = true; // false: the part in view is marked only under the mouse

    bool operator==(const CodeLook&) const = default;
    float row() const { return std::max(std::round(size * lineHeight), std::ceil(size)); }
};

// The cursor at a moment: how much of it can be seen, and how much of its height is left. Visual Studio Code's timing: half a second each
// way, and those that move by degrees stay after ten seconds without a key.
struct CodeCursorLook {
    float alpha = 1.0f, high = 1.0f;
};
inline CodeCursorLook codeCursorAt(CodeCursorMotion motion, double since) {
    if (motion == CodeCursorMotion::Solid || since < 0.0) return {};
    const double half = 0.5, turns = std::floor(since / half);
    const bool back = std::fmod(turns, 2.0) >= 1.0;
    if (motion == CodeCursorMotion::Blink) return {back ? 0.0f : 1.0f, 1.0f};
    if (turns >= 20.0) return {};
    double t = std::fmod(since, half) / half;
    if (back) t = 1.0 - t;
    const double gone = motion == CodeCursorMotion::Smooth ? 0.6 : motion == CodeCursorMotion::Phase ? 0.9 : 0.8; // from 20% on it goes, and is gone here
    const double k = std::clamp((t - 0.2) / (gone - 0.2), 0.0, 1.0);
    const auto left = static_cast<float>(1.0 - k * k * (3.0 - 2.0 * k)); // slow at both ends
    return motion == CodeCursorMotion::Expand ? CodeCursorLook{1.0f, left} : CodeCursorLook{left, 1.0f};
}

} // namespace ayana::editor
