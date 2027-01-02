#pragma once

// macOS-only helpers for the SDL3 backend (implemented in SdlCocoa.mm).

#include "ayana/platform/Platform.h"

#include <string>
#include <vector>

struct SDL_Window;

namespace ayana::platform::cocoa {

bool enableIntegratedTitleBar(SDL_Window* window, float height);
void disableIntegratedTitleBar(SDL_Window* window);
float titleBarLeftInset(SDL_Window* window);
void setDragRegion(SDL_Window* window, const RectF& drag, const std::vector<RectF>& interactive);
bool snapshotChrome(SDL_Window* window, const std::string& path);
void postMouse(SDL_Window* window, int phase, float x, float y); // 0 move, 1 down, 2 drag, 3 up
void postTrackpadScroll(SDL_Window* window, float dx, float dy); // two fingers put down and moved by this much (checks)
// SDL's wheel events don't say what turned: whether the last scroll was two fingers on a trackpad, and whether they were put down since
// this was last asked.
struct TrackpadScroll {
    bool trackpad = false, began = false;
};
void watchScrolling(); // once, before the first event
TrackpadScroll takeScroll();
// Lets a window show over the app's main one when that is fullscreen, instead of staying behind on the desktop.
void joinFullscreen(SDL_Window* window);
// Hides or shows the close, minimize and zoom buttons (the splash screen).
void setWindowButtonsHidden(SDL_Window* window, bool hidden);
// Hides the zoom button when the window can't be resized, shows it when it can (call after a resizable change).
void syncZoomButton(SDL_Window* window);
// System Settings > Accessibility > Display > Reduce motion.
bool reduceMotion();
// The window's rounded corners, in points (0 in fullscreen).
float windowCornerRadius(SDL_Window* window);
bool setMenuBar(const std::vector<MenuItem>& menus, const AppMenuInfo& app);
bool revealInFinder(const std::string& path);
bool moveToTrash(const std::string& path);

} // namespace ayana::platform::cocoa
