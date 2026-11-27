#pragma once

#include "Theme.h"

// Geometry shared by Panel (which sizes the blank ImGui tab label) and
// DockChrome (which draws the tab content), so ImGui's tab widths and hit
// areas line up with what is drawn. ImGui computes a tab's width as
//   label + 2 * FramePadding.x + ItemInnerSpacing.x + FontSize (close button),
// and places the close button at  right - FramePadding.x - FontSize.

namespace ayana::editor::tabs {

inline constexpr float kFramePaddingX = 6.0f; // pushed while dock tab bars update
inline constexpr float kInnerSpacingX = 4.0f; // also the gap between tabs
inline constexpr float kLeftPad = 10.0f;
inline constexpr float kGripGap = 6.0f;
inline constexpr float kIconGap = 8.0f;
inline constexpr float kCloseGap = 10.0f; // title -> close button (selected tab)
inline constexpr float kRightPadUnselected = 10.0f;

inline float closeSize() { return metrics().fontUi; }
inline float imguiOverhead() { return 2.0f * kFramePaddingX + kInnerSpacingX + closeSize(); }

// Full tab width wanted for a title of width `titleW`.
inline float selectedWidth(float titleW) {
    const ThemeMetrics& m = metrics();
    return kLeftPad + m.gripWidth + kGripGap + m.iconSize + kIconGap + titleW + kCloseGap + closeSize() +
           kFramePaddingX;
}
inline float unselectedWidth(float titleW) {
    return kLeftPad + metrics().iconSize + kIconGap + titleW + kRightPadUnselected;
}
// Center x of ImGui's close button relative to the tab's right edge.
inline float closeCenterFromRight() { return kFramePaddingX + closeSize() * 0.5f; }

} // namespace ayana::editor::tabs
