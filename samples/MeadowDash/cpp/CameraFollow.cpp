// CameraFollow.cpp: follows the hero smoothly, and keeps between the level's left edge and the door. The same as
// CameraFollow.lua and CameraFollow.cs.
#include "GameState.h"

#include <algorithm>
#include <optional>

using namespace ayana::module;

struct CameraFollow : Behaviour {
    std::optional<Entity> target;
    float rightEdge = 1000;

    void onStart() override {
        target = scene::find_tag("Player");
        if (const auto door = scene::find("Door")) rightEdge = door->position().x + 3;
        if (target) {
            const Vec3 t = target->position();
            entity.set_position({t.x, t.y + 1.5f, entity.position().z});
        }
    }

    void onLateUpdate(float dt) override {
        if (!target || !target->exists()) return;
        const Vec2 view = game::view_size();
        const float halfX = view.x / 2, halfY = view.y / 2;
        const Vec3 p = entity.position(), t = target->position();
        float x = p.x + (t.x - p.x) * std::min(1.0f, dt * 6);
        float y = p.y + (t.y + 1.5f - p.y) * std::min(1.0f, dt * 3);
        x = std::clamp(x, halfX, std::max(halfX, rightEdge - halfX));
        y = std::max(y, -4 + halfY);
        entity.set_position({x, y, p.z});
    }
};
AYANA_BEHAVIOUR(CameraFollow);
