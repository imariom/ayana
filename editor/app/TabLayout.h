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
inline constexpr float kIconGap = 6.0f;
inline constexpr float kCloseGap = 6.0f; // title -> close button

inline float closeSize() { return metrics().fontUi; }
inline float tabIconSize() { return metrics().iconSize - 1.0f; }
inline float imguiOverhead() { return 2.0f * kFramePaddingX + kInnerSpacingX + closeSize(); }

// Full tab width wanted for a title of width `titleW`: [icon] [title] [x] (D-069). Every tab shows its close
// button, selected or not.
inline float tabWidth(float titleW) {
    return kLeftPad + tabIconSize() + kIconGap + titleW + kCloseGap + closeSize() + kFramePaddingX;
}
// Center x of ImGui's close button relative to the tab's right edge.
inline float closeCenterFromRight() { return kFramePaddingX + closeSize() * 0.5f; }

} // namespace ayana::editor::tabs
