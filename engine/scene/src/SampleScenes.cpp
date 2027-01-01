#include "ayana/scene/SampleScenes.h"
#include "ayana/scene/ParticlePresets.h"
#include "ayana/scene/ScriptList.h"

#include <cmath>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace ayana::scene {

using namespace math;

Scene makeShowcase3D() {
    Scene s("Showcase3D");
    const EntityId cam = s.create("Main Camera");
    {
        const EntityId e = cam;
        s.set<CameraComponent>(e);
        s.transform(e).position = {4.2f, 2.6f, 5.4f};
        const vec3 d = normalize(vec3{0.0f, 0.6f, 0.0f} - s.transform(e).position);
        s.transform(e).rotation = quat::fromEuler({std::asin(d.y), std::atan2(-d.x, -d.z), 0.0f});
    }
    const EntityId sun = s.create("Directional Light");
    s.set<Light>(sun);
    s.transform(sun).position = {0.0f, 5.0f, 0.0f};
    s.transform(sun).rotation = quat::fromEuler({radians(-48.0f), radians(35.0f), 0.0f});

    const EntityId cube = s.create("Cube");
    {
        const EntityId e = cube;
        s.transform(e).position = {0.0f, 0.75f, 0.0f};
        s.transform(e).scale = {1.5f, 1.5f, 1.5f};
        MeshRenderer mr;
        mr.material.baseColor = {0.80f, 0.42f, 0.22f};
        mr.material.roughness = 0.38f;
        s.set(e, mr);
        s.set(e, Rotator{.axis = {0.25f, 1.0f, 0.1f}, .degreesPerSecond = 35.0f});
    }
    const EntityId sphere = s.create("Sphere");
    {
        const EntityId e = sphere;
        s.transform(e).position = {2.1f, 0.5f, -0.8f};
        MeshRenderer mr;
        mr.mesh = render::MeshId::Sphere;
        mr.material.baseColor = {0.9f, 0.9f, 0.92f};
        mr.material.metallic = 1.0f;
        mr.material.roughness = 0.25f;
        s.set(e, mr);
    }
    const EntityId props = s.create("Props");
    auto model = [&](const char* name, const char* path, vec3 pos, float scale, float yawDeg) {
        const EntityId id = s.create(name, props);
        const EntityId e = id;
        s.transform(e).position = pos;
        s.transform(e).scale = {scale, scale, scale};
        s.transform(e).rotation = quat::fromAxisAngle({0, 1, 0}, radians(yawDeg));
        MeshRenderer mr;
        mr.model = path;
        mr.material.baseColor = {1, 1, 1};
        s.set(e, mr);
    };
    model("Tree", "Models/tree.gltf", {-2.2f, 0.0f, 0.6f}, 1.6f, 0.0f);
    model("Tree (1)", "Models/tree.gltf", {-3.0f, 0.0f, -1.2f}, 1.2f, 40.0f);
    model("Tree (2)", "Models/tree.gltf", {3.4f, 0.0f, -2.6f}, 1.4f, 75.0f);
    model("Rock", "Models/rock.glb", {1.9f, 0.0f, 1.2f}, 1.0f, 25.0f);
    model("Rock (1)", "Models/rock.glb", {-1.0f, 0.0f, 2.2f}, 0.6f, 140.0f);
    return s;
}

namespace {

// The camera follows the player and shows nothing left of, right of or below the level (D-218).
void followPlayer(Scene& s, EntityId camera, float right) {
    CameraFollow2D f;
    for (const EntityId e : s.all())
        if (s.info(e).tag == "Player") f.target = e;
    f.offset = {0.0f, 1.5f};
    f.smoothing = {0.16f, 0.33f};
    f.useBounds = true;
    f.boundsMin = {-1.0f, -4.0f};
    f.boundsMax = {right, 20.0f};
    s.set(camera, f);
}

// The sky and its hills, far away: they pass by slowly and repeat without end (D-219).
void addSky(Scene& s) {
    const EntityId e = s.create("Sky");
    s.transform(e).position = {8.0f, 3.5f, 0.0f};
    s.transform(e).scale = {2.0f, 2.0f, 1.0f};
    SpriteRenderer sky;
    sky.texture = "Textures/sky.png";
    sky.order = -100;
    s.set(e, sky);
    s.set(e, Parallax2D{.scroll = {0.2f, 0.0f}, .repeatX = true});
}

} // namespace

