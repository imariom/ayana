#include "ayana/render/Camera.h"

#include <cmath>
#include <tuple>
#include <utility>

namespace ayana::render {

using namespace math;
using platform::Key;

mat4 Camera::view() const { return math::rotation(conjugate(rotation)) * math::translation(-position); }

mat4 Camera::projection(float aspect) const {
    if (orthoHeight <= 0.0f) return perspectiveReverseZ(fovY, aspect, nearPlane, farPlane);
    const float y = orthoHeight * 0.5f, x = y * aspect;
    return orthographicReverseZ(-x, x, -y, y, nearPlane, farPlane);
}

ViewRay Camera::ray(vec2 ndc, float aspect) const {
    if (orthoHeight > 0.0f) {
        const vec3 across = right() * (ndc.x * orthoHeight * 0.5f * aspect) + up() * (ndc.y * orthoHeight * 0.5f);
        return {position + across + forward() * nearPlane, forward()};
    }
    const float h = std::tan(fovY * 0.5f);
    const vec3 to = forward() + right() * (ndc.x * h * aspect) + up() * (ndc.y * h);
    return {position + to * nearPlane, normalize(to)};
}

void Camera::lookAt(vec3 target) {
    const vec3 d = normalize(target - position);
    turnTo(std::atan2(-d.x, -d.z), std::asin(clamp(d.y, -1.0f, 1.0f)));
}

void Camera::level() {
    const vec3 angles = toEuler(rotation);
    turnTo(angles.y, angles.x);
}

bool FlyCameraController::update(Camera& camera, const platform::InputState& input, float dt, bool active) {
    const bool rmb = input.mouseDown(platform::MouseButton::Right);
    if (!m_flying && rmb && active && input.mousePressed(platform::MouseButton::Right)) m_flying = true;
    if (!rmb) m_flying = false;

    vec3 move{}, turn{}; // turn: pitch and yaw
    if (m_flying) {
        turn.y -= input.mouseDeltaX() * lookSensitivity;
        turn.x -= input.mouseDeltaY() * lookSensitivity;
        if (input.wheelY() != 0.0f)
            m_speedMul = clamp(m_speedMul * std::pow(1.15f, input.wheelY()), 0.1f, 20.0f);
        if (input.keyDown(Key::W)) move.z += 1.0f;
        if (input.keyDown(Key::S)) move.z -= 1.0f;
        if (input.keyDown(Key::D)) move.x += 1.0f;
        if (input.keyDown(Key::A)) move.x -= 1.0f;
        if (input.keyDown(Key::E)) move.y += 1.0f;
        if (input.keyDown(Key::Q)) move.y -= 1.0f;
    }

    // Gamepad (always active when the view has focus).
    if (active) {
        auto dead = [](float v) { return std::fabs(v) < 0.15f ? 0.0f : v; };
        using platform::GamepadAxis;
        move.x += dead(input.gamepadAxis(GamepadAxis::LeftX));
        move.z -= dead(input.gamepadAxis(GamepadAxis::LeftY));
        move.y += input.gamepadAxis(GamepadAxis::RightTrigger) - input.gamepadAxis(GamepadAxis::LeftTrigger);
        turn.y -= dead(input.gamepadAxis(GamepadAxis::RightX)) * gamepadLookSpeed * dt;
        turn.x -= dead(input.gamepadAxis(GamepadAxis::RightY)) * gamepadLookSpeed * dt;
    }

    if (turn.x != 0.0f || turn.y != 0.0f) {
        const vec3 angles = toEuler(camera.rotation);
        camera.turnTo(angles.y + turn.y, clamp(angles.x + turn.x, -kHalfPi + 0.01f, kHalfPi - 0.01f));
    }
    if (lengthSq(move) > 0.0f) {
        float speed = baseSpeed * m_speedMul;
        if (input.keyDown(Key::LeftShift) || input.keyDown(Key::RightShift)) speed *= 3.0f;
        const vec3 delta = camera.forward() * move.z + camera.right() * move.x + vec3{0, 1, 0} * move.y;
        camera.position += delta * (speed * dt);
    }
    return m_flying;
}

void orbit(Camera& camera, vec3 pivot, float yaw, float pitch) {
    const vec3 angles = toEuler(camera.rotation);
    const quat before = camera.rotation;
    constexpr float kMost = kHalfPi - 0.01f;
    camera.turnTo(angles.y + yaw, clamp(angles.x + pitch, -kMost, kMost));
    camera.position = pivot + rotate(camera.rotation * conjugate(before), camera.position - pivot);
}

bool OrbitCameraController::update(Camera& camera, const platform::InputState& input, bool active, const std::function<vec3()>& pivot) {
    if (m_drag != ViewDrag::None && (m_byControl ? held == ViewDrag::None : !input.mouseDown(m_button))) m_drag = ViewDrag::None;
    if (m_drag == ViewDrag::None) {
        m_byControl = held != ViewDrag::None;
        if (m_byControl) m_drag = held;
        else if (const StartedDrag started = startedDrag(style, input); active) std::tie(m_drag, m_button) = std::pair{started.drag, started.button};
        if (m_drag != ViewDrag::None) m_pivot = pivot();
    }

    // Two fingers on a trackpad. They keep doing what they began, also while the movement runs out after them.
    const bool fingers = style == NavigationStyle::Blender && m_drag == ViewDrag::None && active && input.fingersMoved();
    if (m_drag == ViewDrag::None && (input.fingersBegan() || (fingers && m_fingers == ViewDrag::None))) {
        m_fingers = blenderDrag(input);
        m_pivot = pivot();
    }
    const ViewDrag doing = fingers ? m_fingers : m_drag;
    const float dx = fingers ? input.fingersX() : input.mouseDeltaX(), dy = fingers ? input.fingersY() : input.mouseDeltaY();
    if (doing == ViewDrag::Orbit && (dx != 0.0f || dy != 0.0f)) {
        if (beforeTurn) beforeTurn();
        orbit(camera, m_pivot, -dx * sensitivity, -dy * sensitivity);
    }
    // How far away the place is, so that sliding and the wheel suit a pebble and a castle. Behind the camera: as if it's near.
    const bool flat = camera.orthoHeight > 0.0f; // the same size at every depth: as if at the depth where the perspective shows as much
    const auto depth = [&](vec3 p) { return flat ? camera.orthoHeight * 0.5f / std::tan(camera.fovY * 0.5f) : std::max(dot(p - camera.position, camera.forward()), 0.5f); };
    const auto zoom = [&](vec3 p, float by) { // by 0.5: half as far
        if (flat) camera.orthoHeight = clamp(camera.orthoHeight * by, 0.05f, 5000.0f);
        else camera.position += camera.forward() * (depth(p) * (1.0f - by));
    };
    if (doing == ViewDrag::Pan) {
        const vec3 by = (camera.right() * -dx + camera.up() * dy) * (depth(m_pivot) * 0.0016f);
        camera.position += by;
        m_pivot += by;
    }
    if (doing == ViewDrag::Zoom && dy != 0.0f) zoom(m_pivot, std::exp(clamp(dy * kZoomPerPoint, -0.7f, 0.7f)));
    if (active && input.pinch() != 1.0f) zoom(pivot(), clamp(1.0f / input.pinch(), 0.5f, 2.0f));
    if (active && doing == ViewDrag::None && input.wheelY() != 0.0f) zoom(pivot(), std::pow(0.88f, clamp(input.wheelY(), -5.0f, 5.0f)));
    return m_drag != ViewDrag::None;
}

} // namespace ayana::render
