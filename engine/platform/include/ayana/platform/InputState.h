#pragma once

#include "ayana/platform/Event.h"

#include <array>
#include <string>

namespace ayana::platform {

// Polled input state built from events. Call beginFrame() before feeding a
// frame's events, then query.
class InputState {
public:
    // Gamepads keep a slot (0 to kMaxPads - 1) from when they connect, in order (M3-G step 9); a pad whose events
    // arrive without GamepadAdded (headless playtests) takes one too.
    static constexpr int kMaxPads = 4;

    void beginFrame();
    void handle(const Event& e);

    bool keyDown(Key k) const { return m_keys[static_cast<usize>(k)]; }
    bool keyPressed(Key k) const { return m_pressed[static_cast<usize>(k)]; }
    bool keyReleased(Key k) const { return m_released[static_cast<usize>(k)]; }
    // Pressed this frame, or repeating while held (for editing text).
    bool keyTyped(Key k) const { return m_typed[static_cast<usize>(k)]; }
    // The text typed this frame (UTF-8), while the window's text input is on.
    const std::string& text() const { return m_text; }
    bool mouseDown(MouseButton b) const { return m_mouse[static_cast<usize>(b)]; }
    bool mousePressed(MouseButton b) const { return m_mousePressed[static_cast<usize>(b)]; }
    bool mouseReleased(MouseButton b) const { return m_mouseReleased[static_cast<usize>(b)]; }
    f32 mouseX() const { return m_mouseX; }
    f32 mouseY() const { return m_mouseY; }
    f32 mouseDeltaX() const { return m_deltaX; }
    f32 mouseDeltaY() const { return m_deltaY; }
    f32 wheelX() const { return m_wheelX; }
    f32 wheelY() const { return m_wheelY; }
    // Two fingers that slide on a trackpad (D-470), in points, and whether they were put down this frame. The wheel has the
    // same movement, for whoever doesn't tell the two apart.
    f32 fingersX() const { return m_fingersX; }
    f32 fingersY() const { return m_fingersY; }
    bool fingersBegan() const { return m_fingersBegan; }
    bool fingersMoved() const { return m_fingersX != 0.0f || m_fingersY != 0.0f; }
    f32 pinch() const { return m_pinch; } // how much farther apart two fingers went: 1 when they didn't
    // Any pad: a button held on any, an axis's value farthest from 0.
    f32 gamepadAxis(GamepadAxis a) const { return padAxis(-1, a); }
    bool gamepadDown(GamepadButton b) const { return padDown(-1, b); }
    // One pad by slot, or -1 for any.
    bool padConnected(int slot) const { return slot >= 0 && slot < kMaxPads && m_pads[static_cast<usize>(slot)].connected; }
    u32 padId(int slot) const { return padConnected(slot) ? m_pads[static_cast<usize>(slot)].id : 0; }
    int padCount() const;
    bool padDown(int slot, GamepadButton b) const;
    bool padPressed(int slot, GamepadButton b) const;
    bool padReleased(int slot, GamepadButton b) const;
    f32 padAxis(int slot, GamepadAxis a) const;
    // A key, mouse button or pad button went down this frame ("press any key").
    bool anyPressed() const;

    // Releases every key and button (e.g. when the window loses focus).
    void releaseAll();
    // The game UI took the mouse this frame (D-107): the game sees no buttons held or pressed.
    void consumeMouse() {
        m_mouse.fill(false);
        m_mousePressed.fill(false);
        m_mouseReleased.fill(false);
    }
    // ... and these keys, and the gamepad's buttons (navigating a menu, D-108).
    void consumeKey(Key k) {
        m_keys[static_cast<usize>(k)] = false;
        m_pressed[static_cast<usize>(k)] = false;
    }
    void consumeWheel() {
        m_wheelX = m_wheelY = m_fingersX = m_fingersY = 0.0f;
        m_fingersBegan = false;
        m_pinch = 1.0f;
    }
    // Every key and the typed text: a text field is being edited (D-111).
    void consumeKeys() {
        m_keys.fill(false);
        m_pressed.fill(false);
        m_typed.fill(false);
        m_text.clear();
    }
    void consumeGamepad();

private:
    struct Pad {
        u32 id = 0;
        bool connected = false;
        std::array<bool, static_cast<usize>(GamepadButton::Count)> down{}, pressed{}, released{};
        std::array<f32, static_cast<usize>(GamepadAxis::Count)> axes{};
    };
    Pad* padFor(u32 id, bool connect);

    std::array<bool, static_cast<usize>(Key::Count)> m_keys{};
    std::array<bool, static_cast<usize>(Key::Count)> m_pressed{};
    std::array<bool, static_cast<usize>(Key::Count)> m_released{};
    std::array<bool, static_cast<usize>(Key::Count)> m_typed{};
    std::string m_text;
    std::array<bool, static_cast<usize>(MouseButton::Count)> m_mouse{};
    std::array<bool, static_cast<usize>(MouseButton::Count)> m_mousePressed{};
    std::array<bool, static_cast<usize>(MouseButton::Count)> m_mouseReleased{};
    std::array<Pad, kMaxPads> m_pads{};
    f32 m_mouseX = 0, m_mouseY = 0, m_deltaX = 0, m_deltaY = 0, m_wheelX = 0, m_wheelY = 0;
    f32 m_fingersX = 0, m_fingersY = 0, m_pinch = 1;
    bool m_fingersBegan = false;
};

} // namespace ayana::platform