Scene makePlatformer() {
    // Tile indices in Textures/tileset.png (8 x 4 cells, tools/gen_sample_art.py).
    enum : i32 {
        Grass = 0, Dirt = 1, Stone = 2, GrassL = 3, GrassR = 4, DirtDeep = 5, StoneBrick = 6, PlatL = 8, PlatM = 9,
        PlatR = 10, Bonus = 13, WaterTop = 14, Water = 15, Flower = 16, Bush = 17, Rock = 18, Sign = 19,
        Mushroom = 20, Back0 = 24
    };
    Scene s("Main");

    // --- Level tilemap: 64 columns (x 0..63), ground top at y = 0 ---
    Tilemap tm;
    tm.tileset = "Textures/tileset.png";
    TileLayer back;
    back.name = "Background";
    back.order = -10;
    TileLayer ground;
    ground.name = "Ground";
    ground.order = 0;
    ground.collision = true;
    TileLayer decor;
    decor.name = "Decor";
    decor.order = 5;

    // Ground segments with three pits (water at the bottom, no collision).
    const std::pair<i32, i32> segments[] = {{0, 13}, {17, 29}, {33, 46}, {49, 63}};
    for (auto [x0, x1] : segments) {
        ground.fillRect(x0, -1, x1, -1, Grass);
        ground.fillRect(x0, -3, x1, -2, Dirt);
        ground.fillRect(x0, -4, x1, -4, DirtDeep);
        if (x0 > 0) ground.set(x0, -1, GrassL);
        if (x1 < 63) ground.set(x1, -1, GrassR);
    }
    for (auto [x0, x1] : {std::pair{14, 16}, std::pair{30, 32}, std::pair{47, 48}}) {
        decor.fillRect(x0, -3, x1, -3, WaterTop);
        decor.fillRect(x0, -4, x1, -4, Water);
    }
    // Walls at both ends.
    ground.fillRect(-1, -4, -1, 12, StoneBrick);
    ground.fillRect(64, -4, 64, 12, StoneBrick);
    // Floating wooden platforms: (left x, right x, y).
    for (auto [x0, x1, y] : {std::tuple{8, 10, 2}, std::tuple{19, 22, 3}, std::tuple{24, 26, 5}, std::tuple{31, 33, 2},
                             std::tuple{37, 40, 3}, std::tuple{42, 44, 5}}) {
        ground.set(x0, y, PlatL);
        ground.fillRect(x0 + 1, y, x1 - 1, y, PlatM);
        ground.set(x1, y, PlatR);
    }
    ground.set(9, 6, Bonus);
    // Stone stairs up to the goal ledge (x 56..63 at y 4).
    for (i32 i = 0; i < 4; ++i) ground.fillRect(52 + i, 0, 52 + i, i, StoneBrick);
    ground.fillRect(56, 0, 63, 4, Stone);
    ground.fillRect(56, 4, 63, 4, StoneBrick);
    // Background ruins and decoration.
    back.fillRect(44, 0, 45, 1, Back0 + 2); // a small cave mouth before the last pit
    for (auto [x, tile] : {std::pair{1, Sign}, std::pair{4, Flower}, std::pair{6, Bush}, std::pair{12, Rock},
                           std::pair{18, Bush}, std::pair{21, Flower}, std::pair{28, Mushroom}, std::pair{34, Flower},
                           std::pair{36, Bush}, std::pair{45, Rock}, std::pair{50, Mushroom}, std::pair{51, Flower}})
        decor.set(x, 0, tile);
    decor.set(58, 5, Flower);
    decor.set(62, 5, Bush);
    tm.layers = {back, ground, decor};
    tm.activeLayer = 1;
    const EntityId level = s.create("Level");
    s.set(level, std::move(tm));
    s.info(level).tag = "Ground";

    auto sprite = [&](const char* name, EntityId parent, vec3 pos, SpriteRenderer sr) {
        const EntityId id = s.create(name, parent);
        const EntityId e = id;
        s.transform(e).position = pos;
        s.set(e, std::move(sr));
        return id;
    };

    // --- Player ---
    {
        SpriteRenderer p;
        p.texture = "Textures/player.png";
        p.columns = 6;
        p.order = 10;
        const EntityId player = sprite("Player", kNoEntity, {2.0f, 0.5f, 0.0f}, p);
        const EntityId e = player;
        s.info(e).tag = "Player";
        s.set<RigidBody2D>(e);
        Collider2D col;
        col.shape = ColliderShape2D::Capsule;
        col.size = {0.5f, 0.9f};
        col.offset = {0.0f, -0.05f};
        col.friction = 0.0f;
        s.set(e, col);
        addScript(s, e, ScriptLanguage::Lua, "Scripts/player.lua");
    }

    // --- Coins ---
    const EntityId coins = s.create("Coins");
    const vec2 coinSpots[] = {{8.5f, 3.6f},  {9.5f, 3.6f},  {10.5f, 3.6f}, {15.5f, 2.2f}, {19.5f, 4.6f}, {21.5f, 4.6f},
                              {25.5f, 6.6f}, {31.5f, 3.6f}, {32.5f, 3.6f}, {38.5f, 4.6f}, {39.5f, 4.6f}, {43.5f, 6.6f},
                              {47.5f, 2.2f}, {53.5f, 3.6f}, {54.5f, 4.6f}, {60.5f, 6.0f}};
    for (const vec2& c : coinSpots) {
        SpriteRenderer sr;
        sr.texture = "Textures/coin.png";
        sr.columns = 4;
        sr.frameCount = 4;
        sr.fps = 8.0f;
        sr.order = 8;
        const EntityId coin = sprite("Coin", coins, {c.x, c.y, 0.0f}, sr);
        const EntityId e = coin;
        s.info(e).name = s.uniqueName("Coin", coins);
        s.info(e).tag = "Collectible";
        Collider2D trigger;
        trigger.shape = ColliderShape2D::Circle;
        trigger.radius = 0.3f;
        trigger.sensor = true;
        s.set(e, trigger);
        addScript(s, e, ScriptLanguage::Lua, "Scripts/coin.lua");
    }

    // --- Enemies ---
    const EntityId enemies = s.create("Enemies");
    for (float x : {11.0f, 25.0f, 40.0f}) {
        SpriteRenderer sl;
        sl.texture = "Textures/slime.png";
        sl.columns = 2;
        sl.frameCount = 2;
        sl.fps = 3.0f;
        sl.order = 9;
        const EntityId slime = sprite("Slime", enemies, {x, 0.5f, 0.0f}, sl);
        const EntityId e = slime;
        s.info(e).name = s.uniqueName("Slime", enemies);
        s.info(e).tag = "Enemy";
        s.set<RigidBody2D>(e);
        Collider2D col;
        col.size = {0.8f, 0.55f};
        col.offset = {0.0f, -0.2f};
        s.set(e, col);
        addScript(s, e, ScriptLanguage::Lua, "Scripts/slime.lua");
    }

    // --- Crates (pushable) ---
    for (float x : {5.5f, 35.5f}) {
        SpriteRenderer cr;
        cr.texture = "Textures/tileset.png";
        cr.columns = 8;
        cr.rows = 4;
        cr.firstFrame = 11;
        cr.order = 1;
        const EntityId crate = sprite("Crate", kNoEntity, {x, 0.5f, 0.0f}, cr);
        const EntityId e = crate;
        s.info(e).name = s.uniqueName("Crate", kNoEntity);
        RigidBody2D rb;
        rb.fixedRotation = false;
        s.set(e, rb);
        Collider2D col;
        col.size = {1.0f, 1.0f};
        col.density = 2.0f;
        s.set(e, col);
    }

    // --- Goal: the door on the ledge ---
    {
        SpriteRenderer door;
        door.texture = "Textures/tileset.png";
        door.columns = 8;
        door.rows = 4;
        door.firstFrame = 23;
        door.order = 4;
        const EntityId goal = sprite("Goal", kNoEntity, {60.5f, 5.5f, 0.0f}, door);
        const EntityId e = goal;
        s.info(e).tag = "Goal";
        Collider2D trigger;
        trigger.size = {0.8f, 1.0f};
        trigger.sensor = true;
        s.set(e, trigger);
        addScript(s, e, ScriptLanguage::Lua, "Scripts/goal.lua");
    }

    // --- Game camera, with the sky backdrop, the HUD and the clear banner ---
    const EntityId cam = s.create("Game Camera");
    {
        const EntityId e = cam;
        s.transform(e).position = {8.0f, 3.5f, 0.0f};
        s.info(e).tag = "MainCamera";
        CameraComponent c;
        c.mode = CameraComponent::Mode::Orthographic2D;
        c.viewHeight = 11.0f;
        s.set(e, c);
        followPlayer(s, e, 65.0f);
    }
    addSky(s);
    const EntityId hud = s.create("HUD", cam);
    addScript(s, hud, ScriptLanguage::Lua, "Scripts/hud.lua");
    {
        SpriteRenderer icon;
        icon.texture = "Textures/coin.png";
        icon.columns = 4;
        icon.order = 100;
        sprite("Coin Icon", hud, {0.0f, 0.0f, 0.0f}, icon);
        for (int i = 1; i <= 3; ++i) {
            SpriteRenderer d;
            d.texture = "Textures/digits.png";
            d.columns = 10;
            d.order = 100;
            sprite(("Digit " + std::to_string(i)).c_str(), hud, {0.25f + 0.55f * static_cast<float>(i), 0.0f, 0.0f}, d);
        }
    }
    {
        SpriteRenderer banner;
        banner.texture = "Textures/clear.png";
        banner.order = 110;
        const EntityId id = sprite("Clear Banner", cam, {0.0f, 1.5f, 0.0f}, banner);
        s.transform(id).scale = {1.5f, 1.5f, 1.0f};
        s.info(id).active = false; // goal.lua shows it
    }

    // --- Music ---
    {
        const EntityId music = s.create("Music");
        AudioSource src;
        src.clip = "Audio/music.wav";
        src.volume = 0.35f;
        src.loop = true;
        s.set(music, src);
    }
    return s;
}

