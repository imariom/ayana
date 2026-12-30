#include "ayana/scripting/Api.h"

#include "ayana/scene/Behavior.h"
#include "ayana/scene/Components.h"

#include <cmath>
#include <format>
#include <utility>

// ai.* and what a behavior tree asks of the game (D-411).

namespace ayana::scripting::api {

namespace {

using Kind = CallbackValue::Kind;
using scene::BehaviorValue;

scene::BehaviorSystem* trees(Context& ctx, EntityId e, const char* what) {
    if (!ctx.behaviors) ctx.fail(std::format("{}: no game is running", what));
    else if (!ctx.scene->exists(e)) ctx.fail(std::format("{}: the object doesn't exist anymore", what));
    else return ctx.behaviors;
    return nullptr;
}
bool told(Context& ctx, const char* what, const std::string& problem) {
    if (!problem.empty()) ctx.fail(std::format("{}: {}", what, problem));
    return problem.empty();
}

// Where one walks when the step doesn't say: the scene's Navigation Mesh, else its Tilemap, one with walls first.
EntityId groundOf(scene::Scene& s) {
    EntityId mesh = scene::kNoEntity, walls = scene::kNoEntity, any = scene::kNoEntity;
    s.world().view<scene::NavigationMesh>().each([&](EntityId e, const scene::NavigationMesh&) {
        if (mesh == scene::kNoEntity && s.isActiveInHierarchy(e)) mesh = e;
    });
    if (mesh != scene::kNoEntity) return mesh;
    s.world().view<scene::Tilemap>().each([&](EntityId e, const scene::Tilemap& t) {
        if (!s.isActiveInHierarchy(e)) return;
        if (any == scene::kNoEntity) any = e;
        for (const scene::TileLayer& l : t.layers)
            if (l.collision && walls == scene::kNoEntity) walls = e;
    });
    return walls != scene::kNoEntity ? walls : any;
}

class Trees final : public scene::BehaviorHost {
public:
    explicit Trees(Context& ctx) : c(ctx) {}
    bool walk(EntityId e, std::string_view map, math::vec3 to, float speed, std::string& problem) override {
        EntityId ground = scene::kNoEntity;
        if (map.empty()) ground = groundOf(*c.scene);
        else if (const auto found = scene_find(c, map)) ground = *found;
        if (ground == scene::kNoEntity) {
            problem = map.empty() ? "there's nothing to walk on: add a Navigation Mesh, or a Tilemap in 2D" : std::format("there's no object '{}' to walk on", map);
            return false;
        }
        const bool goes = entity_walk_to(c, e, ground, to, speed);
        problem = c.takeError();
        return goes;
    }
    bool walking(EntityId e) override { return entity_walking(c, e); }
    void stopWalking(EntityId e) override { entity_stop_walking(c, e); }
    void play(EntityId e, std::string_view clip, float fade, std::string& problem) override {
        const auto* solid = c.scene->get<scene::Animator3D>(e);
        if (solid && solid->animator.empty()) entity_play_clip(c, e, clip, fade);
        else entity_play_anim(c, e, clip);
        problem = c.takeError();
    }
    void emit(EntityId e, std::string_view event) override {
        CallbackValue who;
        who.kind = Kind::Entity;
        who.entity = e;
        c.host->emit(event, who);
    }
    bool call(EntityId e, std::string_view method) override { return c.host->callMethod(e, method); }
    void moved(EntityId e) override { syncBody(c, e); }
    bool runs(EntityId e) override {
        const bool mine = net_mine(c, e);
        return c.takeError().empty() && mine;
    }

private:
    Context& c;
};

} // namespace

void runBehaviors(Context& ctx, float dt) {
    if (!ctx.behaviors || !ctx.host) return;
    Trees host(ctx);
    ctx.behaviors->update(*ctx.scene, dt, host);
}

void ai_put(Context& ctx, i64 entity, std::string_view name, i32 kind, double number, math::vec3 vector, i64 value_entity, std::string_view text) {
    const EntityId e = EntityId::fromBits(static_cast<u64>(entity));
    scene::BehaviorSystem* all = trees(ctx, e, "ai.set");
    if (!all) return;
    BehaviorValue v;
    switch (static_cast<Kind>(kind)) {
    case Kind::Nil: break;
    case Kind::Bool: v = number != 0.0; break;
    case Kind::Number:
        if (!std::isfinite(number)) return ctx.fail(std::format("ai.set: '{}' isn't a number", name));
        v = number;
        break;
    case Kind::String: v = std::string(text); break;
    case Kind::Vector:
        if (!std::isfinite(vector.x) || !std::isfinite(vector.y) || !std::isfinite(vector.z)) return ctx.fail(std::format("ai.set: '{}' isn't a place", name));
        v = vector;
        break;
    case Kind::Entity: v = EntityId::fromBits(static_cast<u64>(value_entity)); break;
    default: return ctx.fail("ai.set: unknown kind of value");
    }
    std::string problem;
    all->set(*ctx.scene, e, name, std::move(v), problem);
    told(ctx, "ai.set", problem);
}

i32 ai_take(Context& ctx, i64 entity, std::string_view name) {
    ctx.taken = {};
    const EntityId e = EntityId::fromBits(static_cast<u64>(entity));
    scene::BehaviorSystem* all = trees(ctx, e, "ai.get");
    if (!all) return 0;
    std::string problem;
    const std::optional<BehaviorValue> v = all->get(*ctx.scene, e, name, problem);
    if (!told(ctx, "ai.get", problem) || !v) return 0;
    if (const bool* b = std::get_if<bool>(&*v)) ctx.taken.kind = Kind::Bool, ctx.taken.number = *b ? 1.0 : 0.0;
    else if (const double* d = std::get_if<double>(&*v)) ctx.taken.kind = Kind::Number, ctx.taken.number = *d;
    else if (const std::string* s = std::get_if<std::string>(&*v)) ctx.taken.kind = Kind::String, ctx.taken.text = *s;
    else if (const math::vec3* p = std::get_if<math::vec3>(&*v)) ctx.taken.kind = Kind::Vector, ctx.taken.vector = *p;
    else if (const EntityId* o = std::get_if<EntityId>(&*v); o && ctx.scene->exists(*o)) ctx.taken.kind = Kind::Entity, ctx.taken.entity = *o;
    return static_cast<i32>(ctx.taken.kind);
}
i64 ai_taken_entity(Context& ctx) { return static_cast<i64>(ctx.taken.entity.bits()); }

std::string ai_step(Context& ctx, EntityId e) {
    const scene::BehaviorSystem* all = trees(ctx, e, "ai.step");
    return all ? all->step(e) : std::string();
}
bool ai_finish(Context& ctx, EntityId e, bool done) {
    scene::BehaviorSystem* all = trees(ctx, e, "ai.finish");
    return all && all->finish(e, done);
}
void ai_restart(Context& ctx, EntityId e) {
    std::string problem;
    if (scene::BehaviorSystem* all = trees(ctx, e, "ai.restart")) all->restart(*ctx.scene, e, problem);
    told(ctx, "ai.restart", problem);
}
void ai_stop(Context& ctx, EntityId e) {
    std::string problem;
    if (scene::BehaviorSystem* all = trees(ctx, e, "ai.stop")) all->stop(*ctx.scene, e, problem);
    told(ctx, "ai.stop", problem);
}

void flow_at(Context& ctx, i64 entity, std::string_view graph, i32 node) {
    if (ctx.flow) ctx.flow->at(EntityId::fromBits(static_cast<u64>(entity)), graph, node);
}
void flow_value(Context& ctx, i64 entity, std::string_view graph, i32 node, std::string_view output, i32 kind, double number, math::vec3 vector, i64 value_entity,
                std::string_view text) {
    if (!ctx.flow || kind < 0 || kind > static_cast<i32>(Kind::Entity)) return;
    CallbackValue v;
    v.kind = static_cast<Kind>(kind);
    v.number = number;
    v.vector = vector;
    v.entity = EntityId::fromBits(static_cast<u64>(value_entity));
    v.text = std::string(text);
    ctx.flow->value(EntityId::fromBits(static_cast<u64>(entity)), graph, node, output, std::move(v));
}

} // namespace ayana::scripting::api
