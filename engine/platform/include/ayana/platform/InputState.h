#pragma once

#include "ayana/platform/Event.h"

#include <array>
#include <string>

namespace ayana::platform {

// Polled input state built from events. Call beginFrame() before feeding a
// frame's events, then query.
class InputState {
public:
    void beginFrame();
    void handle(const Event& e);

    bool keyDown(Key k) const { return m_keys[static_cast<usize>(k)]; }
    bool keyPressed(Key k) const { return m_pressed[static_cast<usize>(k)]; }
    // Pressed this frame, or repeating while held (for editing text).
    bool keyTyped(Key k) const { return m_typed[static_cast<usize>(k)]; }
    // The text typed this frame (UTF-8), while the window's text input is on.
    const std::string& text() const { return m_text; }
    bool mouseDown(MouseButton b) const { return m_mouse[static_cast<usize>(b)]; }
    bool mousePressed(MouseButton b) const { return m_mousePressed[static_cast<usize>(b)]; }
    f32 mouseX() const { return m_mouseX; }
    f32 mouseY() const { return m_mouseY; }
    f32 mouseDeltaX() const { return m_deltaX; }
    f32 mouseDeltaY() const { return m_deltaY; }
    f32 wheelY() const { return m_wheelY; }
    f32 gamepadAxis(GamepadAxis a) const { return m_axes[static_cast<usize>(a)]; }
    bool gamepadDown(GamepadButton b) const { return m_pad[static_cast<usize>(b)]; }

    // Releases every key and button (e.g. when the window loses focus).
    void releaseAll();
    // The game UI took the mouse this frame (D-107): the game sees no buttons held or pressed.
    void consumeMouse() {
        m_mouse.fill(false);
        m_mousePressed.fill(false);
    }
    // ... and these keys, and the gamepad's buttons (navigating a menu, D-108).
    void consumeKey(Key k) {
        m_keys[static_cast<usize>(k)] = false;
        m_pressed[static_cast<usize>(k)] = false;
    }
    void consumeWheel() { m_wheelY = 0.0f; }
    // Every key and the typed text: a text field is being edited (D-111).
    void consumeKeys() {
        m_keys.fill(false);
        m_pressed.fill(false);
        m_typed.fill(false);
        m_text.clear();
    }
    void consumeGamepad() {
        m_pad.fill(false);
        m_axes.fill(0.0f);
    }

private:
    std::array<bool, static_cast<usize>(Key::Count)> m_keys{};
    std::array<bool, static_cast<usize>(Key::Count)> m_pressed{};
    std::array<bool, static_cast<usize>(Key::Count)> m_typed{};
    std::string m_text;
    std::array<bool, static_cast<usize>(MouseButton::Count)> m_mouse{};
    std::array<bool, static_cast<usize>(MouseButton::Count)> m_mousePressed{};
    std::array<bool, static_cast<usize>(GamepadButton::Count)> m_pad{};
    std::array<f32, static_cast<usize>(GamepadAxis::Count)> m_axes{};
    f32 m_mouseX = 0, m_mouseY = 0, m_deltaX = 0, m_deltaY = 0, m_wheelY = 0;
};

} // namespace ayana::platform
