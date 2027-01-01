// Pip.cpp: one of the two creatures. It runs, jumps and bumps, and its face and body show how it's doing, with the
// morph targets of its model. The same as Pip.lua and Pip.cs.
#include "GameState.h"

#include <algorithm>
#include <numbers>
#include <string>

using namespace ayana::module;

struct Pip : Behaviour {
    static constexpr float kSpeed = 6.5f, kJump = 8.6f, kDash = 12, kRadians = std::numbers::pi_v<float> / 180;

    std::size_t who = 0;
    Entity look;
    Vec3 start{}, push{};
    std::array<Entity, 5> berries;
    float facing = 0, phase = 0, alive = 0;
    float dash = 0, dashAgain = 0, dizzy = 0; // seconds left
    float glad = 0, still = 0;                // seconds left of joy, seconds since it last moved
    float squash = 0, squashing = 0;          // how flat it is, and how fast that changes: a spring
    float smile = 0, open = 0, falling = 0;
    bool grounded = true;

    static float degrees(Vec3 to) { return std::atan2(to.x, to.z) / kRadians; }
    bool mine(const Value& whose) const { return static_cast<std::size_t>(whose.as_number()) == who; }

    void backToStart() {
        entity.set_position(start);
        entity.set_velocity({0, 0, 0});
        dash = dashAgain = dizzy = facing = 0;
    }

    void onStart() override {
        const std::string name = entity.name();
        who = name == "Pip Two" ? 1 : 0;
        look = *entity.find_child(name + " Look");
        start = entity.position();
        for (std::size_t i = 0; i < berries.size(); ++i) berries[i] = *entity.find_child(name + " Berry " + std::to_string(i + 1));
        alive = static_cast<float>(who + 1) * 0.9f; // they don't blink at the same time
        events::on("begin", [this] { backToStart(); });
        events::on("home", [this](const Value& whose) {
            if (mine(whose)) glad = 1.2f;
        });
        events::on("fell", [this](const Value& whose) {
            if (!mine(whose)) return;
            backToStart();
            dizzy = 0.6f;
        });
        events::on("bumped", [this](const Value& whose) {
            if (!mine(whose)) return;
            const Entity other = *scene::find(who == 0 ? "Pip Two" : "Pip One");
            Vec3 away = entity.position() - other.position();
            away = {away.x, 0, away.z + 0.001f};
            push = away * (7 / length(away));
            entity.set_velocity(push + Vec3{0, 5, 0});
            dizzy = 0.7f;
            squashing -= 6;
            input::rumble(0.5f, 0.8f, 0.25f);
        });
    }

    void go(float dt) {
        const int player = static_cast<int>(who) + 1;
        const Vec2 move = game_state::playing && dizzy <= 0 ? input::action_vector("move", player) : Vec2{0, 0};
        const float speed = kSpeed - 0.4f * static_cast<float>(game_state::carried[who]); // berries are heavy
        const Vec3 now = entity.velocity();
        Vec3 want{move.x * speed, 0, -move.y * speed};
        if (dizzy > 0) want = push;
        push = push * std::max(0.0f, 1 - 4 * dt);
        float up = now.y;
        const bool moves = std::sqrt(move.x * move.x + move.y * move.y) > 0.1f || dash > 0;
        still = moves ? 0 : still + dt;
        if (dizzy <= 0 && dash <= 0 && (moves || still > 1)) { // where it goes, and after a while to whoever plays
            const float to = moves ? degrees(want) : 0;
            const float turn = std::fmod(to - facing + 540, 360.0f) - 180;
            facing += turn * std::min(1.0f, dt * (moves ? 14.0f : 5.0f));
        }
        if (game_state::playing && dizzy <= 0) {
            if (grounded && input::action_pressed("jump", player)) {
                up = kJump;
                squashing -= 7;
                audio::play("Sounds/jump.wav", 0.4f);
            }
            if (dashAgain <= 0 && input::action_pressed("bump", player)) {
                dash = 0.22f, dashAgain = 0.9f;
                game_state::bumping[who] = true;
                if (length(want) > 0.5f) facing = degrees(want);
                squashing += 5;
            }
        }
        if (dashAgain < 0.5f) game_state::bumping[who] = false; // until Garden finds it has hit, or this
        if (dash > 0) want = {std::sin(facing * kRadians) * kDash, 0, std::cos(facing * kRadians) * kDash};
        const float k = std::min(1.0f, dt * (dash > 0 ? 40.0f : 12.0f));
        entity.set_velocity({now.x + (want.x - now.x) * k, up, now.z + (want.z - now.z) * k});
    }

    // The shapes of its model: 0 is as it was made, 1 is that shape in full.
    void show(float dt) {
        const Vec3 now = entity.velocity();
        const float pace = std::sqrt(now.x * now.x + now.z * now.z);
        const auto body = entity.getCharacterController3D();
        const bool onGround = body && body->onGround();
        if (onGround && !grounded && falling < -3) squashing += std::min(9.0f, -falling); // it lands
        grounded = onGround, falling = now.y;
        if (grounded && !game_state::playing && game_state::winner == static_cast<int>(who) && game_state::two) entity.set_velocity({0, 5, 0}); // it has won: little jumps

        phase += dt * pace * 2.6f;
        const float rest = grounded ? 0.16f * std::sin(phase) * std::min(1.0f, pace / 3) + 0.03f * std::sin(alive * 2.5f) : -0.25f;
        squashing += ((rest - squash) * 220 - squashing * 14) * dt;
        squash = std::clamp(squash + squashing * dt, -1.0f, 1.0f);
        look.set_morph("Squash", std::max(0.0f, squash));
        look.set_morph("Stretch", std::max(0.0f, -squash));

        glad -= dt;
        const bool happy = glad > 0 || game_state::carried[who] > 0 || (!game_state::playing && game_state::winner != 1 - static_cast<int>(who));
        const bool wide = dizzy > 0 || !grounded || dash > 0;
        smile += ((happy && !wide ? 1.0f : 0.0f) - smile) * std::min(1.0f, dt * 10);
        open += ((wide ? 1.0f : 0.0f) - open) * std::min(1.0f, dt * 16);
        look.set_morph("Smile", smile);
        look.set_morph("Open", open);
        alive += dt;
        look.set_morph("Blink", dizzy > 0 ? 0.6f : std::max(0.0f, 1 - std::abs(std::fmod(alive, 2.9f) - 0.1f) * 12));

        look.set_rotation_3d({0, facing + (dizzy > 0 ? dizzy * 900 : 0), 0});
        const float top = 1 - 0.42f * std::max(0.0f, squash) + 0.32f * std::max(0.0f, -squash);
        for (std::size_t i = 0; i < berries.size(); ++i) {
            const float number = static_cast<float>(i + 1);
            berries[i].set_active(static_cast<int>(i) < game_state::carried[who]);
            const float lean = 0.03f * number * number * std::min(1.0f, pace / kSpeed); // the pile leans back as it runs
            berries[i].set_local_position({-std::sin(facing * kRadians) * lean, 1.48f * top + 0.27f * static_cast<float>(i), -std::cos(facing * kRadians) * lean});
        }
    }

    void onUpdate(float dt) override {
        if (dt == 0) return;
        dash -= dt, dashAgain -= dt, dizzy -= dt;
        go(dt);
        show(dt);
    }
};
AYANA_BEHAVIOUR(Pip);
