#include "ayana/render/Camera2D.h"

#include <cmath>

namespace ayana::render {

using namespace math;
using platform::Key;
using platform::MouseButton;

float Camera2D::screenPixelsPerUnit(float fbScale) const {
    const float raw = zoom * fbScale;
    if (!pixelPerfect || (mayShrink && raw < pixelsPerUnit * 0.999f)) return raw;
    return static_cast<float>(pixelScale(fbScale)) * pixelsPerUnit;
}

i32 Camera2D::pixelScale(float fbScale) const {
    return std::max(1, static_cast<i32>(std::lround(zoom * fbScale / pixelsPerUnit)));
}

vec2 Camera2D::renderPosition(float fbScale) const {
    if (!pixelPerfect) return position;
    const float s = screenPixelsPerUnit(fbScale);
    return {std::round(position.x * s) / s, std::round(position.y * s) / s};
}

mat4 Camera2D::viewProj(u32 widthPx, u32 heightPx, float fbScale) const {
    const float s = screenPixelsPerUnit(fbScale);
    const vec2 c = renderPosition(fbScale);
    const float hw = static_cast<float>(widthPx) * 0.5f / s;
    const float hh = static_cast<float>(heightPx) * 0.5f / s;
    // Odd sizes: shift by half a pixel so pixel centers stay on the grid.
    const float ox = (widthPx % 2) ? 0.5f / s : 0.0f;
    const float oy = (heightPx % 2) ? 0.5f / s : 0.0f;
    return orthographicReverseZ(c.x - hw + ox, c.x + hw + ox, c.y - hh + oy, c.y + hh + oy, -100.0f, 100.0f);
}

vec4 Camera2D::visibleRect(u32 widthPx, u32 heightPx, float fbScale) const {
    const float s = screenPixelsPerUnit(fbScale);
    const vec2 c = renderPosition(fbScale);
    const float hw = static_cast<float>(widthPx) * 0.5f / s, hh = static_cast<float>(heightPx) * 0.5f / s;
    return {c.x - hw, c.y - hh, c.x + hw, c.y + hh};
}

vec2 Camera2D::screenToWorld(vec2 p, vec2 viewport, float fbScale) const {
    const float s = screenPixelsPerUnit(fbScale) / fbScale; // points per unit
    const vec2 c = renderPosition(fbScale);
    return {c.x + (p.x - viewport.x * 0.5f) / s, c.y - (p.y - viewport.y * 0.5f) / s};
}

vec2 Camera2D::worldToScreen(vec2 w, vec2 viewport, float fbScale) const {
    const float s = screenPixelsPerUnit(fbScale) / fbScale;
    const vec2 c = renderPosition(fbScale);
    return {viewport.x * 0.5f + (w.x - c.x) * s, viewport.y * 0.5f - (w.y - c.y) * s};
}

bool Camera2DController::update(Camera2D& cam, const platform::InputState& input, float dt, bool active, vec2 cursor,
                                vec2 viewport, float fbScale) {
    const auto zoomAt = [&](vec2 at, float by) { // the world point there stays where it is
        const vec2 before = cam.screenToWorld(at, viewport, fbScale);
        if (cam.zoom != m_shown) m_exact = cam.zoom; // something else changed it
        m_exact = clamp(m_exact * by, minZoom, maxZoom);
        cam.zoom = m_exact;
        if (cam.pixelPerfect) cam.zoom = static_cast<float>(cam.pixelScale(fbScale)) * cam.pixelsPerUnit / fbScale;
        m_shown = cam.zoom;
        cam.position += before - cam.screenToWorld(at, viewport, fbScale);
    };
    if (active && input.mousePressed(MouseButton::Middle) && startedDrag(style, input).drag == ViewDrag::Zoom) m_zooming = true;
    if (!input.mouseDown(MouseButton::Middle)) m_zooming = false;
    if (m_zooming) {
        if (input.mouseDeltaY() != 0.0f) zoomAt(viewport * 0.5f, std::exp(-input.mouseDeltaY() * kZoomPerPoint));
        return true;
    }
    if (active && input.pinch() != 1.0f) zoomAt(cursor, input.pinch());
    const bool fingers = style == NavigationStyle::Blender && active && input.fingersMoved();
    if (input.fingersBegan()) m_fingersZoom = blenderDrag(input) == ViewDrag::Zoom;
    if (fingers && m_fingersZoom) zoomAt(cursor, std::exp(-input.fingersY() * kZoomPerPoint));
    const bool drag = input.mouseDown(MouseButton::Right) || input.mouseDown(MouseButton::Middle);
    const bool pressed = input.mousePressed(MouseButton::Right) || input.mousePressed(MouseButton::Middle);
    if (!m_panning && drag && active && pressed) m_panning = true;
    if (!drag) m_panning = false;

    const float pointsPerUnit = cam.screenPixelsPerUnit(fbScale) / fbScale;
    if (m_panning) {
        cam.position.x -= input.mouseDeltaX() / pointsPerUnit;
        cam.position.y += input.mouseDeltaY() / pointsPerUnit;
    }
    if (fingers && !m_fingersZoom) {
        cam.position.x -= input.fingersX() / pointsPerUnit;
        cam.position.y += input.fingersY() / pointsPerUnit;
    }
    if (active && !fingers && input.wheelY() != 0.0f) zoomAt(cursor, std::pow(1.15f, input.wheelY()));
    if (active && keyboardPan) {
        vec2 move{};
        // Arrows always pan; WASD only while a pan button is held (as in the 3D
        // fly camera), so W/E/R stay free for the transform tools.
        const bool wasd = m_panning;
        if ((wasd && input.keyDown(Key::A)) || input.keyDown(Key::Left)) move.x -= 1.0f;
        if ((wasd && input.keyDown(Key::D)) || input.keyDown(Key::Right)) move.x += 1.0f;
        if ((wasd && input.keyDown(Key::S)) || input.keyDown(Key::Down)) move.y -= 1.0f;
        if ((wasd && input.keyDown(Key::W)) || input.keyDown(Key::Up)) move.y += 1.0f;
        float speed = keyPanSpeed / pointsPerUnit;
        if (input.keyDown(Key::LeftShift) || input.keyDown(Key::RightShift)) speed *= 3.0f;
        cam.position += move * (speed * dt);
    }
    return m_panning;
}

} // namespace ayana::render
