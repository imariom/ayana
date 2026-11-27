#include "ayana/render/Camera.h"

#include <cmath>

namespace ayana::render {

using namespace math;
using platform::Key;

vec3 Camera::forward() const {
    const float cp = std::cos(pitch);
    return {-std::sin(yaw) * cp, std::sin(pitch), -std::cos(yaw) * cp};
}

vec3 Camera::right() const { return {std::cos(yaw), 0.0f, -std::sin(yaw)}; }

mat4 Camera::view() const { return math::lookAt(position, position + forward(), {0.0f, 1.0f, 0.0f}); }

mat4 Camera::projection(float aspect) const { return perspectiveReverseZ(fovY, aspect, nearPlane, farPlane); }

void Camera::lookAt(vec3 target) {
    const vec3 d = normalize(target - position);
    pitch = std::asin(clamp(d.y, -1.0f, 1.0f));
    yaw = std::atan2(-d.x, -d.z);
}

bool FlyCameraController::update(Camera& camera, const platform::InputState& input, float dt, bool active) {
    const bool rmb = input.mouseDown(platform::MouseButton::Right);
    if (!m_flying && rmb && active && input.mousePressed(platform::MouseButton::Right)) m_flying = true;
    if (!rmb) m_flying = false;

    vec3 move{};
    if (m_flying) {
        camera.yaw -= input.mouseDeltaX() * lookSensitivity;
        camera.pitch -= input.mouseDeltaY() * lookSensitivity;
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
        camera.yaw -= dead(input.gamepadAxis(GamepadAxis::RightX)) * gamepadLookSpeed * dt;
        camera.pitch -= dead(input.gamepadAxis(GamepadAxis::RightY)) * gamepadLookSpeed * dt;
    }

    camera.pitch = clamp(camera.pitch, -kHalfPi + 0.01f, kHalfPi - 0.01f);
    if (lengthSq(move) > 0.0f) {
        float speed = baseSpeed * m_speedMul;
        if (input.keyDown(Key::LeftShift) || input.keyDown(Key::RightShift)) speed *= 3.0f;
        const vec3 delta = camera.forward() * move.z + camera.right() * move.x + vec3{0, 1, 0} * move.y;
        camera.position += delta * (speed * dt);
    }
    return m_flying;
}

} // namespace ayana::render
