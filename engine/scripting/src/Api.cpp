// The script API (Api.h; D-053). Behaviour moved here unchanged from the hand-written Lua bindings, which now
// call these functions.

#include "ayana/assets/Mods.h"
#include "ayana/scripting/Api.h"
#include "ayana/scripting/Analytics.h"
#include "ayana/scripting/SaveData.h"

#include "ayana/assets/AssetDatabase.h"
#include "ayana/audio/AudioEngine.h"
#include "ayana/core/Files.h"
#include "ayana/core/Log.h"
#include "ayana/platform/InputState.h"
#include "ayana/reflect/Registry.h"
#include "ayana/scene/Senses.h"
#include "ayana/scene/Shape2D.h"
#include "ayana/scene/LightQueries.h"
#include "ayana/scene/PixelWorld.h"
#include "ayana/scene/Navigation.h"
#include "ayana/scene/PaintAreas.h"
#include "ayana/scene/Physics3D.h"
#include "ayana/scene/PhysicsSystem2D.h"
#include "ayana/scene/SpriteSkin.h"
#include "ayana/platform/InputActions.h"
#include "ayana/platform/InputNames.h"
#include "ayana/render/Camera.h"
#include "ayana/render/Camera2D.h"
#include "ayana/scene/Accessibility.h"
#include "ayana/scene/Localization.h"
#include "ayana/scene/Pathfinding.h"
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

