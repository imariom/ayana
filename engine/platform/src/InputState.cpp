#include "ayana/platform/InputState.h"

namespace ayana::platform {

void InputState::beginFrame() {
    m_pressed.fill(false);
    m_typed.fill(false);
    m_text.clear();
    m_mousePressed.fill(false);
    m_deltaX = m_deltaY = 0.0f;
    m_wheelY = 0.0f;
}

void InputState::releaseAll() {
    m_keys.fill(false);
    m_mouse.fill(false);
    m_pad.fill(false);
}

void InputState::handle(const Event& e) {
    switch (e.type) {
    case EventType::KeyDown:
        if (!e.repeat) m_pressed[static_cast<usize>(e.key)] = true;
        m_typed[static_cast<usize>(e.key)] = true;
        m_keys[static_cast<usize>(e.key)] = true;
        break;
    case EventType::KeyUp: m_keys[static_cast<usize>(e.key)] = false; break;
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
    case EventType::MouseButtonUp: m_mouse[static_cast<usize>(e.mouseButton)] = false; break;
    case EventType::MouseWheel: m_wheelY += e.wheelY; break;
    case EventType::GamepadButtonDown: m_pad[static_cast<usize>(e.gamepadButton)] = true; break;
    case EventType::GamepadButtonUp: m_pad[static_cast<usize>(e.gamepadButton)] = false; break;
    case EventType::GamepadAxisMoved: m_axes[static_cast<usize>(e.gamepadAxis)] = e.axisValue; break;
    case EventType::TextInput: m_text += e.text; break;
    case EventType::WindowFocusLost: releaseAll(); break;
    default: break;
    }
}

} // namespace ayana::platform