Scene makePhysicsDemo() {
    enum : i32 { Grass = 0, Dirt = 1, GrassL = 3, GrassR = 4, DirtDeep = 5, StoneBrick = 6, PlatM = 9, Crate = 11,
                 WaterTop = 14, Water = 15, Sign = 19, Back0 = 24 };
    Scene s("Physics");
    constexpr i32 kRight = 48; // the last column

    // --- Level: ground with one pit (x 12..19), walls, and a tall ledge in the low-gravity zone ---
    Tilemap tm;
    tm.tileset = "Textures/tileset.png";
    TileLayer ground;
    ground.name = "Ground";
    ground.collision = true;
    TileLayer decor;
    decor.name = "Decor";
    decor.order = 5;
    for (auto [x0, x1] : {std::pair{0, 11}, std::pair{20, kRight - 1}}) {
        ground.fillRect(x0, -1, x1, -1, Grass);
        ground.fillRect(x0, -3, x1, -2, Dirt);
        ground.fillRect(x0, -4, x1, -4, DirtDeep);
    }
    ground.set(11, -1, GrassR);
    ground.set(20, -1, GrassL);
    decor.fillRect(12, -3, 19, -3, WaterTop);
    decor.fillRect(12, -4, 19, -4, Water);
    ground.fillRect(-1, -4, -1, 14, StoneBrick);
    ground.fillRect(kRight, -4, kRight, 14, StoneBrick);
    ground.fillRect(28, 0, 29, 7, StoneBrick); // 8 tall: out of reach of a normal jump, easy in low gravity
    for (const i32 x : {3, 22, 34}) decor.set(x, 0, Sign);
    tm.layers = {ground, decor};
    const EntityId level = s.create("Level");
    s.set(level, std::move(tm));
    s.info(level).tag = "Ground";

    auto tile = [](i32 frame, i32 order) {
        SpriteRenderer sr;
        sr.texture = "Textures/tileset.png";
        sr.columns = 8;
        sr.rows = 4;
        sr.firstFrame = frame;
        sr.order = order;
        return sr;
    };
    auto object = [&](const char* name, EntityId parent, vec3 pos, SpriteRenderer sr) {
        const EntityId e = s.create(name, parent);
        s.transform(e).position = pos;
        s.set(e, std::move(sr));
        return e;
    };
    auto coin = [&](EntityId parent, vec2 at) {
        SpriteRenderer sr;
        sr.texture = "Textures/coin.png";
        sr.columns = 4;
        sr.frameCount = 4;
        sr.fps = 8.0f;
        sr.order = 8;
        const EntityId e = object("Coin", parent, {at.x, at.y, 0.0f}, sr);
        s.info(e).name = s.uniqueName("Coin", parent);
        s.info(e).tag = "Collectible";
        Collider2D trigger;
        trigger.shape = ColliderShape2D::Circle;
        trigger.radius = 0.3f;
        trigger.sensor = true;
        s.set(e, trigger);
        addScript(s, e, ScriptLanguage::Lua, "Scripts/coin.lua");
    };
    auto withScript = [&](EntityId e, const char* path, std::vector<ScriptProperty> props) {
        ScriptEntry& entry = addScript(s, e, ScriptLanguage::Lua, path);
        entry.properties = std::move(props);
    };
    auto number = [](const char* name, double v) { return ScriptProperty{name, ScriptValueType::Number, v, false, {}, {}}; };
    auto vector = [](const char* name, vec3 v) { return ScriptProperty{name, ScriptValueType::Vector, 0.0, false, {}, v}; };

    // --- Player (the platformer's) ---
    {
        SpriteRenderer p;
        p.texture = "Textures/player.png";
        p.columns = 6;
        p.order = 10;
        const EntityId e = object("Player", kNoEntity, {1.5f, 0.5f, 0.0f}, p);
        s.info(e).tag = "Player";
        s.set<RigidBody2D>(e);
        Collider2D col;
        col.shape = ColliderShape2D::Capsule;
        col.size = {0.5f, 0.9f};
        col.offset = {0.0f, -0.05f};
        col.friction = 0.0f;
        s.set(e, col);
        addScript(s, e, ScriptLanguage::Lua, "Scripts/player.lua");
    }

    // --- 1. Coins at foot height (the ground check skips triggers) under a one-way platform ---
    const EntityId coins = s.create("Coins");
    for (const float x : {5.5f, 6.5f, 7.5f, 8.5f}) coin(coins, {x, 0.45f});
    {
        const EntityId e = object("One-Way Platform", kNoEntity, {7.0f, 2.75f, 0.0f}, tile(PlatM, 2));
        s.transform(e).scale = {4.0f, 0.5f, 1.0f};
        Collider2D col; // the plank: the top fifth of the tile
        col.size = {1.0f, 0.4f};
        col.offset = {0.0f, 0.3f};
        col.oneWay = true;
        s.set(e, col);
        for (const float x : {5.5f, 6.5f, 7.5f, 8.5f}) coin(coins, {x, 3.6f});
    }

    // --- 2. A moving platform over the pit ---
    {
        const EntityId e = object("Moving Platform", kNoEntity, {13.5f, -0.25f, 0.0f}, tile(PlatM, 2));
        s.transform(e).scale = {3.0f, 0.5f, 1.0f};
        RigidBody2D rb;
        rb.type = physics::BodyType::Kinematic;
        s.set(e, rb);
        Collider2D col; // the plank
        col.size = {1.0f, 0.4f};
        col.offset = {0.0f, 0.3f};
        s.set(e, col);
        withScript(e, "Scripts/mover.lua", {vector("offset", {5.0f, 0.0f, 0.0f}), number("period", 5.0)});
    }

    // --- 3. A low-gravity zone, with a coin on the tall ledge ---
    {
        SpriteRenderer tint = tile(Back0, -5);
        tint.color = {0.45f, 0.65f, 1.0f, 0.22f};
        const EntityId e = object("Low Gravity Zone", kNoEntity, {27.0f, 6.0f, 0.0f}, tint);
        s.transform(e).scale = {8.0f, 12.0f, 1.0f};
        Collider2D trigger;
        trigger.sensor = true;
        s.set(e, trigger);
        withScript(e, "Scripts/gravity_zone.lua", {});
        coin(coins, {28.5f, 8.6f});
        coin(coins, {29.5f, 8.6f});
    }

    // --- 4. A fast ball (Continuous) against a thin wall moving up and down ---
    {
        SpriteRenderer ball;
        ball.texture = "Textures/coin.png";
        ball.columns = 4;
        ball.color = {1.0f, 0.55f, 0.35f, 1.0f};
        ball.order = 9;
        const EntityId e = object("Fast Ball", kNoEntity, {36.0f, 2.5f, 0.0f}, ball);
        RigidBody2D rb;
        rb.gravityScale = 0.0f;
        rb.continuous = true;
        s.set(e, rb);
        Collider2D col;
        col.shape = ColliderShape2D::Circle;
        col.radius = 0.25f;
        col.restitution = 1.0f;
        col.friction = 0.0f;
        s.set(e, col);
        withScript(e, "Scripts/launcher.lua", {});

        const EntityId wall = object("Moving Wall", kNoEntity, {42.0f, 2.5f, 0.0f}, tile(Crate, 3));
        s.transform(wall).scale = {0.2f, 4.0f, 1.0f};
        RigidBody2D wrb;
        wrb.type = physics::BodyType::Kinematic;
        s.set(wall, wrb);
        s.set<Collider2D>(wall);
        withScript(wall, "Scripts/mover.lua", {vector("offset", {0.0f, 1.5f, 0.0f}), number("period", 1.2)});
    }

    // --- Game camera (following the player, inside this level), the sky and the score HUD ---
    const EntityId cam = s.create("Game Camera");
    s.transform(cam).position = {8.0f, 3.5f, 0.0f};
    s.info(cam).tag = "MainCamera";
    {
        CameraComponent c;
        c.mode = CameraComponent::Mode::Orthographic2D;
        c.viewHeight = 11.0f;
        s.set(cam, c);
        followPlayer(s, cam, static_cast<float>(kRight) + 1.0f);
    }
    addSky(s);
    const EntityId hud = s.create("HUD", cam);
    addScript(s, hud, ScriptLanguage::Lua, "Scripts/hud.lua");
    {
        SpriteRenderer icon;
        icon.texture = "Textures/coin.png";
        icon.columns = 4;
        icon.order = 100;
        object("Coin Icon", hud, {0.0f, 0.0f, 0.0f}, icon);
        for (int i = 1; i <= 3; ++i) {
            SpriteRenderer d;
            d.texture = "Textures/digits.png";
            d.columns = 10;
            d.order = 100;
            object(("Digit " + std::to_string(i)).c_str(), hud, {0.25f + 0.55f * static_cast<float>(i), 0.0f, 0.0f}, d);
        }
    }
    return s;
}

