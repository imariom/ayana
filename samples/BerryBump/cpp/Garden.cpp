// Garden.cpp: the round. Who plays, where the berries are, who brought home how many, both cameras and the words on
// the screen. The same as Garden.lua and Garden.cs.
#include "GameState.h"

#include <algorithm>
#include <string>

using namespace ayana::module;

struct Garden : Behaviour {
    static constexpr int kFull = 5; // berries one can carry
    static constexpr double kRound = 60, kGrows = 8, kGolden = 12; // seconds of a round, until a berry is back, between golden ones
    const std::array<std::string, 2> names{"One", "Two"}, colors{"Coral", "Teal"};

    struct Bush {
        Entity berry;
        double back = 0; // when it's ripe again
    };
    struct Loose { // thrown out of someone's hands
        Entity berry;
        Vec3 speed{};
        double ready = 0, gone = 0;
    };

    std::array<Entity, 2> pips, baskets, cameras;
    std::array<Bush, 9> bushes;
    std::array<Loose, 10> loose;
    Entity golden;
    std::array<int, 2> home{};
    double goldenAt = 0, left = 0, rest = 0;
    int shown = 0;

    static std::size_t players() { return game_state::two ? 2 : 1; }
    static std::string frame() { return std::to_string(game::frame()); }

    void showScores() {
        ui::set_text("Solo Score", std::to_string(home[0]));
        ui::set_text("Score One", std::to_string(home[0]));
        ui::set_text("Score Two", std::to_string(home[1]));
        const auto lobby = ui::find("Lobby");
        const bool round = lobby && !lobby->active();
        ui::show("Time", round);
        ui::show("Solo Score", round && !game_state::two);
        ui::show("Score One", round && game_state::two);
        ui::show("Score Two", round && game_state::two);
    }

    // The second player is there from now on: each has half of the screen, and plays with devices of their own.
    void join(const std::string& first, const std::string& second) {
        input::set_devices(1, first);
        input::set_devices(2, second);
        game_state::two = true;
        pips[1].set_active(true);
        cameras[1].set_active(true);
        if (const auto camera = cameras[0].getCameraComponent()) camera->set_screenSize({0.5f, 1});
        ui::show("Divider");
        ui::set_text("Join", second == "keyboard_right" ? "Coral: WASD, Space, Left Shift.  Teal: arrows, Enter, Right Shift" : "Coral: WASD, Space, Shift.  Teal: stick, A, X");
        showScores();
        audio::play("Sounds/home.wav", 0.6f);
        engine::print("game: a second player joins with " + second + " at frame " + frame());
    }

    bool someoneJoins() {
        if (game_state::two) return false;
        const std::string device = input::last_device();
        if (input::pressed("enter")) join("keyboard_left", "keyboard_right");
        else if (device.starts_with("pad") && input::pressed("pad_start")) join("keyboard", device);
        else return false;
        return true;
    }

    void begin() {
        game_state::playing = true;
        game_state::carried = home = {};
        for (const std::string& name : names)
            for (int i = 1; i <= 12; ++i) scene::find("Basket " + name + " " + std::to_string(i))->set_active(false);
        left = kRound, shown = 0, goldenAt = kGolden;
        golden.set_active(false);
        for (Bush& b : bushes) {
            b.berry.set_active(true);
            b.back = 0;
        }
        for (Loose& l : loose) l.berry.set_active(false);
        ui::show("Lobby", false);
        showScores();
        events::emit("begin");
        engine::print("game: a round for " + std::to_string(players()) + " begins at frame " + frame());
    }

    void finish() {
        game_state::playing = false;
        game_state::winner = !game_state::two || home[0] > home[1] ? 0 : home[1] > home[0] ? 1 : -1;
        rest = 1.5;
        std::string title = std::to_string(home[0]) + " berries brought home";
        if (game_state::two) {
            const auto [fewer, more] = std::minmax(home[0], home[1]);
            title = game_state::winner < 0 ? std::to_string(home[0]) + " each: a draw"
                                           : colors[static_cast<std::size_t>(game_state::winner)] + " wins, " + std::to_string(more) + " to " + std::to_string(fewer);
        }
        ui::set_text("Title", title);
        ui::set_text("Begin", "Jump to play again");
        ui::show("Lobby");
        showScores();
        audio::play("Sounds/end.wav", 0.7f);
        engine::print("game: " + title + " at frame " + frame());
    }

    // What someone carried flies apart in a ring. Into the sea, it's gone.
    void scatter(std::size_t who) {
        int count = game_state::carried[who];
        game_state::carried[who] = 0;
        for (Loose& l : loose) {
            if (count == 0) break;
            if (l.berry.active()) continue;
            const float a = static_cast<float>(count) * 2.4f + static_cast<float>(who + 1);
            l.berry.set_position(pips[who].position() + Vec3{0, 1.3f, 0});
            l.berry.set_active(true);
            l.speed = {std::sin(a) * 3.2f, 5, std::cos(a) * 3.2f};
            l.ready = game::time() + 0.6, l.gone = game::time() + 7;
            count -= 1;
        }
    }

    static void take(std::size_t who, int count) {
        game_state::carried[who] = std::min(kFull, game_state::carried[who] + count);
        audio::play("Sounds/pick.wav", 0.5f, 0.9f + 0.1f * static_cast<float>(game_state::carried[who]));
    }

