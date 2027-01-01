#pragma once

// The script API: what gameplay code can do, as plain C++ functions (M3, D-053).
//
// Every function here is marked AYANA_FUNCTION and so is described in the reflection manifest
// (ayana-manifest.json): its group and name in scripts, parameters, defaults and the doc comment above it.
// The Lua bindings call these functions; the C# and C++ bindings and the Luau type definitions are generated
// from the manifest (M3 step 5). Component data (self.SpriteRenderer.fps) isn't listed here: scripts reach
// every reflected component through the registry (D-035).
//
// Attributes: Group = the table or type the function belongs to in scripts (Entity, scene, input, physics,
// game, audio, global); Name = its name there; Property = a property of an Entity (the getter; the setter adds
// Setter); Method = an Entity method. Lua details: Varargs (the last string parameter takes every argument,
// joined with spaces: print(a, b)), Alias = another name, CustomLua (the Lua binding is hand-written), NoLua
// (C ABI, C# and C++ only). Step: it gives a value and also does something, or gives another one each time. Flow (D-425)
// runs it once, in its turn, and keeps what it gave; one without the mark is asked again wherever its value is used.
//
// Errors: a function that can't do what was asked calls ctx.fail(message) and returns a default value. The
// binding turns the message into a script error (Lua: an error with the script's file and line).

#include "ayana/core/Types.h"
#include "ayana/math/Math.h"
#include "ayana/platform/Input.h"
#include "ayana/platform/InputNames.h"
#include "ayana/reflect/Annotations.h"
#include "ayana/render/MadePicture.h"
#include "ayana/scene/Components.h"
#include "ayana/scene/Scene.h"
#include "ayana/scene/Animation2D.h"
#include "ayana/scene/Animation3D.h"
#include "ayana/scene/DebugDraw.h"
#include "ayana/scene/LevelPlan.h"
#include "ayana/scene/Terrain.h"
#include "ayana/scene/Terrain3D.h"
#include "ayana/scene/Timeline.h"
#include "ayana/scene/Ui.h"

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ayana::platform {
class InputActions;
class InputState;
}
namespace ayana::assets {
class Mods;
class AssetDatabase;
}
namespace ayana::audio {
class AudioEngine;
}
namespace ayana::scene {
class PhysicsSystem2D;
class Physics3D;
class SenseSystem;
class BehaviorSystem;
class NavigationSystem;
class SimulationSystem;
}
namespace ayana::reflect {
struct TypeInfo;
}

namespace ayana::scripting {
class SaveData; // SaveData.h
class Analytics; // Analytics.h
class Online;    // Online.h
}

namespace ayana::scripting::api {

using scene::EntityId;

// A value an event carries between scripts of any language (M3-G step 4, D-170): nil, a bool, a number, a string,
// a vector or an entity. The C ABI passes it as its parts (events_emit, the behaviour protocol's ayana_invoke).
struct CallbackValue {
    enum class Kind : i32 { Nil = 0, Bool = 1, Number = 2, String = 3, Vector = 4, Entity = 5 };
    Kind kind = Kind::Nil;
    double number = 0.0; // Number; Bool: 1 or 0
    math::vec3 vector{};
    EntityId entity = scene::kNoEntity;
    std::string text;
};

// A tween (M3-G step 12, D-184), as tween_start checked it.
struct TweenSpec {
    EntityId target = scene::kNoEntity;
    std::string field;       // "position", "scale.y", "SpriteRenderer.color.a", ...
    bool vector = false;     // the value is `to` (a vector) rather than `number`
    double number = 0.0;
    math::vec3 to{};
    double seconds = 0.0;
    scene::UiEase ease = scene::UiEase::Linear;
    double delay = 0.0;
    i32 plays = 1;           // 0: forever
    bool yoyo = false;       // every other play runs backwards
};

// The game's display settings (M3-G step 19, D-191), as scripts see and ask for them. The host applies a request.
struct DisplaySettings {
    bool fullscreen = false;
    i32 width = 1280, height = 720; // the window, in points (in fullscreen, the screen's)
    bool vsync = true;
    float frameRateCap = 0.0f;      // frames a second; 0: none
};

// The parts of a running game the API can't reach through the scene alone (the script runtime implements it).
class Host {
public:
    virtual ~Host() = default;
    virtual EntityId spawn(EntityId templ, std::optional<math::vec3> position) = 0;
    virtual void destroy(EntityId e) = 0;   // at the end of the current update
    virtual void playSound(EntityId e) = 0; // the entity's Audio Source
    virtual void stopSound(EntityId e) = 0;
    virtual void restart() = 0;             // after the current update
    virtual void quit() = 0;                // after the current update: the player exits, the editor stops Play
    // Scripts (D-097), by handle; 0 is no script.
    virtual u64 scriptHandle(EntityId e, scene::ScriptLanguage language, i32 index) = 0;
    virtual u64 addScript(EntityId e, scene::ScriptLanguage language, std::string_view source) = 0;
    virtual bool removeScript(EntityId e, u64 handle) = 0;
    // Timers and events (M3-G step 4, D-170, D-176). `script` owns the callback (0: the Lua Console). C# and C++
    // keep the function under the id this returns; Lua passes its registry reference as `token`. Ids are never 0.
    virtual i64 startTimer(u64 script, double seconds, bool repeat, i64 token) = 0;
    virtual i64 startFrameTimer(u64 script, i64 frames, i64 token) = 0; // fires `frames` updates from now
    virtual bool cancelTimer(i64 timer) = 0;
    virtual i64 subscribe(u64 script, std::string_view name, i64 token) = 0;
    virtual bool unsubscribe(i64 handler) = 0;
    virtual i32 emit(std::string_view name, const CallbackValue& value) = 0;
    virtual bool callMethod(EntityId e, std::string_view method) = 0; // on the object's scripts (D-411); false if none has it
    // Scenes (M3-G step 6, D-178). The scene file is read now (false: ctx.fail says why); the switch happens
    // after the current update.
    virtual bool loadScene(std::string_view path, bool additive) = 0;
    virtual bool unloadScene(std::string_view path) = 0; // false: no such scene is loaded
    virtual std::string currentScene() = 0;
    virtual bool sceneLoaded(std::string_view path) = 0;
    // Loading ahead (D-206). False: ctx.fail says why. Progress: 0 to 1.
    virtual bool preload(std::string_view path) = 0;
    virtual float preloadProgress(std::string_view path) = 0;
    virtual void setKeepOnLoad(EntityId e, bool keep) = 0; // on the object's root, with everything under it
    virtual bool keepsOnLoad(EntityId e) = 0;
    // Prefabs and objects (M3-G step 7, D-179). A prefab's copy, its scripts started; kNoEntity with ctx.fail.
    virtual EntityId instantiate(std::string_view path, std::optional<math::vec3> position, std::optional<float> degrees,
                                 EntityId parent) = 0;
    virtual void destroyAfter(EntityId e, double seconds) = 0; // after `seconds` of game time
    // Raw input (M3-G step 9): rumbles a gamepad (InputState::padId). False if it can't.
    virtual bool rumble(u32 gamepadId, float low, float high, float seconds) = 0;
    // Walking (M3-G step 17): the object goes through `points` at `speed` units a second, from the next frame.
    virtual void walk(EntityId e, std::vector<math::vec3> points, float speed) = 0;
    virtual bool walking(EntityId e) = 0;
    virtual void stopWalking(EntityId e) = 0;
    // Tweens (M3-G step 12, D-184). `token`: Lua's function reference, or (C#, C++) 1 when the language keeps a
    // "when done" function under the id; 0: nothing to call. Ids share the timers' numbering.
    virtual i64 startTween(u64 script, const TweenSpec& spec, i64 token) = 0;
    virtual bool stopTween(i64 tween, bool finish) = 0; // finish: jumps to the end and calls "when done"
    virtual bool tweenRunning(i64 tween) = 0;
    virtual i32 stopTweens(EntityId target) = 0;
};

// Who hears what a watched Flow graph does (TODO 8.7, D-429): the editor's Flow panel. Only the copies of scripts it makes for watching call it.
class FlowWatcher {
public:
    virtual ~FlowWatcher() = default;
    virtual void at(EntityId object, std::string_view graph, i32 node) = 0;
    virtual void value(EntityId object, std::string_view graph, i32 node, std::string_view output, CallbackValue value) = 0;
};

// What the API functions act on. ScriptSystem owns one per VM.
struct Context {
    scene::Scene* scene = nullptr;
    scene::SimulationSystem* simulation = nullptr; // every physics there is; null outside Play mode
    scene::Physics3D* physics3D = nullptr;         // the 3D one; null when there is none
    scene::SenseSystem* senses = nullptr;          // who notices whom (D-410); null outside Play mode
    scene::BehaviorSystem* behaviors = nullptr;    // behavior trees (D-411); the same
    scene::NavigationSystem* navigation = nullptr; // who walks on 3D Navigation Meshes; null outside Play mode
    scene::PhysicsSystem2D* physics = nullptr;     // the 2D one, for the 2D functions; null when there is none
    const platform::InputState* input = nullptr; // null: no input (the Console VM)
    bool inputEnabled = true;                    // false while the editor has keyboard focus
    audio::AudioEngine* audio = nullptr;
    Host* host = nullptr;
    const assets::AssetDatabase* assets = nullptr; // the project's files: assets.read_text
    render::MadePictures pictures;                 // texture.* (D-375): the host hands them to its TextureCache
    std::map<std::string, scene::LevelPlan, std::less<>> plans; // levels.* (D-380), by name
    SaveData* save = nullptr; // save.* (M3-G step 8): ScriptSystem's store
    assets::Mods* mods = nullptr;   // mods.* (D-408), the player's; null when the game doesn't allow them
    FlowWatcher* flow = nullptr;    // the editor's, while it plays; null in a game
    Analytics* analytics = nullptr; // analytics.* (D-383), ScriptSystem's
    platform::InputActions* actions = nullptr; // input.action_* (M3-G step 10): ScriptSystem's
    Online* online = nullptr;                  // net.* (D-401), ScriptSystem's; null outside Play mode
    std::optional<math::vec3> pointerWorld;    // another player's mouse (D-401), while their object's script runs
    CallbackValue taken;                       // what net_take found
    math::vec2 viewSize{16.0f, 9.0f}; // the game camera's visible size in world units
    double startTime = 0.0;           // steady-clock seconds when scripting started
    std::optional<double> simulatedTime; // set: time() returns it (headless playtests: deterministic, D-055)

    // The game's screen (M3-G step 9), as the host shows it: input.mouse_position / mouse_world.
    math::vec2 screenSize{1920.0f, 1080.0f}; // pixels
    float screenDensity = 1.0f;              // pixels per point
    math::vec2 pointer{};                    // the mouse, in pixels from the screen's top left
    bool cursorVisible = true;               // what scripts asked for; the host applies it
    bool cursorLocked = false;

    // The camera and the screen (M3-G step 11, D-183). ScriptSystem writes zoom and the shake into the scene's
    // CameraEffects each frame; the host draws the fade over the game.
    float cameraZoom = 1.0f;
    float shakeStrength = 0.0f, shakeSeconds = 0.0f;
    double shakeStart = 0.0;   // game time
    math::vec3 fadeColor{};    // sRGB, 0 to 1
    float fadeFrom = 0.0f, fadeTo = 0.0f, fadeSeconds = 0.0f;
    double fadeStart = 0.0;    // realTime: fades run while the game is paused
    double realTime = 0.0;     // unscaled seconds since the scripts started (runFrame)

    // Audio (M3-G step 13, D-185): what scripts set, kept here so it reads back without an audio device (headless).
    float volumes[4] = {1.0f, 1.0f, 1.0f, 1.0f}; // master, music, effects, voice
    struct MusicTrack {
        std::string path;
        u32 voice = 0;
        float from = 0.0f, to = 1.0f; // the fade's gain
        double start = 0.0;           // realTime
        float seconds = 0.0f;
    };
    MusicTrack music;                    // the track that's playing (or fading in); path "" when none
    std::vector<MusicTrack> musicLeaving; // fading out
    float musicVolume = 1.0f;             // music.set_volume: the track's own gain, under the Music group's

    // Debug drawing (M3-G step 14, D-186): ScriptSystem's shapes; off in a release player (debugDrawing false).
    scene::DebugDraw* debug = nullptr;
    bool debugDrawing = true;

    // Tilemaps scripts changed (M3-G step 16): ScriptSystem rebuilds their collision before the next physics step.
    std::vector<EntityId> changedTilemaps;
    scene::Grounds* grounds = nullptr;         // landscapes (D-367): ScriptSystem's
    scene::TerrainLibrary* terrains = nullptr; // the tilesets' terrains (D-222): ScriptSystem's
    // The last path_find's points (M3-G step 17), read with path_point.
    std::vector<math::vec3> path;
    // Sprite animation (M3-G step 18): ScriptSystem's animators.
    scene::AnimatorSystem2D* animators = nullptr;
    scene::AnimatorSystem3D* animators3D = nullptr; // TODO 3.6
    scene::TimelineSystem* timelines = nullptr;     // TODO 5.14
    // Display settings and strings (M3-G step 19): what the host reported, changed by requests (each setter counts
    // one in displayVersion, which the host compares with the last it applied).
    DisplaySettings display;
    u32 displayVersion = 0;

    scene::PlanRandom random; // game.random: ScriptSystem seeds it

    // Game time (M3-G step 3, D-175): ScriptSystem::runFrame advances it once a frame.
    float timeScale = 1.0f;     // game.set_time_scale: 0 stops the game's clock, 0.3 is slow motion
    bool paused = false;        // game.pause(): the clock stops; on_update still runs (to resume)
    float frameScale = 1.0f;    // the scale this frame runs at (0 while paused), fixed when the frame starts
    float delta = 0.0f;         // this frame's seconds, scaled
    float unscaledDelta = 0.0f; // this frame's real seconds
    double gameTime = 0.0;      // the scaled seconds played so far
    i64 frame = 0;              // frames since the game started (1 in the first on_update)
    // Game feel (TODO 4.7, D-279): a hit-stop runs game time at hitStopScale until realTime reaches hitStopUntil;
    // squashes spring objects back to their own scale.
    double hitStopUntil = 0.0;
    float hitStopScale = 0.0f;
    struct Squash {
        EntityId entity = scene::kNoEntity;
        math::vec3 rest{1.0f, 1.0f, 1.0f}; // the scale it springs back to
        float amount = 0.0f;
        float seconds = 0.0f;
        double start = 0.0; // game time
    };
    std::vector<Squash> squashes;