// The effects demonstration (polish 5.7, D-144): a night walk past each particle preset, a lamp whose light the
// crates, a moving box, the player and a brick wall shadow, a key-triggered explosion, and a pond that reflects it
// all. Played through by tests/playtest (the Effects tests).
Scene makeEffectsDemo() {
    enum : i32 { Grass = 0, Dirt = 1, GrassL = 3, GrassR = 4, DirtDeep = 5, StoneBrick = 6, Crate = 11, WaterTop = 14,
                 Water = 15, Sign = 19 };
    Scene s("Effects");
    constexpr i32 kRight = 56; // the last column
    constexpr i32 kPond0 = 30, kPond1 = 39; // the pond's columns

    // --- Level: ground with a pond, side walls, and a brick wall that casts shadows ---
    Tilemap tm;
    tm.tileset = "Textures/tileset.png";
    tm.normalMap = "Textures/tileset_normal.png"; // the lamps show the bricks and the ground (D-458)
    TileLayer ground;
    ground.name = "Ground";
    ground.collision = true;
    TileLayer walls; // the tiles that cast shadows: a whole ground that cast would darken only its far half (D-141)
    walls.name = "Walls";
    walls.collision = true;
    walls.castsShadows = true;
    TileLayer decor;
    decor.name = "Decor";
    decor.order = 5;
    for (auto [x0, x1] : {std::pair{0, kPond0 - 1}, std::pair{kPond1 + 1, kRight - 1}}) {
        ground.fillRect(x0, -1, x1, -1, Grass);
        ground.fillRect(x0, -3, x1, -2, Dirt);
        ground.fillRect(x0, -4, x1, -4, DirtDeep);
    }
    ground.set(kPond0 - 1, -1, GrassR);
    ground.set(kPond1 + 1, -1, GrassL);
    ground.fillRect(kPond0, -4, kPond1, -4, DirtDeep); // the pond's floor, under the water
    decor.fillRect(kPond0, -1, kPond1, -1, WaterTop);
    decor.fillRect(kPond0, -3, kPond1, -2, Water);
    ground.fillRect(-1, -4, -1, 14, StoneBrick);
    ground.fillRect(kRight, -4, kRight, 14, StoneBrick);
    walls.fillRect(24, 0, 24, 2, StoneBrick); // a low wall the lamp's light falls over
    for (const i32 x : {2, 26, 44}) decor.set(x, 0, Sign);
    tm.layers = {ground, walls, decor};
    const EntityId level = s.create("Level");
    s.set(level, std::move(tm));
    s.info(level).tag = "Ground";

    auto tile = [](i32 frame, i32 order) {
        SpriteRenderer sr;
        sr.texture = "Textures/tileset.png";
        sr.columns = 8;
        sr.rows = 4;
        sr.firstFrame = frame;
        sr.order = order;
        return sr;
    };
    auto object = [&](const char* name, EntityId parent, vec3 pos) {
        const EntityId e = s.create(name, parent);
        s.transform(e).position = pos;
        return e;
    };
    auto withScript = [&](EntityId e, const char* path, std::vector<ScriptProperty> props) {
        ScriptEntry& entry = addScript(s, e, ScriptLanguage::Lua, path);
        entry.properties = std::move(props);
    };
    auto number = [](const char* name, double v) { return ScriptProperty{name, ScriptValueType::Number, v, false, {}, {}}; };
    auto vector = [](const char* name, vec3 v) { return ScriptProperty{name, ScriptValueType::Vector, 0.0, false, {}, v}; };
    auto effect = [&](const char* name, ParticlePreset preset, vec3 pos) {
        const EntityId e = object(name, kNoEntity, pos);
        ParticleEmitter2D emitter;
        applyParticlePreset(emitter, preset);
        s.set(e, emitter);
        return e;
    };

    // --- Player (the platformer's), casting a shadow from its capsule ---
    {
        const EntityId e = object("Player", kNoEntity, {1.5f, 0.5f, 0.0f});
        SpriteRenderer p;
        p.texture = "Textures/player.png";
        p.columns = 6;
        p.order = 10;
        s.set(e, p);
        s.info(e).tag = "Player";
        s.set<RigidBody2D>(e);
        Collider2D col;
        col.shape = ColliderShape2D::Capsule;
        col.size = {0.5f, 0.9f};
        col.offset = {0.0f, -0.05f};
        col.friction = 0.0f;
        s.set(e, col);
        s.set<ShadowCaster2D>(e, {});
        addScript(s, e, ScriptLanguage::Lua, "Scripts/player.lua");
    }

    // --- 1. The looping presets in a row: fire on a brazier, smoke above it, sparks, magic, dust; rain overhead ---
    effect("Fire", ParticlePreset::Fire, {5.0f, -0.1f, 0.0f});
    effect("Smoke", ParticlePreset::Smoke, {5.0f, 0.4f, 0.0f});
    effect("Sparks", ParticlePreset::Sparks, {9.0f, 0.0f, 0.0f});
    effect("Magic", ParticlePreset::Magic, {13.0f, 0.8f, 0.0f});
    effect("Dust", ParticlePreset::Dust, {17.0f, -0.4f, 0.0f});
    {
        const EntityId rain = effect("Rain", ParticlePreset::Rain, {48.0f, 8.0f, 0.0f});
        s.get<ParticleEmitter2D>(rain)->spawnArea = {14.0f, 0.2f};
    }
    {
        Light2D glow; // the brazier's light
        glow.color = {1.0f, 0.6f, 0.3f};
        glow.radius = 3.5f;
        glow.intensity = 1.4f;
        s.set(object("Brazier Light", kNoEntity, {5.0f, 0.2f, 0.0f}), glow);
    }

    // --- 2. A lamp with shadows: crates, a box that moves through the light, the brick wall, the player ---
    {
        const EntityId lamp = object("Lamp", kNoEntity, {21.0f, 3.0f, 0.0f});
        Light2D light;
        light.color = {1.0f, 0.82f, 0.55f};
        light.radius = 9.0f;
        light.intensity = 1.6f;
        light.shadows = true;
        s.set(lamp, light);
        const EntityId flame = effect("Lamp Flame", ParticlePreset::Fire, {21.0f, 3.0f, 0.0f});
        s.get<ParticleEmitter2D>(flame)->startSize = 0.18f;
        for (const float x : {19.0f, 22.5f}) {
            const EntityId crate = object("Crate", kNoEntity, {x, 0.5f, 0.0f});
            s.info(crate).name = s.uniqueName("Crate", kNoEntity);
            s.set(crate, tile(Crate, 3));
            s.set<Collider2D>(crate);
            s.set<ShadowCaster2D>(crate, {});
        }
        const EntityId box = object("Moving Box", kNoEntity, {18.0f, 4.5f, 0.0f});
        s.set(box, tile(Crate, 3));
        s.transform(box).scale = {0.8f, 0.8f, 1.0f};
        s.set<ShadowCaster2D>(box, {.useCollider = false, .size = {1.0f, 1.0f}});
        withScript(box, "Scripts/mover.lua", {vector("offset", {6.0f, 0.0f, 0.0f}), number("period", 6.0)});
    }

    // --- 3. An explosion on E: a one-shot (it goes off once as the scene starts), then ready for the key ---
    {
        const EntityId e = effect("Explosion", ParticlePreset::Explosion, {27.0f, 1.0f, 0.0f});
        ParticleEmitter2D& boom = *s.get<ParticleEmitter2D>(e);
        boom.loop = false;
        boom.whenDone = ParticleEmitter2D::ParticleDone::Nothing; // kept, for restart_particles()
        withScript(e, "Scripts/burst.lua", {});
    }

    // --- 4. The pond: reflects a lantern, its sparkles and whoever stands on the bank ---
    {
        const EntityId pond = object("Pond", kNoEntity, {(kPond0 + kPond1 + 1) * 0.5f, -1.5f, 0.0f});
        Water2D water;
        water.size = {static_cast<float>(kPond1 - kPond0 + 1), 3.0f};
        water.tint = {0.55f, 0.75f, 1.0f, 1.0f};
        water.strength = 0.8f;
        water.fade = 0.25f;
        water.rippleAmplitude = 0.04f;
        water.order = 6; // over the water tiles
        s.set(pond, water);
        Light2D moon; // something bright above the pond to see in it
        moon.color = {0.7f, 0.8f, 1.0f};
        moon.radius = 4.0f;
        moon.intensity = 1.2f;
        s.set(object("Lantern", kNoEntity, {34.0f, 2.2f, 0.0f}), moon); // under the band's top, 3 up
        effect("Lantern Magic", ParticlePreset::Magic, {34.0f, 2.2f, 0.0f});
    }

    // --- Game camera: night, with bloom ---
    const EntityId cam = s.create("Game Camera");
    s.transform(cam).position = {8.0f, 3.5f, 0.0f};
    s.info(cam).tag = "MainCamera";
    {
        CameraComponent c;
        c.mode = CameraComponent::Mode::Orthographic2D;
        c.viewHeight = 11.0f;
        c.resolution = {320.0f, 180.0f}; // with bars where the window has another shape (D-458)
        c.ambientColor = {0.22f, 0.24f, 0.38f};
        c.bloomStrength = 0.6f;
        s.set(cam, c);
        followPlayer(s, cam, static_cast<float>(kRight) + 1.0f);
    }
    addSky(s);
    return s;
}

} // namespace ayana::scene
