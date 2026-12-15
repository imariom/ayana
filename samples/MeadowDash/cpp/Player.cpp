// Player.cpp: the hero. Runs (A/D, arrows, the left stick), jumps (the "jump" action), throws pebbles at the mouse
// ("fire"), stomps slimes from above and gets hurt by them from the side. The same as Player.lua and Player.cs.
#include "GameState.h"

#include <cmath>
#include <string>

using namespace ayana::module;

struct Player : Behaviour {
    static constexpr float kSpeed = 6, kJumpSpeed = 12, kStompBounce = 8, kPebbleSpeed = 12;

    Vec3 spawn{};
    double safeUntil = 0; // game time: hurt again only after this
    float reload = 0;
    int steps = 0;
    bool arrived = false; // at the door: the hero waits there

    bool onGround() const {
        // Two short rays from inside the capsule to just under its feet; they skip our own body and triggers.
        for (const float dx : {-0.2f, 0.2f}) {
            const Vec3 p = entity.position();
            if (physics::raycast(p + Vec3{dx, -0.35f, 0}, p + Vec3{dx, -0.6f, 0}, entity)) return true;
        }
        return false;
    }

    void hurt(const std::string& why) {
        if (game::time() < safeUntil) return;
        safeUntil = game::time() + 1.5;
        game_state::lives -= 1;
        engine::print("game: hurt by " + why + " at frame " + std::to_string(game::frame()) + ", " +
                      std::to_string(game_state::lives) + " lives left");
        camera::shake(0.3f, 0.3f);
        input::rumble(0.4f, 0.8f, 0.25f);
        audio::play("Audio/hit.wav", 0.8f);
        events::emit("lives", game_state::lives);
        if (game_state::lives <= 0) {
            engine::print("game: game over");
            save::remove("level");
            screen::fade(1, 0.6f);
            timer::after(0.7, [] { scene::load("Scenes/Menu.scene"); });
            return;
        }
        entity.set_position(spawn);
        entity.set_velocity({0, 0, 0});
        tween::to(entity, "SpriteRenderer.color.a", 0.3f, 0.15, {.plays = 10, .yoyo = true}); // blink while safe
    }

    void onStart() override {
        spawn = entity.position();
        events::on("level_done", [this] {
            arrived = true;
            entity.set_velocity({0, entity.velocity().y, 0});
            entity.set_anim_float("speed", 0);
            engine::print("game: the hero took " + std::to_string(steps) + " steps");
        });
    }

    void onUpdate(float dt) override {
        if (game::paused() || arrived) return; // the pause menu has the keys; at the door, the level's over
        const float move = input::axis("horizontal");
        const bool grounded = onGround();
        float vy = entity.velocity().y;
        if (grounded && input::action_pressed("jump")) {
            vy = kJumpSpeed;
            audio::play("Audio/jump.wav", 0.6f);
        }
        entity.set_velocity({move * kSpeed, vy, 0});
        if (move < -0.1f) entity.set_flip_x(true);
        else if (move > 0.1f) entity.set_flip_x(false);
        entity.set_anim_float("speed", std::abs(move * kSpeed));
        entity.set_anim_bool("grounded", grounded);

        reload -= dt;
        if (reload <= 0 && input::action_pressed("fire")) {
            reload = 0.3f;
            const Vec3 aim = input::mouse_world() - entity.position();
            const Vec3 dir = normalized({aim.x, aim.y, 0});
            if (const auto pebble = scene::instantiate("Prefabs/Pebble.prefab", entity.position() + dir * 0.5f))
                pebble->set_velocity(dir * kPebbleSpeed);
        }

        if (entity.position().y < -6) hurt("a fall");
    }

    void onCollisionEnter(Entity other) override {
        if (other.tag() != "Enemy") return;
        if (entity.position().y > other.position().y + 0.4f) {
            engine::print("game: stomped " + other.name() + " at frame " + std::to_string(game::frame()));
            other.destroy();
            entity.set_velocity({entity.velocity().x, kStompBounce, 0});
            audio::play("Audio/hit.wav", 0.8f);
            events::emit("points", 5);
        } else {
            hurt(other.name());
        }
    }

    void onAnimationEvent(std::string_view name) override {
        if (name == "step") {
            steps += 1;
            audio::play("Audio/jump.wav", 0.1f, 2);
        }
    }
};
AYANA_BEHAVIOUR(Player);
