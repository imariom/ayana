#include "ayana/scene/SceneDelta.h"

#include "ayana/reflect/Registry.h"

#include <algorithm>
#include <new>
#include <unordered_map>
#include <unordered_set>

namespace ayana::scene {

using reflect::TypeInfo;

// ---- ComponentValue ----

namespace {
void* allocate(const TypeInfo& t) { return ::operator new(t.size, std::align_val_t{t.align}); }
} // namespace

ComponentValue::ComponentValue(const TypeInfo& type, const void* source) : m_type(&type), m_data(allocate(type)) {
    type.construct(m_data);
    type.copy(m_data, source);
}

ComponentValue::~ComponentValue() { release(); }

void ComponentValue::release() {
    if (!m_data) return;
    m_type->destruct(m_data);
    ::operator delete(m_data, std::align_val_t{m_type->align});
    m_data = nullptr;
}

ComponentValue::ComponentValue(const ComponentValue& other) : ComponentValue(*other.m_type, other.m_data) {}

ComponentValue& ComponentValue::operator=(const ComponentValue& other) {
    if (this != &other) {
        ComponentValue copy(other);
        *this = std::move(copy);
    }
    return *this;
}

ComponentValue::ComponentValue(ComponentValue&& other) noexcept : m_type(other.m_type), m_data(other.m_data) {
    other.m_data = nullptr;
}

ComponentValue& ComponentValue::operator=(ComponentValue&& other) noexcept {
    if (this != &other) {
        release();
        m_type = other.m_type;
        m_data = other.m_data;
        other.m_data = nullptr;
    }
    return *this;
}

// ---- Capture / compare ----

namespace {

// The components undo tracks: every reflected one except the Scene-managed Hierarchy.
const std::vector<const TypeInfo*>& trackedComponents() {
    static const std::vector<const TypeInfo*> types = [] {
        registerReflection();
        std::vector<const TypeInfo*> out;
        for (const TypeInfo* t : reflect::registry().components())
            if (t->id != reflect::typeId<Hierarchy>()) out.push_back(t);
        return out;
    }();
    return types;
}

ecs::World& mutableWorld(const Scene& s) { return const_cast<ecs::World&>(s.world()); } // ComponentOps::get isn't const

Guid nextSiblingOf(const Scene& s, EntityId id) {
    const std::vector<EntityId>& sibs = s.children(s.parent(id));
    const auto it = std::find(sibs.begin(), sibs.end(), id);
    return it != sibs.end() && it + 1 != sibs.end() ? s.guid(*(it + 1)) : Guid{};
}

// Same components with the same values, same parent, same next sibling.
bool sameEntity(const Scene& a, EntityId ea, const Scene& b, EntityId eb) {
    if (a.guid(a.parent(ea)) != b.guid(b.parent(eb))) return false;
    if (nextSiblingOf(a, ea) != nextSiblingOf(b, eb)) return false;
    for (const TypeInfo* t : trackedComponents()) {
        const void* ca = t->component->get(mutableWorld(a), ea);
        const void* cb = t->component->get(mutableWorld(b), eb);
        if (!ca != !cb) return false;
        if (ca && !sameComponentValues(*t, ca, cb)) return false;
    }
    return true;
}

} // namespace

bool sameComponentValues(const TypeInfo& t, const void* a, const void* b) {
    if (t.equal) return t.equal(a, b);
    for (const reflect::FieldInfo& f : t.fields)
        if (!f.attributes.flag("Transient") && !reflect::valuesEqual(*f.type, f.get(a), f.get(b))) return false;
    return true;
}

EntityState captureEntity(const Scene& scene, const Guid& guid) {
    EntityState s;
    s.guid = guid;
    const EntityId id = scene.find(guid);
    if (id == kNoEntity) return s;
    s.exists = true;
    s.parent = scene.guid(scene.parent(id)); // null Guid for roots
    s.nextSibling = nextSiblingOf(scene, id);
    for (const TypeInfo* t : trackedComponents())
        if (const void* c = t->component->get(mutableWorld(scene), id)) s.components.emplace_back(*t, c);
    return s;
}

bool entityMatches(const Scene& scene, EntityId id, const EntityState& state) {
    if (!state.exists || scene.guid(scene.parent(id)) != state.parent || nextSiblingOf(scene, id) != state.nextSibling) return false;
    usize seen = 0;
    for (const TypeInfo* t : trackedComponents()) {
        const void* live = t->component->get(mutableWorld(scene), id);
        const auto kept = std::ranges::find_if(state.components, [t](const ComponentValue& v) { return &v.type() == t; });
        if (!live != (kept == state.components.end())) return false;
        if (!live) continue;
        ++seen;
        if (!sameComponentValues(*t, live, kept->data())) return false;
    }
    return seen == state.components.size();
}

SceneDelta diffScenes(const Scene& before, const Scene& after) {
    SceneDelta d;
    const std::vector<EntityId> oldOrder = before.all();
    const std::vector<EntityId> newOrder = after.all();
    auto record = [&](const Guid& g, usize oldIndex, usize newIndex) {
        d.before.push_back(captureEntity(before, g));
        d.before.back().order = oldIndex;
        d.after.push_back(captureEntity(after, g));
        d.after.back().order = newIndex;
    };
    std::unordered_map<Guid, usize> newIndex;
    for (usize i = 0; i < newOrder.size(); ++i) newIndex.emplace(after.guid(newOrder[i]), i);
    for (usize i = 0; i < oldOrder.size(); ++i) {
        const Guid g = before.guid(oldOrder[i]);
        const auto it = newIndex.find(g);
        if (it == newIndex.end()) record(g, i, 0); // deleted
        else if (!sameEntity(before, oldOrder[i], after, newOrder[it->second])) record(g, i, it->second);
    }
    for (usize i = 0; i < newOrder.size(); ++i) {
        const Guid g = after.guid(newOrder[i]);
        if (before.find(g) == kNoEntity) record(g, 0, i); // created
    }
    return d;
}

void applyStates(Scene& scene, const std::vector<EntityState>& states) {
    ecs::World& world = scene.world();
    // 1. Create the entities that should exist but don't (at the root for now).
    for (const EntityState& s : states)
        if (s.exists && scene.find(s.guid) == kNoEntity) scene.create("", kNoEntity, s.guid);
    // 2. Components: exactly the captured set, with the captured values.
    for (const EntityState& s : states) {
        if (!s.exists) continue;
        const EntityId id = scene.find(s.guid);
        for (const TypeInfo* t : trackedComponents()) {
            const auto it = std::find_if(s.components.begin(), s.components.end(),
                                         [&](const ComponentValue& v) { return &v.type() == t; });
            void* current = t->component->get(world, id);
            if (it == s.components.end()) {
                if (current && t->id != reflect::typeId<EntityInfo>() && t->id != reflect::typeId<Transform>())
                    t->component->remove(world, id);
                continue;
            }
            if (!current) current = t->component->add(world, id);
            t->copy(current, it->data());
        }
    }
    // 3. Parents and sibling order. Later entities (in display order) first, so each one's next
    //    sibling is already in place when it's inserted before it.
    std::vector<const EntityState*> placed;
    for (const EntityState& s : states)
        if (s.exists) placed.push_back(&s);
    std::sort(placed.begin(), placed.end(), [](const EntityState* a, const EntityState* b) { return a->order > b->order; });
    // Detach first, so parents and children that swap places can't form a cycle midway.
    for (const EntityState* s : placed) scene.setParent(scene.find(s->guid), kNoEntity, kNoEntity, false);
    for (const EntityState* s : placed) {
        const EntityId id = scene.find(s->guid);
        const EntityId parent = s->parent ? scene.find(s->parent) : kNoEntity;
        EntityId before = s->nextSibling ? scene.find(s->nextSibling) : kNoEntity;
        if (before == id) before = kNoEntity;
        scene.setParent(id, parent, before, false); // `before` not under `parent`: appended last
    }
    // 4. Delete the entities that shouldn't exist (their kept children were re-parented in 3).
    for (const EntityState& s : states)
        if (!s.exists) scene.destroy(scene.find(s.guid));
}

} // namespace ayana::scene
