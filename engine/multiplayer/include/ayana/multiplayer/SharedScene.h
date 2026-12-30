#pragma once

#include "ayana/net/Session.h"
#include "ayana/scene/Scene.h"

#include <functional>
#include <memory>
#include <string>

// A scene that everyone in a session has a copy of (D-399). The host's is the true one: each step it says which Network Objects came,
// changed and went, and the others make theirs like it. Everything else in the scene is each player's own.

namespace ayana::net {

class SharedScene {
public:
    // What the game does for it. Making and removing an object is more than the scene: its scripts and its body.
    struct Hooks {
        std::function<scene::EntityId(const std::string& prefab, const Guid& guid)> make; // kNoEntity if it can't
        std::function<void(scene::EntityId)> remove;                                      // with what's under it
        std::function<void(scene::EntityId)> moved;                                       // its Transform was set
        std::function<void(const std::string& scene)> load; // someone who joined: load it, then call loaded()
    };

    SharedScene(Session& session, scene::Scene& scene, Hooks hooks);
    ~SharedScene();
    SharedScene(const SharedScene&) = delete;
    SharedScene& operator=(const SharedScene&) = delete;

    // The scene was loaded: the host's others load it too; someone who joined is now told what's in it.
    void loaded(const std::string& path);
    // What came in since: once a frame, before the game's step.
    void receive();
    // What changed since: after the step. Only the host has something to say.
    void send();

    // Joined, and like the host's: from then on the scene can be shown.
    bool ready() const;
    u32 tick() const; // the host's steps so far, as last heard
    // This player moves it. On a server and alone, the host's objects are this one's.
    bool mine(scene::EntityId e) const;
    void setOwner(scene::EntityId e, PlayerId owner); // the host only

    // The session's, once this has dealt with them.
    bool nextEvent(Event& out);

    struct Traffic {
        u64 messages = 0, bytes = 0; // sent and received, of objects
        usize objects = 0;
    };
    Traffic traffic() const;

private:
    struct Impl;
    std::unique_ptr<Impl> m;
};

} // namespace ayana::net
