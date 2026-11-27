#pragma once

#include "ayana/math/Math.h"
#include "ayana/platform/InputState.h"

namespace ayana::render {

// Perspective camera described by position + yaw/pitch (radians).
// Yaw 0 looks down -Z; positive pitch looks up.
struct Camera {
    math::vec3 position{0.0f, 2.0f, 6.0f};
    float yaw = 0.0f;
    float pitch = -0.25f;
    float fovY = math::radians(60.0f);
    float nearPlane = 0.05f;
    float farPlane = 500.0f;

    math::vec3 forward() const;
    math::vec3 right() const;
    math::mat4 view() const;
    math::mat4 projection(float aspect) const; // reverse-Z

    // Points the camera at `target` from its current position.
    void lookAt(math::vec3 target);
};

// "Hold right mouse + WASD to fly" controls, as in most DCC tools.
//   RMB + mouse: look      W/S: forward/back   A/D: left/right
//   Q/E: down/up          Shift: 3x faster     Wheel (while flying): speed
//   Gamepad: left stick move, right stick look, triggers down/up.
class FlyCameraController {
public:
    // `active` = input is directed at this view (e.g. viewport hovered).
    // Returns true while the camera is being flown (RMB held).
    bool update(Camera& camera, const platform::InputState& input, float dt, bool active);

    float speedMultiplier() const { return m_speedMul; }
    float baseSpeed = 4.0f;          // meters per second
    float lookSensitivity = 0.0035f; // radians per point of mouse motion
    float gamepadLookSpeed = 2.5f;   // radians per second

private:
    float m_speedMul = 1.0f;
    bool m_flying = false;
};

} // namespace ayana::render
