#include "ayana/render/Camera.h"

#include <cmath>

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

} // namespace ayana::render
