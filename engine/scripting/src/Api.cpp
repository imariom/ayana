// The script API (Api.h; D-053). Behaviour moved here unchanged from the hand-written Lua bindings, which now
// call these functions.

#include "ayana/scripting/Api.h"
#include "ayana/scripting/SaveData.h"

#include "ayana/audio/AudioEngine.h"
#include "ayana/core/Log.h"
#include "ayana/platform/InputState.h"
#include "ayana/reflect/Registry.h"
#include "ayana/scene/PhysicsSystem2D.h"
#include "ayana/render/Camera2D.h"
#include "ayana/scene/Ui.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <cmath>
#include <format>
#include <initializer_list>

namespace ayana::scripting::api {

namespace {

using scene::kNoEntity;

// Every entity function starts here: false (and an error) if the entity is gone.
bool alive(Context& ctx, EntityId e) {
    if (ctx.scene && ctx.scene->exists(e)) return true;
    ctx.fail("the entity was destroyed");
    return false;
}

// NaN and infinity (a division by zero, usually) are refused where a script writes them.
bool finite(Context& ctx, std::string_view what, std::initializer_list<float> values) {
    for (const float v : values)
        if (!std::isfinite(v)) {
            ctx.fail(std::format("{}: a value is not a finite number (NaN or infinity; a division by zero?)", what));
            return false;
        }
    return true;
}
bool finite(Context& ctx, std::string_view what, math::vec3 v) { return finite(ctx, what, {v.x, v.y, v.z}); }

float worldAngle(const math::mat4& w) { return std::atan2(w.cols[0].y, w.cols[0].x); }

const physics::BodyId* bodyOf(Context& ctx, EntityId e) {
    const scene::RigidBody2D* rb = ctx.scene->get<scene::RigidBody2D>(e);
    if (!ctx.physics || !ctx.physics->world() || !rb || !rb->body.valid()) return nullptr;
    return &rb->body;
}

void syncBody(Context& ctx, EntityId e) {
    if (ctx.physics) ctx.physics->syncTransform(*ctx.scene, e);
}

// After adding or removing a component during Play: rebuild the entity's physics bodies.
void refreshPhysics(Context& ctx, EntityId e) {
    if (!ctx.physics || !ctx.physics->running()) return;
    ctx.physics->removeEntity(*ctx.scene, e);
    ctx.physics->addEntity(*ctx.scene, e);
}

std::optional<EntityId> some(EntityId e) { return e == kNoEntity ? std::nullopt : std::optional<EntityId>(e); }


bool inputActive(const Context& ctx) { return ctx.input && ctx.inputEnabled; }

// "shift", "ctrl", "alt" and "super" name the left key and cover both sides; "left_shift" ... name one.
std::optional<platform::Key> otherSide(std::string_view name) {
    using platform::Key;
    if (name == "shift") return Key::RightShift;
    if (name == "ctrl") return Key::RightCtrl;
    if (name == "alt") return Key::RightAlt;
    if (name == "super") return Key::RightSuper;
    return std::nullopt;
}

std::string lower(std::string_view s) {
    std::string out(s);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

// A key test (down, pressed, released) by name, both sides for the modifier names. An error for an unknown name.
template <typename Test>
bool keyTest(Context& ctx, const char* what, std::string_view key, Test test) {
    const auto k = keyFromName(key);
    if (!k) {
        ctx.fail(std::format("input.{}: unknown key '{}'", what, key));
        return false;
    }
    if (!inputActive(ctx)) return false;
    if (test(*ctx.input, *k)) return true;
    const auto other = otherSide(lower(key));
    return other && test(*ctx.input, *other);
}

std::optional<platform::MouseButton> mouseButton(Context& ctx, const char* what, std::string_view name) {
    if (const auto b = mouseButtonFromName(name)) return b;
    ctx.fail(std::format("input.{}: unknown mouse button '{}' (left, right, middle, x1, x2)", what, name));
    return std::nullopt;
}

std::optional<platform::GamepadButton> padButton(Context& ctx, const char* what, std::string_view name) {
    if (const auto b = padButtonFromName(name)) return b;
    ctx.fail(std::format("input.{}: unknown gamepad button '{}'", what, name));
    return std::nullopt;
}

// The pad's slot (0 to 3), -1 for any; nullopt (an error) for a number out of 1 to 4.
std::optional<int> padSlot(Context& ctx, const char* what, std::optional<i32> pad) {
    if (!pad) return -1;
    if (*pad < 1 || *pad > platform::InputState::kMaxPads) {
        ctx.fail(std::format("input.{}: pads are numbered 1 to {}, not {}", what, platform::InputState::kMaxPads, *pad));
        return std::nullopt;
    }
    return *pad - 1;
}

} // namespace

// The component types scripts may use: reflected components, except the Scene-managed Hierarchy (Transient).
const reflect::TypeInfo* scriptableComponent(std::string_view name) {
    const reflect::TypeInfo* t = reflect::registry().find(name);
    return t && t->isComponent() && !t->attributes.flag("Transient") && !t->attributes.flag("NoScript") ? t : nullptr;
}

std::optional<platform::MouseButton> mouseButtonFromName(std::string_view name) {
    using platform::MouseButton;
    static const std::pair<const char*, MouseButton> names[] = {{"left", MouseButton::Left}, {"right", MouseButton::Right},
                                                               {"middle", MouseButton::Middle}, {"x1", MouseButton::X1},
                                                               {"x2", MouseButton::X2}};
    for (const auto& [n, b] : names)
        if (lower(name) == n) return b;
    return std::nullopt;
}

std::optional<platform::GamepadButton> padButtonFromName(std::string_view name) {
    using platform::GamepadButton;
    static const std::pair<const char*, GamepadButton> names[] = {
        {"a", GamepadButton::South},          {"b", GamepadButton::East},
        {"x", GamepadButton::West},           {"y", GamepadButton::North},
        {"back", GamepadButton::Back},        {"guide", GamepadButton::Guide},
        {"start", GamepadButton::Start},      {"left_stick", GamepadButton::LeftStick},
        {"right_stick", GamepadButton::RightStick}, {"left_shoulder", GamepadButton::LeftShoulder},
        {"right_shoulder", GamepadButton::RightShoulder}, {"dpad_up", GamepadButton::DpadUp},
        {"dpad_down", GamepadButton::DpadDown}, {"dpad_left", GamepadButton::DpadLeft},
        {"dpad_right", GamepadButton::DpadRight}};
    for (const auto& [n, b] : names)
        if (lower(name) == n) return b;
    return std::nullopt;
}

std::optional<platform::GamepadAxis> padAxisFromName(std::string_view name) {
    using platform::GamepadAxis;
    static const std::pair<const char*, GamepadAxis> names[] = {
        {"left_x", GamepadAxis::LeftX},   {"left_y", GamepadAxis::LeftY},
        {"right_x", GamepadAxis::RightX}, {"right_y", GamepadAxis::RightY},
        {"left_trigger", GamepadAxis::LeftTrigger}, {"right_trigger", GamepadAxis::RightTrigger}};
    for (const auto& [n, a] : names)
        if (lower(name) == n) return a;
    return std::nullopt;
}

std::optional<platform::Key> keyFromName(std::string_view keyName) {
    using platform::Key;
    std::string name(keyName);
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (name.size() == 1 && name[0] >= 'a' && name[0] <= 'z')
        return static_cast<Key>(static_cast<int>(Key::A) + (name[0] - 'a'));
    if (name.size() == 1 && name[0] >= '0' && name[0] <= '9')
        return static_cast<Key>(static_cast<int>(Key::Num0) + (name[0] - '0'));
    if (name.size() >= 2 && name.size() <= 3 && name[0] == 'f') { // f1 .. f12
        const int n = std::atoi(name.c_str() + 1);
        if (n >= 1 && n <= 12 && std::to_string(n) == name.substr(1)) return static_cast<Key>(static_cast<int>(Key::F1) + n - 1);
    }
    if (name.size() == 3 && name[0] == 'k' && name[1] == 'p' && name[2] >= '0' && name[2] <= '9') // kp0 .. kp9
        return static_cast<Key>(static_cast<int>(Key::Keypad0) + (name[2] - '0'));
    static const std::pair<const char*, Key> named[] = {
        {"space", Key::Space}, {"enter", Key::Enter}, {"escape", Key::Escape}, {"tab", Key::Tab},
        {"backspace", Key::Backspace}, {"delete", Key::Delete}, {"insert", Key::Insert}, {"home", Key::Home},
        {"end", Key::End}, {"page_up", Key::PageUp}, {"page_down", Key::PageDown},
        {"left", Key::Left}, {"right", Key::Right}, {"up", Key::Up}, {"down", Key::Down},
        {"shift", Key::LeftShift}, {"ctrl", Key::LeftCtrl}, {"alt", Key::LeftAlt}, {"super", Key::LeftSuper},
        {"left_shift", Key::LeftShift}, {"right_shift", Key::RightShift}, {"left_ctrl", Key::LeftCtrl},
        {"right_ctrl", Key::RightCtrl}, {"left_alt", Key::LeftAlt}, {"right_alt", Key::RightAlt},
        {"left_super", Key::LeftSuper}, {"right_super", Key::RightSuper},
        {"minus", Key::Minus}, {"equals", Key::Equals}, {"left_bracket", Key::LeftBracket},
        {"right_bracket", Key::RightBracket}, {"backslash", Key::Backslash}, {"semicolon", Key::Semicolon},
        {"apostrophe", Key::Apostrophe}, {"comma", Key::Comma}, {"period", Key::Period}, {"slash", Key::Slash},
        {"grave", Key::Grave}, {"caps_lock", Key::CapsLock}, {"num_lock", Key::NumLock},
        {"scroll_lock", Key::ScrollLock}, {"print_screen", Key::PrintScreen}, {"pause", Key::Pause},
        {"kp_period", Key::KeypadPeriod}, {"kp_divide", Key::KeypadDivide}, {"kp_multiply", Key::KeypadMultiply},
        {"kp_minus", Key::KeypadMinus}, {"kp_plus", Key::KeypadPlus}, {"kp_enter", Key::KeypadEnter}};
    for (const auto& [n, k] : named)
        if (name == n) return k;
    return std::nullopt;
}

// --- Entity: properties ------------------------------------------------------------------------------------

std::string entity_name(Context& ctx, EntityId e) { return alive(ctx, e) ? ctx.scene->info(e).name : std::string(); }
void entity_set_name(Context& ctx, EntityId e, std::string_view name) {
    if (alive(ctx, e)) ctx.scene->info(e).name = name;
}

std::string entity_tag(Context& ctx, EntityId e) { return alive(ctx, e) ? ctx.scene->info(e).tag : std::string(); }
void entity_set_tag(Context& ctx, EntityId e, std::string_view tag) {
    if (alive(ctx, e)) ctx.scene->info(e).tag = tag;
}

i64 entity_id(Context& ctx, EntityId e) { return alive(ctx, e) ? static_cast<i64>(e.index) : 0; }

bool entity_active(Context& ctx, EntityId e) { return alive(ctx, e) && ctx.scene->info(e).active; }
void entity_set_active(Context& ctx, EntityId e, bool active) {
    if (alive(ctx, e)) ctx.scene->info(e).active = active;
}

math::vec3 entity_position(Context& ctx, EntityId e) {
    if (!alive(ctx, e)) return {};
    const math::mat4 w = ctx.scene->worldMatrix(e);
    return {w.cols[3].x, w.cols[3].y, w.cols[3].z};
}
void entity_set_position(Context& ctx, EntityId e, math::vec3 position) {
    if (!finite(ctx, "position", position)) return;
    if (!alive(ctx, e)) return;
    scene::Scene& s = *ctx.scene;
    const EntityId parent = s.parent(e);
    const math::mat4 pw = parent != kNoEntity ? s.worldMatrix(parent) : math::mat4::identity();
    s.transform(e).position = math::transformPoint(math::inverse(pw), position);
    syncBody(ctx, e);
}

math::vec3 entity_local_position(Context& ctx, EntityId e) {
    return alive(ctx, e) ? ctx.scene->transform(e).position : math::vec3{};
}
void entity_set_local_position(Context& ctx, EntityId e, math::vec3 position) {
    if (!finite(ctx, "local position", position)) return;
    if (!alive(ctx, e)) return;
    ctx.scene->transform(e).position = position;
    syncBody(ctx, e);
}

float entity_rotation(Context& ctx, EntityId e) {
    return alive(ctx, e) ? math::degrees(worldAngle(ctx.scene->worldMatrix(e))) : 0.0f;
}
void entity_set_rotation(Context& ctx, EntityId e, float degrees) {
    if (!finite(ctx, "rotation", {degrees})) return;
    if (!alive(ctx, e)) return;
    const math::mat4 w = ctx.scene->worldMatrix(e);
    ctx.scene->setWorldPose2D(e, {w.cols[3].x, w.cols[3].y}, math::radians(degrees));
    syncBody(ctx, e);
}

math::vec3 entity_scale(Context& ctx, EntityId e) { return alive(ctx, e) ? ctx.scene->transform(e).scale : math::vec3{}; }
void entity_set_scale(Context& ctx, EntityId e, math::vec3 scale) {
    if (!finite(ctx, "scale", scale)) return;
    if (alive(ctx, e)) ctx.scene->transform(e).scale = scale;
}

math::vec3 entity_velocity(Context& ctx, EntityId e) {
    if (!alive(ctx, e)) return {};
    const physics::BodyId* body = bodyOf(ctx, e);
    if (!body) return {};
    const math::vec2 v = ctx.physics->world()->velocity(*body);
    return {v.x, v.y, 0.0f};
}
void entity_set_velocity(Context& ctx, EntityId e, math::vec3 velocity) {
    if (!finite(ctx, "velocity", velocity)) return;
    if (!alive(ctx, e)) return;
    const physics::BodyId* body = bodyOf(ctx, e);
    if (!body)
        return ctx.fail(std::format("velocity: '{}' has no Rigidbody 2D (or Play mode is off)", ctx.scene->name(e)));
    ctx.physics->world()->setVelocity(*body, {velocity.x, velocity.y});
}

bool entity_flip_x(Context& ctx, EntityId e) {
    if (!alive(ctx, e)) return false;
    const scene::SpriteRenderer* sprite = ctx.scene->get<scene::SpriteRenderer>(e);
    return sprite && sprite->flipX;
}
void entity_set_flip_x(Context& ctx, EntityId e, bool flip) {
    if (!alive(ctx, e)) return;
    scene::SpriteRenderer* sprite = ctx.scene->get<scene::SpriteRenderer>(e);
    if (!sprite) return ctx.fail(std::format("flip_x: '{}' has no Sprite Renderer", ctx.scene->name(e)));
    sprite->flipX = flip;
}

std::optional<EntityId> entity_parent(Context& ctx, EntityId e) {
    return alive(ctx, e) ? some(ctx.scene->parent(e)) : std::nullopt;
}

bool entity_exists(Context& ctx, EntityId e) { return ctx.scene && ctx.scene->exists(e); }

bool entity_keep_on_load(Context& ctx, EntityId e) { return alive(ctx, e) && ctx.host && ctx.host->keepsOnLoad(e); }
void entity_set_keep_on_load(Context& ctx, EntityId e, bool keep) {
    if (alive(ctx, e) && ctx.host) ctx.host->setKeepOnLoad(e, keep);
}

// --- Entity: methods ---------------------------------------------------------------------------------------

void entity_apply_impulse(Context& ctx, EntityId e, math::vec3 impulse) {
    if (!finite(ctx, "apply_impulse", impulse)) return;
    if (!alive(ctx, e)) return;
    const physics::BodyId* body = bodyOf(ctx, e);
    if (!body) return ctx.fail(std::format("apply_impulse: '{}' has no Rigidbody 2D", ctx.scene->name(e)));
    ctx.physics->world()->applyImpulse(*body, {impulse.x, impulse.y});
}

void entity_play(Context& ctx, EntityId e, i32 first, i32 count, std::optional<float> fps) {
    if (!alive(ctx, e)) return;
    scene::SpriteRenderer* sprite = ctx.scene->get<scene::SpriteRenderer>(e);
    if (!sprite) return ctx.fail(std::format("play: '{}' has no Sprite Renderer", ctx.scene->name(e)));
    scene::SpriteRenderer& s = *sprite;
    if (s.firstFrame != first || s.frameCount != count) s.time = 0.0f; // restart only on change
    s.firstFrame = first;
    s.frameCount = std::max(1, count);
    s.fps = fps.value_or(s.fps);
}

std::optional<EntityId> entity_find_child(Context& ctx, EntityId e, std::string_view name) {
    if (!alive(ctx, e)) return std::nullopt;
    for (const EntityId c : ctx.scene->children(e))
        if (ctx.scene->name(c) == name) return c;
    return std::nullopt;
}

void entity_play_sound(Context& ctx, EntityId e) {
    if (!alive(ctx, e)) return;
    if (!ctx.scene->has<scene::AudioSource>(e))
        return ctx.fail(std::format("play_sound: '{}' has no Audio Source", ctx.scene->name(e)));
    if (ctx.host) ctx.host->playSound(e);
}

void entity_stop_sound(Context& ctx, EntityId e) {
    if (alive(ctx, e) && ctx.host) ctx.host->stopSound(e);
}

void entity_destroy(Context& ctx, EntityId e, std::optional<float> delay) {
    if (delay && (!std::isfinite(*delay) || *delay < 0.0f)) {
        ctx.fail(std::format("destroy: the delay must be 0 or more seconds, not {}", *delay));
        return;
    }
    if (!alive(ctx, e) || !ctx.host) return;
    if (delay && *delay > 0.0f) ctx.host->destroyAfter(e, *delay);
    else ctx.host->destroy(e);
}

void entity_set_parent(Context& ctx, EntityId e, std::optional<EntityId> parent) {
    if (!alive(ctx, e) || (parent && !alive(ctx, *parent))) return;
    const EntityId p = parent.value_or(scene::kNoEntity);
    for (EntityId a = p; a != scene::kNoEntity; a = ctx.scene->parent(a))
        if (a == e) {
            ctx.fail(std::format("set_parent: '{}' can't go under itself or one of its children", ctx.scene->name(e)));
            return;
        }
    if (ctx.scene->parent(e) != p) ctx.scene->setParent(e, p); // keeps the world pose
}

namespace {
std::optional<scene::ScriptLanguage> scriptLanguage(Context& ctx, i32 language) {
    if (language < 0 || language > static_cast<i32>(scene::ScriptLanguage::Cpp)) {
        ctx.fail("unknown script language");
        return std::nullopt;
    }
    return static_cast<scene::ScriptLanguage>(language);
}
} // namespace

i64 entity_script_handle(Context& ctx, EntityId e, i32 language, i32 index) {
    const auto l = scriptLanguage(ctx, language);
    if (!l || !alive(ctx, e) || !ctx.host || index < 0) return 0;
    return static_cast<i64>(ctx.host->scriptHandle(e, *l, index));
}

i64 entity_add_script(Context& ctx, EntityId e, i32 language, std::string_view source) {
    const auto l = scriptLanguage(ctx, language);
    if (!l || !alive(ctx, e) || !ctx.host) return 0;
    return static_cast<i64>(ctx.host->addScript(e, *l, source));
}

bool entity_remove_script(Context& ctx, EntityId e, i64 script) {
    return alive(ctx, e) && ctx.host && ctx.host->removeScript(e, static_cast<u64>(script));
}

void entity_emit(Context& ctx, EntityId e, i32 count) {
    if (!alive(ctx, e)) return;
    if (!ctx.scene->has<scene::ParticleEmitter2D>(e))
        return ctx.fail(std::format("emit: '{}' has no Particle Emitter 2D", ctx.scene->name(e)));
    ctx.scene->emitParticles(e, std::clamp(count, 0, 4096));
}

void entity_restart_particles(Context& ctx, EntityId e) {
    if (!alive(ctx, e)) return;
    if (!ctx.scene->has<scene::ParticleEmitter2D>(e))
        return ctx.fail(std::format("restart_particles: '{}' has no Particle Emitter 2D", ctx.scene->name(e)));
    ctx.scene->restartParticles(e);
}

i32 entity_particle_count(Context& ctx, EntityId e) {
    if (!alive(ctx, e)) return 0;
    const scene::ParticleEmitter2D* emitter = ctx.scene->get<scene::ParticleEmitter2D>(e);
    return emitter ? static_cast<i32>(emitter->state.particles.size()) : 0;
}

bool entity_has(Context& ctx, EntityId e, std::string_view component) {
    if (!alive(ctx, e)) return false;
    const reflect::TypeInfo* t = scriptableComponent(component);
    if (!t) {
        ctx.fail(std::format("'{}' isn't a component type", component));
        return false;
    }
    return t->component->has(ctx.scene->world(), e);
}

bool entity_add(Context& ctx, EntityId e, std::string_view component) {
    if (!alive(ctx, e)) return false;
    const reflect::TypeInfo* t = scriptableComponent(component);
    if (!t) {
        ctx.fail(std::format("'{}' isn't a component type", component));
        return false;
    }
    if (!t->component->has(ctx.scene->world(), e)) {
        t->component->add(ctx.scene->world(), e);
        refreshPhysics(ctx, e);
    }
    return true;
}

bool entity_remove(Context& ctx, EntityId e, std::string_view component) {
    if (!alive(ctx, e)) return false;
    const reflect::TypeInfo* t = scriptableComponent(component);
    if (!t) {
        ctx.fail(std::format("'{}' isn't a component type", component));
        return false;
    }
    if (t->id == reflect::typeId<scene::EntityInfo>() || t->id == reflect::typeId<scene::Transform>()) {
        ctx.fail(std::format("every entity keeps its {}", t->name));
        return false;
    }
    if (t->id == reflect::typeId<scene::RigidBody2D>() && ctx.physics) ctx.physics->removeEntity(*ctx.scene, e);
    const bool had = t->component->remove(ctx.scene->world(), e);
    refreshPhysics(ctx, e);
    return had;
}

// --- scene -------------------------------------------------------------------------------------------------

std::optional<EntityId> scene_find(Context& ctx, std::string_view name) {
    for (const EntityId id : ctx.scene->all())
        if (ctx.scene->name(id) == name) return id;
    return std::nullopt;
}

// --- ui (polish 3.21) ---

std::optional<EntityId> ui_find(Context& ctx, std::string_view name) { return scene_find(ctx, name); }

bool ui_set_text(Context& ctx, std::string_view name, std::string_view text) {
    const std::optional<EntityId> e = scene_find(ctx, name);
    if (!e) return false;
    if (scene::UiText* t = ctx.scene->get<scene::UiText>(*e)) t->text = text;
    else if (scene::UiTextInput* ti = ctx.scene->get<scene::UiTextInput>(*e)) ti->text = text;
    else return false;
    return true;
}

std::string ui_text(Context& ctx, std::string_view name) {
    const std::optional<EntityId> e = scene_find(ctx, name);
    if (!e) return {};
    if (const scene::UiTextInput* ti = ctx.scene->get<scene::UiTextInput>(*e)) return ti->text;
    if (const scene::UiText* t = ctx.scene->get<scene::UiText>(*e)) return t->text;
    return {};
}

bool ui_show(Context& ctx, std::string_view name, bool shown) {
    const std::optional<EntityId> e = scene_find(ctx, name);
    if (!e) return false;
    entity_set_active(ctx, *e, shown);
    return true;
}

bool ui_hide(Context& ctx, std::string_view name) { return ui_show(ctx, name, false); }

bool ui_set_value(Context& ctx, std::string_view name, float value) {
    const std::optional<EntityId> e = scene_find(ctx, name);
    if (!e) return false;
    if (scene::UiProgressBar* b = ctx.scene->get<scene::UiProgressBar>(*e)) b->value = value;
    else if (scene::UiSlider* s = ctx.scene->get<scene::UiSlider>(*e)) s->value = scene::sliderClamp(*s, value);
    else if (scene::UiToggle* t = ctx.scene->get<scene::UiToggle>(*e)) t->isOn = value != 0.0f;
    else return false;
    return true;
}

float ui_value(Context& ctx, std::string_view name) {
    const std::optional<EntityId> e = scene_find(ctx, name);
    if (!e) return 0.0f;
    if (const scene::UiProgressBar* b = ctx.scene->get<scene::UiProgressBar>(*e)) return b->value;
    if (const scene::UiSlider* s = ctx.scene->get<scene::UiSlider>(*e)) return s->value;
    if (const scene::UiToggle* t = ctx.scene->get<scene::UiToggle>(*e)) return t->isOn ? 1.0f : 0.0f;
    return 0.0f;
}

bool ui_set_frame(Context& ctx, std::string_view name, i32 frame) {
    const std::optional<EntityId> e = scene_find(ctx, name);
    scene::UiImage* img = e ? ctx.scene->get<scene::UiImage>(*e) : nullptr;
    if (!img) return false;
    img->frame = frame;
    return true;
}

namespace {
scene::UiTween* tweenNamed(Context& ctx, std::string_view name) {
    const std::optional<EntityId> e = scene_find(ctx, name);
    return e ? ctx.scene->get<scene::UiTween>(*e) : nullptr;
}
} // namespace

bool ui_play(Context& ctx, std::string_view name) {
    scene::UiTween* tw = tweenNamed(ctx, name);
    if (tw) scene::uiTweenPlay(*tw);
    return tw != nullptr;
}

bool ui_reverse(Context& ctx, std::string_view name) {
    scene::UiTween* tw = tweenNamed(ctx, name);
    if (tw) scene::uiTweenPlay(*tw, true);
    return tw != nullptr;
}

bool ui_stop(Context& ctx, std::string_view name) {
    scene::UiTween* tw = tweenNamed(ctx, name);
    if (tw) scene::uiTweenStop(*tw);
    return tw != nullptr;
}

std::optional<EntityId> scene_find_tag(Context& ctx, std::string_view tag) {
    for (const EntityId id : ctx.scene->all())
        if (ctx.scene->info(id).tag == tag) return id;
    return std::nullopt;
}

std::vector<EntityId> scene_find_all(Context& ctx, std::string_view tag) {
    std::vector<EntityId> out;
    for (const EntityId id : ctx.scene->all())
        if (ctx.scene->info(id).tag == tag && ctx.scene->isActiveInHierarchy(id)) out.push_back(id);
    return out;
}

std::optional<EntityId> scene_spawn(Context& ctx, EntityId templ, std::optional<math::vec3> at) {
    if (at && !finite(ctx, "spawn", *at)) return std::nullopt;
    if (!alive(ctx, templ) || !ctx.host) return std::nullopt;
    return some(ctx.host->spawn(templ, at));
}

std::optional<EntityId> scene_instantiate(Context& ctx, std::string_view path, std::optional<math::vec3> at,
                                          std::optional<float> rotation, std::optional<EntityId> parent) {
    if (at && !finite(ctx, "instantiate", *at)) return std::nullopt;
    if (rotation && !finite(ctx, "instantiate", {*rotation})) return std::nullopt;
    if (parent && !alive(ctx, *parent)) return std::nullopt;
    if (!ctx.host) {
        ctx.fail("scene.instantiate: no game is running");
        return std::nullopt;
    }
    return some(ctx.host->instantiate(path, at, rotation, parent.value_or(scene::kNoEntity)));
}

std::vector<EntityId> scene_find_with(Context& ctx, std::string_view component) {
    std::vector<EntityId> out;
    const reflect::TypeInfo* t = scriptableComponent(component);
    if (!t) {
        ctx.fail(std::format("scene.find_with: '{}' isn't a component type", component));
        return out;
    }
    for (const EntityId id : ctx.scene->all())
        if (t->component->has(ctx.scene->world(), id) && ctx.scene->isActiveInHierarchy(id)) out.push_back(id);
    return out;
}

// Scenes (M3-G step 6, D-178): ScriptSystem reads the file now and switches after the update.
void scene_load(Context& ctx, std::string_view path) {
    if (ctx.host) ctx.host->loadScene(path, false);
    else ctx.fail("scene.load: no game is running");
}

void scene_load_additive(Context& ctx, std::string_view path) {
    if (ctx.host) ctx.host->loadScene(path, true);
    else ctx.fail("scene.load_additive: no game is running");
}

bool scene_unload(Context& ctx, std::string_view path) { return ctx.host && ctx.host->unloadScene(path); }
std::string scene_current(Context& ctx) { return ctx.host ? ctx.host->currentScene() : std::string(); }
bool scene_is_loaded(Context& ctx, std::string_view path) { return ctx.host && ctx.host->sceneLoaded(path); }

// --- save (M3-G step 8, D-180) -------------------------------------------------------------------------------

namespace {
const CallbackValue* saved(Context& ctx, std::string_view key) { return ctx.save ? ctx.save->get(key) : nullptr; }
bool needSave(Context& ctx, std::string_view what) {
    if (ctx.save) return true;
    ctx.fail(std::format("{}: there's no save data here", what));
    return false;
}
} // namespace

void save_set(Context& ctx, std::string_view key, i32 kind, double number, math::vec3 vector, std::string_view text) {
    if (!needSave(ctx, "save.set")) return;
    if (kind < 0 || kind > static_cast<i32>(CallbackValue::Kind::Entity)) {
        ctx.fail("save.set: unknown kind of value");
        return;
    }
    CallbackValue v;
    v.kind = static_cast<CallbackValue::Kind>(kind);
    v.number = number;
    v.vector = vector;
    if (v.kind == CallbackValue::Kind::Entity) v.entity = scene::kNoEntity; // refused below
    v.text = text;
    std::string error;
    if (!ctx.save->set(key, v, error)) ctx.fail(std::move(error));
}

i32 save_kind(Context& ctx, std::string_view key) {
    const CallbackValue* v = saved(ctx, key);
    return v ? static_cast<i32>(v->kind) : 0;
}
double save_number(Context& ctx, std::string_view key) {
    const CallbackValue* v = saved(ctx, key);
    return v ? v->number : 0.0;
}
math::vec3 save_vector(Context& ctx, std::string_view key) {
    const CallbackValue* v = saved(ctx, key);
    return v ? v->vector : math::vec3{};
}
std::string save_text(Context& ctx, std::string_view key) {
    const CallbackValue* v = saved(ctx, key);
    return v ? v->text : std::string();
}

bool save_has(Context& ctx, std::string_view key) { return saved(ctx, key) != nullptr; }
bool save_remove(Context& ctx, std::string_view key) { return ctx.save && ctx.save->remove(key); }

void save_flush(Context& ctx) {
    if (!ctx.save) return;
    std::string error;
    if (!ctx.save->flush(error)) ctx.fail(std::move(error));
}

void save_write(Context& ctx, std::string_view name, std::string_view text) {
    if (!needSave(ctx, "save.write")) return;
    std::string error;
    if (!ctx.save->writeFile(name, text, error)) ctx.fail(std::format("save.write: {}", error));
}

std::optional<std::string> save_read(Context& ctx, std::string_view name) {
    if (!needSave(ctx, "save.read")) return std::nullopt;
    std::string error;
    std::optional<std::string> text = ctx.save->readFile(name, error);
    if (!error.empty()) ctx.fail(std::format("save.read: {}", error));
    return text;
}

bool save_remove_file(Context& ctx, std::string_view name) {
    if (!needSave(ctx, "save.remove_file")) return false;
    std::string error;
    const bool removed = ctx.save->removeFile(name, error);
    if (!error.empty()) ctx.fail(std::format("save.remove_file: {}", error));
    return removed;
}

// --- input -------------------------------------------------------------------------------------------------

bool input_down(Context& ctx, std::string_view key) {
    return keyTest(ctx, "down", key, [](const platform::InputState& in, platform::Key k) { return in.keyDown(k); });
}

bool input_pressed(Context& ctx, std::string_view key) {
    return keyTest(ctx, "pressed", key, [](const platform::InputState& in, platform::Key k) { return in.keyPressed(k); });
}

bool input_released(Context& ctx, std::string_view key) {
    return keyTest(ctx, "released", key, [](const platform::InputState& in, platform::Key k) { return in.keyReleased(k); });
}

bool input_any_pressed(Context& ctx) { return inputActive(ctx) && ctx.input->anyPressed(); }

bool input_mouse_down(Context& ctx, std::string_view button) {
    const auto b = mouseButton(ctx, "mouse_down", button);
    return b && inputActive(ctx) && ctx.input->mouseDown(*b);
}

bool input_mouse_pressed(Context& ctx, std::string_view button) {
    const auto b = mouseButton(ctx, "mouse_pressed", button);
    return b && inputActive(ctx) && ctx.input->mousePressed(*b);
}

bool input_mouse_released(Context& ctx, std::string_view button) {
    const auto b = mouseButton(ctx, "mouse_released", button);
    return b && inputActive(ctx) && ctx.input->mouseReleased(*b);
}

math::vec2 input_mouse_position(Context& ctx) { return ctx.pointer; }

math::vec3 input_mouse_world(Context& ctx) {
    const float density = ctx.screenDensity > 0.0f ? ctx.screenDensity : 1.0f;
    const math::vec2 view{ctx.screenSize.x / density, ctx.screenSize.y / density}; // points
    render::Camera2D camera;
    if (!ctx.scene || !ctx.scene->mainCamera2D(camera, view.y)) { // no 2D camera: the view size around the origin
        camera.position = {0.0f, 0.0f};
        camera.zoom = ctx.viewSize.y > 0.0f ? view.y / ctx.viewSize.y : 1.0f;
        camera.pixelPerfect = false;
    }
    const math::vec2 w = camera.screenToWorld({ctx.pointer.x / density, ctx.pointer.y / density}, view, density);
    return {w.x, w.y, 0.0f};
}

math::vec2 input_mouse_delta(Context& ctx) {
    if (!inputActive(ctx)) return {};
    return {ctx.input->mouseDeltaX() * ctx.screenDensity, ctx.input->mouseDeltaY() * ctx.screenDensity};
}

math::vec2 input_wheel(Context& ctx) {
    if (!inputActive(ctx)) return {};
    return {ctx.input->wheelX(), ctx.input->wheelY()};
}

i32 input_pad_count(Context& ctx) { return ctx.input ? ctx.input->padCount() : 0; }

bool input_pad_connected(Context& ctx, i32 pad) {
    return ctx.input && pad >= 1 && pad <= platform::InputState::kMaxPads && ctx.input->padConnected(pad - 1);
}

bool input_pad_down(Context& ctx, std::string_view button, std::optional<i32> pad) {
    const auto b = padButton(ctx, "pad_down", button);
    const auto slot = padSlot(ctx, "pad_down", pad);
    return b && slot && inputActive(ctx) && ctx.input->padDown(*slot, *b);
}

bool input_pad_pressed(Context& ctx, std::string_view button, std::optional<i32> pad) {
    const auto b = padButton(ctx, "pad_pressed", button);
    const auto slot = padSlot(ctx, "pad_pressed", pad);
    return b && slot && inputActive(ctx) && ctx.input->padPressed(*slot, *b);
}

bool input_pad_released(Context& ctx, std::string_view button, std::optional<i32> pad) {
    const auto b = padButton(ctx, "pad_released", button);
    const auto slot = padSlot(ctx, "pad_released", pad);
    return b && slot && inputActive(ctx) && ctx.input->padReleased(*slot, *b);
}

float input_pad_axis(Context& ctx, std::string_view axis, std::optional<i32> pad) {
    const auto slot = padSlot(ctx, "pad_axis", pad);
    if (const auto a = padAxisFromName(axis)) return slot && inputActive(ctx) ? ctx.input->padAxis(*slot, *a) : 0.0f;
    ctx.fail(std::format("input.pad_axis: unknown axis '{}'", axis));
    return 0.0f;
}

math::vec2 input_pad_stick(Context& ctx, std::string_view stick, std::optional<i32> pad) {
    using platform::GamepadAxis;
    const std::string s = lower(stick);
    if (s != "left" && s != "right") {
        ctx.fail(std::format("input.pad_stick: unknown stick '{}' (left or right)", stick));
        return {};
    }
    const auto slot = padSlot(ctx, "pad_stick", pad);
    if (!slot || !inputActive(ctx)) return {};
    const bool left = s == "left";
    // One pad's stick as a whole: "any pad" is the one pushed farthest.
    int from = *slot;
    if (from < 0) {
        float best = 0.0f;
        for (int i = 0; i < platform::InputState::kMaxPads; ++i) {
            const float x = ctx.input->padAxis(i, left ? GamepadAxis::LeftX : GamepadAxis::RightX);
            const float y = ctx.input->padAxis(i, left ? GamepadAxis::LeftY : GamepadAxis::RightY);
            if (x * x + y * y > best) {
                best = x * x + y * y;
                from = i;
            }
        }
        if (from < 0) return {};
    }
    math::vec2 v{ctx.input->padAxis(from, left ? GamepadAxis::LeftX : GamepadAxis::RightX),
                 -ctx.input->padAxis(from, left ? GamepadAxis::LeftY : GamepadAxis::RightY)}; // y up
    constexpr float kDead = 0.2f;
    const float length = std::sqrt(v.x * v.x + v.y * v.y);
    if (length <= kDead) return {};
    const float scaled = std::min(1.0f, (length - kDead) / (1.0f - kDead)); // 0 at the dead zone's edge
    return {v.x / length * scaled, v.y / length * scaled};
}

bool input_rumble(Context& ctx, float low, float high, float seconds, std::optional<i32> pad) {
    if (!finite(ctx, "rumble", {low, high, seconds})) return false;
    const auto slot = padSlot(ctx, "rumble", pad);
    if (!slot || !ctx.input || !ctx.host) return false;
    bool any = false;
    for (int i = 0; i < platform::InputState::kMaxPads; ++i)
        if ((*slot < 0 || *slot == i) && ctx.input->padConnected(i))
            any = ctx.host->rumble(ctx.input->padId(i), low, high, std::max(0.0f, seconds)) || any;
    return any;
}

void input_set_cursor_visible(Context& ctx, bool visible) { ctx.cursorVisible = visible; }
bool input_cursor_visible(Context& ctx) { return ctx.cursorVisible; }
void input_set_cursor_locked(Context& ctx, bool locked) { ctx.cursorLocked = locked; }
bool input_cursor_locked(Context& ctx) { return ctx.cursorLocked; }

float input_axis(Context& ctx, std::string_view axis) {
    using platform::Key;
    if (axis != "horizontal" && axis != "vertical") {
        ctx.fail(std::format("input.axis: unknown axis '{}' (use \"horizontal\" or \"vertical\")", axis));
        return 0.0f;
    }
    if (!inputActive(ctx)) return 0.0f;
    const platform::InputState& in = *ctx.input;
    const auto stick = [&](platform::GamepadAxis a) {
        const float x = in.gamepadAxis(a);
        return std::abs(x) > 0.2f ? x : 0.0f;
    };
    float v = 0.0f;
    if (axis == "horizontal") {
        v = static_cast<float>((in.keyDown(Key::D) || in.keyDown(Key::Right)) - (in.keyDown(Key::A) || in.keyDown(Key::Left)));
        v += stick(platform::GamepadAxis::LeftX);
    } else {
        v = static_cast<float>((in.keyDown(Key::W) || in.keyDown(Key::Up)) - (in.keyDown(Key::S) || in.keyDown(Key::Down)));
        v -= stick(platform::GamepadAxis::LeftY); // stick y points down
    }
    return std::clamp(v, -1.0f, 1.0f);
}

// --- physics -----------------------------------------------------------------------------------------------

namespace {
u16 layerMask(i32 layers) { return static_cast<u16>(static_cast<u32>(layers) & 0xFFFFu); }
EntityId ignored(const std::optional<EntityId>& e) { return e.value_or(scene::kNoEntity); }
} // namespace

std::optional<RaycastHit> physics_raycast(Context& ctx, math::vec3 from, math::vec3 to, std::optional<EntityId> ignore,
                                          i32 layers, bool triggers) {
    if (!finite(ctx, "physics.raycast", from) || !finite(ctx, "physics.raycast", to)) return std::nullopt;
    if (!ctx.physics || !ctx.physics->running()) return std::nullopt;
    const auto hit = ctx.physics->raycast({from.x, from.y}, {to.x, to.y}, layerMask(layers), triggers, ignored(ignore));
    if (!hit) return std::nullopt;
    return RaycastHit{hit->entity, {hit->point.x, hit->point.y, 0.0f}, {hit->normal.x, hit->normal.y, 0.0f},
                      hit->fraction};
}

std::vector<EntityId> physics_overlap_circle(Context& ctx, math::vec3 center, float radius,
                                             std::optional<EntityId> ignore, i32 layers, bool triggers) {
    if (!finite(ctx, "physics.overlap_circle", center) || !finite(ctx, "physics.overlap_circle", {radius})) return {};
    if (!ctx.physics || !ctx.physics->running()) return {};
    return ctx.physics->overlapCircle({center.x, center.y}, radius, layerMask(layers), triggers, ignored(ignore));
}

std::vector<EntityId> physics_overlap_box(Context& ctx, math::vec3 center, math::vec2 size, float angle,
                                          std::optional<EntityId> ignore, i32 layers, bool triggers) {
    if (!finite(ctx, "physics.overlap_box", center) || !finite(ctx, "physics.overlap_box", {size.x, size.y, angle}))
        return {};
    if (!ctx.physics || !ctx.physics->running()) return {};
    return ctx.physics->overlapBox({center.x, center.y}, size, math::radians(angle), layerMask(layers), triggers,
                                   ignored(ignore));
}

math::vec3 physics_gravity(Context& ctx) {
    if (!ctx.physics || !ctx.physics->running()) return {0.0f, -20.0f, 0.0f};
    const math::vec2 g = ctx.physics->world()->gravity();
    return {g.x, g.y, 0.0f};
}

void physics_set_gravity(Context& ctx, math::vec3 gravity) {
    if (!finite(ctx, "physics.set_gravity", gravity)) return;
    if (ctx.physics && ctx.physics->running()) ctx.physics->setGravity({gravity.x, gravity.y});
}

i32 physics_layer(Context& ctx, std::string_view name) {
    if (!ctx.physics || !ctx.physics->running()) return 0;
    const u16 bit = ctx.physics->layerBit(name);
    if (bit == 0) ctx.fail(std::format("physics.layer: no collision layer called '{}' (see Project Settings)", name));
    return bit;
}

// --- game --------------------------------------------------------------------------------------------------

math::vec2 game_view_size(Context& ctx) { return ctx.viewSize; }

void game_restart(Context& ctx) {
    if (ctx.host) ctx.host->restart();
}

void game_quit(Context& ctx) {
    if (ctx.host) ctx.host->quit();
}

float game_delta(Context& ctx) { return ctx.delta; }
float game_unscaled_delta(Context& ctx) { return ctx.unscaledDelta; }
double game_time(Context& ctx) { return ctx.gameTime; }
i64 game_frame(Context& ctx) { return ctx.frame; }
float game_time_scale(Context& ctx) { return ctx.timeScale; }

void game_set_time_scale(Context& ctx, float scale) {
    if (!(scale >= 0.0f) || !std::isfinite(scale)) { // NaN fails too
        ctx.fail(std::format("game.set_time_scale: the scale must be 0 or more (got {})", scale));
        return;
    }
    ctx.timeScale = scale;
}

void game_pause(Context& ctx) { ctx.paused = true; }
void game_resume(Context& ctx) { ctx.paused = false; }
bool game_paused(Context& ctx) { return ctx.paused; }

// --- timer and events --------------------------------------------------------------------------------------

i64 timer_start(Context& ctx, i64 script, double seconds, bool repeat, i64 token) {
    if (!std::isfinite(seconds) || seconds < 0.0 || (repeat && seconds == 0.0)) {
        ctx.fail(repeat ? std::format("timer.every: the interval must be more than 0 seconds (got {})", seconds)
                        : std::format("timer.after: the delay must be 0 seconds or more (got {})", seconds));
        return 0;
    }
    if (!ctx.host) {
        ctx.fail("timer: no game is running");
        return 0;
    }
    return ctx.host->startTimer(static_cast<u64>(script), seconds, repeat, token);
}

i64 timer_frames(Context& ctx, i64 script, i64 frames, i64 token) {
    if (frames < 1) {
        ctx.fail(std::format("waiting for frames: at least 1 (got {})", frames));
        return 0;
    }
    if (!ctx.host) {
        ctx.fail("timer: no game is running");
        return 0;
    }
    return ctx.host->startFrameTimer(static_cast<u64>(script), frames, token);
}

bool timer_cancel(Context& ctx, i64 timer) { return ctx.host && ctx.host->cancelTimer(timer); }

i64 events_on(Context& ctx, i64 script, std::string_view name, i64 token) {
    if (name.empty()) {
        ctx.fail("events.on: the event needs a name");
        return 0;
    }
    if (!ctx.host) {
        ctx.fail("events.on: no game is running");
        return 0;
    }
    return ctx.host->subscribe(static_cast<u64>(script), name, token);
}

bool events_off(Context& ctx, i64 handler) { return ctx.host && ctx.host->unsubscribe(handler); }

i32 events_emit(Context& ctx, std::string_view name, i32 kind, double number, math::vec3 vector, EntityId entity,
                std::string_view text) {
    if (name.empty()) {
        ctx.fail("events.emit: the event needs a name");
        return 0;
    }
    if (kind < 0 || kind > static_cast<i32>(CallbackValue::Kind::Entity)) {
        ctx.fail(std::format("events.emit: unknown value kind {}", kind));
        return 0;
    }
    if (!ctx.host) return 0;
    CallbackValue v;
    v.kind = static_cast<CallbackValue::Kind>(kind);
    switch (v.kind) {
    case CallbackValue::Kind::Bool: v.number = number != 0.0 ? 1.0 : 0.0; break;
    case CallbackValue::Kind::Number: v.number = number; break;
    case CallbackValue::Kind::String: v.text = std::string(text); break;
    case CallbackValue::Kind::Vector: v.vector = vector; break;
    case CallbackValue::Kind::Entity: v.entity = entity; break;
    case CallbackValue::Kind::Nil: break;
    }
    return ctx.host->emit(name, v);
}

// --- audio -------------------------------------------------------------------------------------------------

void audio_play(Context& ctx, std::string_view path, float volume, float pitch) {
    if (ctx.audio) ctx.audio->play(path, {.volume = volume, .pitch = pitch});
}

void audio_stop_all(Context& ctx) {
    if (ctx.audio) ctx.audio->stopAll();
}

// --- global ------------------------------------------------------------------------------------------------

void log_print(Context&, std::string_view message) { log::info("{}", message); }
void log_warn(Context&, std::string_view message) { log::warn("{}", message); }

void log_error_at(Context&, std::string_view file, i32 line, std::string_view message) {
    if (file.empty()) { // no source location (a C++ exception): a plain error
        log::error("{}", message);
        return;
    }
    Diagnostic d{std::string(file), static_cast<u32>(std::max(0, line)), 0, DiagnosticSeverity::Error, {},
                 std::string(message)};
    log::diagnostic(line > 0 ? std::format("{}({}): {}", file, line, message) : std::format("{}: {}", file, message),
                    std::move(d));
}

double time(Context& ctx) {
    if (ctx.simulatedTime) return *ctx.simulatedTime;
    const double now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    return now - ctx.startTime;
}

} // namespace ayana::scripting::api
