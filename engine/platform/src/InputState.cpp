#include "ayana/platform/InputState.h"

#include <cmath>

namespace ayana::platform {

void InputState::beginFrame() {
    m_pressed.fill(false);
    m_released.fill(false);
    m_typed.fill(false);
    m_text.clear();
    m_mousePressed.fill(false);
    m_mouseReleased.fill(false);
    m_deltaX = m_deltaY = 0.0f;
    consumeWheel();
    for (Pad& p : m_pads) {
        p.pressed.fill(false);
        p.released.fill(false);
    }
}

void InputState::releaseAll() {
    m_keys.fill(false);
    m_mouse.fill(false);
    for (Pad& p : m_pads) p.down.fill(false);
}

void InputState::consumeGamepad() {
    for (Pad& p : m_pads) {
        p.down.fill(false);
        p.pressed.fill(false);
        p.released.fill(false);
        p.axes.fill(0.0f);
    }
}

InputState::Pad* InputState::padFor(u32 id, bool connect) {
    for (Pad& p : m_pads)
        if (p.connected && p.id == id) return &p;
    if (!connect) return nullptr;
    for (Pad& p : m_pads)
        if (!p.connected) {
            p = Pad{};
            p.id = id;
            p.connected = true;
            return &p;
        }
    return nullptr; // more pads than slots: the extra ones are ignored
}

int InputState::padCount() const {
    int n = 0;
    for (const Pad& p : m_pads) n += p.connected ? 1 : 0;
    return n;
}

bool InputState::padDown(int slot, GamepadButton b) const {
    const usize i = static_cast<usize>(b);
    if (slot >= 0) return padConnected(slot) && m_pads[static_cast<usize>(slot)].down[i];
    for (const Pad& p : m_pads)
        if (p.connected && p.down[i]) return true;
    return false;
}

bool InputState::padPressed(int slot, GamepadButton b) const {
    const usize i = static_cast<usize>(b);
    if (slot >= 0) return padConnected(slot) && m_pads[static_cast<usize>(slot)].pressed[i];
    for (const Pad& p : m_pads)
        if (p.connected && p.pressed[i]) return true;
    return false;
}

bool InputState::padReleased(int slot, GamepadButton b) const {
    const usize i = static_cast<usize>(b);
    if (slot >= 0) return padConnected(slot) && m_pads[static_cast<usize>(slot)].released[i];
    for (const Pad& p : m_pads)
        if (p.connected && p.released[i]) return true;
    return false;
}

f32 InputState::padAxis(int slot, GamepadAxis a) const {
    const usize i = static_cast<usize>(a);
    if (slot >= 0) return padConnected(slot) ? m_pads[static_cast<usize>(slot)].axes[i] : 0.0f;
    f32 best = 0.0f;
    for (const Pad& p : m_pads)
        if (p.connected && std::abs(p.axes[i]) > std::abs(best)) best = p.axes[i];
    return best;
}

bool InputState::anyPressed() const {
    for (const bool b : m_pressed)
        if (b) return true;
    for (const bool b : m_mousePressed)
        if (b) return true;
    for (const Pad& p : m_pads)
        for (const bool b : p.pressed)
            if (b) return true;
    return false;
}

void InputState::handle(const Event& e) {
    switch (e.type) {
    case EventType::KeyDown:
        if (!e.repeat) m_pressed[static_cast<usize>(e.key)] = true;
        m_typed[static_cast<usize>(e.key)] = true;
        m_keys[static_cast<usize>(e.key)] = true;
        break;
    case EventType::KeyUp:
        if (m_keys[static_cast<usize>(e.key)]) m_released[static_cast<usize>(e.key)] = true;
        m_keys[static_cast<usize>(e.key)] = false;
        break;
    case EventType::MouseMove:
        m_mouseX = e.x;
        m_mouseY = e.y;
        m_deltaX += e.dx;
        m_deltaY += e.dy;
        break;
    case EventType::MouseButtonDown:
        m_mouse[static_cast<usize>(e.mouseButton)] = true;
        m_mousePressed[static_cast<usize>(e.mouseButton)] = true;
        break;
    case EventType::MouseButtonUp:
        if (m_mouse[static_cast<usize>(e.mouseButton)]) m_mouseReleased[static_cast<usize>(e.mouseButton)] = true;
        m_mouse[static_cast<usize>(e.mouseButton)] = false;
        break;
    case EventType::MouseWheel:
        m_wheelX += e.wheelX;
        m_wheelY += e.wheelY;
        if (e.trackpad) {
            m_fingersX += e.dx;
            m_fingersY += e.dy;
            m_fingersBegan = m_fingersBegan || e.began;
        }
        break;
    case EventType::Pinch:
        if (e.scale > 0.0f) m_pinch *= e.scale;
        break;
    case EventType::GamepadAdded: padFor(e.gamepadId, true); break;
    case EventType::GamepadRemoved:
        if (Pad* p = padFor(e.gamepadId, false)) *p = Pad{};
        break;
    case EventType::GamepadButtonDown:
        if (Pad* p = padFor(e.gamepadId, true)) {
            const usize i = static_cast<usize>(e.gamepadButton);
            if (!p->down[i]) p->pressed[i] = true;
            p->down[i] = true;
        }
        break;
    case EventType::GamepadButtonUp:
        if (Pad* p = padFor(e.gamepadId, true)) {
            const usize i = static_cast<usize>(e.gamepadButton);
            if (p->down[i]) p->released[i] = true;
            p->down[i] = false;
        }
        break;
    case EventType::GamepadAxisMoved:
        if (Pad* p = padFor(e.gamepadId, true)) p->axes[static_cast<usize>(e.gamepadAxis)] = e.axisValue;
        break;
    case EventType::TextInput: m_text += e.text; break;
    case EventType::WindowFocusLost: releaseAll(); break;
    default: break;
    }
}

} // namespace ayana::platform
