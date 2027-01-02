#pragma once

#include "ayana/math/Math.h"
#include "ayana/platform/InputState.h"
#include "ayana/render/Navigation.h"

#include <functional>

namespace ayana::render {

struct ViewRay {
    math::vec3 origin;
    math::vec3 direction; // one unit long
};

// A camera in 3D space, perspective or orthographic. Unturned it looks down -Z with +Y up.
struct Camera {
    math::vec3 position{0.0f, 2.0f, 6.0f};
    math::quat rotation = math::quat::fromEuler({-0.25f, 0.0f, 0.0f});
    float fovY = math::radians(60.0f);
    float orthoHeight = 0.0f; // more than 0: orthographic, with this many world units from the bottom to the top
    float nearPlane = 0.05f;
    float farPlane = 500.0f;

    math::vec3 forward() const { return math::rotate(rotation, {0, 0, -1}); }
    math::vec3 right() const { return math::rotate(rotation, {1, 0, 0}); }
    math::vec3 up() const { return math::rotate(rotation, {0, 1, 0}); }
    math::mat4 view() const;
    math::mat4 projection(float aspect) const; // reverse-Z

    // What's seen at a place in the picture: x and y from -1 (left, bottom) to 1 (right, top). It starts at the near plane.
    ViewRay ray(math::vec2 ndc, float aspect) const;

    // Turned left by `yaw` and up by `pitch` (radians), level with the horizon.
    void turnTo(float yaw, float pitch) { rotation = math::quat::fromEuler({pitch, yaw, 0.0f}); }
    // Points the camera at `target` from its current position, level with the horizon.
    void lookAt(math::vec3 target);
    // Takes out any roll.
    void level();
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

// Turns a view around a place, slides it, and comes closer, as 3D tools do: with the buttons of its `style`, and the wheel.
class OrbitCameraController {
public:
    // `pivot` is asked when a drag or a wheel step starts. Returns true while the view is being dragged.
    bool update(Camera& camera, const platform::InputState& input, bool active, const std::function<math::vec3()>& pivot);

    float sensitivity = 0.008f; // radians per point of mouse motion
    NavigationStyle style = NavigationStyle::Ayana;
    ViewDrag held = ViewDrag::None;    // a control on the screen that's being dragged does this, whatever the buttons are for
    std::function<void()> beforeTurn;  // called each time the view is about to turn: a flat view isn't flat any more

private:
    ViewDrag m_drag = ViewDrag::None;
    ViewDrag m_fingers = ViewDrag::None; // what two fingers on a trackpad do, from when they're put down
    bool m_byControl = false; // it came from `held`
    platform::MouseButton m_button = platform::MouseButton::Middle;
    math::vec3 m_pivot{};
};

// Moves the camera around `pivot` by `yaw` (left) and `pitch` (up, short of straight up or down), in radians. The pivot stays
// where it is in the picture.
void orbit(Camera& camera, math::vec3 pivot, float yaw, float pitch);

} // namespace ayana::render
