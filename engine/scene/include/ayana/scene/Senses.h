#pragma once

// Who notices whom (TODO 7.3, D-410): the Senses component sees, hears and feels harm, and remembers it. Scripts and behavior trees ask.

#include "ayana/math/Math.h"
#include "ayana/scene/Components.h"
#include "ayana/scene/Scene.h"

#include <optional>
#include <unordered_map>
#include <vector>

namespace ayana::scene {

class Physics3D;
class PhysicsSystem2D;

enum class Sense : u8 { None, Seen, Heard, Hurt };

// Where a Senses component looks from, and which way, in the world.
struct Gaze {
    math::vec3 eyes{}, ahead{}, up{};
};
Gaze gazeOf(const Scene& scene, EntityId e, const SensesComponent& senses);
// What others look at: the middle of its collider, or its Noticeable's.
math::vec3 middleOf(const Scene& scene, EntityId e);

class SenseSystem {
public:
    void setPhysics(const PhysicsSystem2D* flat, const Physics3D* solid) { m_flat = flat, m_solid = solid; } // walls; null: there are none
    void reset() { m_minds.clear(); }

    // What one knows of another.
    struct Known {
        EntityId who = kNoEntity; // kNoEntity: a sound of nobody's
        float sure = 0.0f;        // 0 to 1: at 1 it's noticed
        bool noticed = false, seen = false; // seen: now
        Sense how = Sense::None;  // what told of it last
        math::vec3 place{};       // where that was
        float since = 0.0f;       // seconds ago
    };
    struct Event {
        EntityId entity = kNoEntity; // the one with the senses
        bool noticed = false;        // else it lost sight of them for too long
    };
    std::vector<Event> update(const Scene& scene, float dt); // each frame, before scripts

    // A sound of `who`, or nobody's, heard this far.
    void noise(const Scene& scene, math::vec3 at, float radius, EntityId who);
    void hurt(const Scene& scene, EntityId victim, EntityId by, std::optional<math::vec3> from);
    void forget(EntityId e) { m_minds.erase(e); }

    const Known* of(EntityId e, EntityId who) const;
    // The one it's most aware of: noticed before not yet, seen before remembered, and then the nearest in time.
    const Known* first(EntityId e, bool noticed) const;
    // What it could look into: the newest thing it saw, heard or felt.
    const Known* clue(EntityId e) const;

private:
    struct Mind {
        std::vector<Known> known;
        bool told = false; // that it noticed someone
    };
    bool blocked(const Scene& scene, bool flat, math::vec3 from, math::vec3 to, EntityId self, EntityId who) const;
    Known& meet(EntityId e, EntityId who);

    const PhysicsSystem2D* m_flat = nullptr;
    const Physics3D* m_solid = nullptr;
    std::unordered_map<EntityId, Mind> m_minds;
};

} // namespace ayana::scene