const physics::BodyId* bodyOf(Context& ctx, EntityId e) {
    const scene::RigidBody2D* rb = ctx.scene->get<scene::RigidBody2D>(e);
    if (!ctx.physics || !ctx.physics->world() || !rb || !rb->body.valid()) return nullptr;
    return &rb->body;
}

} // namespace
void syncBody(Context& ctx, EntityId e) {
    if (ctx.simulation) ctx.simulation->syncTransform(*ctx.scene, e);
}
namespace {

// After adding or removing a component during Play: rebuild the entity's physics bodies.
void refreshPhysics(Context& ctx, EntityId e) {
    if (!ctx.simulation || !ctx.simulation->running()) return;
    ctx.simulation->removeEntity(*ctx.scene, e);
    ctx.simulation->addEntity(*ctx.scene, e);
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
    return alive(ctx, e) ? math::degrees(ctx.scene->worldAngle2D(e)) : 0.0f;
}
void entity_set_rotation(Context& ctx, EntityId e, float degrees) {
    if (!finite(ctx, "rotation", {degrees})) return;
    if (!alive(ctx, e)) return;
    const math::mat4 w = ctx.scene->worldMatrix(e);
    ctx.scene->setWorldPose2D(e, {w.cols[3].x, w.cols[3].y}, math::radians(degrees));
    syncBody(ctx, e);
}

math::vec3 entity_rotation_3d(Context& ctx, EntityId e) {
    if (!alive(ctx, e)) return {};
    const math::vec3 r = math::toEuler(ctx.scene->worldRotation(e));
    return {math::degrees(r.x), math::degrees(r.y), math::degrees(r.z)};
}
void entity_set_rotation_3d(Context& ctx, EntityId e, math::vec3 degrees) {
    if (!finite(ctx, "rotation_3d", degrees)) return;
    if (!alive(ctx, e)) return;
    ctx.scene->setWorldRotation(
        e, math::quat::fromEuler({math::radians(degrees.x), math::radians(degrees.y), math::radians(degrees.z)}));
    syncBody(ctx, e);
}

math::vec3 entity_forward(Context& ctx, EntityId e) {
    return alive(ctx, e) ? math::rotate(ctx.scene->worldRotation(e), {0.0f, 0.0f, -1.0f}) : math::vec3{};
}
math::vec3 entity_right(Context& ctx, EntityId e) {
    return alive(ctx, e) ? math::rotate(ctx.scene->worldRotation(e), {1.0f, 0.0f, 0.0f}) : math::vec3{};
}
math::vec3 entity_up(Context& ctx, EntityId e) {
    return alive(ctx, e) ? math::rotate(ctx.scene->worldRotation(e), {0.0f, 1.0f, 0.0f}) : math::vec3{};
}

math::vec3 entity_scale(Context& ctx, EntityId e) { return alive(ctx, e) ? ctx.scene->transform(e).scale : math::vec3{}; }
void entity_set_scale(Context& ctx, EntityId e, math::vec3 scale) {
    if (!finite(ctx, "scale", scale)) return;
    if (alive(ctx, e)) ctx.scene->transform(e).scale = scale;
}

namespace {
// The object's 3D physics, when it has a Rigidbody 3D there.
scene::Physics3D* body3D(Context& ctx, EntityId e) { return ctx.physics3D && ctx.physics3D->hasBody(e) ? ctx.physics3D : nullptr; }
} // namespace

math::vec3 entity_velocity(Context& ctx, EntityId e) {
    if (!alive(ctx, e)) return {};
    if (const scene::Physics3D* p = body3D(ctx, e)) return p->velocity(*ctx.scene, e);
    const physics::BodyId* body = bodyOf(ctx, e);
    if (!body) return {};
    const math::vec2 v = ctx.physics->velocity(*ctx.scene, e);
    return {v.x, v.y, 0.0f};
}
void entity_set_velocity(Context& ctx, EntityId e, math::vec3 velocity) {
    if (!finite(ctx, "velocity", velocity)) return;
    if (!alive(ctx, e)) return;
    if (scene::Physics3D* p = body3D(ctx, e)) return p->setVelocity(*ctx.scene, e, velocity);
    const physics::BodyId* body = bodyOf(ctx, e);
    if (!body)
        return ctx.fail(std::format("velocity: '{}' has no Rigidbody (or Play mode is off)", ctx.scene->name(e)));
    ctx.physics->setVelocity(*ctx.scene, e, {velocity.x, velocity.y});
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

void entity_look_at(Context& ctx, EntityId e, math::vec3 point, std::optional<math::vec3> up) {
    if (!finite(ctx, "look_at", point) || (up && !finite(ctx, "look_at", *up))) return;
    if (!alive(ctx, e)) return;
    math::vec3 top = up.value_or(math::vec3{0.0f, 1.0f, 0.0f});
    if (math::length(top) < 1e-6f) return ctx.fail("look_at: up has no direction (it's zero)");
    top = math::normalize(top);
    const math::vec3 back = entity_position(ctx, e) - point;
    if (math::length(back) < 1e-6f) return; // it's there: no direction to turn to
    const math::vec3 z = math::normalize(back);
    math::vec3 x = math::cross(top, z);
    if (math::length(x) < 1e-4f) // along `up` (straight up or down): the top goes to the side, always the same one
        x = math::cross(std::fabs(z.z) < 0.9f ? math::vec3{0.0f, 0.0f, -1.0f} : math::vec3{0.0f, 1.0f, 0.0f}, z);
    x = math::normalize(x);
    ctx.scene->setWorldRotation(e, math::quat::fromBasis(x, math::cross(z, x), z));
    syncBody(ctx, e);
}

bool entity_break_at(Context& ctx, EntityId e, math::vec3 point, std::optional<math::vec3> push) {
    if (!alive(ctx, e) || !finite(ctx, "break_at", point) || (push && !finite(ctx, "break_at", *push))) return false;
    if (!ctx.scene->has<scene::Breakable>(e)) {
        ctx.fail(std::format("break_at: '{}' has no Breakable", ctx.scene->name(e)));
        return false;
    }
    return ctx.physics3D && ctx.physics3D->running() && ctx.physics3D->breakAt(*ctx.scene, e, point, push.value_or(math::vec3{}));
}

bool entity_cut_cloth(Context& ctx, EntityId e, math::vec3 from, math::vec3 to) {
    if (!alive(ctx, e) || !finite(ctx, "cut_cloth", from) || !finite(ctx, "cut_cloth", to)) return false;
    if (!ctx.scene->has<scene::Cloth>(e)) {
        ctx.fail(std::format("cut_cloth: '{}' has no Cloth", ctx.scene->name(e)));
        return false;
    }
    return ctx.physics3D && ctx.physics3D->running() && ctx.physics3D->cutCloth(*ctx.scene, e, from, to);
}

i32 entity_paint_cells(Context& ctx, EntityId e, math::vec2 point, float radius, std::string_view material) {
    if (!alive(ctx, e) || !std::isfinite(point.x) || !std::isfinite(point.y) || !std::isfinite(radius)) return 0;
    scene::PixelWorld* w = ctx.scene->get<scene::PixelWorld>(e);
    if (!w) {
        ctx.fail(std::format("paint_cells: '{}' has no Pixel World", ctx.scene->name(e)));
        return 0;
    }
    scene::PixelMaterial m{};
    if (!scene::pixelMaterialNamed(material, m)) {
        ctx.fail(std::format("paint_cells: no material called '{}' (empty, stone, sand, water, wood, fire or smoke)", material));
        return 0;
    }
    scene::preparePixelWorld(*w);
    return static_cast<i32>(scene::paintPixels(*w, ctx.scene->worldMatrix(e), point, radius, m));
}

std::string entity_pixel_at(Context& ctx, EntityId e, math::vec2 point) {
    if (!alive(ctx, e)) return {};
    scene::PixelWorld* w = ctx.scene->get<scene::PixelWorld>(e);
    if (!w) {
        ctx.fail(std::format("pixel_at: '{}' has no Pixel World", ctx.scene->name(e)));
        return {};
    }
    scene::preparePixelWorld(*w); // a script's first frame can come before the world's
    const i64 cell = scene::pixelCellAt(*w, ctx.scene->worldMatrix(e), point);
    return cell < 0 ? std::string{} : std::string(scene::pixelMaterialName(static_cast<scene::PixelMaterial>(w->cells[static_cast<usize>(cell)])));
}

bool entity_turn_bone(Context& ctx, EntityId e, std::string_view bone, float degrees) {
    if (!alive(ctx, e) || !std::isfinite(degrees)) return false;
    scene::SpriteSkin* skin = ctx.scene->get<scene::SpriteSkin>(e);
    if (!skin) {
        ctx.fail(std::format("turn_bone: '{}' has no Sprite Skin", ctx.scene->name(e)));
        return false;
    }
    if (std::ranges::none_of(skin->bones, [&](const scene::SpriteBone& b) { return b.name == bone; })) {
        ctx.fail(std::format("turn_bone: '{}' has no bone called '{}'", ctx.scene->name(e), bone));
        return false;
    }
    auto& turns = skin->turns;
    const auto it = std::ranges::find_if(turns, [&](const auto& t) { return t.first == bone; });
    if (degrees == 0.0f) {
        if (it != turns.end()) turns.erase(it);
    } else if (it != turns.end()) {
        it->second = degrees;
    } else {
        turns.emplace_back(std::string(bone), degrees);
    }
    return true;
}

void entity_apply_impulse(Context& ctx, EntityId e, math::vec3 impulse, std::optional<math::vec3> at) {
    if (!finite(ctx, "apply_impulse", impulse) || (at && !finite(ctx, "apply_impulse", *at))) return;
    if (!alive(ctx, e)) return;
    if (scene::Physics3D* p = body3D(ctx, e)) return p->applyImpulse(e, impulse, at);
    const physics::BodyId* body = bodyOf(ctx, e);
    if (!body) return ctx.fail(std::format("apply_impulse: '{}' has no Rigidbody", ctx.scene->name(e)));
    if (at) ctx.physics->world()->applyImpulseAt(*body, {impulse.x, impulse.y}, {at->x, at->y});
    else ctx.physics->world()->applyImpulse(*body, {impulse.x, impulse.y});
}

namespace {
// The object's dynamic body for a physics call, or null with an error naming `what`.
const physics::BodyId* bodyFor(Context& ctx, EntityId e, const char* what) {
    if (!alive(ctx, e)) return nullptr;
    const physics::BodyId* body = bodyOf(ctx, e);
    if (!body) ctx.fail(std::format("{}: '{}' has no Rigidbody 2D (or Play mode is off)", what, ctx.scene->name(e)));
    return body;
}
} // namespace

void entity_apply_force(Context& ctx, EntityId e, math::vec3 force, std::optional<math::vec3> at) {
    if (!finite(ctx, "apply_force", force) || (at && !finite(ctx, "apply_force", *at))) return;
    if (!alive(ctx, e)) return;
    if (scene::Physics3D* p = body3D(ctx, e)) return p->applyForce(e, force, at);
    if (const physics::BodyId* body = bodyFor(ctx, e, "apply_force"))
        ctx.physics->world()->applyForce(*body, {force.x, force.y},
                                         at ? std::optional<math::vec2>(math::vec2{at->x, at->y}) : std::nullopt);
}

void entity_apply_torque(Context& ctx, EntityId e, float torque) {
    if (!finite(ctx, "apply_torque", {torque})) return;
    if (const physics::BodyId* body = bodyFor(ctx, e, "apply_torque")) ctx.physics->world()->applyTorque(*body, torque);
}

void entity_apply_angular_impulse(Context& ctx, EntityId e, float impulse) {
    if (!finite(ctx, "apply_angular_impulse", {impulse})) return;
    if (const physics::BodyId* body = bodyFor(ctx, e, "apply_angular_impulse"))
        ctx.physics->world()->applyAngularImpulse(*body, impulse);
}

float entity_angular_velocity(Context& ctx, EntityId e) {
    if (!alive(ctx, e)) return 0.0f;
    const physics::BodyId* body = bodyOf(ctx, e);
    return body ? math::degrees(ctx.physics->world()->angularVelocity(*body)) : 0.0f;
}

void entity_set_angular_velocity(Context& ctx, EntityId e, float degrees) {
    if (!finite(ctx, "angular_velocity", {degrees})) return;
    if (const physics::BodyId* body = bodyFor(ctx, e, "angular_velocity"))
        ctx.physics->world()->setAngularVelocity(*body, math::radians(degrees));
}

math::vec3 entity_angular_velocity_3d(Context& ctx, EntityId e) {
    if (!alive(ctx, e)) return {};
    const scene::Physics3D* p = body3D(ctx, e);
    return p ? p->angularVelocity(e) * math::degrees(1.0f) : math::vec3{};
}

void entity_set_angular_velocity_3d(Context& ctx, EntityId e, math::vec3 degrees) {
    if (!finite(ctx, "angular_velocity_3d", degrees) || !alive(ctx, e)) return;
    if (scene::Physics3D* p = body3D(ctx, e)) return p->setAngularVelocity(e, degrees * math::radians(1.0f));
    ctx.fail(std::format("angular_velocity_3d: '{}' has no Rigidbody 3D (or Play mode is off)", ctx.scene->name(e)));
}

void entity_apply_torque_3d(Context& ctx, EntityId e, math::vec3 torque) {
    if (!finite(ctx, "apply_torque_3d", torque) || !alive(ctx, e)) return;
    if (scene::Physics3D* p = body3D(ctx, e)) return p->applyTorque(e, torque);
    ctx.fail(std::format("apply_torque_3d: '{}' has no Rigidbody 3D (or Play mode is off)", ctx.scene->name(e)));
}

float entity_mass(Context& ctx, EntityId e) {
    if (!alive(ctx, e)) return 0.0f;
    if (const scene::Physics3D* p = body3D(ctx, e)) return p->mass(e);
    const physics::BodyId* body = bodyOf(ctx, e);
    return body ? ctx.physics->world()->mass(*body) : 0.0f;
}

namespace {
std::vector<Contact2D> contactsOf(Context& ctx, EntityId e) {
    std::vector<Contact2D> list;
    if (!alive(ctx, e)) return list;
    if (ctx.physics && ctx.physics->running())
        for (const scene::PhysicsSystem2D::Contact& c : ctx.physics->contacts(e)) list.push_back({c.entity, {c.point.x, c.point.y, 0.0f}, {c.normal.x, c.normal.y, 0.0f}});
    if (ctx.physics3D && ctx.physics3D->running())
        for (const scene::Physics3D::Contact& c : ctx.physics3D->contacts(e)) list.push_back({c.entity, c.point, c.normal});
    // A fixed order (by the other object): the engines' isn't one a script should depend on.
    std::stable_sort(list.begin(), list.end(), [](const auto& a, const auto& b) { return a.entity.bits() < b.entity.bits(); });
    return list;
}
} // namespace

i32 entity_contact_count(Context& ctx, EntityId e) { return static_cast<i32>(contactsOf(ctx, e).size()); }

std::optional<Contact2D> entity_contact(Context& ctx, EntityId e, i32 index) {
    const auto list = contactsOf(ctx, e);
    if (index < 1 || static_cast<usize>(index) > list.size()) return std::nullopt;
    return list[static_cast<usize>(index - 1)];
}

std::optional<Contact2D> entity_contact_with(Context& ctx, EntityId e, EntityId other) {
    for (const auto& c : contactsOf(ctx, e))
        if (c.entity == other) return c;
    return std::nullopt;
}

// --- tilemaps (M3-G step 16, D-188) ---------------------------------------------------------------------------

namespace {
scene::Tilemap* tilemapOf(Context& ctx, EntityId e, const char* what) {
    if (!alive(ctx, e)) return nullptr;
    scene::Tilemap* map = ctx.scene->get<scene::Tilemap>(e);
    if (!map) ctx.fail(std::format("{}: '{}' has no Tilemap", what, ctx.scene->name(e)));
    return map;
}

scene::TileLayer* layerOf(Context& ctx, EntityId e, const char* what, std::optional<std::string_view> name) {
    scene::Tilemap* map = tilemapOf(ctx, e, what);
    if (!map) return nullptr;
    if (map->layers.empty()) {
        ctx.fail(std::format("{}: '{}''s Tilemap has no layers", what, ctx.scene->name(e)));
        return nullptr;
    }
    if (!name) return &map->layers.front();
    for (scene::TileLayer& l : map->layers)
        if (l.name == *name) return &l;
    ctx.fail(std::format("{}: '{}''s Tilemap has no layer '{}'", what, ctx.scene->name(e), *name));
    return nullptr;
}

bool tileOk(Context& ctx, EntityId e, const char* what, i32 tile, const scene::TileLayer& layer) {
    const i32 count = ctx.scene->get<scene::Tilemap>(e)->tilesetOf(layer).count();
    if (tile >= -1 && tile < std::max(1, count)) return true;
    ctx.fail(std::format("{}: tile {} isn't in the tileset (0 to {}, or -1 for none)", what, tile, count - 1));
    return false;
}

// The tilemap's colliders follow (before the next physics step) if the layer collides.
void tilesChanged(Context& ctx, EntityId e, const scene::TileLayer& layer) {
    if (!layer.collision) return;
    if (std::find(ctx.changedTilemaps.begin(), ctx.changedTilemaps.end(), e) == ctx.changedTilemaps.end())
        ctx.changedTilemaps.push_back(e);
}
} // namespace

i32 entity_tile(Context& ctx, EntityId e, i32 x, i32 y, std::optional<std::string_view> layer) {
    const scene::TileLayer* l = layerOf(ctx, e, "tile", layer);
    return l ? scene::TileLayer::plain(l->get(x, y)) : scene::TileLayer::kEmpty;
}

void entity_set_tile(Context& ctx, EntityId e, i32 x, i32 y, i32 tile, std::optional<std::string_view> layer) {
    scene::TileLayer* l = layerOf(ctx, e, "set_tile", layer);
    if (!l || !tileOk(ctx, e, "set_tile", tile, *l) || l->get(x, y) == tile) return;
    l->set(x, y, tile);
    tilesChanged(ctx, e, *l);
}

void entity_fill_tiles(Context& ctx, EntityId e, i32 x0, i32 y0, i32 x1, i32 y1, i32 tile, std::optional<std::string_view> layer) {
    scene::TileLayer* l = layerOf(ctx, e, "fill_tiles", layer);
    if (!l || !tileOk(ctx, e, "fill_tiles", tile, *l)) return;
    constexpr i64 kMaxCells = 1 << 20; // a typo can't freeze the game
    if ((std::abs(static_cast<i64>(x1) - x0) + 1) * (std::abs(static_cast<i64>(y1) - y0) + 1) > kMaxCells)
        return ctx.fail(std::format("fill_tiles: more than {} cells at once", kMaxCells));
    l->fillRect(x0, y0, x1, y1, tile);
    tilesChanged(ctx, e, *l);
}

i32 entity_flood_fill(Context& ctx, EntityId e, i32 x, i32 y, i32 tile, std::optional<std::string_view> layer) {
    scene::TileLayer* l = layerOf(ctx, e, "flood_fill", layer);
    if (!l || !tileOk(ctx, e, "flood_fill", tile, *l)) return 0;
    const usize n = l->floodFill(x, y, tile, 1, ctx.scene->get<scene::Tilemap>(e)->cells());
    if (n > 0) tilesChanged(ctx, e, *l);
    return static_cast<i32>(n);
}

std::string entity_terrain(Context& ctx, EntityId e, i32 x, i32 y, std::optional<std::string_view> layer) {
    const scene::TileLayer* l = layerOf(ctx, e, "terrain", layer);
    if (!l || !ctx.terrains) return {};
    const auto& terrains = ctx.terrains->of(ctx.scene->get<scene::Tilemap>(e)->tilesetOf(*l).texture);
    const i32 i = scene::terrainOf(terrains, l->get(x, y));
    return i < 0 ? std::string() : terrains[static_cast<usize>(i)].name;
}

namespace {
using Cells = std::vector<std::pair<i32, i32>>;

// Between two corner cells. Nothing, after an error, when they're too many: a typo can't freeze the game.
std::optional<Cells> cellsBetween(Context& ctx, const char* what, i32 x0, i32 y0, i32 x1, i32 y1) {
    constexpr i64 kMaxCells = 1 << 18;
    if ((std::abs(static_cast<i64>(x1) - x0) + 1) * (std::abs(static_cast<i64>(y1) - y0) + 1) > kMaxCells)
        return ctx.fail(std::format("{}: more than {} cells at once", what, kMaxCells)), std::nullopt;
    Cells cells;
    for (i32 y = std::min(y0, y1); y <= std::max(y0, y1); ++y)
        for (i32 x = std::min(x0, x1); x <= std::max(x0, x1); ++x) cells.push_back({x, y});
    return cells;
}

bool terrainOn(Context& ctx, EntityId e, const char* what, const Cells& cells, std::string_view terrain, std::optional<std::string_view> layer) {
    scene::TileLayer* l = layerOf(ctx, e, what, layer);
    if (!l) return false;
    const scene::Tileset set = ctx.scene->get<scene::Tilemap>(e)->tilesetOf(*l);
    static const std::vector<assets::TileTerrain> kNone;
    const std::vector<assets::TileTerrain>& terrains = ctx.terrains ? ctx.terrains->of(set.texture) : kNone;
    i32 index = -1;
    for (usize i = 0; i < terrains.size() && index < 0; ++i)
        if (terrains[i].name == terrain) index = static_cast<i32>(i);
    if (index < 0 && !terrain.empty()) return ctx.fail(std::format("{}: the tileset '{}' has no terrain '{}'", what, set.texture, terrain)), false;
    scene::paintTerrain(*l, terrains, index, cells);
    tilesChanged(ctx, e, *l);
    return true;
}

bool areaOn(Context& ctx, EntityId e, const char* what, const Cells& cells, std::string_view area) {
    if (!alive(ctx, e)) return false;
    scene::Tilemap* map = ctx.scene->get<scene::Tilemap>(e);
    if (!map) return ctx.fail(std::format("{}: the object has no Tilemap", what)), false;
    static const std::vector<assets::TileArea> kNone;
    const std::vector<assets::TileArea>& areas = ctx.terrains ? ctx.terrains->areas(map->tileset) : kNone;
    i32 index = -1;
    for (usize i = 0; i < areas.size() && index < 0; ++i)
        if (areas[i].name == area) index = static_cast<i32>(i);
    if (index < 0 && !area.empty()) return ctx.fail(std::format("{}: the tileset '{}' has no area '{}'", what, map->tileset, area)), false;
    std::vector<std::string> errors;
    const auto terrainsOf = [&](const std::string& tileset) -> const std::vector<assets::TileTerrain>& {
        static const std::vector<assets::TileTerrain> kNoTerrains;
        return ctx.terrains ? ctx.terrains->of(tileset) : kNoTerrains;
    };
    for (const usize l : scene::paintArea(*map, areas, terrainsOf, index, cells, &errors)) tilesChanged(ctx, e, map->layers[l]);
    if (!errors.empty()) log::warn("{}: {}", what, errors.front());
    return true;
}
} // namespace

void entity_paint_area(Context& ctx, EntityId e, i32 x0, i32 y0, i32 x1, i32 y1, std::string_view area) {
    if (const auto cells = cellsBetween(ctx, "paint_area", x0, y0, x1, y1)) areaOn(ctx, e, "paint_area", *cells, area);
}

std::string entity_area(Context& ctx, EntityId e, i32 x, i32 y) {
    if (!alive(ctx, e)) return {};
    const scene::Tilemap* map = ctx.scene->get<scene::Tilemap>(e);
    if (!map || !ctx.terrains) return {};
    const std::vector<assets::TileArea>& areas = ctx.terrains->areas(map->tileset);
    const i32 i = scene::areaAt(*map, x, y);
    return i >= 0 && i < static_cast<i32>(areas.size()) ? areas[static_cast<usize>(i)].name : std::string();
}

void entity_set_terrain(Context& ctx, EntityId e, i32 x, i32 y, std::string_view terrain, std::optional<std::string_view> layer) {
    terrainOn(ctx, e, "set_terrain", {{x, y}}, terrain, layer);
}

void entity_fill_terrain(Context& ctx, EntityId e, i32 x0, i32 y0, i32 x1, i32 y1, std::string_view terrain,
                         std::optional<std::string_view> layer) {
    if (const auto cells = cellsBetween(ctx, "fill_terrain", x0, y0, x1, y1)) terrainOn(ctx, e, "fill_terrain", *cells, terrain, layer);
}

void entity_clear_tiles(Context& ctx, EntityId e, std::optional<std::string_view> layer) {
    scene::TileLayer* l = layerOf(ctx, e, "clear_tiles", layer);
    if (!l || l->size() == 0) return;
    l->clear();
    tilesChanged(ctx, e, *l);
}

i32 entity_tile_count(Context& ctx, EntityId e, std::optional<std::string_view> layer) {
    const scene::TileLayer* l = layerOf(ctx, e, "tile_count", layer);
    return l ? static_cast<i32>(l->size()) : 0;
}

math::vec2 entity_cell_at(Context& ctx, EntityId e, math::vec3 point) {
    if (!finite(ctx, "cell_at", point) || !tilemapOf(ctx, e, "cell_at")) return {};
    const math::vec3 local = math::transformPoint(math::inverse(ctx.scene->worldMatrix(e)), point);
    const scene::Cell cell = ctx.scene->get<scene::Tilemap>(e)->cells().at({local.x, local.y});
    return {static_cast<float>(cell.x), static_cast<float>(cell.y)};
}

math::vec3 entity_cell_center(Context& ctx, EntityId e, i32 x, i32 y) {
    const scene::Tilemap* map = tilemapOf(ctx, e, "cell_center");
    if (!map) return {};
    const math::vec2 middle = map->cells().center(x, y);
    return math::transformPoint(ctx.scene->worldMatrix(e), {middle.x, middle.y, 0.0f});
}

i32 entity_cell_distance(Context& ctx, EntityId e, i32 x0, i32 y0, i32 x1, i32 y1) {
    const scene::Tilemap* map = tilemapOf(ctx, e, "cell_distance");
    return map ? map->cells().distance({x0, y0}, {x1, y1}) : 0;
}

math::vec2 entity_cell_neighbor(Context& ctx, EntityId e, i32 x, i32 y, i32 side) {
    const scene::Tilemap* map = tilemapOf(ctx, e, "cell_neighbor");
    if (!map) return {};
    const scene::TileGrid grid = map->cells();
    if (side < 1 || side > grid.sides()) return ctx.fail(std::format("cell_neighbor: a cell of this tilemap has sides 1 to {}, not {}", grid.sides(), side)), math::vec2{};
    const scene::Cell cell = grid.neighbor({std::clamp(x, -1'000'000'000, 1'000'000'000), std::clamp(y, -1'000'000'000, 1'000'000'000)}, side - 1);
    return {static_cast<float>(cell.x), static_cast<float>(cell.y)};
}

// --- levels made by rules (6.7, D-380) --------------------------------------------------------------------

namespace {
constexpr usize kMostPlans = 64;

scene::LevelPlan* planOf(Context& ctx, const char* what, std::string_view name) {
    const auto it = ctx.plans.find(name);
    if (it == ctx.plans.end()) return ctx.fail(std::format("{}: there's no plan '{}': call levels.start first", what, name)), nullptr;
    return &it->second;
}
std::optional<char> markOf(Context& ctx, const char* what, std::string_view mark) {
    if (mark.size() == 1 && mark[0] >= ' ' && mark[0] < 127 && mark[0] != '/' && mark[0] != '?') return mark[0];
    return ctx.fail(std::format("{}: a mark is one letter, digit or sign (but not / or ?), not '{}'", what, mark)), std::nullopt;
}
std::optional<math::vec2> cellOf(const std::optional<scene::PlanCell>& c) {
    if (!c) return std::nullopt;
    return math::vec2{static_cast<float>(c->first), static_cast<float>(c->second)};
}
// Where a plan's cells with a mark are on a Tilemap.
std::optional<Cells> cellsLaid(Context& ctx, const char* what, std::string_view name, std::string_view mark, i32 x, i32 y) {
    const scene::LevelPlan* p = planOf(ctx, what, name);
    const auto m = p ? markOf(ctx, what, mark) : std::nullopt;
    if (!m) return std::nullopt;
    constexpr i32 kFar = 1'000'000'000;
    x = std::clamp(x, -kFar, kFar), y = std::clamp(y, -kFar, kFar);
    Cells cells;
    for (i32 py = 0; py < p->height(); ++py)
        for (i32 px = 0; px < p->width(); ++px)
            if (p->get(px, py) == *m) cells.push_back({x + px, y + py});
    return cells;
}
} // namespace

void levels_start(Context& ctx, std::string_view plan, i32 width, i32 height, i32 seed, std::string_view fill) {
    if (plan.empty()) return ctx.fail("levels.start: a plan needs a name");
    if (width < 1 || height < 1 || i64{width} * height > scene::LevelPlan::kMostCells)
        return ctx.fail(std::format("levels.start: {} x {} cells: a plan has 1 to {}", width, height, scene::LevelPlan::kMostCells));
    if (!ctx.plans.contains(plan) && ctx.plans.size() >= kMostPlans) return ctx.fail(std::format("levels.start: there are {} plans already: use a name again", kMostPlans));
    if (const auto m = markOf(ctx, "levels.start", fill)) ctx.plans.insert_or_assign(std::string(plan), scene::LevelPlan(width, height, seed, *m));
}
i32 levels_rooms(Context& ctx, std::string_view plan, i32 most, i32 smallest, i32 largest, i32 corridor, float loops) {
    scene::LevelPlan* p = planOf(ctx, "levels.rooms", plan);
    return p ? p->makeRooms(most, smallest, largest, corridor, loops) : 0;
}
std::optional<LevelRoom> levels_room(Context& ctx, std::string_view plan, i32 index) {
    const scene::LevelPlan* p = planOf(ctx, "levels.room", plan);
    if (!p || index < 1 || index > static_cast<i32>(p->rooms().size())) return std::nullopt;
    const scene::PlanRoom& r = p->rooms()[static_cast<usize>(index - 1)];
    return LevelRoom{r.x, r.y, r.width, r.height};
}
void levels_caves(Context& ctx, std::string_view plan, float open, i32 smooth) {
    if (scene::LevelPlan* p = planOf(ctx, "levels.caves", plan)) p->makeCaves(open, smooth);
}
i32 levels_connect(Context& ctx, std::string_view plan, std::string_view mark, i32 smallest) {
    scene::LevelPlan* p = planOf(ctx, "levels.connect", plan);
    const auto m = p ? markOf(ctx, "levels.connect", mark) : std::nullopt;
    return m ? p->connect(*m, smallest) : 0;
}
void levels_noise(Context& ctx, std::string_view plan, std::string_view mark, float above, float size, std::optional<std::string_view> over, i32 detail) {
    scene::LevelPlan* p = planOf(ctx, "levels.noise", plan);
    const auto m = p ? markOf(ctx, "levels.noise", mark) : std::nullopt;
    if (!m || !finite(ctx, "levels.noise", {above, size})) return;
    std::optional<char> only;
    if (over && !(only = markOf(ctx, "levels.noise", *over))) return;
    p->makeNoise(*m, above, size, detail, only);
}
i32 levels_replace(Context& ctx, std::string_view plan, std::string_view find, std::string_view put, float chance, i32 most, bool turn) {
    scene::LevelPlan* p = planOf(ctx, "levels.replace", plan);
    if (!p) return 0;
    std::string error;
    const i32 count = p->replace(find, put, chance, most, turn, &error);
    if (!error.empty()) ctx.fail(std::format("levels.replace: '{}' to '{}': {}", find, put, error));
    return count;
}
void levels_write(Context& ctx, std::string_view plan, i32 x, i32 y, std::string_view picture) {
    if (scene::LevelPlan* p = planOf(ctx, "levels.write", plan)) p->write(x, y, picture);
}
std::string levels_text(Context& ctx, std::string_view plan) {
    const scene::LevelPlan* p = planOf(ctx, "levels.text", plan);
    return p ? p->text() : std::string();
}
std::string levels_get(Context& ctx, std::string_view plan, i32 x, i32 y) {
    const scene::LevelPlan* p = planOf(ctx, "levels.get", plan);
    return p ? std::string(1, p->get(x, y)) : std::string();
}
void levels_set(Context& ctx, std::string_view plan, i32 x, i32 y, std::string_view mark) {
    scene::LevelPlan* p = planOf(ctx, "levels.set", plan);
    if (const auto m = p ? markOf(ctx, "levels.set", mark) : std::nullopt) p->set(x, y, *m);
}
i32 levels_count(Context& ctx, std::string_view plan, std::string_view mark) {
    const scene::LevelPlan* p = planOf(ctx, "levels.count", plan);
    const auto m = p ? markOf(ctx, "levels.count", mark) : std::nullopt;
    return m ? p->count(*m) : 0;
}
std::optional<math::vec2> levels_pick(Context& ctx, std::string_view plan, std::string_view mark) {
    scene::LevelPlan* p = planOf(ctx, "levels.pick", plan);
    const auto m = p ? markOf(ctx, "levels.pick", mark) : std::nullopt;
    return m ? cellOf(p->pick(*m)) : std::nullopt;
}
std::optional<math::vec2> levels_farthest(Context& ctx, std::string_view plan, i32 x, i32 y, std::string_view mark) {
    const scene::LevelPlan* p = planOf(ctx, "levels.farthest", plan);
    const auto m = p ? markOf(ctx, "levels.farthest", mark) : std::nullopt;
    return m ? cellOf(p->farthest(x, y, *m)) : std::nullopt;
}
float levels_random(Context& ctx, std::string_view plan) {
    scene::LevelPlan* p = planOf(ctx, "levels.random", plan);
    return p ? p->random().part() : 0.0f;
}
i32 levels_random_int(Context& ctx, std::string_view plan, i32 lowest, i32 highest) {
    scene::LevelPlan* p = planOf(ctx, "levels.random_int", plan);
    return p ? p->random().whole(lowest, highest) : 0;
}
float levels_noise_at(Context& ctx, float x, float y, i32 seed, float size, i32 detail) {
    return finite(ctx, "levels.noise_at", {x, y, size}) ? scene::planNoise(static_cast<double>(x), static_cast<double>(y), seed, size, detail) : 0.0f;
}

i32 entity_lay_tiles(Context& ctx, EntityId e, std::string_view plan, std::string_view mark, i32 tile, i32 x, i32 y, std::optional<std::string_view> layer) {
    scene::TileLayer* l = layerOf(ctx, e, "lay_tiles", layer);
    if (!l || !tileOk(ctx, e, "lay_tiles", tile, *l)) return 0;
    const auto cells = cellsLaid(ctx, "lay_tiles", plan, mark, x, y);
    if (!cells) return 0;
    for (const auto& [cx, cy] : *cells) l->set(cx, cy, tile);
    tilesChanged(ctx, e, *l);
    return static_cast<i32>(cells->size());
}
i32 entity_lay_terrain(Context& ctx, EntityId e, std::string_view plan, std::string_view mark, std::string_view terrain, i32 x, i32 y, std::optional<std::string_view> layer) {
    const auto cells = cellsLaid(ctx, "lay_terrain", plan, mark, x, y);
    return cells && terrainOn(ctx, e, "lay_terrain", *cells, terrain, layer) ? static_cast<i32>(cells->size()) : 0;
}
i32 entity_lay_area(Context& ctx, EntityId e, std::string_view plan, std::string_view mark, std::string_view area, i32 x, i32 y) {
    const auto cells = cellsLaid(ctx, "lay_area", plan, mark, x, y);
    return cells && areaOn(ctx, e, "lay_area", *cells, area) ? static_cast<i32>(cells->size()) : 0;
}

// --- shapes and paths (6.6, D-379) -------------------------------------------------------------------------

namespace {
scene::Shape2D* shapeOf(Context& ctx, EntityId e, const char* what, bool path) {
    if (!alive(ctx, e)) return nullptr;
    scene::Shape2D* s = ctx.scene->get<scene::Shape2D>(e);
    if (!s) return ctx.fail(std::format("{}: '{}' has no Shape 2D", what, ctx.scene->name(e))), nullptr;
    if (path && s->kind != scene::ShapeKind::Path) return ctx.fail(std::format("{}: the Shape 2D of '{}' isn't a Path", what, ctx.scene->name(e))), nullptr;
    return s;
}
// Its edge in the world: distances are the world's, whatever the object's scale.
struct WorldLine {
    std::vector<math::vec2> points;
    bool closed = false;
    float z = 0.0f;
};
WorldLine lineOf(Context& ctx, EntityId e, const char* what) {
    WorldLine line;
    const scene::Shape2D* s = shapeOf(ctx, e, what, false);
    if (!s) return line;
    const math::mat4 w = ctx.scene->worldMatrix(e);
    const float scale = std::max(math::length(w.cols[0].xyz()), math::length(w.cols[1].xyz()));
    line.closed = scene::shapeCloses(*s);
    line.z = w.cols[3].z;
    line.points = scene::shapeEdge(*s, 0.005f / std::max(scale, 1e-6f));
    for (math::vec2& p : line.points) {
        const math::vec3 at = math::transformPoint(w, {p.x, p.y, 0.0f});
        p = {at.x, at.y};
    }
    if (line.points.empty()) ctx.fail(std::format("{}: the Shape 2D of '{}' has no size, or its path fewer than two points", what, ctx.scene->name(e)));
    return line;
}
scene::PathPoint* pathPointOf(Context& ctx, EntityId e, const char* what, i32 index) {
    scene::Shape2D* s = shapeOf(ctx, e, what, true);
    if (!s) return nullptr;
    if (index >= 1 && index <= static_cast<i32>(s->points.size())) return &s->points[static_cast<usize>(index - 1)];
    return ctx.fail(std::format("{}: the path of '{}' has points 1 to {}, not {}", what, ctx.scene->name(e), s->points.size(), index)), nullptr;
}
std::optional<math::vec2> toPath(Context& ctx, EntityId e, const char* what, math::vec3 point) {
    if (!finite(ctx, what, point)) return std::nullopt;
    const math::vec3 at = math::transformPoint(math::inverse(ctx.scene->worldMatrix(e)), point);
    if (!std::isfinite(at.x) || !std::isfinite(at.y)) return ctx.fail(std::format("{}: '{}' has a scale of 0", what, ctx.scene->name(e))), std::nullopt;
    return math::vec2{at.x, at.y};
}
} // namespace

float entity_path_length(Context& ctx, EntityId e) {
    const WorldLine line = lineOf(ctx, e, "path_length");
    return scene::pathLength(line.points, line.closed);
}

math::vec3 entity_path_position(Context& ctx, EntityId e, float distance) {
    if (!finite(ctx, "path_position", {distance})) return {};
    const WorldLine line = lineOf(ctx, e, "path_position");
    const math::vec2 at = scene::pathPlace(line.points, line.closed, distance).at;
    return {at.x, at.y, line.z};
}

math::vec3 entity_path_direction(Context& ctx, EntityId e, float distance) {
    if (!finite(ctx, "path_direction", {distance})) return {};
    const WorldLine line = lineOf(ctx, e, "path_direction");
    const math::vec2 along = scene::pathPlace(line.points, line.closed, distance).along;
    return {along.x, along.y, 0.0f};
}

float entity_path_nearest(Context& ctx, EntityId e, math::vec3 point) {
    if (!finite(ctx, "path_nearest", point)) return 0.0f;
    const WorldLine line = lineOf(ctx, e, "path_nearest");
    return scene::pathNearest(line.points, line.closed, {point.x, point.y});
}

i32 entity_path_points(Context& ctx, EntityId e) {
    const scene::Shape2D* s = shapeOf(ctx, e, "path_points", true);
    return s ? static_cast<i32>(s->points.size()) : 0;
}

math::vec3 entity_path_point(Context& ctx, EntityId e, i32 index) {
    const scene::PathPoint* p = pathPointOf(ctx, e, "path_point", index);
    return p ? math::transformPoint(ctx.scene->worldMatrix(e), {p->at.x, p->at.y, 0.0f}) : math::vec3{};
}

void entity_set_path_point(Context& ctx, EntityId e, i32 index, math::vec3 point) {
    if (scene::PathPoint* p = pathPointOf(ctx, e, "set_path_point", index))
        if (const auto at = toPath(ctx, e, "set_path_point", point)) p->at = *at;
}

void entity_add_path_point(Context& ctx, EntityId e, math::vec3 point, bool smooth) {
    scene::Shape2D* s = shapeOf(ctx, e, "add_path_point", true);
    if (!s) return;
    if (s->points.size() >= 2048) return ctx.fail(std::format("add_path_point: the path of '{}' has 2048 points, as many as it can have", ctx.scene->name(e)));
    if (const auto at = toPath(ctx, e, "add_path_point", point)) s->points.push_back({.at = *at, .joint = smooth ? scene::PathJoint::Smooth : scene::PathJoint::Corner});
}

float entity_path_width(Context& ctx, EntityId e, i32 index) {
    const scene::PathPoint* p = pathPointOf(ctx, e, "path_width", index);
    return p ? p->width : 0.0f;
}

void entity_set_path_width(Context& ctx, EntityId e, i32 index, float width) {
    if (!finite(ctx, "set_path_width", {width})) return;
    if (scene::PathPoint* p = pathPointOf(ctx, e, "set_path_width", index)) p->width = std::clamp(width, 0.0f, 100.0f);
}

void entity_remove_path_point(Context& ctx, EntityId e, i32 index) {
    if (const scene::PathPoint* p = pathPointOf(ctx, e, "remove_path_point", index)) {
        std::vector<scene::PathPoint>& points = ctx.scene->get<scene::Shape2D>(e)->points;
        points.erase(points.begin() + (p - points.data()));
    }
}

void entity_clear_path(Context& ctx, EntityId e) {
    if (scene::Shape2D* s = shapeOf(ctx, e, "clear_path", true)) s->points.clear();
}

// --- pathfinding (M3-G step 17, D-189) ---------------------------------------------------------------------

namespace {
// Whether `map` is a 3D Navigation Mesh (TODO 3.9), not a Tilemap.
bool onMesh(Context& ctx, EntityId map) { return ctx.navigation && ctx.navigation->isMap(*ctx.scene, map); }

// The path's points in the world: the middles of the cells after the start's. Empty: no way.
std::vector<math::vec3> findWay(Context& ctx, EntityId mapEntity, math::vec3 from, math::vec3 to, bool diagonal,
                                const char* what) {
    if (!finite(ctx, what, from) || !finite(ctx, what, to)) return {};
    if (onMesh(ctx, mapEntity)) {
        std::string error;
        std::vector<math::vec3> way = ctx.navigation->path(*ctx.scene, mapEntity, from, to, error);
        if (!error.empty()) ctx.fail(std::format("{}: {}", what, error));
        return way;
    }
    if (alive(ctx, mapEntity) && !ctx.scene->has<scene::Tilemap>(mapEntity))
        return ctx.fail(std::format("{}: '{}' has no Tilemap and no Navigation Mesh", what, ctx.scene->name(mapEntity))), std::vector<math::vec3>{};
    scene::Tilemap* map = tilemapOf(ctx, mapEntity, what);
    if (!map) return {};
    const math::vec2 a = entity_cell_at(ctx, mapEntity, from), b = entity_cell_at(ctx, mapEntity, to);
    const scene::Cell start{static_cast<i32>(a.x), static_cast<i32>(a.y)}, goal{static_cast<i32>(b.x), static_cast<i32>(b.y)};
    const scene::PathOptions options = scene::tilemapPathOptions(*map, start, goal, diagonal);
    const std::vector<scene::Cell> cells =
        scene::findPath([map](i32 x, i32 y) { return scene::tileBlocked(*map, x, y); }, start, goal, options);
    std::vector<math::vec3> points;
    for (usize i = cells.size() > 1 ? 1 : 0; i < cells.size(); ++i)
        points.push_back(entity_cell_center(ctx, mapEntity, cells[i].x, cells[i].y));
    return points;
}
} // namespace

i32 path_find(Context& ctx, EntityId map, math::vec3 from, math::vec3 to, bool diagonal) {
    ctx.path = findWay(ctx, map, from, to, diagonal, "path.find");
    return static_cast<i32>(ctx.path.size());
}

math::vec3 path_point(Context& ctx, i32 index) {
    if (index < 1 || static_cast<usize>(index) > ctx.path.size()) {
        ctx.fail(std::format("path.point: the path has {} points, not {}", ctx.path.size(), index));
        return {};
    }
    return ctx.path[static_cast<usize>(index - 1)];
}

bool entity_walk_to(Context& ctx, EntityId e, EntityId map, math::vec3 to, float speed, bool diagonal) {
    if (!alive(ctx, e) || !finite(ctx, "walk_to", {speed})) return false;
    if (speed <= 0.0f) return ctx.fail(std::format("walk_to: the speed must be more than 0, not {}", speed)), false;
    if (!ctx.host) return ctx.fail("walk_to: no game is running"), false;
    if (onMesh(ctx, map)) {
        if (!finite(ctx, "walk_to", to)) return false;
        std::string error;
        ctx.host->stopWalking(e); // a walk on a tilemap
        const bool goes = ctx.navigation->walk(*ctx.scene, e, map, to, speed, error);
        if (!error.empty()) ctx.fail("walk_to: " + error);
        return goes;
    }
    std::vector<math::vec3> points = findWay(ctx, map, entity_position(ctx, e), to, diagonal, "walk_to");
    if (points.empty()) return false;
    points.back() = {to.x, to.y, entity_position(ctx, e).z}; // the end is where it was asked to go, not the cell's middle
    for (math::vec3& p : points) p.z = entity_position(ctx, e).z;
    if (ctx.navigation) ctx.navigation->stop(*ctx.scene, e);
    ctx.host->walk(e, std::move(points), speed);
    return true;
}

bool entity_walking(Context& ctx, EntityId e) { return alive(ctx, e) && ((ctx.host && ctx.host->walking(e)) || (ctx.navigation && ctx.navigation->walking(e))); }

void entity_stop_walking(Context& ctx, EntityId e) {
    if (!alive(ctx, e)) return;
    if (ctx.host) ctx.host->stopWalking(e);
    if (ctx.navigation) ctx.navigation->stop(*ctx.scene, e);
}

// --- sprite animation (M3-G step 18, D-190) ------------------------------------------------------------------

namespace {
using ParamType = scene::AnimatorController2D::Param::Type;
bool animated(Context& ctx, EntityId e, const char* what) {
    if (!alive(ctx, e)) return false;
    if (!ctx.animators) return ctx.fail(std::format("{}: no game is running", what)), false;
    return true;
}
// An object with an Animator 3D, and no 2D one, has its animator there (D-262).
bool in3D(Context& ctx, EntityId e) { return ctx.animators3D && ctx.scene->has<scene::Animator3D>(e) && !ctx.scene->has<scene::Animator2D>(e); }
void setAnim(Context& ctx, EntityId e, const char* what, std::string_view param, float value, ParamType type) {
    if (!animated(ctx, e, what)) return;
    std::string error;
    if (!(in3D(ctx, e) ? ctx.animators3D->setParam(*ctx.scene, e, param, value, type, error) : ctx.animators->setParam(*ctx.scene, e, param, value, type, error)))
        ctx.fail(std::format("{}: '{}': {}", what, ctx.scene->name(e), error));
}
float getAnim(Context& ctx, EntityId e, const char* what, std::string_view param) {
    if (!animated(ctx, e, what)) return 0.0f;
    std::string error;
    const auto v = in3D(ctx, e) ? ctx.animators3D->param(*ctx.scene, e, param, error) : ctx.animators->param(*ctx.scene, e, param, error);
    if (!v) ctx.fail(std::format("{}: '{}': {}", what, ctx.scene->name(e), error));
    return v.value_or(0.0f);
}
} // namespace

void entity_set_anim_float(Context& ctx, EntityId e, std::string_view param, float value) {
    if (finite(ctx, "set_anim_float", {value})) setAnim(ctx, e, "set_anim_float", param, value, ParamType::Float);
}
void entity_set_anim_bool(Context& ctx, EntityId e, std::string_view param, bool value) {
    setAnim(ctx, e, "set_anim_bool", param, value ? 1.0f : 0.0f, ParamType::Bool);
}
void entity_trigger_anim(Context& ctx, EntityId e, std::string_view param) {
    setAnim(ctx, e, "trigger_anim", param, 1.0f, ParamType::Trigger);
}
float entity_anim_float(Context& ctx, EntityId e, std::string_view param) { return getAnim(ctx, e, "anim_float", param); }
bool entity_anim_bool(Context& ctx, EntityId e, std::string_view param) { return getAnim(ctx, e, "anim_bool", param) != 0.0f; }

std::string entity_anim_state(Context& ctx, EntityId e) {
    if (alive(ctx, e) && in3D(ctx, e)) {
        const scene::Animator3D& a = *ctx.scene->get<scene::Animator3D>(e);
        return a.runs.empty() ? std::string() : a.runs[0].state;
    }
    return alive(ctx, e) && ctx.animators ? ctx.animators->state(*ctx.scene, e) : std::string();
}

void entity_play_anim(Context& ctx, EntityId e, std::string_view state) {
    if (!animated(ctx, e, "play_anim")) return;
    std::string error;
    if (!(in3D(ctx, e) ? ctx.animators3D->playState(*ctx.scene, e, state, {}, error) : ctx.animators->play(*ctx.scene, e, state, error)))
        ctx.fail(std::format("play_anim: '{}': {}", ctx.scene->name(e), error));
}

float entity_anim_time(Context& ctx, EntityId e) {
    if (alive(ctx, e) && in3D(ctx, e)) return entity_clip_time(ctx, e);
    return alive(ctx, e) && ctx.animators ? ctx.animators->stateTime(*ctx.scene, e) : 0.0f;
}

void entity_play_clip(Context& ctx, EntityId e, std::string_view clip, std::optional<float> fade) {
    if (!alive(ctx, e) || (fade && !finite(ctx, "play_clip", {*fade}))) return;
    if (!ctx.animators3D) return ctx.fail("play_clip: no game is running");
    std::string error;
    if (!ctx.animators3D->play(*ctx.scene, e, clip, fade, error)) ctx.fail("play_clip: " + error);
}

void deliverTimelineEvents(Context& ctx, const std::vector<scene::TimelineSystem::Event>& events) {
    using Event = scene::TimelineSystem::Event;
    for (const Event& ev : events) {
        if (ev.kind == Event::Kind::Sound) {
            constexpr audio::Group groups[] = {audio::Group::Effects, audio::Group::Music, audio::Group::Voice};
            scene::TimelinePlayer* p = ctx.scene->exists(ev.entity) ? ctx.scene->get<scene::TimelinePlayer>(ev.entity) : nullptr;
            if (!ctx.audio || !p) continue;
            const audio::Voice voice = ctx.audio->play(ev.name, {.volume = ev.volume, .group = groups[static_cast<usize>(ev.group)]});
            if (voice.id != 0) p->voices.push_back(voice.id);
        } else if (ctx.host) {
            CallbackValue who;
            who.kind = CallbackValue::Kind::Entity;
            who.entity = ev.entity;
            ctx.host->emit(ev.kind == Event::Kind::Finished ? "timeline_finished" : ev.name, who);
        }
    }
}

namespace {
scene::TimelinePlayer* timelineOf(Context& ctx, EntityId e, const char* what) {
    if (!alive(ctx, e)) return nullptr;
    scene::TimelinePlayer* p = ctx.scene->get<scene::TimelinePlayer>(e);
    if (!p) ctx.fail(std::format("{}: '{}' has no Timeline", what, ctx.scene->name(e)));
    else if (!ctx.timelines) ctx.fail(std::format("{}: no game is running", what));
    return ctx.timelines ? p : nullptr;
}
void stopTimelineSounds(Context& ctx, scene::TimelinePlayer& p) {
    for (const u32 voice : std::exchange(p.voices, {}))
        if (ctx.audio) ctx.audio->stop({voice});
}
} // namespace

void entity_play_timeline(Context& ctx, EntityId e, float from) {
    scene::TimelinePlayer* p = timelineOf(ctx, e, "play_timeline");
    if (!p || !finite(ctx, "play_timeline", {from})) return;
    if (!ctx.timelines->timeline(p->timeline)) return ctx.fail(std::format("play_timeline: '{}' has no timeline to play", ctx.scene->name(e)));
    stopTimelineSounds(ctx, *p);
    ctx.timelines->play(*p, from);
}

void entity_stop_timeline(Context& ctx, EntityId e) {
    scene::TimelinePlayer* p = timelineOf(ctx, e, "stop_timeline");
    if (!p) return;
    stopTimelineSounds(ctx, *p);
    ctx.timelines->stop(*ctx.scene, e);
}

void entity_finish_timeline(Context& ctx, EntityId e) {
    scene::TimelinePlayer* p = timelineOf(ctx, e, "finish_timeline");
    if (!p) return;
    stopTimelineSounds(ctx, *p);
    deliverTimelineEvents(ctx, ctx.timelines->finish(*ctx.scene, e, [&ctx](EntityId moved) { syncBody(ctx, moved); }));
}

bool entity_timeline_playing(Context& ctx, EntityId e) {
    const scene::TimelinePlayer* p = timelineOf(ctx, e, "timeline_playing");
    return p && p->playing;
}

float entity_timeline_time(Context& ctx, EntityId e) {
    const scene::TimelinePlayer* p = timelineOf(ctx, e, "timeline_time");
    return p ? p->time : 0.0f;
}

float entity_clip_time(Context& ctx, EntityId e) {
    const scene::Animator3D* a = alive(ctx, e) ? ctx.scene->get<scene::Animator3D>(e) : nullptr;
    return a && !a->runs.empty() && !a->runs[0].tracks.empty() ? a->runs[0].tracks.back().time : 0.0f;
}

float entity_clip_length(Context& ctx, EntityId e, std::string_view clip) {
    const scene::Animator3D* a = alive(ctx, e) ? ctx.scene->get<scene::Animator3D>(e) : nullptr;
    const scene::MeshRenderer* mesh = a ? ctx.scene->get<scene::MeshRenderer>(e) : nullptr;
    const scene::Rig* rig = mesh && ctx.animators3D ? ctx.animators3D->rig(mesh->model) : nullptr;
    const assets::ModelClip* c = rig ? rig->clip(clip.empty() ? std::string_view(a->clip) : clip) : nullptr;
    return c ? c->seconds : 0.0f;
}

std::optional<math::vec3> entity_joint_position(Context& ctx, EntityId e, std::string_view joint) {
    if (!alive(ctx, e)) return std::nullopt;
    if (const scene::SpriteSkin* skin = ctx.scene->get<scene::SpriteSkin>(e)) { // where a bone starts (D-378)
        const auto it = std::ranges::find(skin->bones, joint, &scene::SpriteBone::name);
        if (it == skin->bones.end()) return std::nullopt;
        math::vec2 start, end;
        scene::bonePlace(*skin, static_cast<usize>(it - skin->bones.begin()), start, end);
        const math::vec2 at = scene::skinPlace(*ctx.scene, e, ctx.animators ? ctx.animators->textures() : nullptr).toWorld(start);
        return math::vec3{at.x, at.y, ctx.scene->worldMatrix(e).cols[3].z};
    }
    const scene::Animator3D* a = ctx.scene->get<scene::Animator3D>(e);
    const scene::Rig* rig = a && ctx.animators3D ? ctx.animators3D->rig(a->model) : nullptr;
    const i32 node = rig ? rig->node(joint) : -1;
    if (node < 0 || static_cast<usize>(node) >= a->nodes.size()) return std::nullopt;
    return (ctx.scene->worldMatrix(e) * a->nodes[static_cast<usize>(node)]).cols[3].xyz();
}

namespace {
void aimJoint(Context& ctx, EntityId e, const char* what, scene::Animator3D::Aim aim) {
    if (!alive(ctx, e) || !finite(ctx, what, {aim.point.x, aim.point.y, aim.point.z, aim.weight, aim.limit})) return;
    if (aim.pole && !finite(ctx, what, {aim.pole->x, aim.pole->y, aim.pole->z})) return;
    if (scene::SpriteSkin* skin = ctx.scene->get<scene::SpriteSkin>(e)) { // D-378
        if (std::ranges::find(skin->bones, aim.joint, &scene::SpriteBone::name) == skin->bones.end())
            return ctx.fail(std::format("{}: '{}' has no bone called '{}'", what, ctx.scene->name(e), aim.joint));
        scene::SpriteSkin::Aim flat{.look = aim.look, .bone = std::move(aim.joint), .point = {aim.point.x, aim.point.y}, .weight = aim.weight, .limit = aim.limit};
        if (aim.pole) flat.pole = math::vec2{aim.pole->x, aim.pole->y};
        skin->aims.push_back(std::move(flat));
        return;
    }
    scene::Animator3D* a = ctx.scene->get<scene::Animator3D>(e);
    const scene::MeshRenderer* mesh = a ? ctx.scene->get<scene::MeshRenderer>(e) : nullptr;
    const scene::Rig* rig = mesh && ctx.animators3D ? ctx.animators3D->rig(mesh->model) : nullptr;
    if (!rig) return ctx.fail(std::format("{}: '{}' has no Animator 3D with an animated model, and no Sprite Skin", what, ctx.scene->name(e)));
    if (rig->node(aim.joint) < 0) return ctx.fail(std::format("{}: the model of '{}' has no joint called '{}'", what, ctx.scene->name(e), aim.joint));
    a->aims.push_back(std::move(aim));
}
} // namespace

void entity_reach_for(Context& ctx, EntityId e, std::string_view joint, math::vec3 point, float weight, std::optional<math::vec3> pole) {
    aimJoint(ctx, e, "reach_for", {.joint = std::string(joint), .point = point, .weight = weight, .pole = pole});
}
void entity_look_toward(Context& ctx, EntityId e, std::string_view joint, math::vec3 point, float weight, float limit) {
    aimJoint(ctx, e, "look_toward", {.look = true, .joint = std::string(joint), .point = point, .weight = weight, .limit = math::radians(std::max(limit, 0.0f))});
}

float entity_joint_angle(Context& ctx, EntityId e) {
    if (!alive(ctx, e)) return 0.0f;
    if (ctx.physics3D && ctx.scene->has<scene::Joint3D>(e)) return math::degrees(ctx.physics3D->jointAngle(e)); // D-364
    if (!ctx.physics || !ctx.physics->world()) return 0.0f;
    const scene::Joint2D* j = ctx.scene->get<scene::Joint2D>(e);
    return j ? math::degrees(ctx.physics->world()->hingeAngle(j->joint)) : 0.0f;
}

float entity_joint_length(Context& ctx, EntityId e) {
    if (!alive(ctx, e)) return 0.0f;
    if (ctx.physics3D && ctx.scene->has<scene::Joint3D>(e)) return ctx.physics3D->jointLength(e);
    if (!ctx.physics || !ctx.physics->world()) return 0.0f;
    const scene::Joint2D* j = ctx.scene->get<scene::Joint2D>(e);
    return j ? ctx.physics->world()->jointLength(j->joint) : 0.0f;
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

std::vector<EntityId> entity_children(Context& ctx, EntityId e) {
    if (!alive(ctx, e)) return {};
    const auto all = ctx.scene->children(e);
    return {all.begin(), all.end()};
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

bool entity_sound_playing(Context& ctx, EntityId e) {
    if (!alive(ctx, e)) return false;
    const scene::AudioSource* a = ctx.scene->get<scene::AudioSource>(e);
    return a && ctx.audio && a->voice != 0 && ctx.audio->isPlaying({a->voice});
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

bool entity_call(Context& ctx, EntityId e, std::string_view name) {
    if (!alive(ctx, e) || !ctx.host) return false;
    if (name.empty()) {
        ctx.fail("call: which function?");
        return false;
    }
    return ctx.host->callMethod(e, name);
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
    if (scene::ParticleEmitter3D* p3 = ctx.scene->get<scene::ParticleEmitter3D>(e)) { // D-293: next frame, on top of its rate
        p3->pending = std::min<u32>(p3->pending + static_cast<u32>(std::clamp(count, 0, 1 << 16)), 1u << 20);
        return;
    }
    if (!ctx.scene->has<scene::ParticleEmitter2D>(e))
        return ctx.fail(std::format("emit: '{}' has no Particle Emitter 2D or 3D", ctx.scene->name(e)));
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

void assets_preload(Context& ctx, std::string_view path) {
    if (ctx.host) ctx.host->preload(path);
    else ctx.fail("assets.preload: no game is running");
}

float assets_progress(Context& ctx, std::string_view path) { return ctx.host ? ctx.host->preloadProgress(path) : 0.0f; }

std::string assets_read_text(Context& ctx, std::string_view path) {
    const assets::AssetInfo* a = ctx.assets ? ctx.assets->find(path) : nullptr;
    if (!a) return ctx.fail(std::format("assets.read_text: there's no '{}' in the project", path)), std::string();
    if (a->type != assets::AssetType::Data && a->type != assets::AssetType::Strings) // others may not be in the packaged game, or not as they are
        return ctx.fail(std::format("assets.read_text: '{}' isn't a data file (.json, .csv, .tsv, .txt, .xml, .toml, .yaml or .strings)", path)), std::string();
    std::optional<std::string> text = readTextFile(ctx.assets->absolutePath(path));
    if (!text) return ctx.fail(std::format("assets.read_text: '{}' can't be read", path)), std::string();
    if (text->starts_with("\xEF\xBB\xBF")) text->erase(0, 3); // the mark some editors put first, which JSON readers don't take
    return *std::move(text);
}

bool assets_exists(Context& ctx, std::string_view path) { return ctx.assets && ctx.assets->find(path); }

// --- texture (TODO 6.2, D-375) -------------------------------------------------------------------------------

namespace {
constexpr i32 kMostPixels = 2048;    // a side
constexpr usize kMostPictures = 256; // more is a script that makes one each frame

std::string madeName(std::string_view name) { return name.starts_with(render::kMadePrefix) ? std::string(name) : std::string(render::kMadePrefix) + std::string(name); }

render::MadePicture* pictureOf(Context& ctx, std::string_view what, std::string_view name) {
    const auto it = ctx.pictures.find(madeName(name));
    if (it == ctx.pictures.end()) return ctx.fail(std::format("{}: no texture '{}' was made: call texture.create first", what, name)), nullptr;
    return &it->second;
}
u64 nextVersion() { // never one that was used, also by a game before this one
    static u64 last = 0;
    return ++last;
}
u8 byteOf(float v) { return static_cast<u8>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f)); }
} // namespace

std::string texture_create(Context& ctx, std::string_view name, i32 width, i32 height, bool smooth) {
    if (name.empty() || name == render::kMadePrefix) return ctx.fail("texture.create: it needs a name"), std::string();
    if (width < 1 || height < 1 || width > kMostPixels || height > kMostPixels)
        return ctx.fail(std::format("texture.create: {} x {} pixels: each is 1 to {}", width, height, kMostPixels)), std::string();
    const std::string made = madeName(name);
    if (!ctx.pictures.contains(made) && ctx.pictures.size() >= kMostPictures)
        return ctx.fail(std::format("texture.create: there are {} already: use one again, or remove some", kMostPictures)), std::string();
    render::MadePicture& p = ctx.pictures[made];
    p.image.width = static_cast<u32>(width);
    p.image.height = static_cast<u32>(height);
    p.image.rgba.assign(usize{p.image.width} * p.image.height * 4, 0);
    p.smooth = smooth;
    p.version = nextVersion();
    return made;
}

void texture_fill(Context& ctx, std::string_view name, i32 x, i32 y, i32 width, i32 height, math::vec3 color, float alpha) {
    render::MadePicture* p = pictureOf(ctx, "texture.fill", name);
    if (!p || !finite(ctx, "texture.fill", {color.x, color.y, color.z}) || !finite(ctx, "texture.fill", {alpha})) return;
    const i64 left = std::max<i64>(x, 0), top = std::max<i64>(y, 0);
    const i64 right = std::min<i64>(i64{x} + width, p->image.width), bottom = std::min<i64>(i64{y} + height, p->image.height);
    if (left >= right || top >= bottom) return;
    const u8 rgba[4] = {byteOf(color.x), byteOf(color.y), byteOf(color.z), byteOf(alpha)};
    for (i64 row = top; row < bottom; ++row) {
        u8* at = p->image.rgba.data() + (static_cast<usize>(row) * p->image.width + static_cast<usize>(left)) * 4;
        for (i64 i = left; i < right; ++i, at += 4) std::copy_n(rgba, 4, at);
    }
    p->version = nextVersion();
}

void texture_set_pixel(Context& ctx, std::string_view name, i32 x, i32 y, math::vec3 color, float alpha) { texture_fill(ctx, name, x, y, 1, 1, color, alpha); }

math::vec3 texture_pixel(Context& ctx, std::string_view name, i32 x, i32 y) {
    const render::MadePicture* p = pictureOf(ctx, "texture.pixel", name);
    if (!p || x < 0 || y < 0 || static_cast<u32>(x) >= p->image.width || static_cast<u32>(y) >= p->image.height) return {};
    const u8* at = p->image.rgba.data() + (usize{p->image.width} * static_cast<usize>(y) + static_cast<usize>(x)) * 4;
    return {static_cast<float>(at[0]) / 255.0f, static_cast<float>(at[1]) / 255.0f, static_cast<float>(at[2]) / 255.0f};
}

bool texture_remove(Context& ctx, std::string_view name) { return ctx.pictures.erase(madeName(name)) > 0; }

// --- save (M3-G step 8, D-180) -------------------------------------------------------------------------------

namespace {
// Keys starting with '@' are the engine's (input rebinds, D-182): scripts don't see them.
bool reserved(std::string_view key) { return key.starts_with('@'); }
const CallbackValue* saved(Context& ctx, std::string_view key) {
    return ctx.save && !reserved(key) ? ctx.save->get(key) : nullptr;
}
bool needSave(Context& ctx, std::string_view what) {
    if (ctx.save) return true;
    ctx.fail(std::format("{}: there's no save data here", what));
    return false;
}
} // namespace

void save_set(Context& ctx, std::string_view key, i32 kind, double number, math::vec3 vector, std::string_view text) {
    if (!needSave(ctx, "save.set")) return;
    if (reserved(key)) {
        ctx.fail(std::format("save.set: keys starting with '@' are the engine's ('{}')", key));
        return;
    }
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
bool save_remove(Context& ctx, std::string_view key) { return ctx.save && !reserved(key) && ctx.save->remove(key); }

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

namespace {
// A camera and its part of the screen that scripts see, in pixels (D-452).
struct Seen {
    EntityId camera = scene::kNoEntity;
    math::vec4 pixels{};
    bool main = true; // the game's, with a timeline's blend; all of the screen
};
Seen seenAt(const Context& ctx, math::vec2 pixels) {
    if (!ctx.scene || !(ctx.screenSize.x > 0.0f) || !(ctx.screenSize.y > 0.0f)) return {.pixels = {0, 0, ctx.screenSize.x, ctx.screenSize.y}};
    const scene::Scene::ScreenPart part = ctx.scene->screenPartAt({pixels.x / ctx.screenSize.x, pixels.y / ctx.screenSize.y});
    return {part.camera, part.pixels(ctx.screenSize), part.camera == ctx.scene->mainCamera()};
}
Seen seenThrough(const Context& ctx, EntityId camera) {
    return {camera, ctx.scene->screenPartOf(camera).pixels(ctx.screenSize), camera == ctx.scene->mainCamera()};
}

// As a 2D camera, with its part in points; without a 2D camera, the view size around the origin.
render::Camera2D camera2DOf(const Context& ctx, const Seen& seen, math::vec2& viewPoints, float& density) {
    density = ctx.screenDensity > 0.0f ? ctx.screenDensity : 1.0f;
    viewPoints = {seen.pixels.z / density, seen.pixels.w / density};
    render::Camera2D camera;
    if (!ctx.scene || !(seen.main ? ctx.scene->mainCamera2D(camera, viewPoints.y) : ctx.scene->camera2D(seen.camera, camera, viewPoints.y))) {
        camera.position = {0.0f, 0.0f};
        camera.zoom = ctx.viewSize.y > 0.0f ? viewPoints.y / ctx.viewSize.y * ctx.cameraZoom : 1.0f;
        camera.pixelPerfect = false;
    }
    return camera;
}
// As a 3D camera; false when it's a 2D one, which wins for the game's, or there's none.
bool camera3DOf(const Context& ctx, const Seen& seen, render::Camera& camera, float& aspect) {
    aspect = seen.pixels.z / std::max(1.0f, seen.pixels.w);
    if (!ctx.scene || !(aspect > 0.0f)) return false;
    if (seen.main) return !ctx.scene->hasCamera2D() && ctx.scene->applyMainCamera(camera);
    const scene::CameraComponent* c = ctx.scene->get<scene::CameraComponent>(seen.camera);
    if (!c || c->mode == scene::CameraComponent::Mode::Orthographic2D) return false;
    ctx.scene->camera3D(seen.camera, camera);
    return true;
}
constexpr math::vec2 kNotSeen{-1.0f, -1.0f};
math::vec2 onScreen(const Context& ctx, const Seen& seen, math::vec3 point) {
    const math::vec4& px = seen.pixels;
    render::Camera camera3D;
    if (float aspect = 1.0f; camera3DOf(ctx, seen, camera3D, aspect)) {
        const math::vec4 clip = camera3D.projection(aspect) * camera3D.view() * math::vec4(point, 1.0f);
        if (clip.w <= 1e-6f || (camera3D.orthoHeight > 0.0f && math::dot(point - camera3D.position, camera3D.forward()) < 0.0f)) return kNotSeen;
        return {px.x + (clip.x / clip.w * 0.5f + 0.5f) * px.z, px.y + (0.5f - clip.y / clip.w * 0.5f) * px.w};
    }
    math::vec2 view;
    float density = 1.0f;
    const render::Camera2D camera = camera2DOf(ctx, seen, view, density);
    const math::vec2 p = camera.worldToScreen({point.x, point.y}, view, density);
    return {px.x + p.x * density, px.y + p.y * density};
}
} // namespace

ScreenRay camera_screen_ray(Context& ctx, math::vec2 pixels) {
    if (!finite(ctx, "camera.screen_ray", {pixels.x, pixels.y})) return {};
    const Seen seen = seenAt(ctx, pixels);
    render::Camera camera;
    float aspect = 1.0f;
    if (!camera3DOf(ctx, seen, camera, aspect)) {
        ctx.fail("camera.screen_ray: the game's camera isn't a 3D one");
        return {};
    }
    const render::ViewRay ray = camera.ray({(pixels.x - seen.pixels.x) / seen.pixels.z * 2.0f - 1.0f, 1.0f - (pixels.y - seen.pixels.y) / seen.pixels.w * 2.0f}, aspect);
    return {ray.origin, ray.direction};
}

math::vec3 camera_screen_to_world(Context& ctx, math::vec2 pixels) {
    if (!finite(ctx, "camera.screen_to_world", {pixels.x, pixels.y})) return {};
    const Seen seen = seenAt(ctx, pixels);
    math::vec2 view;
    float density = 1.0f;
    const render::Camera2D camera = camera2DOf(ctx, seen, view, density);
    const math::vec2 w = camera.screenToWorld({(pixels.x - seen.pixels.x) / density, (pixels.y - seen.pixels.y) / density}, view, density);
    return {w.x, w.y, 0.0f};
}

math::vec2 camera_world_to_screen(Context& ctx, math::vec3 point, std::optional<EntityId> camera) {
    if (!finite(ctx, "camera.world_to_screen", point)) return {};
    if (!ctx.scene) return onScreen(ctx, {.pixels = {0, 0, ctx.screenSize.x, ctx.screenSize.y}}, point);
    if (!camera) return onScreen(ctx, seenThrough(ctx, ctx.scene->mainCamera()), point);
    if (!alive(ctx, *camera) || !ctx.scene->has<scene::CameraComponent>(*camera)) {
        ctx.fail("camera.world_to_screen: that object has no Camera");
        return {};
    }
    const Seen seen = seenThrough(ctx, *camera);
    const math::vec2 p = onScreen(ctx, seen, point);
    const math::vec4& px = seen.pixels;
    return p.x < px.x || p.y < px.y || p.x > px.x + px.z || p.y > px.y + px.w ? kNotSeen : p;
}

std::optional<EntityId> camera_at(Context& ctx, math::vec2 pixels) {
    if (!finite(ctx, "camera.at", {pixels.x, pixels.y}) || !ctx.scene) return std::nullopt;
    return some(seenAt(ctx, pixels).camera);
}

math::vec3 input_mouse_world(Context& ctx) { return ctx.pointerWorld ? *ctx.pointerWorld : camera_screen_to_world(ctx, ctx.pointer); }

std::optional<EntityId> camera_main(Context& ctx) { return ctx.scene ? some(ctx.scene->mainCamera()) : std::nullopt; }

void camera_set_main(Context& ctx, std::optional<EntityId> camera) {
    if (!ctx.scene) return;
    if (camera && (!alive(ctx, *camera) || !ctx.scene->has<scene::CameraComponent>(*camera))) {
        ctx.fail("camera.set_main: that object has no Camera");
        return;
    }
    ctx.scene->cameraEffects().main = camera ? *camera : kNoEntity;
}

float camera_zoom(Context& ctx) { return ctx.cameraZoom; }

void camera_set_zoom(Context& ctx, float zoom) {
    if (!finite(ctx, "camera.set_zoom", {zoom})) return;
    if (zoom <= 0.0f) {
        ctx.fail(std::format("camera.set_zoom: the zoom is more than 0, not {}", zoom));
        return;
    }
    ctx.cameraZoom = zoom;
    if (ctx.scene) ctx.scene->cameraEffects().zoom = zoom; // felt at once (mouse_world this frame)
}

void camera_shake(Context& ctx, float strength, float seconds) {
    if (!finite(ctx, "camera.shake", {strength, seconds})) return;
    ctx.shakeStrength = std::max(0.0f, strength);
    ctx.shakeSeconds = std::max(0.0f, seconds);
    ctx.shakeStart = ctx.gameTime;
}

bool camera_shaking(Context& ctx) {
    return ctx.shakeStrength > 0.0f && ctx.gameTime - ctx.shakeStart < static_cast<double>(ctx.shakeSeconds);
}

math::vec2 cameraShakeOffset(const Context& ctx) {
    const double t = ctx.gameTime - ctx.shakeStart;
    if (ctx.shakeStrength <= 0.0f || ctx.shakeSeconds <= 0.0f || t < 0.0 || t >= ctx.shakeSeconds) return {};
    if (scene::accessibility().reduceMotion) return {}; // D-382
    const float decay = 1.0f - static_cast<float>(t / ctx.shakeSeconds);
    const float s = ctx.shakeStrength * decay * decay; // eases out
    const double a = t * 60.0;
    // Deterministic wobble (headless runs repeat): sums of sines at unrelated rates, within -1 .. 1.
    return {s * static_cast<float>(0.6 * std::sin(a * 1.07) + 0.4 * std::sin(a * 0.43 + 1.3)),
            s * static_cast<float>(0.6 * std::sin(a * 0.91 + 2.1) + 0.4 * std::sin(a * 0.57 + 0.7))};
}

float screenFadeAlpha(const Context& ctx) {
    if (ctx.fadeSeconds <= 0.0f) return ctx.fadeTo;
    const float k = std::clamp(static_cast<float>((ctx.realTime - ctx.fadeStart) / ctx.fadeSeconds), 0.0f, 1.0f);
    return ctx.fadeFrom + (ctx.fadeTo - ctx.fadeFrom) * k;
}

void screen_fade(Context& ctx, float alpha, float seconds, std::optional<math::vec3> color) {
    if (!finite(ctx, "screen.fade", {alpha, seconds})) return;
    if (color && !finite(ctx, "screen.fade", *color)) return;
    ctx.fadeFrom = screenFadeAlpha(ctx);
    ctx.fadeTo = std::clamp(alpha, 0.0f, 1.0f);
    ctx.fadeSeconds = std::max(0.0f, seconds);
    ctx.fadeStart = ctx.realTime;
    if (color) ctx.fadeColor = {std::clamp(color->x, 0.0f, 1.0f), std::clamp(color->y, 0.0f, 1.0f), std::clamp(color->z, 0.0f, 1.0f)};
}

float screen_fade_alpha(Context& ctx) { return screenFadeAlpha(ctx); }

bool screen_fading(Context& ctx) {
    return ctx.fadeSeconds > 0.0f && ctx.realTime - ctx.fadeStart < static_cast<double>(ctx.fadeSeconds);
}

math::vec2 screen_size(Context& ctx) { return ctx.screenSize; }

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

// --- input actions (M3-G step 10, D-182) ------------------------------------------------------------------

namespace {
// The action, or an error: an unknown name, or (with `want`) a kind that can't be read this way.
bool action(Context& ctx, const char* what, std::string_view name) {
    if (ctx.actions && ctx.actions->has(name)) return true;
    ctx.fail(std::format("input.{}: there's no input action '{}' (Project Settings > Input)", what, name));
    return false;
}
const platform::InputState* actionInput(const Context& ctx) { return inputActive(ctx) ? ctx.input : nullptr; }
// 1 to 4, 0 for anyone; nullopt (an error) for another number.
std::optional<int> playerOf(Context& ctx, const char* what, std::optional<i32> player) {
    if (!player) return 0;
    if (*player >= 1 && *player <= platform::InputActions::kPlayers) return *player;
    ctx.fail(std::format("input.{}: players are numbered 1 to {}, not {}", what, platform::InputActions::kPlayers, *player));
    return std::nullopt;
}
constexpr const char* kRebindKey = "@input."; // save data's reserved keys: the rebinds
} // namespace

float input_axis(Context& ctx, std::string_view axis, std::optional<i32> player) {
    const auto who = playerOf(ctx, "axis", player);
    if (!who || !action(ctx, "axis", axis)) return 0.0f;
    if (ctx.actions->kind(axis) == platform::InputActions::Kind::Vector) {
        ctx.fail(std::format("input.axis: '{}' is a vector action; read it with input.action_vector", axis));
        return 0.0f;
    }
    return ctx.actions->axis(axis, actionInput(ctx), *who);
}

bool input_action_down(Context& ctx, std::string_view name, std::optional<i32> player) {
    const auto who = playerOf(ctx, "action_down", player);
    return who && action(ctx, "action_down", name) && ctx.actions->down(name, actionInput(ctx), *who);
}
bool input_action_pressed(Context& ctx, std::string_view name, std::optional<i32> player) {
    const auto who = playerOf(ctx, "action_pressed", player);
    return who && action(ctx, "action_pressed", name) && ctx.actions->pressed(name, actionInput(ctx), *who);
}
bool input_action_released(Context& ctx, std::string_view name, std::optional<i32> player) {
    const auto who = playerOf(ctx, "action_released", player);
    return who && action(ctx, "action_released", name) && ctx.actions->released(name, actionInput(ctx), *who);
}

float input_action_axis(Context& ctx, std::string_view name, std::optional<i32> player) {
    const auto who = playerOf(ctx, "action_axis", player);
    if (!who || !action(ctx, "action_axis", name)) return 0.0f;
    if (ctx.actions->kind(name) == platform::InputActions::Kind::Vector) {
        ctx.fail(std::format("input.action_axis: '{}' is a vector action; read it with input.action_vector", name));
        return 0.0f;
    }
    return ctx.actions->axis(name, actionInput(ctx), *who);
}

math::vec2 input_action_vector(Context& ctx, std::string_view name, std::optional<i32> player) {
    const auto who = playerOf(ctx, "action_vector", player);
    if (!who || !action(ctx, "action_vector", name)) return {};
    if (ctx.actions->kind(name) != platform::InputActions::Kind::Vector) {
        ctx.fail(std::format("input.action_vector: '{}' is a {} action; read it with input.action_axis", name,
                             platform::InputActions::kindName(*ctx.actions->kind(name))));
        return {};
    }
    return ctx.actions->vector(name, actionInput(ctx), *who);
}

void input_set_devices(Context& ctx, i32 player, std::string_view devices) {
    const auto who = playerOf(ctx, "set_devices", player);
    if (!who || !ctx.actions) return;
    std::string error;
    if (const auto d = platform::InputActions::devicesFrom(devices, error)) ctx.actions->setDevices(*who, *d, actionInput(ctx));
    else ctx.fail("input.set_devices: " + error);
}
std::string input_devices(Context& ctx, i32 player) {
    const auto who = playerOf(ctx, "devices", player);
    return who && ctx.actions ? platform::InputActions::devicesText(ctx.actions->devices(*who)) : std::string();
}
std::string input_last_device(Context& ctx) { return inputActive(ctx) ? platform::InputActions::lastDevice(*ctx.input) : std::string(); }

bool input_has_action(Context& ctx, std::string_view name) { return ctx.actions && ctx.actions->has(name); }

i32 input_binding_count(Context& ctx, std::string_view name) {
    return action(ctx, "binding_count", name) ? static_cast<i32>(ctx.actions->bindings(name).size()) : 0;
}

std::string input_binding(Context& ctx, std::string_view name, i32 slot) {
    if (!action(ctx, "binding", name)) return {};
    const auto& b = ctx.actions->bindings(name);
    return slot >= 1 && static_cast<usize>(slot) <= b.size() ? b[static_cast<usize>(slot - 1)] : std::string();
}

namespace {
// Keeps an action's bindings in save data (or forgets them when they're the defaults again).
void keepBindings(Context& ctx, std::string_view name) {
    if (!ctx.save) return;
    const std::string key = kRebindKey + std::string(name);
    if (ctx.actions->isDefault(name)) {
        ctx.save->remove(key);
        return;
    }
    CallbackValue v;
    v.kind = CallbackValue::Kind::String;
    for (const std::string& b : ctx.actions->bindings(name)) v.text += (v.text.empty() ? "" : ", ") + b;
    std::string error;
    if (!ctx.save->set(key, v, error)) ctx.fail(std::move(error));
}
} // namespace

void input_rebind(Context& ctx, std::string_view name, i32 slot, std::string_view binding) {
    if (!action(ctx, "rebind", name)) return;
    if (slot < 1) {
        ctx.fail(std::format("input.rebind: slots start at 1, not {}", slot));
        return;
    }
    if (std::string error = ctx.actions->setBinding(name, static_cast<usize>(slot - 1), binding); !error.empty()) {
        ctx.fail(std::format("input.rebind: {}", error));
        return;
    }
    keepBindings(ctx, name);
}

void input_reset_bindings(Context& ctx, std::optional<std::string_view> name) {
    if (name) {
        if (!action(ctx, "reset_bindings", *name)) return;
        ctx.actions->reset(*name);
        keepBindings(ctx, *name);
        return;
    }
    if (!ctx.actions) return;
    for (const std::string& n : ctx.actions->names()) {
        ctx.actions->reset(n);
        keepBindings(ctx, n);
    }
}

std::string input_last_pressed(Context& ctx) {
    return inputActive(ctx) ? platform::InputActions::lastPressed(*ctx.input) : std::string();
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

std::optional<RaycastHit> physics_cast_circle(Context& ctx, math::vec3 from, math::vec3 to, float radius,
                                              std::optional<EntityId> ignore, i32 layers, bool triggers) {
    if (!finite(ctx, "physics.cast_circle", from) || !finite(ctx, "physics.cast_circle", to) ||
        !finite(ctx, "physics.cast_circle", {radius}))
        return std::nullopt;
    if (radius <= 0.0f) return ctx.fail("physics.cast_circle: the radius must be more than 0"), std::nullopt;
    if (!ctx.physics || !ctx.physics->running()) return std::nullopt;
    const auto hit = ctx.physics->castCircle({from.x, from.y}, {to.x, to.y}, radius, layerMask(layers), triggers, ignored(ignore));
    if (!hit) return std::nullopt;
    return RaycastHit{hit->entity, {hit->point.x, hit->point.y, 0.0f}, {hit->normal.x, hit->normal.y, 0.0f}, hit->fraction};
}

std::optional<RaycastHit> physics_cast_box(Context& ctx, math::vec3 from, math::vec3 to, math::vec2 size, float angle,
                                           std::optional<EntityId> ignore, i32 layers, bool triggers) {
    if (!finite(ctx, "physics.cast_box", from) || !finite(ctx, "physics.cast_box", to) ||
        !finite(ctx, "physics.cast_box", {size.x, size.y, angle}))
        return std::nullopt;
    if (size.x <= 0.0f || size.y <= 0.0f) return ctx.fail("physics.cast_box: the size must be more than 0"), std::nullopt;
    if (!ctx.physics || !ctx.physics->running()) return std::nullopt;
    const auto hit = ctx.physics->castBox({from.x, from.y}, {to.x, to.y}, size, math::radians(angle), layerMask(layers),
                                          triggers, ignored(ignore));
    if (!hit) return std::nullopt;
    return RaycastHit{hit->entity, {hit->point.x, hit->point.y, 0.0f}, {hit->normal.x, hit->normal.y, 0.0f}, hit->fraction};
}

namespace {
std::vector<scene::LightOn> lightsAt(Context& ctx, math::vec3 point) {
    if (!ctx.scene) return {};
    // Colliders stop 3D lights. The ray ends just short of the point: what's asked about is often on a surface.
    const scene::Blocked3D blocked = [&](math::vec3 from, math::vec3 to) {
        const math::vec3 way = to - from;
        const float away = math::length(way);
        if (away < 0.06f) return false;
        return ctx.physics3D->raycast(from, to - way * (0.05f / away), {0xFFFF, false, scene::kNoEntity}).has_value();
    };
    return scene::LightField(*ctx.scene).at(point, ctx.physics3D && ctx.physics3D->running() ? blocked : scene::Blocked3D{});
}
} // namespace

float lighting_at(Context& ctx, math::vec3 point) {
    if (!finite(ctx, "lighting.at", point)) return 0.0f;
    float sum = 0.0f;
    for (const scene::LightOn& l : lightsAt(ctx, point)) sum += l.brightness;
    return sum;
}

std::vector<EntityId> lighting_lights_at(Context& ctx, math::vec3 point) {
    std::vector<EntityId> out;
    if (!finite(ctx, "lighting.lights_at", point)) return out;
    for (const scene::LightOn& l : lightsAt(ctx, point)) out.push_back(l.light);
    return out;
}

void entity_set_material(Context& ctx, EntityId e, std::string_view material) {
    if (!alive(ctx, e)) return;
    scene::SpriteRenderer* sprite = ctx.scene->get<scene::SpriteRenderer>(e);
    scene::MeshRenderer* mesh = ctx.scene->get<scene::MeshRenderer>(e);
    if (sprite) sprite->material = material;
    if (mesh) mesh->materialAsset = material;
    if (!sprite && !mesh) ctx.fail("set_material: it has no Sprite Renderer or Mesh Renderer");
}

void entity_set_material_value(Context& ctx, EntityId e, std::string_view name, float x, float y, float z, float w) {
    if (!alive(ctx, e) || !finite(ctx, "set_material_value", {x, y, z}) || !finite(ctx, "set_material_value", {w})) return;
    if (name.empty()) {
        ctx.fail("set_material_value: which setting?");
        return;
    }
    scene::MaterialValues* v = ctx.scene->get<scene::MaterialValues>(e);
    if (!v) v = &ctx.scene->set(e, scene::MaterialValues{});
    const auto it = std::ranges::find(v->values, name, &scene::MaterialValue::name);
    if (it == v->values.end()) v->values.push_back({std::string(name), {x, y, z, w}});
    else it->value = {x, y, z, w};
}

void entity_clear_material_value(Context& ctx, EntityId e, std::string_view name) {
    if (!alive(ctx, e)) return;
    if (scene::MaterialValues* v = ctx.scene->get<scene::MaterialValues>(e)) std::erase_if(v->values, [&](const scene::MaterialValue& m) { return m.name == name; });
}

namespace {
// What its model is made of, and which of its morph targets has this name. Null, having said why, when there's none.
const scene::Rig* morphOf(Context& ctx, EntityId e, std::string_view what, std::string_view name, usize& which) {
    const scene::MeshRenderer* mesh = ctx.scene->get<scene::MeshRenderer>(e);
    const scene::Rig* rig = mesh && ctx.animators3D ? ctx.animators3D->rig(mesh->model) : nullptr;
    if (!rig) return ctx.fail(std::format("{}: '{}' has no Mesh Renderer with a model", what, ctx.scene->name(e))), nullptr;
    const auto it = std::ranges::find(rig->shapes, name, &assets::ModelShape::name);
    if (it == rig->shapes.end()) return ctx.fail(std::format("{}: the model of '{}' has no morph target called '{}'", what, ctx.scene->name(e), name)), nullptr;
    which = static_cast<usize>(it - rig->shapes.begin());
    return rig;
}
} // namespace

void entity_set_morph(Context& ctx, EntityId e, std::string_view name, float value) {
    usize which = 0;
    if (!alive(ctx, e) || !finite(ctx, "set_morph", {value}) || !morphOf(ctx, e, "set_morph", name, which)) return;
    scene::MorphTargets* m = ctx.scene->get<scene::MorphTargets>(e);
    if (!m) m = &ctx.scene->set(e, scene::MorphTargets{});
    const auto it = std::ranges::find(m->values, name, &scene::MorphValue::name);
    if (it == m->values.end()) m->values.push_back({std::string(name), value});
    else it->value = value;
}

float entity_morph(Context& ctx, EntityId e, std::string_view name) {
    usize which = 0;
    const scene::Rig* rig = alive(ctx, e) ? morphOf(ctx, e, "morph", name, which) : nullptr;
    if (!rig) return 0.0f;
    if (const scene::MorphTargets* m = ctx.scene->get<scene::MorphTargets>(e); m && m->enabled)
        if (const auto it = std::ranges::find(m->values, name, &scene::MorphValue::name); it != m->values.end()) return it->value;
    const scene::Animator3D* a = ctx.scene->get<scene::Animator3D>(e);
    return a && a->morphs.size() == rig->shapes.size() ? a->morphs[which] : rig->shapes[which].rest;
}

void entity_clear_morph(Context& ctx, EntityId e, std::string_view name) {
    if (!alive(ctx, e)) return;
    if (scene::MorphTargets* m = ctx.scene->get<scene::MorphTargets>(e)) std::erase_if(m->values, [&](const scene::MorphValue& v) { return name.empty() || v.name == name; });
}

std::string entity_morph_name(Context& ctx, EntityId e, i32 number) {
    const scene::MeshRenderer* mesh = alive(ctx, e) ? ctx.scene->get<scene::MeshRenderer>(e) : nullptr;
    const scene::Rig* rig = mesh && ctx.animators3D ? ctx.animators3D->rig(mesh->model) : nullptr;
    return rig && number >= 1 && static_cast<usize>(number) <= rig->shapes.size() ? rig->shapes[static_cast<usize>(number) - 1].name : std::string();
}

namespace {
// Its Terrain and the ground of it, or null, having said why.
const assets::TerrainData* groundOf(Context& ctx, EntityId e, std::string_view what, math::vec3 point, const scene::Terrain3D*& terrain) {
    if (!alive(ctx, e) || !finite(ctx, what, point)) return nullptr;
    terrain = ctx.scene->get<scene::Terrain3D>(e);
    if (!terrain) return ctx.fail(std::format("{}: '{}' has no Terrain", what, ctx.scene->name(e))), nullptr;
    return ctx.grounds ? ctx.grounds->get(terrain->asset) : nullptr;
}
} // namespace

std::optional<math::vec3> entity_terrain_point(Context& ctx, EntityId e, math::vec3 point) {
    const scene::Terrain3D* t = nullptr;
    const assets::TerrainData* ground = groundOf(ctx, e, "terrain_point", point, t);
    return ground ? scene::groundAt(ctx.scene->worldMatrix(e), *t, *ground, point) : std::nullopt;
}

std::string entity_terrain_layer(Context& ctx, EntityId e, math::vec3 point) {
    const scene::Terrain3D* t = nullptr;
    const assets::TerrainData* ground = groundOf(ctx, e, "terrain_layer", point, t);
    const std::optional<math::vec2> place = ground ? scene::placeOn(ctx.scene->worldMatrix(e), *t, point) : std::nullopt;
    if (!place) return {};
    usize layer = ground->layerAt(*place);
    if (!ground->caves.empty()) { // in a cave, what its walls are
        const render::TerrainShape shape = scene::terrainShape(*t);
        const float up = (math::transformPoint(math::inverse(ctx.scene->worldMatrix(e)), point).y - shape.lowest) / shape.size.y, above = 1.5f / static_cast<float>(ground->caves.levels);
        if (up + above < ground->heightAt(*place) && !ground->solidAt(*place, up + above)) layer = scene::wallsOf(*t);
    }
    return layer < t->layers.size() ? t->layers[layer].name : std::string();
}

float entity_light_at(Context& ctx, EntityId e, math::vec3 point) {
    if (!alive(ctx, e) || !finite(ctx, "light_at", point)) return 0.0f;
    if (!ctx.scene->has<scene::Light2D>(e) && !ctx.scene->has<scene::Light>(e)) {
        ctx.fail(std::format("light_at: '{}' has no Light or Light 2D", ctx.scene->name(e)));
        return 0.0f;
    }
    float sum = 0.0f;
    for (const scene::LightOn& l : lightsAt(ctx, point))
        if (l.light == e) sum += l.brightness;
    return sum;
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

namespace {
scene::QueryFilter3D filter3D(std::optional<EntityId> ignore, i32 layers, bool triggers) { return {layerMask(layers), triggers, ignored(ignore)}; }
std::optional<RaycastHit> toHit(const std::optional<scene::Physics3D::Hit>& h) {
    return h ? std::optional(RaycastHit{h->entity, h->point, h->normal, h->fraction}) : std::nullopt;
}
bool has3D(const Context& ctx) { return ctx.physics3D && ctx.physics3D->running(); }
} // namespace

std::optional<RaycastHit> physics_raycast_3d(Context& ctx, math::vec3 from, math::vec3 to, std::optional<EntityId> ignore, i32 layers, bool triggers) {
    if (!finite(ctx, "physics.raycast_3d", from) || !finite(ctx, "physics.raycast_3d", to) || !has3D(ctx)) return std::nullopt;
    return toHit(ctx.physics3D->raycast(from, to, filter3D(ignore, layers, triggers)));
}

std::optional<RaycastHit> physics_cast_sphere(Context& ctx, math::vec3 from, math::vec3 to, float radius, std::optional<EntityId> ignore, i32 layers,
                                              bool triggers) {
    if (!finite(ctx, "physics.cast_sphere", from) || !finite(ctx, "physics.cast_sphere", to) || !finite(ctx, "physics.cast_sphere", {radius})) return std::nullopt;
    if (radius <= 0.0f) return ctx.fail("physics.cast_sphere: the radius must be more than 0"), std::nullopt;
    return has3D(ctx) ? toHit(ctx.physics3D->castSphere(from, to, radius, filter3D(ignore, layers, triggers))) : std::nullopt;
}

std::vector<EntityId> physics_overlap_sphere(Context& ctx, math::vec3 center, float radius, std::optional<EntityId> ignore, i32 layers, bool triggers) {
    if (!finite(ctx, "physics.overlap_sphere", center) || !finite(ctx, "physics.overlap_sphere", {radius}) || !has3D(ctx)) return {};
    return ctx.physics3D->overlapSphere(center, radius, filter3D(ignore, layers, triggers));
}

std::vector<EntityId> physics_overlap_box_3d(Context& ctx, math::vec3 center, math::vec3 size, std::optional<math::vec3> rotation,
                                             std::optional<EntityId> ignore, i32 layers, bool triggers) {
    const math::vec3 turn = rotation.value_or(math::vec3{}) * math::radians(1.0f);
    if (!finite(ctx, "physics.overlap_box_3d", center) || !finite(ctx, "physics.overlap_box_3d", size) || !finite(ctx, "physics.overlap_box_3d", turn) ||
        !has3D(ctx))
        return {};
    return ctx.physics3D->overlapBox(center, size, math::quat::fromEuler(turn), filter3D(ignore, layers, triggers));
}

math::vec3 physics_gravity_3d(Context& ctx) { return has3D(ctx) ? ctx.physics3D->settings().gravity : math::vec3{0.0f, -9.81f, 0.0f}; }

void physics_set_gravity_3d(Context& ctx, math::vec3 gravity) {
    if (finite(ctx, "physics.set_gravity_3d", gravity) && has3D(ctx)) ctx.physics3D->setGravity(gravity);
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

float game_random(Context& ctx, float lowest, float highest) {
    if (!finite(ctx, "game.random", {lowest, highest})) return 0.0f;
    return lowest + (highest - lowest) * ctx.random.part();
}
i32 game_random_int(Context& ctx, i32 lowest, i32 highest) { return ctx.random.whole(lowest, highest); }

void game_set_time_scale(Context& ctx, float scale) {
    if (!(scale >= 0.0f) || !std::isfinite(scale)) { // NaN fails too
        ctx.fail(std::format("game.set_time_scale: the scale must be 0 or more (got {})", scale));
        return;
    }
    ctx.timeScale = scale;
}

void game_hit_stop(Context& ctx, float seconds, float scale) {
    if (!(seconds >= 0.0f) || !(scale >= 0.0f) || !std::isfinite(seconds) || !std::isfinite(scale)) {
        ctx.fail(std::format("game.hit_stop: seconds and scale must be 0 or more (got {} and {})", seconds, scale));
        return;
    }
    ctx.hitStopUntil = ctx.realTime + static_cast<double>(seconds); // from the next frame, as set_time_scale (D-279)
    ctx.hitStopScale = scale;
}

void entity_squash(Context& ctx, EntityId e, float amount, float seconds) {
    if (!alive(ctx, e)) return;
    if (!std::isfinite(amount) || !(amount > -0.9f) || !(amount < 9.0f) || !(seconds > 0.0f) || !std::isfinite(seconds)) {
        ctx.fail(std::format("squash: the amount must be between -0.9 and 9, and seconds more than 0 (got {} and {})", amount, seconds));
        return;
    }
    math::vec3 rest = ctx.scene->transform(e).scale;
    const auto it = std::ranges::find_if(ctx.squashes, [e](const Context::Squash& s) { return s.entity == e; });
    if (it != ctx.squashes.end()) { // from the scale the last one was going back to
        rest = it->rest;
        ctx.squashes.erase(it);
    }
    ctx.squashes.push_back({e, rest, amount, seconds, ctx.gameTime});
    advanceSquashes(ctx); // squashed at once
}

void entity_record(Context& ctx, EntityId e, float seconds) {
    if (!alive(ctx, e)) return;
    if (!(seconds >= 0.0f) || !std::isfinite(seconds)) return ctx.fail(std::format("record: seconds must be 0 or more (got {})", seconds));
    if (seconds == 0.0f) {
        if (scene::Rewind* r = ctx.scene->get<scene::Rewind>(e)) {
            r->seconds = 0.0f;
            r->samples.clear();
        }
        return;
    }
    scene::Rewind* r = ctx.scene->get<scene::Rewind>(e);
    if (!r) r = &ctx.scene->set<scene::Rewind>(e);
    r->seconds = std::min(seconds, 600.0f); // ten minutes at most: a typo can't take the memory
}

namespace {
bool hasBody(Context& ctx, EntityId e) { return body3D(ctx, e) || bodyOf(ctx, e); }
} // namespace

float entity_rewind(Context& ctx, EntityId e, float seconds) {
    if (!alive(ctx, e)) return 0.0f;
    if (!(seconds >= 0.0f) || !std::isfinite(seconds)) {
        ctx.fail(std::format("rewind: seconds must be 0 or more (got {})", seconds));
        return 0.0f;
    }
    scene::Rewind* r = ctx.scene->get<scene::Rewind>(e);
    if (!r || r->samples.empty()) return 0.0f;
    const double newest = r->samples.back().time, when = newest - seconds;
    while (r->samples.size() > 1 && r->samples.back().time > when) r->samples.pop_back(); // the future is forgotten
    const scene::RewindSample& s = r->samples.back();
    entity_set_position(ctx, e, s.position);
    ctx.scene->setWorldRotation(e, s.rotation);
    ctx.scene->transform(e).scale = s.scale;
    syncBody(ctx, e);
    if (hasBody(ctx, e)) entity_set_velocity(ctx, e, s.velocity);
    r->rewoundAt = ctx.frame; // not recorded again this frame
    return static_cast<float>(newest - s.time);
}

void entity_ghosts(Context& ctx, EntityId e, i32 count, float every, float alpha) {
    if (!alive(ctx, e)) return;
    if (count < 0 || !(every > 0.0f) || !std::isfinite(every) || !std::isfinite(alpha))
        return ctx.fail(std::format("ghosts: count must be 0 or more and every more than 0 (got {} and {})", count, every));
    scene::Rewind* r = ctx.scene->get<scene::Rewind>(e);
    if (!r) r = &ctx.scene->set<scene::Rewind>(e);
    r->ghosts = std::min(count, 64);
    r->ghostEvery = every;
    r->ghostAlpha = std::clamp(alpha, 0.0f, 1.0f);
}

void recordRewinds(Context& ctx) {
    if (ctx.frameScale <= 0.0f) return; // nothing moved: paused, or a hit-stop
    ctx.scene->world().view<scene::Rewind>().each([&](EntityId e, scene::Rewind& r) {
        if (r.seconds <= 0.0f || r.rewoundAt == ctx.frame) return;
        r.samples.push_back({ctx.gameTime, entity_position(ctx, e), ctx.scene->worldRotation(e), ctx.scene->transform(e).scale,
                             hasBody(ctx, e) ? entity_velocity(ctx, e) : math::vec3{}});
        const double oldest = ctx.gameTime - r.seconds;
        usize drop = 0;
        while (drop + 1 < r.samples.size() && r.samples[drop + 1].time <= oldest) ++drop; // keep one at or before the start
        r.samples.erase(r.samples.begin(), r.samples.begin() + static_cast<std::ptrdiff_t>(drop));
    });
}

void advanceSquashes(Context& ctx) {
    std::erase_if(ctx.squashes, [&](const Context::Squash& s) {
        if (!ctx.scene->exists(s.entity)) return true;
        const double t = std::clamp((ctx.gameTime - s.start) / static_cast<double>(s.seconds), 0.0, 1.0);
        // From the whole amount to none, through a little of the other way: a damped spring that ends at rest.
        const float k = static_cast<float>((1.0 - t) * (1.0 - t) * std::cos(2.5 * 3.14159265358979 * t));
        const float wide = 1.0f + s.amount * k;
        ctx.scene->transform(s.entity).scale = {s.rest.x * wide, s.rest.y / wide, s.rest.z};
        return t >= 1.0;
    });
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

// --- tween (M3-G step 12, D-184) ----------------------------------------------------------------------------

namespace {
// ".x" / ".r" ... the component index of a vector, or -1.
int axisOf(std::string_view s) {
    if (s == "x" || s == "r") return 0;
    if (s == "y" || s == "g") return 1;
    if (s == "z" || s == "b") return 2;
    if (s == "w" || s == "a") return 3;
    return -1;
}

// A resolved field: the entity's own ("position", "rotation", "scale") or a reflected component's.
struct TweenField {
    enum class Own : u8 { None, Position, Rotation, Scale } own = Own::None;
    const reflect::FieldInfo* field = nullptr;
    const reflect::TypeInfo* type = nullptr;
    int axis = -1;   // one component of a vector
    int width = 1;   // the vector's size (1: a number)
};

std::optional<TweenField> resolveTween(Context& ctx, EntityId e, std::string_view path, std::string& error) {
    TweenField f;
    const usize firstDot = path.find('.');
    const std::string_view head = path.substr(0, firstDot);
    std::string_view rest = firstDot == std::string_view::npos ? std::string_view() : path.substr(firstDot + 1);
    if (head == "position" || head == "rotation" || head == "scale") {
        f.own = head == "position" ? TweenField::Own::Position : head == "rotation" ? TweenField::Own::Rotation : TweenField::Own::Scale;
        f.width = f.own == TweenField::Own::Rotation ? 1 : 3;
    } else {
        f.type = scriptableComponent(head);
        if (!f.type) {
            error = std::format("'{}': no field '{}' (position, rotation, scale, or Component.field)", path, head);
            return std::nullopt;
        }
        if (!f.type->component->has(ctx.scene->world(), e)) {
            error = std::format("'{}': the object has no {}", path, head);
            return std::nullopt;
        }
        const usize dot = rest.find('.');
        const std::string_view name = rest.substr(0, dot);
        f.field = name.empty() ? nullptr : f.type->field(name);
        if (!f.field) {
            error = std::format("'{}': {} has no field '{}'", path, head, name);
            return std::nullopt;
        }
        rest = dot == std::string_view::npos ? std::string_view() : rest.substr(dot + 1);
        switch (f.field->type->kind) {
        case reflect::Kind::Float: f.width = 1; break;
        case reflect::Kind::Vec2: f.width = 2; break;
        case reflect::Kind::Vec3: f.width = 3; break;
        case reflect::Kind::Vec4: f.width = 4; break;
        default:
            error = std::format("'{}': only number and vector fields can be tweened", path);
            return std::nullopt;
        }
    }
    if (!rest.empty()) {
        f.axis = axisOf(rest);
        if (f.width == 1 || f.axis < 0 || f.axis >= f.width) {
            error = std::format("'{}': '.{}' isn't a part of it", path, rest);
            return std::nullopt;
        }
    }
    return f;
}

float* componentFloats(Context& ctx, EntityId e, const TweenField& f) {
    return static_cast<float*>(f.field->get(f.type->component->get(ctx.scene->world(), e)));
}

math::vec3 ownVector(Context& ctx, EntityId e, TweenField::Own own) {
    return own == TweenField::Own::Position ? entity_position(ctx, e) : entity_scale(ctx, e);
}
} // namespace

bool tweenRead(Context& ctx, EntityId e, std::string_view field, bool& isVector, double& number, math::vec3& vector,
               std::string& error) {
    if (!ctx.scene || !ctx.scene->exists(e)) {
        error = "the object is gone";
        return false;
    }
    const auto f = resolveTween(ctx, e, field, error);
    if (!f) return false;
    isVector = f->width > 1 && f->axis < 0;
    if (f->own == TweenField::Own::Rotation) {
        number = entity_rotation(ctx, e);
        return true;
    }
    float values[4]{};
    if (f->own != TweenField::Own::None) {
        const math::vec3 v = ownVector(ctx, e, f->own);
        values[0] = v.x, values[1] = v.y, values[2] = v.z;
    } else {
        const float* p = componentFloats(ctx, e, *f);
        for (int i = 0; i < f->width; ++i) values[i] = p[i];
    }
    if (isVector) vector = {values[0], values[1], f->width > 2 ? values[2] : 0.0f};
    else number = values[f->axis < 0 ? 0 : f->axis];
    return true;
}

void tweenWrite(Context& ctx, EntityId e, std::string_view field, double number, math::vec3 vector) {
    std::string error;
    const auto f = ctx.scene && ctx.scene->exists(e) ? resolveTween(ctx, e, field, error) : std::nullopt;
    if (!f) return;
    const float n = static_cast<float>(number);
    if (f->own == TweenField::Own::Rotation) {
        entity_set_rotation(ctx, e, n);
        return;
    }
    if (f->own != TweenField::Own::None) {
        math::vec3 v = ownVector(ctx, e, f->own);
        if (f->axis >= 0) (&v.x)[f->axis] = n;
        else v = vector;
        if (f->own == TweenField::Own::Position) entity_set_position(ctx, e, v);
        else entity_set_scale(ctx, e, v);
        return;
    }
    float* p = componentFloats(ctx, e, *f);
    if (f->axis >= 0) p[f->axis] = n;
    else if (f->width == 1) p[0] = n;
    else
        for (int i = 0; i < std::min(f->width, 3); ++i) p[i] = (&vector.x)[i]; // a vec4 keeps its w
}

i64 tween_start(Context& ctx, i64 script, EntityId target, std::string_view field, bool isVector, double number,
                math::vec3 vector, double seconds, std::string_view ease, double delay, i32 plays, bool yoyo, i64 token) {
    if (!ctx.host) {
        ctx.fail("tween: no game is running");
        return 0;
    }
    if (!alive(ctx, target)) return 0;
    if (!std::isfinite(number) || !std::isfinite(seconds) || !std::isfinite(delay) || !finite(ctx, "tween.to", vector))
        return ctx.fail("tween.to: the value, seconds and delay must be numbers"), 0;
    if (seconds < 0.0 || delay < 0.0 || plays < 0)
        return ctx.fail("tween.to: seconds, delay and plays can't be negative"), 0;
    static const std::pair<const char*, scene::UiEase> eases[] = {
        {"linear", scene::UiEase::Linear}, {"in", scene::UiEase::In},         {"out", scene::UiEase::Out},
        {"in_out", scene::UiEase::InOut},  {"back", scene::UiEase::Back},     {"bounce", scene::UiEase::Bounce},
        {"elastic", scene::UiEase::Elastic}};
    TweenSpec spec;
    bool known = false;
    for (const auto& [n, e] : eases)
        if (ease == n) {
            spec.ease = e;
            known = true;
        }
    if (!known)
        return ctx.fail(std::format("tween.to: unknown ease '{}' (linear, in, out, in_out, back, bounce, elastic)", ease)), 0;
    bool fieldIsVector = false;
    double n = 0.0;
    math::vec3 v{};
    std::string error;
    if (!tweenRead(ctx, target, field, fieldIsVector, n, v, error)) return ctx.fail(std::format("tween.to: {}", error)), 0;
    if (fieldIsVector != isVector)
        return ctx.fail(std::format("tween.to: '{}' takes a {}", field, fieldIsVector ? "vector" : "number")), 0;
    spec.target = target;
    spec.field = field;
    spec.vector = isVector;
    spec.number = number;
    spec.to = vector;
    spec.seconds = seconds;
    spec.delay = delay;
    spec.plays = plays;
    spec.yoyo = yoyo;
    return ctx.host->startTween(static_cast<u64>(script), spec, token);
}

bool tween_stop(Context& ctx, i64 tween) { return ctx.host && ctx.host->stopTween(tween, false); }
bool tween_finish(Context& ctx, i64 tween) { return ctx.host && ctx.host->stopTween(tween, true); }
bool tween_running(Context& ctx, i64 tween) { return ctx.host && ctx.host->tweenRunning(tween); }
i32 tween_stop_all(Context& ctx, EntityId target) { return ctx.host ? ctx.host->stopTweens(target) : 0; }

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
    ctx.music = {};
    ctx.musicLeaving.clear();
}

namespace {
// "master" is 0; the groups follow in audio::Group's order, one up.
std::optional<int> volumeIndex(Context& ctx, const char* what, std::string_view group) {
    static constexpr const char* names[] = {"master", "music", "effects", "voice"};
    for (int i = 0; i < 4; ++i)
        if (group == names[i]) return i;
    ctx.fail(std::format("audio.{}: unknown volume group '{}' (master, music, effects, voice)", what, group));
    return std::nullopt;
}
constexpr audio::Group kGroupOf[4] = {audio::Group::Count, audio::Group::Music, audio::Group::Effects, audio::Group::Voice};

float musicGain(const Context& ctx, const Context::MusicTrack& t) {
    const float k = t.seconds <= 0.0f ? 1.0f
                                      : std::clamp(static_cast<float>((ctx.realTime - t.start) / t.seconds), 0.0f, 1.0f);
    return (t.from + (t.to - t.from) * k) * ctx.musicVolume;
}
} // namespace

void applyVolumes(Context& ctx) {
    if (!ctx.audio) return;
    for (int i = 1; i < 4; ++i) ctx.audio->setGroupVolume(kGroupOf[i], ctx.volumes[i] * ctx.volumes[0]);
}

void updateMusic(Context& ctx) {
    if (ctx.audio && ctx.music.voice) ctx.audio->setVolume({ctx.music.voice}, musicGain(ctx, ctx.music));
    std::erase_if(ctx.musicLeaving, [&ctx](const Context::MusicTrack& t) {
        const bool done = t.seconds <= 0.0f || ctx.realTime - t.start >= t.seconds;
        if (ctx.audio && t.voice) {
            if (done) ctx.audio->stop({t.voice});
            else ctx.audio->setVolume({t.voice}, musicGain(ctx, t));
        }
        return done;
    });
}

void audio_play_in(Context& ctx, std::string_view group, std::string_view path, float volume, float pitch) {
    const auto i = volumeIndex(ctx, "play_in", group);
    if (!i) return;
    if (*i == 0) return ctx.fail("audio.play_in: a sound plays in music, effects or voice, not master");
    if (ctx.audio) ctx.audio->play(path, {.volume = volume, .pitch = pitch, .group = kGroupOf[*i]});
}

void audio_set_volume(Context& ctx, std::string_view group, float volume) {
    if (!finite(ctx, "audio.set_volume", {volume})) return;
    const auto i = volumeIndex(ctx, "set_volume", group);
    if (!i) return;
    ctx.volumes[*i] = std::clamp(volume, 0.0f, 1.0f);
    applyVolumes(ctx);
}

float audio_volume(Context& ctx, std::string_view group) {
    const auto i = volumeIndex(ctx, "volume", group);
    return i ? ctx.volumes[*i] : 0.0f;
}

namespace {
// The current track starts fading out from where it is.
void musicLeave(Context& ctx, float fade) {
    if (ctx.music.path.empty()) return;
    Context::MusicTrack leaving = ctx.music;
    leaving.from = musicGain(ctx, ctx.music) / std::max(ctx.musicVolume, 1e-6f);
    leaving.to = 0.0f;
    leaving.start = ctx.realTime;
    leaving.seconds = std::max(0.0f, fade);
    ctx.musicLeaving.push_back(leaving);
    ctx.music = {};
}
} // namespace

void music_play(Context& ctx, std::string_view path, float fade) {
    if (!finite(ctx, "music.play", {fade})) return;
    if (path.empty()) return ctx.fail("music.play: no track (use music.stop to stop the music)");
    if (path == ctx.music.path) return; // already playing: it carries on
    musicLeave(ctx, fade);
    Context::MusicTrack t;
    t.path = path;
    t.from = fade > 0.0f ? 0.0f : 1.0f;
    t.to = 1.0f;
    t.start = ctx.realTime;
    t.seconds = std::max(0.0f, fade);
    if (ctx.audio) t.voice = ctx.audio->play(path, {.volume = musicGain(ctx, t), .loop = true, .group = audio::Group::Music}).id;
    ctx.music = std::move(t);
    updateMusic(ctx);
}

void music_stop(Context& ctx, float fade) {
    if (!finite(ctx, "music.stop", {fade})) return;
    musicLeave(ctx, fade);
    updateMusic(ctx);
}

std::string music_current(Context& ctx) { return ctx.music.path; }
bool music_playing(Context& ctx) { return !ctx.music.path.empty(); }

void music_set_volume(Context& ctx, float volume) {
    if (!finite(ctx, "music.set_volume", {volume})) return;
    ctx.musicVolume = std::clamp(volume, 0.0f, 1.0f);
    updateMusic(ctx);
}

float music_volume(Context& ctx) { return ctx.musicVolume; }

// --- display and text (M3-G step 19, D-191) -------------------------------------------------------------------

void display_set_fullscreen(Context& ctx, bool on) {
    ctx.display.fullscreen = on;
    ++ctx.displayVersion;
}
bool display_fullscreen(Context& ctx) { return ctx.display.fullscreen; }

void display_set_resolution(Context& ctx, i32 width, i32 height) {
    if (width < 320 || height < 200 || width > 16384 || height > 16384)
        return ctx.fail(std::format("display.set_resolution: {} x {} isn't a window size (320 x 200 to 16384)", width, height));
    ctx.display.width = width;
    ctx.display.height = height;
    ++ctx.displayVersion;
}
math::vec2 display_resolution(Context& ctx) {
    return {static_cast<float>(ctx.display.width), static_cast<float>(ctx.display.height)};
}

void display_set_vsync(Context& ctx, bool on) {
    ctx.display.vsync = on;
    ++ctx.displayVersion;
}
bool display_vsync(Context& ctx) { return ctx.display.vsync; }

void display_set_frame_rate_cap(Context& ctx, float fps) {
    if (!finite(ctx, "display.set_frame_rate_cap", {fps})) return;
    if (fps < 0.0f) return ctx.fail("display.set_frame_rate_cap: 0 (none) or more frames a second");
    ctx.display.frameRateCap = fps;
    ++ctx.displayVersion;
}
float display_frame_rate_cap(Context& ctx) { return ctx.display.frameRateCap; }

std::string text_get(Context&, std::string_view key) { return scene::strings().get(key); }
bool text_has(Context&, std::string_view key) { return scene::strings().has(key); }

void text_set_language(Context& ctx, std::string_view code) {
    if (!scene::strings().setLanguage(code))
        ctx.fail(std::format("text.set_language: there are no strings for '{}' (Localization/{}.strings)", code, code));
}

std::string text_language(Context&) { return scene::strings().language(); }
std::string text_number(Context& ctx, double value, i32 decimals) {
    if (decimals < 0 || decimals > 9) {
        ctx.fail(std::format("text.number: decimals must be 0 to 9 (got {})", decimals));
        return {};
    }
    if (std::isnan(value)) return "not a number";
    if (std::isinf(value)) return value > 0.0 ? "infinite" : "-infinite";
    std::string s = std::format("{:.{}f}", value, decimals);
    if (s.find('.') != std::string::npos) {
        s.erase(s.find_last_not_of('0') + 1);
        if (s.back() == '.') s.pop_back();
    }
    return s == "-0" ? "0" : s;
}
std::string text_vector(Context& ctx, math::vec3 value, i32 decimals) {
    const auto part = [&](float v) { return text_number(ctx, static_cast<double>(v), decimals); };
    const std::string x = part(value.x), y = part(value.y), z = part(value.z);
    return ctx.failed() ? std::string() : std::format("({}, {}, {})", x, y, z);
}

i32 text_language_count(Context&) { return static_cast<i32>(scene::strings().languages().size()); }

std::string text_language_at(Context& ctx, i32 index) {
    const std::vector<std::string> all = scene::strings().languages();
    if (index < 1 || static_cast<usize>(index) > all.size()) {
        ctx.fail(std::format("text.language_at: there are {} languages, not {}", all.size(), index));
        return {};
    }
    return all[static_cast<usize>(index - 1)];
}

// --- accessibility and captions (TODO 6.9, D-382) -------------------------------------------------------------

namespace {
void setScale(Context& ctx, const char* what, float scale, float& to) {
    using A = scene::Accessibility;
    if (!finite(ctx, what, {scale})) return;
    if (scale < A::kSmallest || scale > A::kLargest) return ctx.fail(std::format("{}: {} isn't from {} to {}", what, scale, A::kSmallest, A::kLargest));
    to = scale;
}
} // namespace

void accessibility_set_text_scale(Context& ctx, float scale) { setScale(ctx, "accessibility.set_text_scale", scale, scene::accessibility().textScale); }
float accessibility_text_scale(Context&) { return scene::accessibility().textScale; }
void accessibility_set_ui_scale(Context& ctx, float scale) { setScale(ctx, "accessibility.set_ui_scale", scale, scene::accessibility().uiScale); }
float accessibility_ui_scale(Context&) { return scene::accessibility().uiScale; }

void accessibility_set_color_filter(Context& ctx, std::string_view kind, float amount) {
    if (!finite(ctx, "accessibility.set_color_filter", {amount})) return;
    const auto vision = scene::colorVisionFromName(kind);
    if (!vision) return ctx.fail(std::format("accessibility.set_color_filter: there's no '{}' (none, protanopia, deuteranopia or tritanopia)", kind));
    scene::accessibility().vision = *vision;
    scene::accessibility().visionAmount = std::clamp(amount, 0.0f, 1.0f);
}
std::string accessibility_color_filter(Context&) { return std::string(scene::nameOf(scene::accessibility().vision)); }

void accessibility_set_reduce_motion(Context&, bool on) { scene::accessibility().reduceMotion = on; }
bool accessibility_reduce_motion(Context&) { return scene::accessibility().reduceMotion; }

void captions_set_enabled(Context&, bool on) { scene::accessibility().captions = on; }
bool captions_enabled(Context&) { return scene::accessibility().captions; }
void captions_show(Context& ctx, std::string_view text, float seconds, std::string_view speaker) {
    if (!finite(ctx, "captions.show", {seconds})) return;
    scene::accessibility().caption(text, seconds, speaker);
}
void captions_clear(Context&) { scene::accessibility().shown.clear(); }
void captions_set_background(Context& ctx, float amount) {
    if (finite(ctx, "captions.set_background", {amount})) scene::accessibility().captionBackground = std::clamp(amount, 0.0f, 1.0f);
}
std::string captions_current(Context&) {
    std::string out;
    for (const scene::Caption& c : scene::accessibility().shown) {
        if (!out.empty()) out += '\n';
        if (!c.speaker.empty()) out += c.speaker + ": ";
        out += c.text;
    }
    return out;
}

// --- senses (TODO 7.3, D-410) -------------------------------------------------------------------------------

namespace {
bool canSense(Context& ctx, EntityId e, const char* what) {
    if (!alive(ctx, e)) return false;
    if (!ctx.scene->has<scene::SensesComponent>(e)) return ctx.fail(std::format("{}: '{}' has no Senses", what, ctx.scene->name(e))), false;
    if (!ctx.senses) return ctx.fail(std::format("{}: no game is running", what)), false;
    return true;
}
} // namespace

std::optional<EntityId> senses_target(Context& ctx, EntityId e) {
    const auto* k = canSense(ctx, e, "senses.target") ? ctx.senses->first(e, true) : nullptr;
    return k ? std::optional(k->who) : std::nullopt;
}
bool senses_sees(Context& ctx, EntityId e, std::optional<EntityId> who) {
    if (!canSense(ctx, e, "senses.sees")) return false;
    const auto* k = who ? ctx.senses->of(e, *who) : ctx.senses->first(e, false);
    return k && k->seen;
}
float senses_sure(Context& ctx, EntityId e, std::optional<EntityId> who) {
    if (!canSense(ctx, e, "senses.sure")) return 0.0f;
    const auto* k = who ? ctx.senses->of(e, *who) : ctx.senses->first(e, false);
    return !k ? 0.0f : k->noticed ? 1.0f : k->sure;
}
std::optional<math::vec3> senses_place(Context& ctx, EntityId e) {
    const auto* k = canSense(ctx, e, "senses.place") ? ctx.senses->clue(e) : nullptr;
    return k ? std::optional(k->place) : std::nullopt;
}
std::string senses_how(Context& ctx, EntityId e) {
    const auto* k = canSense(ctx, e, "senses.how") ? ctx.senses->clue(e) : nullptr;
    constexpr const char* names[] = {"", "seen", "heard", "hurt"};
    return names[k ? static_cast<usize>(k->how) : 0];
}
float senses_since(Context& ctx, EntityId e) {
    const auto* k = canSense(ctx, e, "senses.since") ? ctx.senses->clue(e) : nullptr;
    return k ? k->since : 0.0f;
}
void senses_noise(Context& ctx, math::vec3 at, float radius, std::optional<EntityId> who) {
    if (!finite(ctx, "senses.noise", at)) return;
    if (!std::isfinite(radius) || radius < 0.0f) return ctx.fail("senses.noise: the radius is 0 or more");
    if (ctx.senses) ctx.senses->noise(*ctx.scene, at, radius, who && ctx.scene->exists(*who) ? *who : kNoEntity);
}
void senses_hurt(Context& ctx, EntityId e, std::optional<EntityId> by, std::optional<math::vec3> from) {
    if (from && !finite(ctx, "senses.hurt", *from)) return;
    if (canSense(ctx, e, "senses.hurt")) ctx.senses->hurt(*ctx.scene, e, by && ctx.scene->exists(*by) ? *by : kNoEntity, from);
}
void senses_forget(Context& ctx, EntityId e) {
    if (canSense(ctx, e, "senses.forget")) ctx.senses->forget(e);
}

// --- mods (TODO 7.2 e, D-408) --------------------------------------------------------------------------------

namespace {
const assets::Mod* modOf(const Context& ctx, std::string_view id) {
    if (!ctx.mods) return nullptr;
    const auto it = std::ranges::find_if(ctx.mods->all(), [&](const assets::Mod& m) { return m.package.id == id; });
    return it == ctx.mods->all().end() ? nullptr : &*it;
}
} // namespace

i32 mods_count(Context& ctx) { return ctx.mods ? static_cast<i32>(ctx.mods->all().size()) : 0; }
std::string mods_id(Context& ctx, i32 index) { return index >= 1 && index <= mods_count(ctx) ? ctx.mods->all()[static_cast<usize>(index - 1)].package.id : std::string(); }
std::string mods_name(Context& ctx, std::string_view id) {
    const assets::Mod* m = modOf(ctx, id);
    return m ? m->package.name : std::string();
}
std::string mods_version(Context& ctx, std::string_view id) {
    const assets::Mod* m = modOf(ctx, id);
    return m ? m->package.version : std::string();
}
std::string mods_description(Context& ctx, std::string_view id) {
    const assets::Mod* m = modOf(ctx, id);
    return m ? m->package.description : std::string();
}
std::string mods_author(Context& ctx, std::string_view id) {
    const assets::Mod* m = modOf(ctx, id);
    return m ? m->package.author : std::string();
}
bool mods_used(Context& ctx, std::string_view id) {
    const assets::Mod* m = modOf(ctx, id);
    return m && m->used;
}
std::string mods_problem(Context& ctx, std::string_view id) {
    const assets::Mod* m = modOf(ctx, id);
    return m ? m->problem : std::string();
}
bool mods_enabled(Context& ctx, std::string_view id) {
    const assets::Mod* m = modOf(ctx, id);
    return m && m->enabled;
}
void mods_set_enabled(Context& ctx, std::string_view id, bool on) {
    if (!ctx.mods || !ctx.mods->setEnabled(id, on)) ctx.fail(std::format("mods.set_enabled: there's no mod '{}'", id));
}
std::string mods_folder(Context& ctx) {
    if (!ctx.mods) return {};
    const std::u8string s = ctx.mods->folder().u8string();
    return {s.begin(), s.end()};
}

// --- analytics (TODO 6.9, D-383) -----------------------------------------------------------------------------

bool analytics_should_ask(Context& ctx) { return ctx.analytics && ctx.analytics->available() && ctx.analytics->consent() == Analytics::Consent::Unknown; }
void analytics_set_consent(Context& ctx, bool yes) {
    if (ctx.analytics) ctx.analytics->setConsent(yes);
}
std::string analytics_consent(Context& ctx) {
    const auto c = ctx.analytics ? ctx.analytics->consent() : Analytics::Consent::Unknown;
    return c == Analytics::Consent::Yes ? "yes" : c == Analytics::Consent::No ? "no" : "unknown";
}
void analytics_event(Context& ctx, std::string_view name, std::string_view label, float value) {
    std::string error;
    if (ctx.analytics && !ctx.analytics->event(name, label, static_cast<double>(value), error)) ctx.fail("analytics.event: " + error);
}

// --- draw (M3-G step 14, D-186) ------------------------------------------------------------------------------

namespace {
// An sRGB color (0 to 1) as the renderer's linear one; white without.
math::vec4 debugColor(std::optional<math::vec3> c) {
    if (!c) return {1.0f, 1.0f, 1.0f, 1.0f};
    const auto linear = [](float v) {
        v = std::clamp(v, 0.0f, 1.0f);
        return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f);
    };
    return {linear(c->x), linear(c->y), linear(c->z), 1.0f};
}
// Whether to draw: debug drawing is on, and the numbers are numbers.
bool drawing(Context& ctx, const char* what, std::optional<math::vec3> color, float seconds) {
    if (!finite(ctx, what, {seconds}) || (color && !finite(ctx, what, *color))) return false;
    return ctx.debug && ctx.debugDrawing;
}
double until(const Context& ctx, float seconds) { return ctx.realTime + std::max(0.0f, seconds); }
} // namespace

void draw_line(Context& ctx, math::vec3 from, math::vec3 to, std::optional<math::vec3> color, float seconds, bool on_top) {
    if (!finite(ctx, "draw.line", from) || !finite(ctx, "draw.line", to) || !drawing(ctx, "draw.line", color, seconds)) return;
    ctx.debug->line(from, to, debugColor(color), until(ctx, seconds), on_top);
}

void draw_box(Context& ctx, math::vec3 center, math::vec2 size, std::optional<math::vec3> color, float seconds, float angle) {
    if (!finite(ctx, "draw.box", center) || !finite(ctx, "draw.box", {size.x, size.y, angle}) ||
        !drawing(ctx, "draw.box", color, seconds))
        return;
    ctx.debug->box(center, size, angle, debugColor(color), until(ctx, seconds));
}

void draw_circle(Context& ctx, math::vec3 center, float radius, std::optional<math::vec3> color, float seconds) {
    if (!finite(ctx, "draw.circle", center) || !finite(ctx, "draw.circle", {radius}) ||
        !drawing(ctx, "draw.circle", color, seconds))
        return;
    ctx.debug->circle(center, std::abs(radius), debugColor(color), until(ctx, seconds));
}

void draw_cube(Context& ctx, math::vec3 center, math::vec3 size, std::optional<math::vec3> color, float seconds,
               std::optional<math::vec3> rotation, bool on_top) {
    const math::vec3 turn = rotation.value_or(math::vec3{});
    if (!finite(ctx, "draw.cube", center) || !finite(ctx, "draw.cube", size) || !finite(ctx, "draw.cube", turn) ||
        !drawing(ctx, "draw.cube", color, seconds))
        return;
    ctx.debug->cube(center, size, math::quat::fromEuler({math::radians(turn.x), math::radians(turn.y), math::radians(turn.z)}), debugColor(color),
                    until(ctx, seconds), on_top);
}

void draw_sphere(Context& ctx, math::vec3 center, float radius, std::optional<math::vec3> color, float seconds, bool on_top) {
    if (!finite(ctx, "draw.sphere", center) || !finite(ctx, "draw.sphere", {radius}) || !drawing(ctx, "draw.sphere", color, seconds)) return;
    ctx.debug->sphere(center, std::abs(radius), debugColor(color), until(ctx, seconds), on_top);
}

void draw_text(Context& ctx, math::vec3 at, std::string_view text, std::optional<math::vec3> color, float seconds) {
    if (!finite(ctx, "draw.text", at) || !drawing(ctx, "draw.text", color, seconds)) return;
    ctx.debug->text(at, std::string(text), debugColor(color), until(ctx, seconds));
}

void draw_clear(Context& ctx) {
    if (ctx.debug) ctx.debug->clear();
}

bool draw_enabled(Context& ctx) { return ctx.debug && ctx.debugDrawing; }
i32 draw_count(Context& ctx) { return ctx.debug ? static_cast<i32>(ctx.debug->count()) : 0; }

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
