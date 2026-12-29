#pragma once

// Named input actions (M3-G step 10, D-173, D-182): "jump", "move", ... bound to keys, mouse buttons and gamepad
// controls. Project Settings > Input defines them; scripts read them and may rebind them at runtime.
//
// A binding is text:
//   one control       "space", "mouse_left", "pad_a", "pad_left_x", "-pad_left_y" (a flipped axis),
//                     "pad_left_stick" / "pad_right_stick" (a vector, y up)
//   two, for an axis  "a/d"          negative / positive
//   four, for a vector "a/d/s/w"     left / right / down / up
// Button actions take one control (a pad axis counts past 0.5); axis actions one control or two; vector actions a
// stick or four controls. Gamepad controls read any pad. Sticks and pad axes have a dead zone of 0.2.

#include "ayana/core/Types.h"
#include "ayana/math/Math.h"
#include "ayana/platform/Input.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ayana::platform {

class InputState;

class InputActions {
public:
    enum class Kind : u8 { Button, Axis, Vector };
    struct Definition {
        std::string name;
        Kind kind = Kind::Button;
        std::vector<std::string> bindings;
    };

    static std::optional<Kind> kindFromName(std::string_view name); // "button", "axis", "vector"
    static std::string_view kindName(Kind kind);
    // Lower-case letters, digits and '_', starting with a letter; up to 64.
    static bool validName(std::string_view name);
    // Why `binding` can't bind an action of this kind, or "" if it can.
    static std::string check(Kind kind, std::string_view binding);
    // The binding as stored: lower case, no spaces.
    static std::string normalize(std::string_view binding);
    // The actions every project has unless it defines one by the same name: "horizontal" and "vertical" (axes)
    // and "move" (a vector), from the arrows, WASD, the left stick and the d-pad.
    static std::vector<Definition> builtIns();

    // Replaces every action: the project's, then the built-ins it doesn't name. Bad names, duplicates and bindings
    // are left out; each is described in the result.
    std::vector<std::string> define(const std::vector<Definition>& project);

    bool has(std::string_view name) const { return find(name) != nullptr; }
    std::optional<Kind> kind(std::string_view name) const;
    std::vector<std::string> names() const;
    // The action's bindings now (empty if there's no such action).
    const std::vector<std::string>& bindings(std::string_view name) const;
    // Whether the bindings are the ones the action was defined with.
    bool isDefault(std::string_view name) const;
    // Sets binding `slot` (0-based; the count adds one), or removes it when `binding` is empty. "" on success,
    // else why not (nothing changes).
    std::string setBinding(std::string_view name, usize slot, std::string_view binding);
    // Replaces all the action's bindings (rebinds read back from save data); bad ones are left out and described.
    std::vector<std::string> setBindings(std::string_view name, const std::vector<std::string>& bindings);
    // Back to the definition's bindings.
    void reset(std::string_view name);

    // Reading. `in` null reads as nothing held. Any kind is down past 0.5 (an axis's size, a vector's length).
    bool down(std::string_view name, const InputState* in) const;
    bool pressed(std::string_view name, const InputState* in) const;  // down now, not at the last endFrame
    bool released(std::string_view name, const InputState* in) const; // down at the last endFrame, not now
    // A button reads 0 or 1; an axis -1 to 1 (the binding pushed farthest); a vector its x.
    float axis(std::string_view name, const InputState* in) const;
    // A vector action's value, at most 1 long (the binding pushed farthest); an axis gives (value, 0).
    math::vec2 vector(std::string_view name, const InputState* in) const;
    // Remembers what's down, for the next frame's pressed / released. Call once a frame, after the scripts ran.
    void endFrame(const InputState* in);

    // Every action's value now, in their order; and the other way: actions that have these values, whatever is held (another player's,
    // whose bindings may be others). Too few leave the rest at 0.
    std::vector<math::vec2> values(const InputState* in) const;
    void give(const std::vector<math::vec2>& values);
    usize count() const { return m_actions.size(); }
    Kind kindAt(usize i) const { return m_actions[i].definition.kind; }

    // A binding for the first key, mouse button or pad button that went down this frame, or "": for a controls
    // menu's "press a key".
    static std::string lastPressed(const InputState& in);

private:
    struct Control {
        enum class Type : u8 { Key, Mouse, PadButton, PadAxis, Stick } type = Type::Key;
        Key key = Key::Unknown;
        MouseButton mouse = MouseButton::Left;
        GamepadButton button = GamepadButton::South;
        GamepadAxis axis = GamepadAxis::LeftX;
        bool rightStick = false;
        bool flip = false;
    };
    struct Binding {
        std::vector<Control> parts;
    };
    struct Action {
        Definition definition;
        std::vector<std::string> bindings;
        std::vector<Binding> parsed;
        bool wasDown = false;
        std::optional<math::vec2> given;
    };

    static std::optional<Binding> parse(Kind kind, std::string_view text, std::string& error);
    static float value(const Control& c, const InputState& in);
    static math::vec2 stick(const Control& c, const InputState& in);
    static math::vec2 read(const Action& a, const InputState* in); // x only for buttons and axes
    const Action* find(std::string_view name) const;
    Action* find(std::string_view name);

    std::vector<Action> m_actions;
};

} // namespace ayana::platform
