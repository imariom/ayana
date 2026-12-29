#pragma once

#include "ayana/multiplayer/SharedScene.h"
#include "ayana/net/Session.h"
#include "ayana/platform/InputActions.h"
#include "ayana/platform/InputState.h"
#include "ayana/scripting/Api.h"
#include "ayana/scripting/ScriptSystem.h"

#include <map>
#include <optional>
#include <string>

// Multiplayer for scripts (D-401): the session and its shared scene, and each player's input as their objects' scripts read it.

namespace ayana::scripting {

// What a player holds, points at and gives (net.set_input), as bytes and back.
class PlayerInput {
public:
    platform::InputState state;
    platform::InputActions actions;
    std::optional<math::vec3> pointer; // in the world, in a 2D game
    std::map<u32, api::CallbackValue> given; // net.set_input, by the hash of its name

    // Another step's: what's held now, so what is pressed and released since the last. Anything broken is nothing held.
    void feed(std::span<const u8> bytes);

private:
    bool read(std::span<const u8> bytes);
};

// What of the script system it needs.
class OnlineGame {
public:
    virtual ~OnlineGame() = default;
    virtual scene::EntityId makeShared(const std::string& prefab, const Guid& guid) = 0;
    virtual void removeShared(scene::EntityId e) = 0;
    virtual void sharedMoved(scene::EntityId e) = 0;
    virtual bool loadShared(const std::string& scene, std::string& error) = 0;
    virtual void tellScripts(const std::string& event, const api::CallbackValue& value) = 0;
    virtual api::Context& onlineContext() = 0;
};

class Online {
public:
    explicit Online(scene::Scene& scene);

    // A run of the scripts begins; null: it ended. The session goes on through game.restart.
    void bind(OnlineGame* game) { m_game = game; }
    bool boundTo(const scene::Scene& scene) const { return m_scene == &scene; }
    void setGame(net::Game game) { m_of = std::move(game); }

    bool host(net::HostOptions options);
    bool join(net::JoinOptions options);
    void leave();
    const std::string& problem() const { return m_problem; }

    // Another scene's scripts run now, here: they hear "net_ready" once it's shared, as the first ones did.
    void loaded(const std::string& scene) {
        shared.loaded(scene);
        m_ready = false;
    }
    void receive(float dt);
    void beginFrame(); // before the scripts' update: what the others hold, for it
    void beginStep();
    void endSteps() { m_inStep = false; }
    void send() { shared.send(); }

    // Whose input the scripts of an object read: null for this computer's own, as without a session.
    PlayerInput* inputFor(scene::EntityId e, bool fixed);
    // net.input: what the player whose object it is gave, for this step (or frame).
    const api::CallbackValue* given(scene::EntityId e, std::string_view name) const;

    void say(std::string_view name, const api::CallbackValue& value, net::PlayerId to);

    net::Session session;
    net::SharedScene shared;
    std::map<u32, api::CallbackValue> mine; // net.set_input
    net::PlayerId sender = net::kNobody;    // of the event being heard

private:
    net::PlayerId ownerOf(scene::EntityId e) const;
    std::vector<u8> readInput();
    PlayerInput& of(std::map<net::PlayerId, PlayerInput>& all, net::PlayerId p);
    void latch(const api::Context& ctx);
    void nobodyKnowsActions();

    scene::Scene* m_scene;
    OnlineGame* m_game = nullptr;
    net::Game m_of;
    std::string m_problem;
    bool m_ready = false;
    std::map<net::PlayerId, PlayerInput> m_steps, m_frames; // for on_fixed_update, and for the rest
    PlayerInput m_nobody;
    bool m_inStep = false;
    // Pressed since the last step, though maybe not held anymore.
    std::vector<math::vec2> m_actions;
    std::vector<u16> m_keys;
    u32 m_mouse = 0, m_pad = 0;
};

u32 nameHash(std::string_view name);

} // namespace ayana::scripting
