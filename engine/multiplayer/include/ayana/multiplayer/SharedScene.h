#pragma once

#include "ayana/net/Session.h"
#include "ayana/scene/Scene.h"

#include <functional>
#include <span>
#include <vector>
#include <memory>
#include <string>

// A scene that everyone in a session has a copy of (D-399). The host's is the true one: each step it says which Network Objects came,
// changed and went, and the others make theirs like it. Everything else in the scene is each player's own.
//
// What a player moves themselves can't wait for the host (D-400): it runs ahead here with the same input that the host gets, and the
// host's answers pull it right where they differ. What others move is shown a moment late, between two places that are known.

namespace ayana::net {

class SharedScene {
public:
    // What the game does for it. Making and removing an object is more than the scene: its scripts and its body.
    struct Hooks {
        std::function<scene::EntityId(const std::string& prefab, const Guid& guid)> make; // kNoEntity if it can't
        std::function<void(scene::EntityId)> remove;                                      // with what's under it
        std::function<void(scene::EntityId)> moved;                                       // its Transform was set
        std::function<void(const std::string& scene)> load; // someone who joined: load it, then call loaded()
        std::function<std::vector<u8>()> input;             // what this player holds and points at, for a step: up to kMostInput bytes
    };

    SharedScene(Session& session, scene::Scene& scene, Hooks hooks);
    ~SharedScene();
    SharedScene(const SharedScene&) = delete;
    SharedScene& operator=(const SharedScene&) = delete;

    // The scene was loaded: the host's others load it too; someone who joined is now told what's in it.
    void loaded(const std::string& path);
    // What came in since: once a frame, before the game's step.
    void receive(float dt = 1.0f / 60.0f);
    // A fixed step of the game begins: before its scripts, with every object where the last step left it.
    void beginStep();
    // The input that a player's objects run on in this step, on the host and for the player alike. Empty: none came yet.
    std::span<const u8> inputOf(PlayerId player) const;
    // What changed since: after the step. Only the host has something to say.
    void send();

    // Joined, and like the host's: from then on the scene can be shown.
    bool ready() const;
    u32 tick() const; // the host's steps so far, as last heard
    // This player moves it. On a server and alone, the host's objects are this one's.
    bool mine(scene::EntityId e) const;
    void setOwner(scene::EntityId e, PlayerId owner); // the host only

    // Whether the object is one that everyone has.
    bool shares(scene::EntityId e) const;

    // The game's own messages. They surely arrive, in order, and after what changed in the scene before them. The host says them to one
    // player or to all; someone who joined, to the host.
    void say(std::span<const u8> bytes, PlayerId to = kNobody);
    bool nextSaid(PlayerId& from, std::vector<u8>& bytes);

    // The session's, once this has dealt with them.
    bool nextEvent(Event& out);

    static constexpr usize kMostInput = 256;

    // How far this player's own objects were from the host's answer, at the last one (world units). 0 on the host.
    float lastError() const;

    struct Traffic {
        u64 messages = 0, bytesIn = 0, bytesOut = 0;
        usize objects = 0;
    };
    Traffic traffic() const;

private:
    struct Impl;
    std::unique_ptr<Impl> m;
};

} // namespace ayana::net