    void pick(std::size_t who) {
        const Vec3 at = pips[who].position();
        const double now = game::time();
        for (Bush& b : bushes) {
            if (!b.berry.active() || game_state::carried[who] >= kFull || flat(at, b.berry.position()) >= 1.05f) continue;
            b.berry.set_active(false);
            b.back = now + kGrows;
            take(who, 1);
        }
        for (Loose& l : loose) {
            if (!l.berry.active() || now <= l.ready || game_state::carried[who] >= kFull || length(at + Vec3{0, 0.3f, 0} - l.berry.position()) >= 0.9f) continue;
            l.berry.set_active(false);
            take(who, 1);
        }
        if (golden.active() && flat(at, golden.position()) < 0.9f) { // as many as one can carry, at once
            golden.set_active(false);
            take(who, kFull);
            engine::print("game: " + colors[who] + " has the golden berry at frame " + frame());
        }
    }

    void bringHome(std::size_t who) {
        const int count = game_state::carried[who];
        if (count == 0 || flat(pips[who].position(), baskets[who].position()) > 1.6f) return;
        for (int i = home[who] + 1; i <= std::min(12, home[who] + count); ++i) scene::find("Basket " + names[who] + " " + std::to_string(i))->set_active(true);
        home[who] += count;
        game_state::carried[who] = 0;
        showScores();
        audio::play("Sounds/home.wav", 0.7f);
        events::emit("home", static_cast<int>(who));
        engine::print("game: " + colors[who] + " brings " + std::to_string(count) + " home at frame " + frame() + ": " + std::to_string(home[who]));
    }

    void onStart() override {
        game_state::playing = game_state::two = false;
        game_state::winner = -1;
        game_state::carried = {};
        game_state::bumping = {};
        for (std::size_t i = 0; i < 2; ++i) {
            pips[i] = *scene::find("Pip " + names[i]);
            baskets[i] = *scene::find("Basket " + names[i]);
            cameras[i] = *scene::find("Camera " + names[i]);
        }
        for (std::size_t i = 0; i < bushes.size(); ++i) bushes[i].berry = *scene::find("Berry " + std::to_string(i + 1));
        for (std::size_t i = 0; i < loose.size(); ++i) loose[i].berry = *scene::find("Loose Berry " + std::to_string(i + 1));
        golden = *scene::find("Golden Berry");
    }

    void onUpdate(float dt) override {
        const bool joined = someoneJoins();
        if (!game_state::playing) {
            rest -= static_cast<double>(dt);
            if (rest <= 0 && !joined && input::action_pressed("jump")) begin();
            return;
        }

        left -= static_cast<double>(dt);
        if (const int seconds = static_cast<int>(std::ceil(left)); seconds != shown) {
            shown = seconds;
            ui::set_text("Time Text", std::to_string(shown));
        }
        if (left <= 0) return finish();

        const double now = game::time();
        for (Bush& b : bushes) {
            if (b.berry.active() || now <= b.back) continue;
            b.berry.set_active(true);
            b.berry.set_scale({0.05f, 0.05f, 0.05f});
            tween::to(b.berry, "Transform.scale", Vec3{0.42f, 0.395f, 0.42f}, 0.5, {.ease = "back"});
        }
        if (!golden.active() && kRound - left > goldenAt) {
            golden.set_active(true);
            goldenAt += kGolden;
        }
        golden.set_position({0, 2 + 0.15f * static_cast<float>(std::sin(now * 3)), 0});
        for (Loose& l : loose)
            if (l.berry.active()) fly(l, dt, now);

        for (std::size_t who = 0; who < players(); ++who) {
            pick(who);
            bringHome(who);
            if (pips[who].position().y < -1.3f) {
                game_state::carried[who] = 0;
                audio::play("Sounds/splash.wav", 0.6f);
                events::emit("fell", static_cast<int>(who));
                engine::print("game: " + colors[who] + " falls in the sea at frame " + frame());
            }
            const std::size_t other = 1 - who;
            if (game_state::two && game_state::bumping[who] && length(pips[0].position() - pips[1].position()) < 1.15f) {
                game_state::bumping[who] = false;
                engine::print("game: " + colors[who] + " bumps " + colors[other] + ", who had " + std::to_string(game_state::carried[other]) + ", at frame " + frame());
                scatter(other);
                audio::play("Sounds/bump.wav", 0.8f);
                events::emit("bumped", static_cast<int>(other));
            }
        }
    }

    void fly(Loose& l, float dt, double now) {
        const Vec3 from = l.berry.position();
        Vec3 to = from + l.speed * dt;
        l.speed.y -= 18 * dt;
        if (const auto hit = physics::raycast(from, to - Vec3{0, 0.18f, 0}, pips[0])) {
            to = hit->point + Vec3{0, 0.18f, 0};
            l.speed = {l.speed.x * 0.4f, std::max(0.0f, -l.speed.y * 0.4f - 0.8f), l.speed.z * 0.4f};
        }
        l.berry.set_position(to);
        if (now > l.gone || to.y < -1.2f) l.berry.set_active(false);
    }

    void onLateUpdate(float dt) override {
        for (std::size_t who = 0; who < players(); ++who) {
            const Vec3 away = game_state::two ? Vec3{0, 7.8f, 8.8f} : Vec3{0, 7.2f, 8.5f};
            const Vec3 from = cameras[who].position(), to = pips[who].position() + away;
            cameras[who].set_position(from + (to - from) * std::min(1.0f, dt * 5));
        }
    }
};
AYANA_BEHAVIOUR(Garden);
