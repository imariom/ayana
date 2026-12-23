#include "EditorCommands.h"
#include "EditorContext.h"
#include "ParticlePresets.h"

#include <ayana/scene/Particles.h>
#include <ayana/render/Camera2D.h>
#include <doctest/doctest.h>

#include <string>

using namespace ayana;
using namespace ayana::editor;

// Polish 5.2 (D-139): starting points, the particles-needed hint, the paused preview.

TEST_CASE("particle presets: each is a working effect, and applying one keeps the emitter's own settings") {
    for (const ParticlePreset p : particlePresets()) {
        scene::ParticleEmitter2D e;
        e.texture = "Sprites/ember.png";
        e.seed = 7;
        e.order = 12;
        e.enabled = false;
        e.state.particles.resize(3);
        applyParticlePreset(e, p);
        CAPTURE(particlePresetName(p));
        CHECK(e.texture == "Sprites/ember.png");
        CHECK(e.seed == 7);
        CHECK(e.order == 12);
        CHECK_FALSE(e.enabled);
        CHECK(e.state.particles.empty());
        // Enough room for what it emits, so no preset starts with the "thinner than set" hint.
        CHECK(particlesNeeded(e) <= e.maxParticles);
        // Something visible appears within a second (Explosion at once).
        e.enabled = true;
        scene::ParticleState s;
        for (int i = 0; i < 60; ++i) scene::updateParticles(e, s, {}, 1.0f / 60.0f);
        if (p == ParticlePreset::Explosion) {
            CHECK_FALSE(e.loop);
            CHECK(s.particles.empty()); // a one-shot: gone once it has played
            CHECK(s.finished);
        } else {
            CHECK_FALSE(s.particles.empty());
        }
    }
}

TEST_CASE("particles needed: rate x longest lifetime, plus overlapping bursts") {
    scene::ParticleEmitter2D e;
    e.rate = 40.0f;
    e.lifetime = {0.5f, 2.0f};
    e.burst = 0;
    CHECK(particlesNeeded(e) == 80);
    e.burst = 10;
    e.burstInterval = 0.5f; // four bursts alive at once
    CHECK(particlesNeeded(e) == 120);
    e.rate = 0.0f;
    e.burstInterval = 0.0f; // one burst
    CHECK(particlesNeeded(e) == 10);
    e.loop = false; // a one-shot emits at most rate x duration, plus the burst
    e.rate = 100.0f;
    e.duration = 0.1f;
    CHECK(particlesNeeded(e) == 20);
}

TEST_CASE("effects: Create > Effects and Start From are one named undo step each") {
    scene::Scene scene{"Test"};
    render::Camera camera;
    EditorContext ctx;
    EditorCommands commands{ctx};
    ctx.scene = &scene;
    ctx.camera = &camera;
    ctx.commands = &commands;
    render::Camera2D camera2D;
    ctx.camera2D = &camera2D; // new objects go where the 2D view looks
    ctx.dimension = 1; // the 2D view: a 2D emitter (the 3D view makes a 3D one, below)
    commands.endFrame();

    const scene::EntityId fire = commands.createEffect(ParticlePreset::Fire);
    commands.endFrame();
    REQUIRE(scene.exists(fire));
    CHECK(scene.name(fire) == "Fire");
    CHECK(scene.get<scene::ParticleEmitter2D>(fire)->useMiddle);
    REQUIRE(commands.undoCount() == 1);
    CHECK(commands.undoName(0) == "Create Fire");

    commands.applyEffectPreset(fire, ParticlePreset::Rain);
    commands.endFrame();
    REQUIRE(commands.undoCount() == 2);
    CHECK(commands.undoName(1) == "Start From Rain");
    CHECK(scene.get<scene::ParticleEmitter2D>(fire)->alignToDirection);
    commands.undo();
    CHECK_FALSE(scene.get<scene::ParticleEmitter2D>(fire)->alignToDirection);
    CHECK(scene.get<scene::ParticleEmitter2D>(fire)->useMiddle);
    commands.undo();
    CHECK_FALSE(scene.exists(fire));
}

TEST_CASE("effects: the paused preview holds particles; Restart replays a burst") {
    scene::Scene scene{"Test"};
    const scene::EntityId boom = scene.create("Boom");
    scene::ParticleEmitter2D e;
    applyParticlePreset(e, ParticlePreset::Explosion);
    scene.set(boom, e);
    scene.update(1.0f / 60.0f, false);
    const auto& state = scene.get<scene::ParticleEmitter2D>(boom)->state;
    REQUIRE_FALSE(state.particles.empty());
    const float age = state.particles[0].age;
    for (int i = 0; i < 30; ++i) scene.update(1.0f / 60.0f, false, false); // paused
    CHECK(state.particles[0].age == age);
    for (int i = 0; i < 120; ++i) scene.update(1.0f / 60.0f, false); // played out
    CHECK(state.particles.empty());
    scene.restartParticles(boom); // E5: the burst plays again
    CHECK(state.particles.size() == 60);
}

TEST_CASE("effects: in the 3D view, Create > Effects makes a 3D emitter from the same preset (D-287)") {
    scene::Scene scene{"Test"};
    render::Camera camera;
    EditorContext ctx;
    EditorCommands commands{ctx};
    ctx.scene = &scene;
    ctx.camera = &camera;
    ctx.commands = &commands;
    ctx.dimension = 0;
    commands.endFrame();
    const scene::EntityId sparks = commands.createEffect(ParticlePreset::Sparks);
    commands.endFrame();
    REQUIRE(scene.exists(sparks));
    const scene::ParticleEmitter3D* e = scene.get<scene::ParticleEmitter3D>(sparks);
    REQUIRE(e);
    CHECK_FALSE(scene.has<scene::ParticleEmitter2D>(sparks));
    CHECK(e->collide); // sparks bounce
    CHECK(e->gravity.y < 0.0f);
    CHECK(e->rate > 100.0f); // the GPU's many more
    CHECK(commands.undoName(0) == "Create Sparks");
    commands.applyEffectPreset(sparks, ParticlePreset::Smoke);
    commands.endFrame();
    CHECK(scene.get<scene::ParticleEmitter3D>(sparks)->lit); // smoke takes the light
    CHECK(commands.undoName(1) == "Start From Smoke");
}