    std::string error; // the last failure, for the binding to raise
    void fail(std::string message) {
        if (error.empty()) error = std::move(message);
    }
    bool failed() const { return !error.empty(); }
    std::string takeError() { return std::exchange(error, {}); }
};

// A physics.raycast hit.
AYANA_STRUCT()
struct RaycastHit {
    EntityId entity;          // the object hit
    math::vec3 point{};       // where, in world space
    math::vec3 normal{};      // the surface normal there
    float fraction = 0.0f;    // 0 at `from`, 1 at `to`
};

// What's under a point of the screen, seen through a 3D camera (camera.screen_ray, TODO 2.7).
AYANA_STRUCT()
struct ScreenRay {
    math::vec3 origin{};              // on the camera's near plane
    math::vec3 direction{0, 0, -1}; // one unit long
};

// One of an object's contacts (entity:contact, M3-G step 15).
AYANA_STRUCT()
struct Contact2D {
    EntityId entity;     // the object touching it
    math::vec3 point{};  // where, in world space
    math::vec3 normal{}; // the way this object is pushed (away from the other)
};

// The reflected component type scripts may use by this name (not Transient, e.g. the Hierarchy), or null.
const reflect::TypeInfo* scriptableComponent(std::string_view name);
// A field tweens can animate (M3-G step 12): "position", "rotation" (degrees), "scale", each with ".x" / ".y" /
// ".z", or "Component.field" with a number or vector field, and ".x" ... ".w" (or ".r" ... ".a") of a vector one.
// Reads it into `number` or `vector` (`isVector` says which); false with `error` if there's no such field.
bool tweenRead(Context& ctx, EntityId e, std::string_view field, bool& isVector, double& number, math::vec3& vector,
               std::string& error);
// Writes it (a vec4 field keeps its w when given a vector; a vec2 its x and y).
void tweenWrite(Context& ctx, EntityId e, std::string_view field, double number, math::vec3 vector);

// Puts the script volumes (ctx.volumes) into the audio engine: each group at its volume times the master (the
// engine's own master stays the host's, which mutes scripted runs). Then the music's gains.
void applyVolumes(Context& ctx);
// Moves the music's fades on (ctx.realTime) and stops the tracks that faded out. Once a frame.
void updateMusic(Context& ctx);

// Squash and stretch (D-279): each object's scale this frame, from game time; once a frame, after it advances.
void advanceSquashes(Context& ctx);
// Gameplay rewind (D-285): what each recording object is like now, once a frame after physics.
void recordRewinds(Context& ctx);

// Timelines (D-365): tells scripts of the events they reached (events.on), and plays the sounds.
void deliverTimelineEvents(Context& ctx, const std::vector<scene::TimelineSystem::Event>& events);
void runBehaviors(Context& ctx, float dt); // a frame of the behavior trees (D-411, ApiAi.cpp)
void syncBody(Context& ctx, EntityId e);   // its physics body, after it was put somewhere

// The camera shake's offset now (world units) and the screen fade's alpha now (M3-G step 11).
math::vec2 cameraShakeOffset(const Context& ctx);
float screenFadeAlpha(const Context& ctx);

// Keys, mouse buttons and gamepad controls by their script names ("a", "space", "left", ...; platform/InputNames.h).
using platform::keyFromName;
using platform::mouseButtonFromName;
using platform::padAxisFromName;
using platform::padButtonFromName;

// --- Entity: properties ------------------------------------------------------------------------------------

/// The object's name, as shown in the Hierarchy.
AYANA_FUNCTION(Group = Entity, Property = name)
std::string entity_name(Context& ctx, EntityId e);
AYANA_FUNCTION(Group = Entity, Property = name, Setter)
void entity_set_name(Context& ctx, EntityId e, std::string_view name);

/// A free-form label ("Player", "Enemy"), set in the Inspector; scene.find_tag looks for it.
AYANA_FUNCTION(Group = Entity, Property = tag)
std::string entity_tag(Context& ctx, EntityId e);
AYANA_FUNCTION(Group = Entity, Property = tag, Setter)
void entity_set_tag(Context& ctx, EntityId e, std::string_view tag);

/// A number that identifies the object while the game runs.
AYANA_FUNCTION(Group = Entity, Property = id)
i64 entity_id(Context& ctx, EntityId e);

/// Whether the object is active (inactive objects aren't drawn and don't collide).
AYANA_FUNCTION(Group = Entity, Property = active)
bool entity_active(Context& ctx, EntityId e);
AYANA_FUNCTION(Group = Entity, Property = active, Setter)
void entity_set_active(Context& ctx, EntityId e, bool active);

/// The position in world space.
AYANA_FUNCTION(Group = Entity, Property = position)
math::vec3 entity_position(Context& ctx, EntityId e);
AYANA_FUNCTION(Group = Entity, Property = position, Setter)
void entity_set_position(Context& ctx, EntityId e, math::vec3 position);

/// The position relative to the parent.
AYANA_FUNCTION(Group = Entity, Property = local_position)
math::vec3 entity_local_position(Context& ctx, EntityId e);
AYANA_FUNCTION(Group = Entity, Property = local_position, Setter)
void entity_set_local_position(Context& ctx, EntityId e, math::vec3 position);

/// The rotation around Z in degrees (2D), in world space. Setting it keeps the rotation around X and Y.
AYANA_FUNCTION(Group = Entity, Property = rotation)
float entity_rotation(Context& ctx, EntityId e);
AYANA_FUNCTION(Group = Entity, Property = rotation, Setter)
void entity_set_rotation(Context& ctx, EntityId e, float degrees);

/// The rotation around X, Y and Z in degrees (3D), in world space, as the Inspector shows it: Z turns first, then X,
/// then Y. X reads back as -90 to 90, so another way to write the same rotation can come back.
AYANA_FUNCTION(Group = Entity, Property = rotation_3d)
math::vec3 entity_rotation_3d(Context& ctx, EntityId e);
AYANA_FUNCTION(Group = Entity, Property = rotation_3d, Setter)
void entity_set_rotation_3d(Context& ctx, EntityId e, math::vec3 degrees);

/// The way the object faces in world space (3D), one unit long: its -Z, as for cameras and lights.
AYANA_FUNCTION(Group = Entity, Property = forward)
math::vec3 entity_forward(Context& ctx, EntityId e);

/// The object's right side in world space (its X), one unit long.
AYANA_FUNCTION(Group = Entity, Property = right)
math::vec3 entity_right(Context& ctx, EntityId e);

/// The object's top in world space (its Y), one unit long.
AYANA_FUNCTION(Group = Entity, Property = up)
math::vec3 entity_up(Context& ctx, EntityId e);

/// The local scale.
AYANA_FUNCTION(Group = Entity, Property = scale)
math::vec3 entity_scale(Context& ctx, EntityId e);
AYANA_FUNCTION(Group = Entity, Property = scale, Setter)
void entity_set_scale(Context& ctx, EntityId e, math::vec3 scale);

/// The Rigidbody 2D's or 3D's velocity in world units per second (zero without one, or outside Play mode).
AYANA_FUNCTION(Group = Entity, Property = velocity)
math::vec3 entity_velocity(Context& ctx, EntityId e);
/// Sets the Rigidbody 2D's or 3D's velocity (an error without one).
AYANA_FUNCTION(Group = Entity, Property = velocity, Setter)
void entity_set_velocity(Context& ctx, EntityId e, math::vec3 velocity);

/// Whether the Sprite Renderer is mirrored horizontally.
AYANA_FUNCTION(Group = Entity, Property = flip_x)
bool entity_flip_x(Context& ctx, EntityId e);
AYANA_FUNCTION(Group = Entity, Property = flip_x, Setter)
void entity_set_flip_x(Context& ctx, EntityId e, bool flip);

/// Whether the object still exists: false once it's destroyed (a scene load, `destroy`). The one property a
/// destroyed object still answers; the others are an error.
AYANA_FUNCTION(Group = Entity, Property = exists)
bool entity_exists(Context& ctx, EntityId e);

/// The parent object, or nothing at the top of the Hierarchy.
AYANA_FUNCTION(Group = Entity, Property = parent)
std::optional<EntityId> entity_parent(Context& ctx, EntityId e);

/// Whether the object survives `scene.load` (a player, music, a score keeper). It applies to the object's root
/// object, with everything under it.
AYANA_FUNCTION(Group = Entity, Property = keep_on_load)
bool entity_keep_on_load(Context& ctx, EntityId e);
AYANA_FUNCTION(Group = Entity, Property = keep_on_load, Setter)
void entity_set_keep_on_load(Context& ctx, EntityId e, bool keep);

// --- Entity: methods ---------------------------------------------------------------------------------------

/// Turns the object so that its `forward` (-Z) points at a world position (3D), with its top toward `up` (Y if left
/// out). At its own position, it stays as it is.
AYANA_FUNCTION(Group = Entity, Method = look_at)
void entity_look_at(Context& ctx, EntityId e, math::vec3 point, std::optional<math::vec3> up = std::nullopt);

/// Pushes the Rigidbody 2D or 3D (an instant change of velocity scaled by its mass). With a world point `at` off its
/// center, it also turns it.
AYANA_FUNCTION(Group = Entity, Method = apply_impulse)
void entity_apply_impulse(Context& ctx, EntityId e, math::vec3 impulse, std::optional<math::vec3> at = std::nullopt);
/// Breaks its Breakable (D-293) at a point in the world, the pieces that come loose going off at `push` units a second.
/// Broken already: the pieces still standing near the point come loose. False when it has no Breakable, or 3D physics
/// isn't running.
AYANA_FUNCTION(Group = Entity, Method = break_at, Step)
bool entity_break_at(Context& ctx, EntityId e, math::vec3 point, std::optional<math::vec3> push = std::nullopt);
/// Cuts its Cloth (D-462) along the line between two points in the world near it, such as where a sword went in and where
/// it came out. What's no longer held falls. True when something came apart; switching the Cloth off and on mends it.
AYANA_FUNCTION(Group = Entity, Method = cut_cloth, Step)
bool entity_cut_cloth(Context& ctx, EntityId e, math::vec3 from, math::vec3 to);
/// Makes every cell of its Pixel World (D-298) within `radius` of a point in the world into `material`: "empty", "stone",
/// "sand", "water", "wood", "fire" or "smoke". Returns how many cells changed.
AYANA_FUNCTION(Group = Entity, Method = paint_cells, Step)
i32 entity_paint_cells(Context& ctx, EntityId e, math::vec2 point, float radius, std::string_view material);
/// What its Pixel World's cell at a point in the world is made of, as paint_cells names it; empty outside the world.
AYANA_FUNCTION(Group = Entity, Method = pixel_at)
std::string entity_pixel_at(Context& ctx, EntityId e, math::vec2 point);
/// How bright this object's own light is at a point in the world, as lighting.at has it; 0 when it's in its shadow, too far
/// or switched off. An error when it has no Light or Light 2D.
AYANA_FUNCTION(Group = Entity, Method = light_at)
float entity_light_at(Context& ctx, EntityId e, math::vec3 point);
/// The place on its Terrain's ground straight above or below a point in the world: for a point in a cave, its floor. None beside the
/// terrain or in a hole.
AYANA_FUNCTION(Group = Entity, Method = terrain_point)
std::optional<math::vec3> entity_terrain_point(Context& ctx, EntityId e, math::vec3 point);
/// What its Terrain's ground is mostly painted with there: a layer's name, "Grass". In a cave, its walls' layer. Empty beside the terrain.
AYANA_FUNCTION(Group = Entity, Method = terrain_layer)
std::string entity_terrain_layer(Context& ctx, EntityId e, math::vec3 point);
/// Draws its sprite or mesh with another material: a file ("Materials/ice.material"), one of the engine's styles ("engine:Outline",
/// "engine:Flash"...), which goes on top of its own look, or "" for none.
AYANA_FUNCTION(Group = Entity, Method = set_material)
void entity_set_material(Context& ctx, EntityId e, std::string_view material);
/// Gives a setting of its material's shader a value for this object only, in its Material Values: a number in x, a color in x, y
/// and z. The others that share the material stay as they are. A name the shader doesn't
/// have changes nothing.
AYANA_FUNCTION(Group = Entity, Method = set_material_value)
void entity_set_material_value(Context& ctx, EntityId e, std::string_view name, float x, float y = 0.0f, float z = 0.0f, float w = 1.0f);
/// Takes back this object's own value for a setting of its material's shader, so the material's counts again.
AYANA_FUNCTION(Group = Entity, Method = clear_material_value)
void entity_clear_material_value(Context& ctx, EntityId e, std::string_view name);
/// Changes the shape of its model: how much of one of its morph targets ("Smile") there is, from 0 to 1, in its Morph Targets. It counts in place of
/// what its animations say of that one, until `clear_morph`. More than 1 exaggerates.
AYANA_FUNCTION(Group = Entity, Method = set_morph)
void entity_set_morph(Context& ctx, EntityId e, std::string_view name, float value);
/// How much there is of one of its model's morph targets: what `set_morph` or its Morph Targets say, else its animations.
AYANA_FUNCTION(Group = Entity, Method = morph)
float entity_morph(Context& ctx, EntityId e, std::string_view name);
/// Gives one of its model's morph targets back to its animations, or to how the model was made. Without a name, all of them.
AYANA_FUNCTION(Group = Entity, Method = clear_morph)
void entity_clear_morph(Context& ctx, EntityId e, std::string_view name = "");
/// The name of one of its model's morph targets, counted from 1; "" after the last one. To go through them all.
AYANA_FUNCTION(Group = Entity, Method = morph_name)
std::string entity_morph_name(Context& ctx, EntityId e, i32 number);
/// Turns a bone of its Sprite Skin (D-299) by `degrees`, counter-clockwise, on top of what its clips do: to aim an arm or
/// a head. It stays turned until it's set again; 0 lets the clips have it all. False when it has no such bone.
AYANA_FUNCTION(Group = Entity, Method = turn_bone, Step)
bool entity_turn_bone(Context& ctx, EntityId e, std::string_view bone, float degrees);

/// Pushes the Rigidbody 2D with a force over the next physics step: call it from on_fixed_update to keep pushing.
/// With a world point `at` off its center, it also turns it.
AYANA_FUNCTION(Group = Entity, Method = apply_force)
void entity_apply_force(Context& ctx, EntityId e, math::vec3 force, std::optional<math::vec3> at = std::nullopt);

/// Turns the Rigidbody 2D with a torque over the next physics step (counter-clockwise when positive).
AYANA_FUNCTION(Group = Entity, Method = apply_torque)
void entity_apply_torque(Context& ctx, EntityId e, float torque);

/// Turns the Rigidbody 2D at once (an instant change of its turning speed, scaled by its inertia).
AYANA_FUNCTION(Group = Entity, Method = apply_angular_impulse)
void entity_apply_angular_impulse(Context& ctx, EntityId e, float impulse);

/// How fast the Rigidbody 2D turns, degrees a second, counter-clockwise.
AYANA_FUNCTION(Group = Entity, Property = angular_velocity)
float entity_angular_velocity(Context& ctx, EntityId e);
AYANA_FUNCTION(Group = Entity, Property = angular_velocity, Setter)
void entity_set_angular_velocity(Context& ctx, EntityId e, float degrees);

/// How fast the Rigidbody 3D turns around each world axis, in degrees per second (zero without one).
AYANA_FUNCTION(Group = Entity, Property = angular_velocity_3d)
math::vec3 entity_angular_velocity_3d(Context& ctx, EntityId e);
AYANA_FUNCTION(Group = Entity, Property = angular_velocity_3d, Setter)
void entity_set_angular_velocity_3d(Context& ctx, EntityId e, math::vec3 degrees);

/// Turns the Rigidbody 3D around the axis `torque` points along, for this step: call it in on_fixed_update.
AYANA_FUNCTION(Group = Entity, Method = apply_torque_3d)
void entity_apply_torque_3d(Context& ctx, EntityId e, math::vec3 torque);

/// The Rigidbody 2D's mass, from its colliders' density and size.
AYANA_FUNCTION(Group = Entity, Property = mass)
float entity_mass(Context& ctx, EntityId e);

/// How many things the object's collider touches now.
AYANA_FUNCTION(Group = Entity, Method = contact_count)
i32 entity_contact_count(Context& ctx, EntityId e);

/// One of the things the object touches (1 to contact_count): the other object, the point, and the normal pushing
/// this one away. In on_collision_enter, the other object's contact says where they met.
AYANA_FUNCTION(Group = Entity, Method = contact)
std::optional<Contact2D> entity_contact(Context& ctx, EntityId e, i32 index);

/// The object's contact with `other`, if they touch.
AYANA_FUNCTION(Group = Entity, Method = contact_with)
std::optional<Contact2D> entity_contact_with(Context& ctx, EntityId e, EntityId other);

/// The tile at cell (x, y) of the object's Tilemap (an index into its tileset, row by row from the top left), or -1
/// for none. `layer`: a layer's name; the first layer without one.
AYANA_FUNCTION(Group = Entity, Method = tile)
i32 entity_tile(Context& ctx, EntityId e, i32 x, i32 y, std::optional<std::string_view> layer = std::nullopt);

/// Sets the tile at cell (x, y) (-1 erases it). A collision layer's colliders follow before the next physics step.
AYANA_FUNCTION(Group = Entity, Method = set_tile)
void entity_set_tile(Context& ctx, EntityId e, i32 x, i32 y, i32 tile, std::optional<std::string_view> layer = std::nullopt);

/// Sets every cell of the rectangle between two corner cells (inclusive, any order) to `tile` (-1 erases).
AYANA_FUNCTION(Group = Entity, Method = fill_tiles)
void entity_fill_tiles(Context& ctx, EntityId e, i32 x0, i32 y0, i32 x1, i32 y1, i32 tile,
                       std::optional<std::string_view> layer = std::nullopt);

/// Replaces the region of touching cells (up, down, left, right) that have the same tile as cell (x, y) with
/// `tile`. Empty space is filled up to one cell past the layer's tiles. How many cells changed.
AYANA_FUNCTION(Group = Entity, Method = flood_fill, Step)
i32 entity_flood_fill(Context& ctx, EntityId e, i32 x, i32 y, i32 tile, std::optional<std::string_view> layer = std::nullopt);

/// The terrain of the tile at cell (x, y), by the name it has in the tileset, or "" for none.
AYANA_FUNCTION(Group = Entity, Method = terrain)
std::string entity_terrain(Context& ctx, EntityId e, i32 x, i32 y, std::optional<std::string_view> layer = std::nullopt);

/// Makes cell (x, y) a terrain of the tileset's ("" erases it): picks the tile that fits, and fits the cells around it.
AYANA_FUNCTION(Group = Entity, Method = set_terrain)
void entity_set_terrain(Context& ctx, EntityId e, i32 x, i32 y, std::string_view terrain,
                        std::optional<std::string_view> layer = std::nullopt);

/// The same for every cell of the rectangle between two corner cells (inclusive, any order).
AYANA_FUNCTION(Group = Entity, Method = fill_terrain)
void entity_fill_terrain(Context& ctx, EntityId e, i32 x0, i32 y0, i32 x1, i32 y1, std::string_view terrain,
                         std::optional<std::string_view> layer = std::nullopt);

/// Makes the rectangle between two corner cells (inclusive, any order) an area of the tileset's, such as "Forest" ("" for
/// none): its rules make the ground, the decorations and what's solid, there and around it (D-283).
AYANA_FUNCTION(Group = Entity, Method = paint_area)
void entity_paint_area(Context& ctx, EntityId e, i32 x0, i32 y0, i32 x1, i32 y1, std::string_view area);

/// The area cell (x, y) was painted, by its name in the tileset, or "" for none.
AYANA_FUNCTION(Group = Entity, Method = area)
std::string entity_area(Context& ctx, EntityId e, i32 x, i32 y);

/// Lays the cells of a plan (levels.start) that have `mark` onto the object's Tilemap as `tile`, with the plan's (0, 0) at cell (x, y). -1 erases there. How many cells.
AYANA_FUNCTION(Group = Entity, Method = lay_tiles, Step)
i32 entity_lay_tiles(Context& ctx, EntityId e, std::string_view plan, std::string_view mark, i32 tile, i32 x = 0, i32 y = 0, std::optional<std::string_view> layer = std::nullopt);

/// The same with a terrain of the tileset's, whose tiles fit each other. All cells are laid before they're fitted.
AYANA_FUNCTION(Group = Entity, Method = lay_terrain, Step)
i32 entity_lay_terrain(Context& ctx, EntityId e, std::string_view plan, std::string_view mark, std::string_view terrain, i32 x = 0, i32 y = 0,
                       std::optional<std::string_view> layer = std::nullopt);

/// The same with an area of the tileset's, whose rules make the ground, the decorations and what's solid.
AYANA_FUNCTION(Group = Entity, Method = lay_area, Step)
i32 entity_lay_area(Context& ctx, EntityId e, std::string_view plan, std::string_view mark, std::string_view area, i32 x = 0, i32 y = 0);

/// Erases every tile of a layer.
AYANA_FUNCTION(Group = Entity, Method = clear_tiles)
void entity_clear_tiles(Context& ctx, EntityId e, std::optional<std::string_view> layer = std::nullopt);

/// How many cells of a layer have a tile.
AYANA_FUNCTION(Group = Entity, Method = tile_count)
i32 entity_tile_count(Context& ctx, EntityId e, std::optional<std::string_view> layer = std::nullopt);

/// The cell of the object's Tilemap a world point is in (x and y; cells are one unit, scaled with the object).
AYANA_FUNCTION(Group = Entity, Method = cell_at)
math::vec2 entity_cell_at(Context& ctx, EntityId e, math::vec3 point);

/// The world point at the middle of cell (x, y).
AYANA_FUNCTION(Group = Entity, Method = cell_center)
math::vec3 entity_cell_center(Context& ctx, EntityId e, i32 x, i32 y);

/// With a Tilemap: how many steps from side to side it is from cell (x0, y0) to cell (x1, y1), on its kind of grid and
/// with nothing in the way.
AYANA_FUNCTION(Group = Entity, Method = cell_distance)
i32 entity_cell_distance(Context& ctx, EntityId e, i32 x0, i32 y0, i32 x1, i32 y1);

/// With a Tilemap: the cell on the other side of side `side` of cell (x, y). A cell has 4 sides, or 6 on a hexagonal
/// grid, numbered from 1, counter-clockwise from the right.
AYANA_FUNCTION(Group = Entity, Method = cell_neighbor)
math::vec2 entity_cell_neighbor(Context& ctx, EntityId e, i32 x, i32 y, i32 side);

/// With a Shape 2D: how long its path is in the world, or the way around it for a closed one and for the other kinds of shape.
AYANA_FUNCTION(Group = Entity, Method = path_length)
float entity_path_length(Context& ctx, EntityId e);

/// With a Shape 2D: the point in the world that's `distance` along its path from the start. Past its end it's the end; a closed one goes round again.
AYANA_FUNCTION(Group = Entity, Method = path_position)
math::vec3 entity_path_position(Context& ctx, EntityId e, float distance);

/// With a Shape 2D: which way its path goes there, of length 1.
AYANA_FUNCTION(Group = Entity, Method = path_direction)
math::vec3 entity_path_direction(Context& ctx, EntityId e, float distance);

/// With a Shape 2D: how far along its path the place nearest to a point in the world is.
AYANA_FUNCTION(Group = Entity, Method = path_nearest)
float entity_path_nearest(Context& ctx, EntityId e, math::vec3 point);

/// How many points the path of the object's Shape 2D has.
AYANA_FUNCTION(Group = Entity, Method = path_points)
i32 entity_path_points(Context& ctx, EntityId e);

/// Where point `index` (1 to path_points) of the object's path is in the world.
AYANA_FUNCTION(Group = Entity, Method = path_point)
math::vec3 entity_path_point(Context& ctx, EntityId e, i32 index);

/// Moves point `index` (1 to path_points) of the object's path to a point in the world. What's drawn and an Outline collider follow.
AYANA_FUNCTION(Group = Entity, Method = set_path_point)
void entity_set_path_point(Context& ctx, EntityId e, i32 index, math::vec3 point);

/// Adds a point in the world to the end of the object's path. `smooth`: the path curves through it.
AYANA_FUNCTION(Group = Entity, Method = add_path_point)
void entity_add_path_point(Context& ctx, EntityId e, math::vec3 point, bool smooth = false);

/// How wide the outline of the object's path is at point `index` (1 to path_points), times the Outline of its Shape 2D.
AYANA_FUNCTION(Group = Entity, Method = path_width)
float entity_path_width(Context& ctx, EntityId e, i32 index);

/// Makes the outline of the object's path this wide at point `index` (1 to path_points), times the Outline of its Shape 2D: 1 as it is, 0 a tip.
AYANA_FUNCTION(Group = Entity, Method = set_path_width)
void entity_set_path_width(Context& ctx, EntityId e, i32 index, float width);

/// Takes point `index` (1 to path_points) out of the object's path.
AYANA_FUNCTION(Group = Entity, Method = remove_path_point)
void entity_remove_path_point(Context& ctx, EntityId e, i32 index);

/// Takes every point out of the object's path, to draw another with add_path_point.
AYANA_FUNCTION(Group = Entity, Method = clear_path)
void entity_clear_path(Context& ctx, EntityId e);

/// With a Tilemap: finds a way across it from the cell `from` is in to the cell `to` is in, around tiles on its
/// collision layers (`diagonal`: corners too, never squeezing between two solid cells). The number of points (cell
/// middles after the start's, the last in the goal's cell), 0 for none; path_point reads them. With a Navigation Mesh (3D): the corners of the shortest way between the points. Each language's
/// path.find / Pathfinding.Find / path::find returns them as a list.
AYANA_FUNCTION(Group = path, Name = find, Internal)
i32 path_find(Context& ctx, EntityId map, math::vec3 from, math::vec3 to, bool diagonal);

/// Point `index` (1 to the count) of the last path_find.
AYANA_FUNCTION(Group = path, Name = point, Internal)
math::vec3 path_point(Context& ctx, i32 index);

/// Walks the object to `to` across `map` at `speed` units a second. `map` has a Tilemap (around its solid tiles; `diagonal`: corners
/// too) or, in 3D, a Navigation Mesh (around walls, and around others that walk; a Navigation Agent says how). A Rigidbody or Character
/// Controller goes by its velocity, anything else by its position. False (and it stays) if there's no way. A new walk replaces the last.
AYANA_FUNCTION(Group = Entity, Method = walk_to, Step)
bool entity_walk_to(Context& ctx, EntityId e, EntityId map, math::vec3 to, float speed, bool diagonal = true);

/// Gameplay rewind (D-285): keeps the object's last `seconds` of game time (where it was, its turn, scale and velocity),
/// to rewind it or show its ghosts. 0 stops and forgets. An error if negative.
AYANA_FUNCTION(Group = Entity, Method = record)
void entity_record(Context& ctx, EntityId e, float seconds);

/// Puts the object back where it was `seconds` ago (as far as it's kept): its place, turn, scale and velocity; what came
/// after is forgotten. Called each frame while a key is held, it plays the object backwards. How far it went back.
AYANA_FUNCTION(Group = Entity, Method = rewind, Step)
float entity_rewind(Context& ctx, EntityId e, float seconds);

/// Shows `count` fading copies of the object's sprite where it was, `every` seconds apart, behind it (0: none). They
/// need it to be recorded (record) at least that far back.
AYANA_FUNCTION(Group = Entity, Method = ghosts)
void entity_ghosts(Context& ctx, EntityId e, i32 count, float every = 0.1f, float alpha = 0.5f);

/// Squash and stretch: the object becomes (1 + amount) times as wide and 1 / (1 + amount) times as tall, so its area
/// stays the same (0.3 squashes it flat, as on landing; -0.3 stretches it tall, as on a jump), and springs back to its
/// own scale over `seconds` of game time, wobbling a little. A new one starts from the scale it was going back to.
AYANA_FUNCTION(Group = Entity, Method = squash)
void entity_squash(Context& ctx, EntityId e, float amount, float seconds = 0.25f);

/// Whether the object is still walking (walk_to).
AYANA_FUNCTION(Group = Entity, Method = walking)
bool entity_walking(Context& ctx, EntityId e);

/// Stops the object's walk where it is.
AYANA_FUNCTION(Group = Entity, Method = stop_walking)
void entity_stop_walking(Context& ctx, EntityId e);

/// Sets a float or int parameter of the object's Animator 2D or 3D (an int is rounded).
AYANA_FUNCTION(Group = Entity, Method = set_anim_float)
void entity_set_anim_float(Context& ctx, EntityId e, std::string_view param, float value);

/// Sets a bool parameter of the object's Animator 2D or 3D.
AYANA_FUNCTION(Group = Entity, Method = set_anim_bool)
void entity_set_anim_bool(Context& ctx, EntityId e, std::string_view param, bool value);

/// Sets a trigger parameter of the object's Animator 2D or 3D: on until a transition that reads it is taken.
AYANA_FUNCTION(Group = Entity, Method = trigger_anim)
void entity_trigger_anim(Context& ctx, EntityId e, std::string_view param);

/// A float or int parameter of the object's Animator 2D or 3D.
AYANA_FUNCTION(Group = Entity, Method = anim_float)
float entity_anim_float(Context& ctx, EntityId e, std::string_view param);

/// A bool or trigger parameter of the object's Animator 2D or 3D.
AYANA_FUNCTION(Group = Entity, Method = anim_bool)
bool entity_anim_bool(Context& ctx, EntityId e, std::string_view param);

/// The state the object's Animator 2D or 3D is in ("" before it starts).
AYANA_FUNCTION(Group = Entity, Method = anim_state)
std::string entity_anim_state(Context& ctx, EntityId e);

/// Puts the object's Animator 2D in a state now, from the start of its clip; an Animator 3D fades to it.
AYANA_FUNCTION(Group = Entity, Method = play_anim)
void entity_play_anim(Context& ctx, EntityId e, std::string_view state);

/// Seconds the object's Animator 2D or 3D has been in its state.
AYANA_FUNCTION(Group = Entity, Method = anim_time)
float entity_anim_time(Context& ctx, EntityId e);

/// Fades the object's Animator 3D to one of its model's animations, from its start, over `fade` seconds (default: the component's). An error
/// if the model has none by that name.
AYANA_FUNCTION(Group = Entity, Method = play_clip)
void entity_play_clip(Context& ctx, EntityId e, std::string_view clip, std::optional<float> fade = std::nullopt);

/// Plays the object's Timeline, from its start or from a time in seconds. Its named events go to events.on, and
/// "timeline_finished" when it ends, each with this object.
AYANA_FUNCTION(Group = Entity, Method = play_timeline)
void entity_play_timeline(Context& ctx, EntityId e, float from = 0.0f);

/// Stops the object's Timeline where it is, with its sounds. The game's own camera shows again.
AYANA_FUNCTION(Group = Entity, Method = stop_timeline)
void entity_stop_timeline(Context& ctx, EntityId e);

/// Skips to the end of the object's Timeline: everything is as its end has it, and its events still to come happen now. Its sounds stop.
AYANA_FUNCTION(Group = Entity, Method = finish_timeline)
void entity_finish_timeline(Context& ctx, EntityId e);

/// Whether the object's Timeline is playing.
AYANA_FUNCTION(Group = Entity, Method = timeline_playing)
bool entity_timeline_playing(Context& ctx, EntityId e);

/// How far the object's Timeline is, in seconds.
AYANA_FUNCTION(Group = Entity, Method = timeline_time)
float entity_timeline_time(Context& ctx, EntityId e);

/// Seconds the object's Animator 3D has been playing its clip, without starting over when it loops (it runs at the component's speed).
AYANA_FUNCTION(Group = Entity, Method = clip_time)
float entity_clip_time(Context& ctx, EntityId e);

/// How long one of the animations of the object's model is, in seconds (without a name: the one it's playing). 0 if there's none.
AYANA_FUNCTION(Group = Entity, Method = clip_length)
float entity_clip_length(Context& ctx, EntityId e, std::string_view clip = "");

/// Where a joint of the object's animated model is in the world, or where a bone of its Sprite Skin starts. Nothing when it has none by that name.
AYANA_FUNCTION(Group = Entity, Method = joint_position)
std::optional<math::vec3> entity_joint_position(Context& ctx, EntityId e, std::string_view joint);

/// Bends a limb of the object's animated model so that a joint, a hand or a foot, is at a point in the world, or as near as it reaches. The two joints
/// above it turn. For this frame, over what the animations do: call it in on_update for as long as it should hold. `weight`: how much of it shows, 0 to 1.
/// `pole`: a point that the elbow or the knee turns to (default: it bends the way it does in the clip).
/// With a Sprite Skin, the end of a bone gets there: it turns, and so does the bone it hangs from.
AYANA_FUNCTION(Group = Entity, Method = reach_for)
void entity_reach_for(Context& ctx, EntityId e, std::string_view joint, math::vec3 point, float weight = 1.0f, std::optional<math::vec3> pole = std::nullopt);

/// Turns a joint of the object's animated model, or a bone of its Sprite Skin, such as its head, towards a point in the world, by at most `limit` degrees. For this frame, as reach_for.
AYANA_FUNCTION(Group = Entity, Method = look_toward)
void entity_look_toward(Context& ctx, EntityId e, std::string_view joint, math::vec3 point, float weight = 1.0f, float limit = 70.0f);

/// The angle of a Joint 2D or Joint 3D hinge now, degrees from where it started (0 for other joints).
AYANA_FUNCTION(Group = Entity, Method = joint_angle)
float entity_joint_angle(Context& ctx, EntityId e);

/// The length of a Joint 2D or Joint 3D now: the distance between its anchors (0 for a hinge), or how far a 3D slider has moved.
AYANA_FUNCTION(Group = Entity, Method = joint_length)
float entity_joint_length(Context& ctx, EntityId e);

/// Plays a sprite animation: frames first .. first + count - 1 at `fps` (default: the sprite's). It restarts
/// only when the frames change, so calling it every frame is fine.
AYANA_FUNCTION(Group = Entity, Method = play)
void entity_play(Context& ctx, EntityId e, i32 first, i32 count = 1, std::optional<float> fps = std::nullopt);

/// The direct child with this name, or nothing.
AYANA_FUNCTION(Group = Entity, Method = find_child)
std::optional<EntityId> entity_find_child(Context& ctx, EntityId e, std::string_view name);

/// Its direct children, in the Hierarchy's order.
AYANA_FUNCTION(Group = Entity, Method = children)
std::vector<EntityId> entity_children(Context& ctx, EntityId e);

/// Plays the object's Audio Source (from the start if it's playing).
AYANA_FUNCTION(Group = Entity, Method = play_sound)
void entity_play_sound(Context& ctx, EntityId e);

/// Stops the object's Audio Source.
AYANA_FUNCTION(Group = Entity, Method = stop_sound)
void entity_stop_sound(Context& ctx, EntityId e);

/// Whether the object's Audio Source is playing. Its volume and pitch apply as they change.
AYANA_FUNCTION(Group = Entity, Method = sound_playing)
bool entity_sound_playing(Context& ctx, EntityId e);

/// Removes the object (and its children) at the end of the current update, or after `delay` seconds of game time
/// (it slows with the time scale and waits while paused).
AYANA_FUNCTION(Group = Entity, Method = destroy)
void entity_destroy(Context& ctx, EntityId e, std::optional<float> delay = std::nullopt);

/// Calls a function of the object's scripts by its name, whichever language they're in: "open_door" is also OpenDoor in C#
/// and openDoor in C++ (registered with AYANA_METHOD). It gets the object, as from a button. False if none of them has it.
/// To send a value too, use events.
AYANA_FUNCTION(Group = Entity, Method = call, Step)
bool entity_call(Context& ctx, EntityId e, std::string_view name);

/// Moves the object under `parent` (nothing: to the top of the Hierarchy), keeping where it is in the world. An error
/// if `parent` is the object itself or one of its children.
AYANA_FUNCTION(Group = Entity, Method = set_parent)
void entity_set_parent(Context& ctx, EntityId e, std::optional<EntityId> parent = std::nullopt);

/// Emits particles from the object's Particle Emitter 2D now, whether or not it's emitting (up to its
/// maximum).
AYANA_FUNCTION(Group = Entity, Method = emit)
void entity_emit(Context& ctx, EntityId e, i32 count = 1);

/// Starts the object's Particle Emitter 2D again from nothing: its burst, and for a one-shot (Loop off) its
/// duration. Plays a pooled explosion again.
AYANA_FUNCTION(Group = Entity, Method = restart_particles)
void entity_restart_particles(Context& ctx, EntityId e);

/// How many particles of the object's Particle Emitter 2D are alive.
AYANA_FUNCTION(Group = Entity, Method = particle_count)
i32 entity_particle_count(Context& ctx, EntityId e);

/// Whether the object has a component of this type ("SpriteRenderer", "Light", ...).
AYANA_FUNCTION(Group = Entity, Method = has)
bool entity_has(Context& ctx, EntityId e, std::string_view component);

/// Adds a component of this type with default values (nothing happens if there is one). In Lua it returns
/// the component.
AYANA_FUNCTION(Group = Entity, Method = add, CustomLua, Step)
bool entity_add(Context& ctx, EntityId e, std::string_view component);

/// Removes a component of this type; true if there was one. Every object keeps its EntityInfo and Transform.
AYANA_FUNCTION(Group = Entity, Method = remove, Step)
bool entity_remove(Context& ctx, EntityId e, std::string_view component);

// --- Entity: scripts ---------------------------------------------------------------------------------------
// What GetScript, AddScript and RemoveScript are built on in C# (Ayana.Engine/Scripts.cs) and C++ modules
// (Module.h); Lua's script(), add_script() and remove_script() are in ScriptSystem.cpp. Neither a Method nor a
// Property, and NoLua: they are in the C ABI only, not in any script API. `language` is a scene::ScriptLanguage.

/// The handle of the object's index-th script of a language, in the list's order; 0 past the last one.
AYANA_FUNCTION(Group = Entity, NoLua)
i64 entity_script_handle(Context& ctx, EntityId e, i32 language, i32 index);

/// Adds a script (a Lua path or a class name) to the object and starts it; 0 if it couldn't be made.
AYANA_FUNCTION(Group = Entity, NoLua, Step)
i64 entity_add_script(Context& ctx, EntityId e, i32 language, std::string_view source);

/// Removes the object's script with this handle. False if the object has no such script.
AYANA_FUNCTION(Group = Entity, NoLua, Step)
bool entity_remove_script(Context& ctx, EntityId e, i64 script);

// --- scene -------------------------------------------------------------------------------------------------

/// The first object with this name, or nothing.
AYANA_FUNCTION(Group = scene, Name = find)
std::optional<EntityId> scene_find(Context& ctx, std::string_view name);

/// The first object with this tag, or nothing.
AYANA_FUNCTION(Group = scene, Name = find_tag)
std::optional<EntityId> scene_find_tag(Context& ctx, std::string_view tag);

/// Every active object with this tag, in Hierarchy order.
AYANA_FUNCTION(Group = scene, Name = find_all)
std::vector<EntityId> scene_find_all(Context& ctx, std::string_view tag);

/// A copy of `template` (with its children and scripts, active), at `at` in world space or where the
/// template is. Its scripts start right away.
AYANA_FUNCTION(Group = scene, Name = spawn, Step)
std::optional<EntityId> scene_spawn(Context& ctx, EntityId templ, std::optional<math::vec3> at = std::nullopt);

/// A copy of a prefab asset ("Prefabs/Bullet.prefab"), active, at `at` in world space (else where the prefab puts
/// it), turned to `rotation` degrees (2D), under `parent` (else at the top of the Hierarchy). Its scripts start right
/// away. An error if the prefab can't be read.
AYANA_FUNCTION(Group = scene, Name = instantiate, Step)
std::optional<EntityId> scene_instantiate(Context& ctx, std::string_view path, std::optional<math::vec3> at = std::nullopt,
                                          std::optional<float> rotation = std::nullopt,
                                          std::optional<EntityId> parent = std::nullopt);

/// Every active object with this component ("Rigidbody2D", "SpriteRenderer", ...), in Hierarchy order. An error for
/// a name that isn't a component.
AYANA_FUNCTION(Group = scene, Name = find_with)
std::vector<EntityId> scene_find_with(Context& ctx, std::string_view component);

/// Loads another scene (an asset path such as "Scenes/Level2.scene") in place of this one, after the current
/// update: its objects are destroyed (their scripts' `on_destroy` runs) except the ones marked `keep_on_load`, the
/// new scene's scripts start, then every script's `on_scene_loaded` runs. An error now if the file can't be read.
/// `game.state`, the time scale and the kept objects' timers carry on. The last load of a frame wins.
AYANA_FUNCTION(Group = scene, Name = load)
void scene_load(Context& ctx, std::string_view path);

/// Adds a scene's objects to this one, after the current update, then calls every script's `on_scene_loaded`. An
/// error now if the file can't be read. `scene.unload` removes them again; the next `scene.load` removes them too.
AYANA_FUNCTION(Group = scene, Name = load_additive)
void scene_load_additive(Context& ctx, std::string_view path);

/// Removes the objects a `scene.load_additive` of this path added, after the current update. False if that scene
/// isn't loaded. An error for the main scene: replace it with `scene.load`.
AYANA_FUNCTION(Group = scene, Name = unload, Step)
bool scene_unload(Context& ctx, std::string_view path);

/// The main scene's asset path: the one the game started with, or the last `scene.load` (once it has happened).
AYANA_FUNCTION(Group = scene, Name = current)
std::string scene_current(Context& ctx);

/// True if this scene is the main one or was added with `scene.load_additive` (and not unloaded).
AYANA_FUNCTION(Group = scene, Name = is_loaded)
bool scene_is_loaded(Context& ctx, std::string_view path);

// --- assets (D-206) ---------------------------------------------------------------------------------------------

/// Starts loading what an asset needs while the game goes on: for a scene or prefab the textures and models it uses,
/// or a single texture or model. Without it, they load when they're first drawn, which can stall a frame. An error if
/// there's no such asset. Show a loading screen until `assets.progress` is 1, then call `scene.load`.
AYANA_FUNCTION(Group = assets, Name = preload)
void assets_preload(Context& ctx, std::string_view path);

/// How much of what `assets.preload` of this path asked for is ready, from 0 to 1. 0 if it was never asked for.
AYANA_FUNCTION(Group = assets, Name = progress)
float assets_progress(Context& ctx, std::string_view path);

/// The text of a data file of the project: `.json`, `.csv`, `.tsv`, `.txt`, `.xml`, `.toml`, `.yaml` or `.strings`, by its path in Assets. They go into the
/// packaged game too. An error if there's no such file. Read it once, in `on_start`: it's read from the disk each time.
AYANA_FUNCTION(Group = assets, Name = read_text)
std::string assets_read_text(Context& ctx, std::string_view path);

/// True if the project has a file with this path in Assets.
AYANA_FUNCTION(Group = assets, Name = exists)
bool assets_exists(Context& ctx, std::string_view path);

// --- texture (TODO 6.2, D-375) -----------------------------------------------------------------------------------

/// Makes a texture to draw into, see-through at first, and gives its name, `made:` and then yours: set it as the texture of a Sprite Renderer, a UI
/// Image or a Particle Emitter. At most 2048 pixels wide and high. One with this name is replaced. `smooth`: blurred when it's enlarged, not pixelated.
AYANA_FUNCTION(Group = texture, Name = create, Step)
std::string texture_create(Context& ctx, std::string_view name, i32 width, i32 height, bool smooth = false);

/// Colors one pixel of a texture made with `texture.create`; (0, 0) is the top left. `color`: red, green and blue, 0 to 1. Outside it, nothing happens.
AYANA_FUNCTION(Group = texture, Name = set_pixel)
void texture_set_pixel(Context& ctx, std::string_view name, i32 x, i32 y, math::vec3 color, float alpha = 1.0f);

/// Colors a rectangle of a texture made with `texture.create`: much faster than each of its pixels. What's outside is left out.
AYANA_FUNCTION(Group = texture, Name = fill)
void texture_fill(Context& ctx, std::string_view name, i32 x, i32 y, i32 width, i32 height, math::vec3 color, float alpha = 1.0f);

/// The color of a pixel of a texture made with `texture.create`, 0 to 1; black outside it.
AYANA_FUNCTION(Group = texture, Name = pixel)
math::vec3 texture_pixel(Context& ctx, std::string_view name, i32 x, i32 y);

/// Removes a texture made with `texture.create`. What shows it shows nothing then. False if there was none.
AYANA_FUNCTION(Group = texture, Name = remove, Step)
bool texture_remove(Context& ctx, std::string_view name);

// --- levels made by rules (TODO 6.7, D-380) ---------------------------------------------------------------------

/// A room that levels.rooms made, in cells. (x, y) is its bottom left one.
AYANA_STRUCT()
struct LevelRoom {
    i32 x = 0;
    i32 y = 0;
    i32 width = 0;
    i32 height = 0;
};

/// Starts a plan of a level: a grid of marks, one character each, with (0, 0) at the bottom left. `#` is solid; so is a space. The same seed makes the same level,
/// in every language and on every platform. `fill`: what it's full of at first. A plan with this name is replaced. At most 1048576 cells.
AYANA_FUNCTION(Group = levels, Name = start)
void levels_start(Context& ctx, std::string_view plan, i32 width, i32 height, i32 seed, std::string_view fill = "#");

/// Makes up to `most` rooms of `.` that don't touch, `smallest` to `largest` cells wide and high, and corridors of `,` between them, `corridor` cells wide. Every room
/// can be reached. `loops`: how many of the rooms get one more corridor, 0 to 1. How many rooms fitted.
AYANA_FUNCTION(Group = levels, Name = rooms, Step)
i32 levels_rooms(Context& ctx, std::string_view plan, i32 most, i32 smallest = 4, i32 largest = 9, i32 corridor = 1, float loops = 0.15f);

/// Room `index` (1 to what levels.rooms gave), or nothing.
AYANA_FUNCTION(Group = levels, Name = room)
std::optional<LevelRoom> levels_room(Context& ctx, std::string_view plan, i32 index);

/// Makes the whole plan caves: `open` of the cells become `.` at random, then for `smooth` rounds each becomes what most of those around it are. levels.connect joins them.
AYANA_FUNCTION(Group = levels, Name = caves)
void levels_caves(Context& ctx, std::string_view plan, float open = 0.55f, i32 smooth = 5);

/// Joins the parts of a plan that no way goes between, by short ways of `mark`. Parts of fewer than `smallest` cells are filled up instead. How many ways it made.
AYANA_FUNCTION(Group = levels, Name = connect, Step)
i32 levels_connect(Context& ctx, std::string_view plan, std::string_view mark = ".", i32 smallest = 12);

/// Puts `mark` where smooth noise is at least `above` (0 to 1; 0.5 is about half of the cells), in patches about `size` cells apart. `over`: only on cells with this
/// mark. Each call has a noise of its own.
AYANA_FUNCTION(Group = levels, Name = noise)
void levels_noise(Context& ctx, std::string_view plan, std::string_view mark, float above = 0.5f, float size = 8.0f, std::optional<std::string_view> over = std::nullopt, i32 detail = 3);

/// A rule: wherever a plan looks like the picture `find`, it becomes the picture `put`. Pictures are rows of marks from the top, with `/` between them. `?` is any mark in
/// `find`, and stays as it is in `put`. `chance`: how many of the places, 0 to 1; `most`: no more than this (0: all). They fit turned and mirrored too, unless `turn` is false. How
/// many places it changed.
AYANA_FUNCTION(Group = levels, Name = replace, Step)
i32 levels_replace(Context& ctx, std::string_view plan, std::string_view find, std::string_view put, float chance = 1.0f, i32 most = 0, bool turn = true);

/// Puts a picture into a plan, such as a room drawn by hand, with its bottom left at a cell. `?` leaves what's there.
AYANA_FUNCTION(Group = levels, Name = write)
void levels_write(Context& ctx, std::string_view plan, i32 x, i32 y, std::string_view picture);

/// All of a plan as text, a line for each row from the top: print it to look at it.
AYANA_FUNCTION(Group = levels, Name = text)
std::string levels_text(Context& ctx, std::string_view plan);

/// The mark at a cell of a plan; `#` outside it.
AYANA_FUNCTION(Group = levels, Name = get)
std::string levels_get(Context& ctx, std::string_view plan, i32 x, i32 y);

/// Changes the mark at a cell of a plan. Outside it, nothing happens.
AYANA_FUNCTION(Group = levels, Name = set)
void levels_set(Context& ctx, std::string_view plan, i32 x, i32 y, std::string_view mark);

/// How many cells of a plan have a mark.
AYANA_FUNCTION(Group = levels, Name = count)
i32 levels_count(Context& ctx, std::string_view plan, std::string_view mark);

/// A cell of a plan with this mark, by chance: x and y. Nothing when there's none.
AYANA_FUNCTION(Group = levels, Name = pick, Step)
std::optional<math::vec2> levels_pick(Context& ctx, std::string_view plan, std::string_view mark = ".");

/// The cell with this mark that's the longest walk from (x, y), from side to side around what's solid: a place for the way out. Nothing when no way goes to one.
AYANA_FUNCTION(Group = levels, Name = farthest)
std::optional<math::vec2> levels_farthest(Context& ctx, std::string_view plan, i32 x, i32 y, std::string_view mark = ".");

/// A number from 0 to 1 from a plan's own chance, which follows its seed.
AYANA_FUNCTION(Group = levels, Name = random, Step)
float levels_random(Context& ctx, std::string_view plan);

/// A whole number from `lowest` to `highest`, both included, in the same way.
AYANA_FUNCTION(Group = levels, Name = random_int, Step)
i32 levels_random_int(Context& ctx, std::string_view plan, i32 lowest, i32 highest);

/// Smooth noise at a point, 0 to 1: hills about `size` apart. It needs no plan: heights of a ground, how thick the grass is, a light that flickers. `detail`: layers, each
/// twice as fine and half as strong.
AYANA_FUNCTION(Group = levels, Name = noise_at)
float levels_noise_at(Context& ctx, float x, float y, i32 seed = 0, float size = 8.0f, i32 detail = 3);

// --- save (M3-G step 8, D-172, D-180) ---------------------------------------------------------------------------
// save.set / save.get take any value, so each language writes them on the Internal save_set / save_kind /
// save_number / save_vector / save_text: Lua in ScriptSystem.cpp, C# in Ayana.Engine/Save.cs, C++ in Module.h.

/// Sets a saved value for `key`: `kind` is a CallbackValue kind (0 nil removes the key; an entity is an error).
AYANA_FUNCTION(Group = save, Name = set, Internal)
void save_set(Context& ctx, std::string_view key, i32 kind, double number, math::vec3 vector, std::string_view text);

/// The kind of the value saved under `key` (0: none).
AYANA_FUNCTION(Group = save, Name = kind, Internal)
i32 save_kind(Context& ctx, std::string_view key);

/// The number (or bool: 1 or 0) saved under `key`.
AYANA_FUNCTION(Group = save, Name = number, Internal)
double save_number(Context& ctx, std::string_view key);

/// The vector saved under `key`.
AYANA_FUNCTION(Group = save, Name = vector, Internal)
math::vec3 save_vector(Context& ctx, std::string_view key);

/// The string saved under `key`.
AYANA_FUNCTION(Group = save, Name = text, Internal)
std::string save_text(Context& ctx, std::string_view key);

/// True if a value is saved under `key`.
AYANA_FUNCTION(Group = save, Name = has)
bool save_has(Context& ctx, std::string_view key);

/// Removes the value saved under `key`. False if there was none.
AYANA_FUNCTION(Group = save, Name = remove, Step)
bool save_remove(Context& ctx, std::string_view key);

/// Writes the saved values to disk now (they're also written when the game stops). An error if that fails.
AYANA_FUNCTION(Group = save, Name = flush)
void save_flush(Context& ctx);

/// Writes a whole save file (a slot, options), any text, usually JSON. `name`: letters, digits, '-', '_' and '.'.
/// Written at once and safely: a crash leaves the old file or the new one, never half of it.
AYANA_FUNCTION(Group = save, Name = write)
void save_write(Context& ctx, std::string_view name, std::string_view text);

/// A save file's text, or nothing if there's no such file.
AYANA_FUNCTION(Group = save, Name = read)
std::optional<std::string> save_read(Context& ctx, std::string_view name);

/// Deletes a save file. False if there was none.
AYANA_FUNCTION(Group = save, Name = remove_file, Step)
bool save_remove_file(Context& ctx, std::string_view name);

// --- net (TODO 7.1, D-401) ----------------------------------------------------------------------------------------
// net.set, get, send, send_to, send_all, set_input and input take or give any value, so each language writes them on the Internal net_put
// and net_take: Lua in LuaNet.cpp, C# in Ayana.Engine/Net.cs, C++ in Module.h.

/// Starts a multiplayer game that others can join, with the scene as it is. This computer decides what happens, and is player 1. `players`: at
/// most this many, with this one. `port`: what they type after the address. `name`: this player's. False if it can't: net.problem says why.
AYANA_FUNCTION(Group = net, Name = host, Step)
bool net_host(Context& ctx, i32 players = 8, i32 port = 7777, std::string_view password = "", std::string_view name = "");

/// Joins a game at an address ("192.168.1.20", "play.example.com:7777"). It takes a moment: the event "net_ready" comes when the host's scene is
/// here, or "net_ended" with the reason. False if the address can't be one.
AYANA_FUNCTION(Group = net, Name = join, Step)
bool net_join(Context& ctx, std::string_view address, std::string_view password = "", std::string_view name = "");

/// Leaves the multiplayer game. When the host does, it ends for everyone.
AYANA_FUNCTION(Group = net, Name = leave)
void net_leave(Context& ctx);

/// True in a multiplayer game: hosting it, or joined with the host's scene here.
AYANA_FUNCTION(Group = net, Name = online)
bool net_online(Context& ctx);

/// True where the game is decided: at the host, and in a game for one. What only the host does goes behind it: `if net.is_host() then`.
AYANA_FUNCTION(Group = net, Name = is_host)
bool net_is_host(Context& ctx);

/// The port a hosted game is on: what others type after this computer's address. With `port` 0, net.host picks a free one. 0 when not hosting.
AYANA_FUNCTION(Group = net, Name = port)
i32 net_port(Context& ctx);

/// This computer's address on its network ("192.168.1.20"): what the others in the room type to join. "" without a network. Over the internet
/// it's another one, the router's.
AYANA_FUNCTION(Group = net, Name = address)
std::string net_address(Context& ctx);

/// Why the last net.host or net.join didn't work, or the game ended. "" when nothing went wrong.
AYANA_FUNCTION(Group = net, Name = problem)
std::string net_problem(Context& ctx);

/// This computer's player: 1 at the host and in a game for one, 0 on a server.
AYANA_FUNCTION(Group = net, Name = player)
i32 net_player(Context& ctx);

/// How many players there are.
AYANA_FUNCTION(Group = net, Name = player_count)
i32 net_player_count(Context& ctx);

/// The number of one of the players: `index` is 1 to net.player_count. The numbers of those who left aren't given again. 0 if there's no such one.
AYANA_FUNCTION(Group = net, Name = player_at)
i32 net_player_at(Context& ctx, i32 index);

/// A player's name, also after they left. "" when there was no such player.
AYANA_FUNCTION(Group = net, Name = player_name)
std::string net_player_name(Context& ctx, i32 player);

/// Milliseconds to a player and back; -1 when it isn't known. Someone who joined can ask about the host, player 1.
AYANA_FUNCTION(Group = net, Name = ping)
i32 net_ping(Context& ctx, i32 player = 1);

/// Who sent the message, inside a handler of net.send: the player's number.
AYANA_FUNCTION(Group = net, Name = sender)
i32 net_sender(Context& ctx);

/// Shows a player the door. They read `why`. Only the host can.
AYANA_FUNCTION(Group = net, Name = kick)
void net_kick(Context& ctx, i32 player, std::string_view why = "");

/// The player whose object it is, by its Network Object or the one above it. 1 is the host.
AYANA_FUNCTION(Group = net, Name = owner)
i32 net_owner(Context& ctx, EntityId e);

/// Gives an object to a player: their input moves it. Only the host can; elsewhere nothing happens.
AYANA_FUNCTION(Group = net, Name = set_owner)
void net_set_owner(Context& ctx, EntityId e, i32 player);

/// True if the object is this computer's player's. Always, in a game for one.
AYANA_FUNCTION(Group = net, Name = mine)
bool net_mine(Context& ctx, EntityId e);

/// Tries a bad connection: what this computer sends takes `lag` milliseconds longer, and `loss` percent of it gets lost. 0 and 0 is as it is.
AYANA_FUNCTION(Group = net, Name = simulate)
void net_simulate(Context& ctx, i32 lag, float loss = 0.0f);

/// Puts a value somewhere, for every language's net.set (what = 0), send (1), send_to (2), send_all (3) and set_input (4).
AYANA_FUNCTION(Group = net, Name = put, Internal)
void net_put(Context& ctx, i32 what, i64 entity, i32 player, std::string_view name, i32 kind, double number, math::vec3 vector, i64 value_entity, std::string_view text);

/// Finds a value for net.get (what = 0) and net.input (4): its kind, 0 for none. Then net_taken_number, _vector and _text have it.
AYANA_FUNCTION(Group = net, Name = take, Internal)
i32 net_take(Context& ctx, i32 what, i64 entity, std::string_view name);
/// The number, or 1 for true that net_take found.
AYANA_FUNCTION(Group = net, Name = taken_number, Internal)
double net_taken_number(Context& ctx);
/// The vector that net_take found.
AYANA_FUNCTION(Group = net, Name = taken_vector, Internal)
math::vec3 net_taken_vector(Context& ctx);
/// The text that net_take found.
AYANA_FUNCTION(Group = net, Name = taken_text, Internal)
std::string net_taken_text(Context& ctx);

// --- input -------------------------------------------------------------------------------------------------

/// Whether a key is held: "a" .. "z", "0" .. "9", "f1" .. "f12", "space", "enter", "escape", "tab", "backspace",
/// "delete", "insert", "home", "end", "page_up", "page_down", "left", "right", "up", "down", "shift", "ctrl", "alt",
/// "super" (either side; "left_shift", "right_shift", ... for one), "minus", "equals", "left_bracket",
/// "right_bracket", "backslash", "semicolon", "apostrophe", "comma", "period", "slash", "grave", "caps_lock",
/// "num_lock", "scroll_lock", "print_screen", "pause", and the numpad: "kp0" .. "kp9", "kp_period", "kp_divide",
/// "kp_multiply", "kp_minus", "kp_plus", "kp_enter". An error for any other name.
AYANA_FUNCTION(Group = input, Name = down)
bool input_down(Context& ctx, std::string_view key);

/// Whether a key went down this frame.
AYANA_FUNCTION(Group = input, Name = pressed)
bool input_pressed(Context& ctx, std::string_view key);

/// Whether a key went up this frame.
AYANA_FUNCTION(Group = input, Name = released)
bool input_released(Context& ctx, std::string_view key);

/// Whether any key, mouse button or gamepad button went down this frame ("press any key").
AYANA_FUNCTION(Group = input, Name = any_pressed)
bool input_any_pressed(Context& ctx);

/// Whether a mouse button is held: "left", "right", "middle", "x1", "x2".
AYANA_FUNCTION(Group = input, Name = mouse_down)
bool input_mouse_down(Context& ctx, std::string_view button);

/// Whether a mouse button went down this frame.
AYANA_FUNCTION(Group = input, Name = mouse_pressed)
bool input_mouse_pressed(Context& ctx, std::string_view button);

/// Whether a mouse button went up this frame.
AYANA_FUNCTION(Group = input, Name = mouse_released)
bool input_mouse_released(Context& ctx, std::string_view button);

/// Where the mouse is on the game's screen, in pixels from its top left (as game UI measures).
AYANA_FUNCTION(Group = input, Name = mouse_position)
math::vec2 input_mouse_position(Context& ctx);

/// Where the mouse is in the world, through the scene's 2D camera (z 0): for aiming and clicking on objects.
AYANA_FUNCTION(Group = input, Name = mouse_world)
math::vec3 input_mouse_world(Context& ctx);

/// How far the mouse moved this frame, in pixels (x right, y down); it keeps counting while the cursor is locked.
AYANA_FUNCTION(Group = input, Name = mouse_delta)
math::vec2 input_mouse_delta(Context& ctx);

/// The mouse wheel's turn this frame: y up / away from you, x right (trackpads and tilting wheels).
AYANA_FUNCTION(Group = input, Name = wheel)
math::vec2 input_wheel(Context& ctx);

/// How many gamepads are connected (up to 4). Pads are numbered 1 to 4 in the order they connected.
AYANA_FUNCTION(Group = input, Name = pad_count)
i32 input_pad_count(Context& ctx);

/// Whether gamepad `pad` (1 to 4) is connected.
AYANA_FUNCTION(Group = input, Name = pad_connected)
bool input_pad_connected(Context& ctx, i32 pad);

/// Whether a gamepad button is held, on pad `pad` (1 to 4) or any pad: "a", "b", "x", "y" (the bottom, right, left
/// and top face buttons, whatever the pad prints on them), "back", "guide", "start", "left_stick", "right_stick",
/// "left_shoulder", "right_shoulder", "dpad_up", "dpad_down", "dpad_left", "dpad_right".
AYANA_FUNCTION(Group = input, Name = pad_down)
bool input_pad_down(Context& ctx, std::string_view button, std::optional<i32> pad = std::nullopt);

/// Whether a gamepad button went down this frame, on pad `pad` or any pad.
AYANA_FUNCTION(Group = input, Name = pad_pressed)
bool input_pad_pressed(Context& ctx, std::string_view button, std::optional<i32> pad = std::nullopt);

/// Whether a gamepad button went up this frame, on pad `pad` or any pad.
AYANA_FUNCTION(Group = input, Name = pad_released)
bool input_pad_released(Context& ctx, std::string_view button, std::optional<i32> pad = std::nullopt);

/// A gamepad axis as the pad reports it, on pad `pad` or the one pushed farthest: "left_x", "left_y", "right_x",
/// "right_y" (-1 to 1, y down) and "left_trigger", "right_trigger" (0 to 1).
AYANA_FUNCTION(Group = input, Name = pad_axis)
float input_pad_axis(Context& ctx, std::string_view axis, std::optional<i32> pad = std::nullopt);

/// A stick ("left" or "right") as a vector, y up, with a small dead zone (0.2) so a resting stick reads 0.
AYANA_FUNCTION(Group = input, Name = pad_stick)
math::vec2 input_pad_stick(Context& ctx, std::string_view stick, std::optional<i32> pad = std::nullopt);

/// Rumbles gamepad `pad` (or every pad): `low` and `high` are the two motors' strengths (0 to 1), for `seconds`
/// (0 stops it). False if no pad could rumble.
AYANA_FUNCTION(Group = input, Name = rumble, Step)
bool input_rumble(Context& ctx, float low, float high, float seconds, std::optional<i32> pad = std::nullopt);

/// Shows or hides the mouse cursor over the game.
AYANA_FUNCTION(Group = input, Name = set_cursor_visible)
void input_set_cursor_visible(Context& ctx, bool visible);

/// Whether the game asked for the cursor to show (true unless hidden).
AYANA_FUNCTION(Group = input, Name = cursor_visible)
bool input_cursor_visible(Context& ctx);

/// Locks the cursor in the game window, hidden, for mouse look: `mouse_delta` keeps counting. In the editor's Play
/// mode it's locked while the Game view has focus: Escape frees it, and a click on the Game view locks it again.
AYANA_FUNCTION(Group = input, Name = set_cursor_locked)
void input_set_cursor_locked(Context& ctx, bool locked);

/// Whether the game asked for the cursor to be locked.
AYANA_FUNCTION(Group = input, Name = cursor_locked)
bool input_cursor_locked(Context& ctx);

/// The camera the game shows (the one set_main picked, else the first enabled camera), or nothing.
AYANA_FUNCTION(Group = camera, Name = main)
std::optional<EntityId> camera_main(Context& ctx);

/// Makes this object's camera the one the game shows (nil: the first enabled camera again). Lasts until the scene
/// changes.
AYANA_FUNCTION(Group = camera, Name = set_main)
void camera_set_main(Context& ctx, std::optional<EntityId> camera);

/// The world point at a screen point (pixels from the top left), through the game's 2D camera: on a split screen, the one
/// whose part the point is in. In 3D, see camera.screen_ray.
AYANA_FUNCTION(Group = camera, Name = screen_to_world)
math::vec3 camera_screen_to_world(Context& ctx, math::vec2 pixels);

/// The ray into a 3D scene from a screen point (pixels from the top left), through the game's 3D camera: for finding what's
/// under the mouse. On a split screen, through the camera whose part the point is in. Fails without a 3D camera.
AYANA_FUNCTION(Group = camera, Name = screen_ray)
ScreenRay camera_screen_ray(Context& ctx, math::vec2 pixels);

/// Where a world point is on the screen, in pixels from the top left, through the game's camera. A point behind a 3D camera
/// isn't on it: (-1, -1). With `camera`, through that one: on a split screen, where each has a part. What's outside its part
/// isn't on it either.
AYANA_FUNCTION(Group = camera, Name = world_to_screen)
math::vec2 camera_world_to_screen(Context& ctx, math::vec3 point, std::optional<EntityId> camera = std::nullopt);

/// The camera that's seen at a point of the screen (pixels from the top left): on a split screen, the one whose part it is.
AYANA_FUNCTION(Group = camera, Name = at)
std::optional<EntityId> camera_at(Context& ctx, math::vec2 pixels);

/// The zoom on top of the camera's own size: 1 is as set in the Inspector, 2 shows half as much.
AYANA_FUNCTION(Group = camera, Name = zoom)
float camera_zoom(Context& ctx);

/// Sets the zoom (more than 0); it lasts across scene loads.
AYANA_FUNCTION(Group = camera, Name = set_zoom)
void camera_set_zoom(Context& ctx, float zoom);

/// Shakes the camera up to `strength` world units, fading out over `seconds` of game time (0 stops a shake).
AYANA_FUNCTION(Group = camera, Name = shake)
void camera_shake(Context& ctx, float strength, float seconds);

/// Whether the camera is shaking.
AYANA_FUNCTION(Group = camera, Name = shaking)
bool camera_shaking(Context& ctx);

/// Fades the screen to `alpha` (0 clear, 1 covered) over `seconds`, in `color` (0 to 1; nil keeps the last, black
/// at first). Runs while the game is paused and carries on across scene loads: fade out, load, fade in.
AYANA_FUNCTION(Group = screen, Name = fade)
void screen_fade(Context& ctx, float alpha, float seconds, std::optional<math::vec3> color = std::nullopt);

/// How covered the screen is now, 0 to 1.
AYANA_FUNCTION(Group = screen, Name = fade_alpha)
float screen_fade_alpha(Context& ctx);

/// Whether a fade is still under way.
AYANA_FUNCTION(Group = screen, Name = fading)
bool screen_fading(Context& ctx);

/// The game's screen size in pixels (the Game view's, in the editor).
AYANA_FUNCTION(Group = screen, Name = size)
math::vec2 screen_size(Context& ctx);

/// An axis action's value, -1 to 1 (`action_axis`): "horizontal" and "vertical" are built in (the arrows, WASD,
/// the left stick and the d-pad); Project Settings > Input defines more. With `player` (1 to 4), on that player's devices.
AYANA_FUNCTION(Group = input, Name = axis)
float input_axis(Context& ctx, std::string_view axis, std::optional<i32> player = std::nullopt);

/// Whether an input action (Project Settings > Input) is held: a button, or an axis or vector pushed past half. With
/// `player` (1 to 4), on that player's devices (input.set_devices); without, on anyone's.
AYANA_FUNCTION(Group = input, Name = action_down)
bool input_action_down(Context& ctx, std::string_view action, std::optional<i32> player = std::nullopt);

/// Whether an input action went down this frame, for `player` or anyone.
AYANA_FUNCTION(Group = input, Name = action_pressed)
bool input_action_pressed(Context& ctx, std::string_view action, std::optional<i32> player = std::nullopt);

/// Whether an input action went up this frame, for `player` or anyone.
AYANA_FUNCTION(Group = input, Name = action_released)
bool input_action_released(Context& ctx, std::string_view action, std::optional<i32> player = std::nullopt);

/// An axis action's value, -1 to 1 (the binding pushed farthest), for `player` or anyone; a button action reads 0 or 1.
AYANA_FUNCTION(Group = input, Name = action_axis)
float input_action_axis(Context& ctx, std::string_view action, std::optional<i32> player = std::nullopt);

/// A vector action's value ("move" is built in), at most 1 long, y up, for `player` or anyone.
AYANA_FUNCTION(Group = input, Name = action_vector)
math::vec2 input_action_vector(Context& ctx, std::string_view action, std::optional<i32> player = std::nullopt);

/// What a player (1 to 4) plays with: "keyboard" (with the mouse), "keyboard_left" and "keyboard_right" (half of it each, for two
/// on one keyboard), "mouse", "pad1" to "pad4", or several with commas between; "" for nothing. At first each has the
/// gamepad of their number, and the first one the keyboard too.
AYANA_FUNCTION(Group = input, Name = set_devices)
void input_set_devices(Context& ctx, i32 player, std::string_view devices);

/// What a player (1 to 4) plays with, as set_devices takes it.
AYANA_FUNCTION(Group = input, Name = devices)
std::string input_devices(Context& ctx, i32 player);

/// Where something was pressed this frame: "keyboard", "mouse" or "pad2", or "": for a screen where players join.
AYANA_FUNCTION(Group = input, Name = last_device)
std::string input_last_device(Context& ctx);

/// Whether there's an input action by this name.
AYANA_FUNCTION(Group = input, Name = has_action)
bool input_has_action(Context& ctx, std::string_view action);

/// How many bindings an input action has now.
AYANA_FUNCTION(Group = input, Name = binding_count)
i32 input_binding_count(Context& ctx, std::string_view action);

/// An input action's binding `slot` (1 to binding_count): "space", "pad_a", "a/d", ...; "" past the last.
AYANA_FUNCTION(Group = input, Name = binding)
std::string input_binding(Context& ctx, std::string_view action, i32 slot);

/// Sets an input action's binding `slot` (binding_count + 1 adds one; "" removes it). Kept in save data, so it
/// lasts between runs. An error if the binding doesn't fit the action.
AYANA_FUNCTION(Group = input, Name = rebind)
void input_rebind(Context& ctx, std::string_view action, i32 slot, std::string_view binding);

/// Puts an input action's bindings (or every action's) back as the project defines them.
AYANA_FUNCTION(Group = input, Name = reset_bindings)
void input_reset_bindings(Context& ctx, std::optional<std::string_view> action = std::nullopt);

/// The binding for the key, mouse button or gamepad button that went down this frame ("k", "mouse_right",
/// "pad_y"), or "": for a controls menu's "press a key".
AYANA_FUNCTION(Group = input, Name = last_pressed)
std::string input_last_pressed(Context& ctx);

// --- lighting (TODO 5.1, D-351) -------------------------------------------------------------------------------

/// How bright the lights make a point: 0 in the dark, 1 as in the middle of a white light of intensity 1. All that reach it
/// are added up, less what their shadows take; ambient light doesn't count. In 2D, Shadow Casters 2D stop a light with
/// Shadows; in 3D, colliders do. For guards that see you in the light, or plants that grow in it.
AYANA_FUNCTION(Group = lighting, Name = at)
float lighting_at(Context& ctx, math::vec3 point);

/// The lights that reach a point, the brightest first. Empty in the dark.
AYANA_FUNCTION(Group = lighting, Name = lights_at)
std::vector<EntityId> lighting_lights_at(Context& ctx, math::vec3 point);

// --- physics -----------------------------------------------------------------------------------------------

/// The first collider on the segment from `from` to `to` (2D), or nothing. `ignore`: an object to skip, usually
/// your own. `layers`: which layers to look at (from layer("Ground"), added together; all by default).
/// Triggers are skipped unless `triggers` is true.
AYANA_FUNCTION(Group = physics, Name = raycast)
std::optional<RaycastHit> physics_raycast(Context& ctx, math::vec3 from, math::vec3 to,
                                          std::optional<EntityId> ignore = std::nullopt, i32 layers = -1,
                                          bool triggers = false);

/// The objects with a collider inside the circle, nearest first. `ignore`, `layers` and `triggers` work as in raycast.
AYANA_FUNCTION(Group = physics, Name = overlap_circle)
std::vector<EntityId> physics_overlap_circle(Context& ctx, math::vec3 center, float radius,
                                             std::optional<EntityId> ignore = std::nullopt, i32 layers = -1,
                                             bool triggers = false);

/// The objects with a collider inside the box (`size` wide and high, turned by `angle` degrees), nearest first.
/// `ignore`, `layers` and `triggers` work as in raycast.
AYANA_FUNCTION(Group = physics, Name = overlap_box)
std::vector<EntityId> physics_overlap_box(Context& ctx, math::vec3 center, math::vec2 size, float angle = 0,
                                          std::optional<EntityId> ignore = std::nullopt, i32 layers = -1,
                                          bool triggers = false);

/// Moves a circle from `from` to `to` and returns the first collider it touches, or nothing: a fat raycast, for
/// "would the player fit there". `ignore`, `layers` and `triggers` work as in raycast.
AYANA_FUNCTION(Group = physics, Name = cast_circle)
std::optional<RaycastHit> physics_cast_circle(Context& ctx, math::vec3 from, math::vec3 to, float radius,
                                              std::optional<EntityId> ignore = std::nullopt, i32 layers = -1,
                                              bool triggers = false);

/// As cast_circle with a box (`size` wide and high, turned by `angle` degrees).
AYANA_FUNCTION(Group = physics, Name = cast_box)
std::optional<RaycastHit> physics_cast_box(Context& ctx, math::vec3 from, math::vec3 to, math::vec2 size, float angle = 0,
                                           std::optional<EntityId> ignore = std::nullopt, i32 layers = -1,
                                           bool triggers = false);

/// The first 3D collider on the segment from `from` to `to`, or nothing. `ignore`, `layers` and `triggers` work as in raycast.
/// With camera.screen_ray: what's under the mouse.
AYANA_FUNCTION(Group = physics, Name = raycast_3d)
std::optional<RaycastHit> physics_raycast_3d(Context& ctx, math::vec3 from, math::vec3 to, std::optional<EntityId> ignore = std::nullopt,
                                             i32 layers = -1, bool triggers = false);

/// Moves a sphere from `from` to `to` and returns the first 3D collider it touches, or nothing: a fat raycast_3d.
AYANA_FUNCTION(Group = physics, Name = cast_sphere)
std::optional<RaycastHit> physics_cast_sphere(Context& ctx, math::vec3 from, math::vec3 to, float radius,
                                              std::optional<EntityId> ignore = std::nullopt, i32 layers = -1, bool triggers = false);

/// The objects with a 3D collider inside the sphere, nearest first. `ignore`, `layers` and `triggers` work as in raycast.
AYANA_FUNCTION(Group = physics, Name = overlap_sphere)
std::vector<EntityId> physics_overlap_sphere(Context& ctx, math::vec3 center, float radius, std::optional<EntityId> ignore = std::nullopt,
                                             i32 layers = -1, bool triggers = false);

/// The objects with a 3D collider inside the box (turned by `rotation`, in degrees as rotation_3d), nearest first.
AYANA_FUNCTION(Group = physics, Name = overlap_box_3d)
std::vector<EntityId> physics_overlap_box_3d(Context& ctx, math::vec3 center, math::vec3 size, std::optional<math::vec3> rotation = std::nullopt,
                                             std::optional<EntityId> ignore = std::nullopt, i32 layers = -1, bool triggers = false);

/// The gravity of 3D physics in world units per second squared, (0, -9.81, 0) unless Project Settings says otherwise.
AYANA_FUNCTION(Group = physics, Name = gravity_3d)
math::vec3 physics_gravity_3d(Context& ctx);

/// Changes the gravity of 3D physics until Play stops (or the game restarts).
AYANA_FUNCTION(Group = physics, Name = set_gravity_3d)
void physics_set_gravity_3d(Context& ctx, math::vec3 gravity);

/// The gravity of 2D physics in world units per second squared, (0, -20, 0) unless Project Settings says otherwise.
AYANA_FUNCTION(Group = physics, Name = gravity)
math::vec3 physics_gravity(Context& ctx);

/// Changes gravity until Play stops (or the game restarts): a gravity switch, a level underwater.
AYANA_FUNCTION(Group = physics, Name = set_gravity)
void physics_set_gravity(Context& ctx, math::vec3 gravity);

/// The `layers` value of the raycast and overlap queries for one collision layer, by its name in Project Settings.
/// Add them together for several. An error if there's no layer by that name.
AYANA_FUNCTION(Group = physics, Name = layer)
i32 physics_layer(Context& ctx, std::string_view name);

// --- game --------------------------------------------------------------------------------------------------

/// The game camera's visible size in world units.
AYANA_FUNCTION(Group = game, Name = view_size)
math::vec2 game_view_size(Context& ctx);

/// Restarts the scene after the current update.
AYANA_FUNCTION(Group = game, Name = restart)
void game_restart(Context& ctx);

/// Ends the game after the current update: the player exits; in the editor, Play stops.
AYANA_FUNCTION(Group = game, Name = quit)
void game_quit(Context& ctx);

/// This frame's seconds of game time: the real seconds times the time scale, 0 while paused. Physics, particles,
/// sprite animation and the `dt` of `on_update` follow it.
AYANA_FUNCTION(Group = game, Name = delta)
float game_delta(Context& ctx);

/// This frame's real seconds, whatever the time scale (for a pause menu's own animation).
AYANA_FUNCTION(Group = game, Name = unscaled_delta)
float game_unscaled_delta(Context& ctx);

/// Seconds of game time played so far: it slows with the time scale and stops while paused. `time()` is real time.
AYANA_FUNCTION(Group = game, Name = time)
double game_time(Context& ctx);

/// Frames since the game started: 0 in `on_start`, 1 in the first `on_update`.
AYANA_FUNCTION(Group = game, Name = frame)
i64 game_frame(Context& ctx);

/// How fast game time runs: 1 normal, 0.5 slow motion, 0 stopped.
AYANA_FUNCTION(Group = game, Name = time_scale)
float game_time_scale(Context& ctx);

/// Sets how fast game time runs, from the next frame: 1 normal, 0.5 slow motion, 2 double speed, 0 stopped. An
/// error if negative. The scale is kept while paused and goes back to 1 when the game restarts.
AYANA_FUNCTION(Group = game, Name = set_time_scale)
void game_set_time_scale(Context& ctx, float scale);

/// Hit-stop: game time stops (or runs at `scale`) for `seconds` of real time, then goes on at its time scale, so a
/// hit lands harder. A new one replaces one still running; 0 seconds ends it. An error if either is negative.
AYANA_FUNCTION(Group = game, Name = hit_stop)
void game_hit_stop(Context& ctx, float seconds, float scale = 0.0f);

/// Pauses the game from the next frame: game time stops (physics, particles, animation, `dt` 0). Scripts' `on_update`
/// still runs, so a script can resume on a key; game UI and sounds carry on.
AYANA_FUNCTION(Group = game, Name = pause)
void game_pause(Context& ctx);

/// Resumes a paused game, at the time scale it had.
AYANA_FUNCTION(Group = game, Name = resume)
void game_resume(Context& ctx);

/// True while the game is paused (game.pause()).
AYANA_FUNCTION(Group = game, Name = paused)
bool game_paused(Context& ctx);

/// A number from `lowest` to just under `highest`, by chance. The same in every language: a headless run with `--seed` gets the
/// same ones each time.
AYANA_FUNCTION(Group = game, Name = random, Step)
float game_random(Context& ctx, float lowest = 0.0f, float highest = 1.0f);

/// A whole number from `lowest` to `highest`, both included, by chance: game.random_int(1, 6) is a die.
AYANA_FUNCTION(Group = game, Name = random_int, Step)
i32 game_random_int(Context& ctx, i32 lowest, i32 highest);

// --- timer and events (M3-G step 4, D-170, D-176) ------------------------------------------------------------
// Internal: in the C ABI only. The engine keeps the timers and handlers and calls back the script that owns one
// (ScriptSystem::Backend::invokeCallback); each language keeps the function under a token of its own and offers
// its own shape on top: Lua timer.after(s, fn) (ScriptSystem.cpp), C# Timer.After(s, () => ...)
// (Ayana.Engine/Callbacks.cs), C++ timer::after(s, [] { ... }) (Module.h).

/// Starts a timer for `script`, called after `seconds` of game time, then (`repeat`) every `seconds`. The timer's
/// id. `token`: Lua's function reference; 0 from C# and C++, which keep the function under the id.
AYANA_FUNCTION(Group = timer, Name = start, Internal)
i64 timer_start(Context& ctx, i64 script, double seconds, bool repeat, i64 token);

/// Starts a timer for `script` counted in frames: called at the start of the update `frames` frames from now (1: the
/// next one), whatever the time scale, paused or not. The timer's id; cancel it with timer_cancel. `token`: as
/// timer_start's. What waiting a number of frames is built on (M3-G step 5).
AYANA_FUNCTION(Group = timer, Name = frames, Internal)
i64 timer_frames(Context& ctx, i64 script, i64 frames, i64 token);

/// Stops a timer. True if it was still waiting.
AYANA_FUNCTION(Group = timer, Name = cancel, Internal)
bool timer_cancel(Context& ctx, i64 timer);

/// Starts a tween for `script` (Lua's tween.to, C#'s Tween.To, C++'s tween::to): `field` of `target` goes to the
/// number or (`isVector`) the vector over `seconds` of game time, with `ease` ("linear", "in", "out", "in_out",
/// "back", "bounce", "elastic"), after `delay`, `plays` times (0: forever), backwards every other play with `yoyo`.
/// `token`: as Host::startTween's. The tween's id.
AYANA_FUNCTION(Group = tween, Name = start, Internal)
i64 tween_start(Context& ctx, i64 script, EntityId target, std::string_view field, bool isVector, double number,
                math::vec3 vector, double seconds, std::string_view ease, double delay, i32 plays, bool yoyo, i64 token);

/// Stops a tween where it is. True if it was still running.
AYANA_FUNCTION(Group = tween, Name = stop, Step)
bool tween_stop(Context& ctx, i64 tween);

/// Jumps a tween to its end and calls its "when done" now. True if it was still running.
AYANA_FUNCTION(Group = tween, Name = finish, Step)
bool tween_finish(Context& ctx, i64 tween);

/// Whether a tween is still running (waiting out its delay counts).
AYANA_FUNCTION(Group = tween, Name = running)
bool tween_running(Context& ctx, i64 tween);

/// Stops every tween on an object, where they are. How many there were.
AYANA_FUNCTION(Group = tween, Name = stop_all, Step)
i32 tween_stop_all(Context& ctx, EntityId target);

/// Calls back `script` whenever `name` is emitted. The handler's id. `token`: as timer_start's.
AYANA_FUNCTION(Group = events, Name = on, Internal)
i64 events_on(Context& ctx, i64 script, std::string_view name, i64 token);

/// Stops a handler. True if it was still on.
AYANA_FUNCTION(Group = events, Name = off, Internal)
bool events_off(Context& ctx, i64 handler);

/// Calls every handler of `name` now, in the order they were added, with a value (`kind`: CallbackValue::Kind;
/// the part it names is used). How many handlers ran.
AYANA_FUNCTION(Group = events, Name = emit, Internal)
i32 events_emit(Context& ctx, std::string_view name, i32 kind, double number, math::vec3 vector, EntityId entity,
                std::string_view text);

// --- ui (polish 3.21, docs/UI.md) --------------------------------------------------------------------------
// Game UI elements by name. C# has the same as the UI class (managed/Ayana.Engine/UI.cs).

/// The UI element called `name` (the first in the Hierarchy), or nothing.
AYANA_FUNCTION(Group = ui, Name = find, NoCSharp)
std::optional<EntityId> ui_find(Context& ctx, std::string_view name);

/// Sets the text of a UI Text (or a text input) by name. False when there's no such element.
AYANA_FUNCTION(Group = ui, Name = set_text, NoCSharp, Step)
bool ui_set_text(Context& ctx, std::string_view name, std::string_view text);

/// The text of a UI Text (or a text input) by name; empty when there's no such element.
AYANA_FUNCTION(Group = ui, Name = text, NoCSharp)
std::string ui_text(Context& ctx, std::string_view name);

/// Shows (or hides) an element and what it holds: a menu, a prompt. False when there's no such element.
AYANA_FUNCTION(Group = ui, Name = show, NoCSharp, Step)
bool ui_show(Context& ctx, std::string_view name, bool shown = true);

/// Hides an element and what it holds. False when there's no such element.
AYANA_FUNCTION(Group = ui, Name = hide, NoCSharp, Step)
bool ui_hide(Context& ctx, std::string_view name);

/// Sets a progress bar's or slider's value, or a toggle (non-zero: on), by name. False when there's none.
AYANA_FUNCTION(Group = ui, Name = set_value, NoCSharp, Step)
bool ui_set_value(Context& ctx, std::string_view name, float value);

/// A progress bar's or slider's value, or a toggle's (1 on, 0 off), by name; 0 when there's none.
AYANA_FUNCTION(Group = ui, Name = value, NoCSharp)
float ui_value(Context& ctx, std::string_view name);

/// Shows a sprite sheet cell of a UI Image by name (counted from the top-left). False when there's none.
AYANA_FUNCTION(Group = ui, Name = set_frame, NoCSharp, Step)
bool ui_set_frame(Context& ctx, std::string_view name, i32 frame);

/// Plays an element's UI Tween from the start (polish 3.25). False when it has none.
AYANA_FUNCTION(Group = ui, Name = play, NoCSharp, Step)
bool ui_play(Context& ctx, std::string_view name);

/// Plays an element's UI Tween backwards, from its end to its start (a menu closing). False when it has none.
AYANA_FUNCTION(Group = ui, Name = reverse, NoCSharp, Step)
bool ui_reverse(Context& ctx, std::string_view name);

/// Stops an element's UI Tween: the element looks as designed again. False when it has none.
AYANA_FUNCTION(Group = ui, Name = stop, NoCSharp, Step)
bool ui_stop(Context& ctx, std::string_view name);

// --- audio -------------------------------------------------------------------------------------------------

/// Plays a sound asset once ("Audio/coin.wav").
AYANA_FUNCTION(Group = audio, Name = play)
void audio_play(Context& ctx, std::string_view path, float volume = 1.0f, float pitch = 1.0f);

/// Stops every sound (the music too).
AYANA_FUNCTION(Group = audio, Name = stop_all)
void audio_stop_all(Context& ctx);

/// Plays a sound asset once in a volume group ("effects", "music" or "voice").
AYANA_FUNCTION(Group = audio, Name = play_in)
void audio_play_in(Context& ctx, std::string_view group, std::string_view path, float volume = 1.0f, float pitch = 1.0f);

/// Sets a volume group's volume, 0 to 1: "master" (everything), "music", "effects" or "voice". For a settings menu;
/// keep it in save data to remember it.
AYANA_FUNCTION(Group = audio, Name = set_volume)
void audio_set_volume(Context& ctx, std::string_view group, float volume);

/// A volume group's volume ("master", "music", "effects" or "voice").
AYANA_FUNCTION(Group = audio, Name = volume)
float audio_volume(Context& ctx, std::string_view group);

/// Draws a line for debugging, `seconds` long (0: this frame), in `color` (0 to 1; white without). Debug drawing
/// shows in the editor's Game and Scene views and in development players; a release player leaves it out. In a 3D scene,
/// what's in front of it hides it, unless `on_top`.
AYANA_FUNCTION(Group = draw, Name = line)
void draw_line(Context& ctx, math::vec3 from, math::vec3 to, std::optional<math::vec3> color = std::nullopt,
               float seconds = 0.0f, bool on_top = false);

/// Draws a box's outline for debugging (`size`: width and height; `angle` in degrees), like draw.line.
AYANA_FUNCTION(Group = draw, Name = box)
void draw_box(Context& ctx, math::vec3 center, math::vec2 size, std::optional<math::vec3> color = std::nullopt,
              float seconds = 0.0f, float angle = 0.0f);

/// Draws a circle's outline for debugging, like draw.line.
AYANA_FUNCTION(Group = draw, Name = circle)
void draw_circle(Context& ctx, math::vec3 center, float radius, std::optional<math::vec3> color = std::nullopt,
                 float seconds = 0.0f);

/// Draws the edges of a 3D box for debugging, turned by `rotation` (degrees, as rotation_3d), like draw.line.
AYANA_FUNCTION(Group = draw, Name = cube)
void draw_cube(Context& ctx, math::vec3 center, math::vec3 size, std::optional<math::vec3> color = std::nullopt, float seconds = 0.0f,
               std::optional<math::vec3> rotation = std::nullopt, bool on_top = false);

/// Draws a sphere as three circles for debugging, like draw.line.
AYANA_FUNCTION(Group = draw, Name = sphere)
void draw_sphere(Context& ctx, math::vec3 center, float radius, std::optional<math::vec3> color = std::nullopt, float seconds = 0.0f,
                 bool on_top = false);

/// Draws text at a world point for debugging, like draw.line.
AYANA_FUNCTION(Group = draw, Name = text)
void draw_text(Context& ctx, math::vec3 at, std::string_view text, std::optional<math::vec3> color = std::nullopt,
               float seconds = 0.0f);

/// Removes every debug shape now.
AYANA_FUNCTION(Group = draw, Name = clear)
void draw_clear(Context& ctx);

/// Whether debug drawing shows here (not in a release player).
AYANA_FUNCTION(Group = draw, Name = enabled)
bool draw_enabled(Context& ctx);

/// How many debug shapes are showing.
AYANA_FUNCTION(Group = draw, Name = count)
i32 draw_count(Context& ctx);

/// Fullscreen (borderless, at the screen's resolution) or a window. Kept until changed; a settings menu saves it
/// itself. The editor's Play mode leaves its window as it is.
AYANA_FUNCTION(Group = display, Name = set_fullscreen)
void display_set_fullscreen(Context& ctx, bool on);

/// Whether the game is fullscreen.
AYANA_FUNCTION(Group = display, Name = fullscreen)
bool display_fullscreen(Context& ctx);

/// The window's size in points, when not fullscreen.
AYANA_FUNCTION(Group = display, Name = set_resolution)
void display_set_resolution(Context& ctx, i32 width, i32 height);

/// The window's size in points (the screen's when fullscreen).
AYANA_FUNCTION(Group = display, Name = resolution)
math::vec2 display_resolution(Context& ctx);

/// Waits for the screen between frames (no tearing; the screen's frame rate) or not.
AYANA_FUNCTION(Group = display, Name = set_vsync)
void display_set_vsync(Context& ctx, bool on);

/// Whether vsync is on.
AYANA_FUNCTION(Group = display, Name = vsync)
bool display_vsync(Context& ctx);

/// The most frames a second the game draws (0: as many as it can, or the screen's with vsync).
AYANA_FUNCTION(Group = display, Name = set_frame_rate_cap)
void display_set_frame_rate_cap(Context& ctx, float fps);

/// The frame-rate cap (0: none).
AYANA_FUNCTION(Group = display, Name = frame_rate_cap)
float display_frame_rate_cap(Context& ctx);

/// How much bigger the game's UI texts are than designed (1; 0.5 to 3). A text grows as far as its box lets it. Lasts until the game stops: a
/// settings menu saves it itself, as with display.
AYANA_FUNCTION(Group = accessibility, Name = set_text_scale)
void accessibility_set_text_scale(Context& ctx, float scale);

/// The text scale (1: as designed).
AYANA_FUNCTION(Group = accessibility, Name = text_scale)
float accessibility_text_scale(Context& ctx);

/// How much bigger the whole UI is than designed (1; 0.5 to 3): every UI Canvas on the screen, with its buttons and pictures.
AYANA_FUNCTION(Group = accessibility, Name = set_ui_scale)
void accessibility_set_ui_scale(Context& ctx, float scale);

/// The UI scale (1: as designed).
AYANA_FUNCTION(Group = accessibility, Name = ui_scale)
float accessibility_ui_scale(Context& ctx);

/// Changes the picture's colors so that a color-blind player tells more of them apart: "protanopia" (red), "deuteranopia" (green), "tritanopia"
/// (blue), or "none". `amount` is how strongly, 0 to 1.
AYANA_FUNCTION(Group = accessibility, Name = set_color_filter)
void accessibility_set_color_filter(Context& ctx, std::string_view kind, float amount = 1.0f);

/// The color filter: "none", "protanopia", "deuteranopia" or "tritanopia".
AYANA_FUNCTION(Group = accessibility, Name = color_filter)
std::string accessibility_color_filter(Context& ctx);

/// Less motion: the camera doesn't shake, and UI animations fade without moving or growing. Ask reduce_motion() before your own effects.
AYANA_FUNCTION(Group = accessibility, Name = set_reduce_motion)
void accessibility_set_reduce_motion(Context& ctx, bool on);

/// Whether the player asked for less motion.
AYANA_FUNCTION(Group = accessibility, Name = reduce_motion)
bool accessibility_reduce_motion(Context& ctx);

/// Shows captions at the bottom of the screen, or not (off when the game starts).
AYANA_FUNCTION(Group = captions, Name = set_enabled)
void captions_set_enabled(Context& ctx, bool on);

/// Whether captions are shown.
AYANA_FUNCTION(Group = captions, Name = enabled)
bool captions_enabled(Context& ctx);

/// A caption for what's heard: words, or [a door creaks]. `text` and `speaker` can be localization keys. Without `seconds` it stays as long as it
/// takes to read. Call it whether captions are on or not. An Audio Source has a Caption of its own.
AYANA_FUNCTION(Group = captions, Name = show)
void captions_show(Context& ctx, std::string_view text, float seconds = 0.0f, std::string_view speaker = "");

/// Takes every caption away.
AYANA_FUNCTION(Group = captions, Name = clear)
void captions_clear(Context& ctx);

/// How dark the box behind captions is: 0 (none) to 1 (black).
AYANA_FUNCTION(Group = captions, Name = set_background)
void captions_set_background(Context& ctx, float amount);

/// The captions there are now, one on a line, the oldest first ("" without any), whether they're shown or not.
AYANA_FUNCTION(Group = captions, Name = current)
std::string captions_current(Context& ctx);

/// Whether the game sends its maker what players do, and this player hasn't been asked yet: Project Settings > Game has an address, and
/// analytics.consent() is "unknown". Ask with a yes and a no that are as easy to choose.
AYANA_FUNCTION(Group = analytics, Name = should_ask)
bool analytics_should_ask(Context& ctx);

/// The player's answer, kept on this computer. Without a yes nothing is kept or sent; a no later forgets the player's number and what waits.
AYANA_FUNCTION(Group = analytics, Name = set_consent)
void analytics_set_consent(Context& ctx, bool yes);

/// "yes", "no", or "unknown" when the player hasn't been asked.
AYANA_FUNCTION(Group = analytics, Name = consent)
std::string analytics_consent(Context& ctx);

/// Something that happened: analytics.event("level_done", "Cave", 42.5). Goes to the project's address with others, only with the player's
/// consent. Never put in it what tells who someone is. The editor writes it to the Console instead.
AYANA_FUNCTION(Group = analytics, Name = event)
void analytics_event(Context& ctx, std::string_view name, std::string_view label = "", float value = 0.0f);

/// The one that an object with Senses has noticed: the one it sees, or else the one it remembers best. Nil if there's none.
AYANA_FUNCTION(Group = senses, Name = target)
std::optional<EntityId> senses_target(Context& ctx, EntityId e);

/// Whether an object with Senses sees another right now, sure of it or not yet. `who` left out: anyone it looks for.
AYANA_FUNCTION(Group = senses, Name = sees)
bool senses_sees(Context& ctx, EntityId e, std::optional<EntityId> who = std::nullopt);

/// How sure an object with Senses is of another, 0 to 1. At 1 it has noticed them. `who` left out: the one it's surest of.
AYANA_FUNCTION(Group = senses, Name = sure)
float senses_sure(Context& ctx, EntityId e, std::optional<EntityId> who = std::nullopt);

/// Where the newest thing was that it saw, heard or felt: a place to look into. Nil if there's nothing it remembers.
AYANA_FUNCTION(Group = senses, Name = place)
std::optional<math::vec3> senses_place(Context& ctx, EntityId e);

/// What told it of that: "seen", "heard", "hurt", or "" for nothing.
AYANA_FUNCTION(Group = senses, Name = how)
std::string senses_how(Context& ctx, EntityId e);

/// How many seconds ago that was. 0 while it sees someone, and when there's nothing.
AYANA_FUNCTION(Group = senses, Name = since)
float senses_since(Context& ctx, EntityId e);

/// A noise: objects with Senses within `radius` hear it, from half as far through a wall. `who` made it; left out: nobody.
AYANA_FUNCTION(Group = senses, Name = noise)
void senses_noise(Context& ctx, math::vec3 at, float radius, std::optional<EntityId> who = std::nullopt);

/// Tells an object with Senses that it was hurt: it notices `by` at once, wherever they are. `from`: where it came from, if not from them.
AYANA_FUNCTION(Group = senses, Name = hurt)
void senses_hurt(Context& ctx, EntityId e, std::optional<EntityId> by = std::nullopt, std::optional<math::vec3> from = std::nullopt);

/// Makes an object with Senses forget everyone.
AYANA_FUNCTION(Group = senses, Name = forget)
void senses_forget(Context& ctx, EntityId e);

// --- ai -----------------------------------------------------------------------------------------------------
// Behavior trees (TODO 7.3 b, D-411). ai.get and ai.set take or give any value, so each language writes them on the Internal ai_put and
// ai_take, as net's: Lua in LuaAi.cpp, C# in Ayana.Engine/Ai.cs, C++ in Module.h.

/// The step the object's Behavior Tree is on: its note, or the method it calls, or what it is ("walk_to"). Empty when it does nothing.
AYANA_FUNCTION(Group = ai, Name = step)
std::string ai_step(Context& ctx, EntityId e);

/// Ends the "do ... wait=true" step that the object's Behavior Tree is on. `done`: false when it couldn't be done. False if no step waits.
AYANA_FUNCTION(Group = ai, Name = finish, Step)
bool ai_finish(Context& ctx, EntityId e, bool done = true);

/// Starts the object's Behavior Tree from the top, with the values its file has. Also one that was stopped.
AYANA_FUNCTION(Group = ai, Name = restart)
void ai_restart(Context& ctx, EntityId e);

/// Stops the object's Behavior Tree, and the walk it's on, until ai.restart. A script then says what the object does.
AYANA_FUNCTION(Group = ai, Name = stop)
void ai_stop(Context& ctx, EntityId e);

/// Changes one of a Behavior Tree's values, for every language's ai.set.
AYANA_FUNCTION(Group = ai, Name = put, Internal)
void ai_put(Context& ctx, i64 entity, std::string_view name, i32 kind, double number, math::vec3 vector, i64 value_entity, std::string_view text);

/// Finds one of a Behavior Tree's values for ai.get: its kind, 0 for none. Then net_taken_number, _vector, _text and ai_taken_entity have it.
AYANA_FUNCTION(Group = ai, Name = take, Internal)
i32 ai_take(Context& ctx, i64 entity, std::string_view name);
/// The object that ai_take found.
AYANA_FUNCTION(Group = ai, Name = taken_entity, Internal)
i64 ai_taken_entity(Context& ctx);

// --- flow ---------------------------------------------------------------------------------------------------
// What the copy of a script that runs while its Flow graph is watched calls (TODO 8.7, D-429). Not for scripts: each language's own flow.at and
// flow.value are on these. Without a watcher they do nothing.

/// The script of a watched graph came to this node.
AYANA_FUNCTION(Group = flow, Name = at, Internal)
void flow_at(Context& ctx, i64 entity, std::string_view graph, i32 node);

/// What one of its nodes gave.
AYANA_FUNCTION(Group = flow, Name = value, Internal)
void flow_value(Context& ctx, i64 entity, std::string_view graph, i32 node, std::string_view output, i32 kind, double number, math::vec3 vector, i64 value_entity,
                std::string_view text);

/// How many mods the player has: folders in mods.folder(), used or not. 0 when the game doesn't allow mods (Project Settings > Game).
AYANA_FUNCTION(Group = mods, Name = count)
i32 mods_count(Context& ctx);

/// The id of one of the mods: `index` is 1 to mods.count(). "" if there's no such one.
AYANA_FUNCTION(Group = mods, Name = id)
std::string mods_id(Context& ctx, i32 index);

/// A mod's name.
AYANA_FUNCTION(Group = mods, Name = name)
std::string mods_name(Context& ctx, std::string_view id);

/// A mod's version, such as "1.0".
AYANA_FUNCTION(Group = mods, Name = version)
std::string mods_version(Context& ctx, std::string_view id);

/// What a mod says of itself.
AYANA_FUNCTION(Group = mods, Name = description)
std::string mods_description(Context& ctx, std::string_view id);

/// Who made a mod.
AYANA_FUNCTION(Group = mods, Name = author)
std::string mods_author(Context& ctx, std::string_view id);

/// Whether a mod is used in this run of the game.
AYANA_FUNCTION(Group = mods, Name = used)
bool mods_used(Context& ctx, std::string_view id);

/// Why a mod that's switched on isn't used, or "".
AYANA_FUNCTION(Group = mods, Name = problem)
std::string mods_problem(Context& ctx, std::string_view id);

/// Whether a mod is switched on. Those that are new are.
AYANA_FUNCTION(Group = mods, Name = enabled)
bool mods_enabled(Context& ctx, std::string_view id);

/// Switches a mod on or off, from the next time the game starts.
AYANA_FUNCTION(Group = mods, Name = set_enabled)
void mods_set_enabled(Context& ctx, std::string_view id, bool on);

/// The folder on this computer where players put mods, to show them. "" when the game doesn't allow them.
AYANA_FUNCTION(Group = mods, Name = folder)
std::string mods_folder(Context& ctx);

/// The string for `key` in the current language (Localization/<language>.strings), else in the default language,
/// else the key itself.
AYANA_FUNCTION(Group = text, Name = get)
std::string text_get(Context& ctx, std::string_view key);

/// Whether `key` has a string in the current or the default language.
AYANA_FUNCTION(Group = text, Name = has)
bool text_has(Context& ctx, std::string_view key);

/// Switches the language ("pt"): every text.get and UI Text with a Key follows. An error if there are no strings for
/// it. The editor's Stop puts back the language Play started with.
AYANA_FUNCTION(Group = text, Name = set_language)
void text_set_language(Context& ctx, std::string_view code);

/// The current language's code.
AYANA_FUNCTION(Group = text, Name = language)
std::string text_language(Context& ctx);

/// How many languages the game has strings for.
AYANA_FUNCTION(Group = text, Name = language_count)
i32 text_language_count(Context& ctx);

/// Language `index` (1 to language_count), in alphabetical order of their codes: for a settings menu's list.
AYANA_FUNCTION(Group = text, Name = language_at)
std::string text_language_at(Context& ctx, i32 index);

/// A number as text to show, the same in every language: rounded to at most `decimals` places (0 to 9), without zeros at the
/// end. 3 is "3" and 2.5 is "2.5".
AYANA_FUNCTION(Group = text, Name = number)
std::string text_number(Context& ctx, double value, i32 decimals = 3);

/// A vector as text to show: "(1, 2.5, 0)". Its numbers are as text.number writes them.
AYANA_FUNCTION(Group = text, Name = vector)
std::string text_vector(Context& ctx, math::vec3 value, i32 decimals = 3);

/// Plays a music track, looping, in the Music group. It carries on across scene loads; playing the track that's
/// already playing changes nothing, so every level can ask for its music. Another track crossfades over
/// `fade` seconds (real time: it carries on while the game is paused).
AYANA_FUNCTION(Group = music, Name = play)
void music_play(Context& ctx, std::string_view path, float fade = 0.0f);

/// Stops the music, fading out over `fade` seconds.
AYANA_FUNCTION(Group = music, Name = stop)
void music_stop(Context& ctx, float fade = 0.0f);

/// The track that's playing ("" when none, or when it's fading out).
AYANA_FUNCTION(Group = music, Name = current)
std::string music_current(Context& ctx);

/// Whether a track is playing (fading in counts; fading out doesn't).
AYANA_FUNCTION(Group = music, Name = playing)
bool music_playing(Context& ctx);

/// Sets the music's own volume (0 to 1), under the Music group's.
AYANA_FUNCTION(Group = music, Name = set_volume)
void music_set_volume(Context& ctx, float volume);

/// The music's own volume.
AYANA_FUNCTION(Group = music, Name = volume)
float music_volume(Context& ctx);

// --- global ------------------------------------------------------------------------------------------------

/// Writes a line to the Console.
AYANA_FUNCTION(Group = global, Name = print, Alias = log, Varargs)
void log_print(Context& ctx, std::string_view message);

/// Writes a warning to the Console.
AYANA_FUNCTION(Group = global, Name = warn, Varargs)
void log_warn(Context& ctx, std::string_view message);

/// Writes an error located in a source file (C# and C++ exceptions); the Console row opens it there.
AYANA_FUNCTION(Group = global, Name = error_at, NoLua)
void log_error_at(Context& ctx, std::string_view file, i32 line, std::string_view message);

/// Seconds since scripting started.
AYANA_FUNCTION(Group = global, Name = time)
double time(Context& ctx);

} // namespace ayana::scripting::api
