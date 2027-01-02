#pragma once

#include "ayana/math/Math.h"
#include "ayana/platform/InputState.h"
#include "ayana/render/Navigation.h"

namespace ayana::render {

// Orthographic 2D camera. 1 world unit = 1 tile = `pixelsPerUnit` art pixels.
struct Camera2D {
    math::vec2 position{0.0f, 0.0f}; // world point at the view center
    float zoom = 48.0f;              // screen points per world unit
    float pixelsPerUnit = 16.0f;     // art pixels per world unit
    bool pixelPerfect = true;        // integer art-pixel scale, pixel-snapped position
    bool mayShrink = false;          // where not even one pixel fits for each of the art's: smaller art, rather than less of it

    // Physical screen pixels per world unit. With pixelPerfect, an integer
    // multiple of pixelsPerUnit so every art pixel covers whole screen pixels.
    float screenPixelsPerUnit(float framebufferScale) const;
    // Integer art-pixel scale in pixel-perfect mode (e.g. 3 = each art pixel is 3x3 screen pixels).
    i32 pixelScale(float framebufferScale) const;
    // Position actually used for rendering (snapped to the screen pixel grid in pixel-perfect mode).
    math::vec2 renderPosition(float framebufferScale) const;

    // View-projection for a viewport of widthPx x heightPx physical pixels.
    math::mat4 viewProj(u32 widthPx, u32 heightPx, float framebufferScale) const;
    // The world rectangle a view of this size shows: (min x, min y, max x, max y).
    math::vec4 visibleRect(u32 widthPx, u32 heightPx, float framebufferScale) const;
    // Conversions between world units and viewport points (origin top-left).
    math::vec2 screenToWorld(math::vec2 pointsFromTopLeft, math::vec2 viewportPoints, float framebufferScale) const;
    math::vec2 worldToScreen(math::vec2 world, math::vec2 viewportPoints, float framebufferScale) const;
};

// Editor-style 2D navigation:
//   right or middle mouse drag: pan      wheel: zoom toward the cursor
//   W/A/S/D or arrows: pan               Shift: faster
//   Blender's style: Ctrl or Cmd and the middle mouse: zoom (there is nothing to turn around, so without them it pans),
//   and two fingers on a trackpad do the same; a pinch zooms in both styles
class Camera2DController {
public:
    // `cursor` in viewport points (origin top-left); `active` = view hovered.
    // Returns true while panning with the mouse.
    bool update(Camera2D& camera, const platform::InputState& input, float dt, bool active, math::vec2 cursor,
                math::vec2 viewportPoints, float framebufferScale);

    float minZoom = 4.0f;
    float maxZoom = 512.0f;
    float keyPanSpeed = 600.0f; // points per second
    bool keyboardPan = true;    // arrows / WASD pan (off in Play mode: keys belong to the game)

    NavigationStyle style = NavigationStyle::Ayana;

private:
    bool m_panning = false;
    bool m_zooming = false;         // dragging to zoom
    bool m_fingersZoom = false;     // and what two fingers do, from when they're put down
    float m_exact = 0.0f, m_shown = 0.0f; // the zoom before it was brought to whole pixels, and after: small steps add up
};

} // namespace ayana::render
