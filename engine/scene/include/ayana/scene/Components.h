#pragma once

// The scene's ECS components (D-033). Each one is reflected (D-032), which is
// how the serializer, the Inspector, scripts and copy/paste find their fields.

#include "ayana/core/Guid.h"
#include "ayana/ecs/Entity.h"
#include "ayana/math/Math.h"
#include "ayana/physics/World2D.h"
#include "ayana/reflect/Annotations.h"
#include "ayana/render/RenderWorld.h"
#include "ayana/scene/ParticleState.h"
#include "ayana/scene/Tilemap.h"

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ayana::render {
struct ClothMesh; // ClothMesh.h: what a Cloth is made of
}

namespace ayana::scene {

struct Fracture; // Fracture.h: a Breakable's pieces


// Every entity has these three.

// Name, tag and the active flag.
AYANA_COMPONENT(Hidden)
struct EntityInfo {
    std::string name;
    std::string tag; // free-form label for scripts ("Player", "Enemy", ...); empty = untagged
    bool active = true;
    AYANA_FIELD(Min = 0, Max = 15, Tooltip = "Collision layer (Project Settings names them)")
    i32 layer = 0;
};

// Parent and children (in display order). The Scene keeps both sides in sync;
// don't edit this directly, use Scene::setParent(). Scene files store it as
// each entity's `parent` plus the entity order, not as a component.
AYANA_COMPONENT(Hidden, Transient)
struct Hierarchy {
    ecs::Entity parent{};
    std::vector<ecs::Entity> children;
};

// Links an entity to the one it was instantiated from in a prefab (D-037). Every
// entity of an instance has one; the instance root's `instance` is its own Guid.
// Scene files store instances as the prefab plus overrides, not this component.
AYANA_COMPONENT(Hidden, Transient)
struct PrefabLink {
    AYANA_FIELD(Asset = Prefab)
    std::string prefab;  // the prefab asset
    Guid source;         // the matching entity in the prefab
    Guid instance;       // the instance root's Guid
};

AYANA_COMPONENT(Category = "Core",
                Tooltip = "Where the object is, how it's turned and how large it is. Every object has one, and children move with their parent.")
struct Transform {
    AYANA_FIELD(Step = 0.05)
    math::vec3 position{};
    math::quat rotation{};
    AYANA_FIELD(Step = 0.01)
    math::vec3 scale{1.0f, 1.0f, 1.0f};

    math::mat4 local() const { return math::trs(position, rotation, scale); }
};

// The optional components.

// A built-in mesh, or a model asset when `model` is set. For models the
// imported materials are used and `material.baseColor` tints them.
AYANA_COMPONENT(Category = "Rendering", Icon = "box",
                Tooltip = "Draws a 3D shape: a built-in mesh or a model from Assets, with its materials.")
struct MeshRenderer {
    bool enabled = true;
    render::MeshId mesh = render::MeshId::Cube;
    AYANA_FIELD(Asset = Model)
    std::string model; // asset path, e.g. "Models/tree.gltf"
    AYANA_FIELD(Tooltip = "One part of the model, by its name. Empty: all of it")
    std::string part; // one node of the model, by name; empty: all of it (D-243)
    render::Material material;
    AYANA_FIELD(Asset = Material, Tooltip = "A material file, used instead of the settings here and the model's own")
    std::string materialAsset; // asset path, e.g. "Materials/bricks.material" (D-238)
    AYANA_FIELD(Tooltip = "Whether it stands in the way of light. Off for a lamp around its own light, for example")
    bool castShadows = true;
    AYANA_FIELD(Advanced, DisplayName = "Takes Decals", Tooltip = "Whether decals show on it, and rain and snow. Off for what moves through them. An animated character only has those that are On Character")
    bool decals = true; // D-360
};

// A value for a setting of its material's shader.
AYANA_STRUCT()
struct MaterialValue {
    std::string name; // the setting's, as the shader has it
    AYANA_FIELD(Step = 0.01, Tooltip = "A number is in the first, a color in the first three")
    math::vec4 value{};

    bool operator==(const MaterialValue&) const = default;
};

// This object's own values for the settings of its material's shader (D-354), in place of the material's: one enemy dissolves while the
// others that share its material don't. Scripts change them with entity:set_material_value().
AYANA_COMPONENT(DisplayName = "Material Values", Category = "Rendering", Icon = "sliders-horizontal",
                Tooltip = "Gives this object its own values for its material's settings, while others with the same material keep theirs.")
struct MaterialValues {
    bool enabled = true;
    std::vector<MaterialValue> values;
};

// How much of one of a model's morph targets there is.
AYANA_STRUCT()
struct MorphValue {
    std::string name; // the morph target's, as the model has it
    AYANA_FIELD(Step = 0.01, Tooltip = "0 is none of it, 1 all of it")
    float value = 0.0f;

    bool operator==(const MorphValue&) const = default;
};

// Changes the shape of a model that has morph targets (D-454): a face that smiles, blinks or talks. What's listed here counts in place of what the
// object's animations say; the others stay theirs. Scripts change them with entity:set_morph().
AYANA_COMPONENT(DisplayName = "Morph Targets", Category = "Rendering", Icon = "user",
                Tooltip = "Changes the shape of a model that was made with morph targets (shape keys, blend shapes): a face that smiles or blinks.")
struct MorphTargets {
    bool enabled = true;
    std::vector<MorphValue> values;
};

// A light for 3D scenes. Directional: the sun, the same everywhere, along the entity's local -Z axis (the first one counts).
// Point: from where the entity is, in every direction. Spot: from there along its -Z axis, in a cone.
AYANA_COMPONENT(DisplayName = "Light", Category = "Rendering", Icon = "sun",
                Tooltip = "Lights a 3D scene. Directional is a sun, the same everywhere; Point shines in every direction; Spot shines in a cone.")
struct Light {
    AYANA_ENUM()
    enum class Kind : u8 { Directional, Point, Spot };

    bool enabled = true;
    AYANA_FIELD(DisplayName = "Type")
    Kind kind = Kind::Directional;
    AYANA_FIELD(Color)
    math::vec3 color{1.0f, 0.95f, 0.88f};
    AYANA_FIELD(Min = 0, Max = 1000, Step = 0.05, Tooltip = "How bright. For Point and Spot: one unit away; it falls with the square of the distance")
    float intensity = 2.2f;
    AYANA_FIELD(Min = 0.01, Max = 1000, Step = 0.05, Tooltip = "Point and Spot: how far the light reaches")
    float range = 8.0f;
    AYANA_FIELD(Min = 1, Max = 179, Step = 1, Tooltip = "Spot: how wide the cone is, in degrees")
    float spotAngle = 50.0f;
    AYANA_FIELD(Advanced, Min = 0, Max = 1, Step = 0.01, Tooltip = "Spot: how much of the cone fades towards its edge")
    float spotSoftness = 0.3f;
    AYANA_FIELD(DisplayName = "In Fog", Min = 0, Max = 20, Step = 0.05, Tooltip = "How strongly it lights the fog, when Sky and Fog has Light in Fog. 0: not at all")
    float inFog = 1.0f;
    AYANA_FIELD(Category = "Shadows", Tooltip = "Whether meshes cast shadows in its light. For Point and Spot: in that of the lights nearest to the camera, as there's a fixed number of shadow maps")
    bool shadows = true;
    AYANA_FIELD(Advanced, Min = 0, Max = 1, Step = 0.01, Tooltip = "How dark the shadows are")
    float shadowStrength = 1.0f;
    AYANA_FIELD(Advanced, Min = 0.01, Max = 100, Step = 0.01, Tooltip = "Point and Spot: what's nearer to the light than this casts no shadow, such as its own lamp")
    float shadowStart = 0.1f;
    AYANA_FIELD(Advanced, Min = 1, Max = 1000, Step = 1, Tooltip = "Directional: how far from the camera there are shadows. Less makes them sharper")
    float shadowDistance = 60.0f;
    AYANA_FIELD(Advanced, Min = 1, Max = 4, Tooltip = "Shadow maps, from near to far. More are sharper, and take longer")
    i32 shadowCascades = 3;
};

// Light that bounces (D-290): a box of probes around the entity that learn, as the game runs, the light reaching them
// from every side, sun and lamps and what those light, and light everything in it with that in place of the flat ambient.
// The first one counts.
AYANA_COMPONENT(DisplayName = "Global Illumination", Category = "Rendering", Icon = "sun",
                Tooltip = "Light that bounces from surface to surface inside a box around the object, so shade and rooms look natural. A scene uses the first one.")
struct GlobalIllumination {
    bool enabled = true;
    AYANA_FIELD(Tooltip = "How far the probes reach, along each side, around the entity (its scale too)")
    math::vec3 size{16.0f, 8.0f, 16.0f};
    AYANA_FIELD(Min = 0.25, Max = 8, Step = 0.05, Tooltip = "How far apart the probes are. Nearer: finer light, more to update")
    float spacing = 1.0f;
    AYANA_FIELD(Min = 0, Max = 4, Step = 0.01, Tooltip = "How bright the bounced light is")
    float intensity = 1.0f;
};

// A picture on whatever is inside its box (TODO 5.9, D-360): dirt, a poster, a crack, a bullet hole. It falls along the object's -Z, as a light shines, so
// `look_at` turns it into a wall.
AYANA_COMPONENT(DisplayName = "Decal", Category = "Rendering", Icon = "image",
                Tooltip = "Puts a picture on whatever is inside its box: dirt, a poster, a crack. It falls along the object's -Z, the way a light shines.")
struct Decal {
    bool enabled = true;
    AYANA_FIELD(Asset = Material, Tooltip = "What it's made of: its color texture and how see-through that is, its normal map, metallic, roughness and glow")
    std::string material;
    AYANA_FIELD(Color, Tooltip = "Times the material's")
    math::vec4 color{1.0f, 1.0f, 1.0f, 1.0f}; // sRGB
    AYANA_FIELD(Min = 0.01, Step = 0.05, Tooltip = "Its width and height, and how deep it reaches: only what's in this box gets it")
    math::vec3 size{1.0f, 1.0f, 0.5f};
    AYANA_FIELD(DisplayName = "Covers", Min = 0, Max = 1, Step = 0.05, Tooltip = "How much of the surface's own shine it replaces with its material's. 0: only the color, as paint that has soaked in")
    float cover = 1.0f;
    AYANA_FIELD(Advanced, DisplayName = "Max Angle", Min = 1, Max = 89, Step = 1, Tooltip = "Degrees: surfaces turned further away from it stay clean, so that it doesn't smear down a wall")
    float maxAngle = 75.0f;
    AYANA_FIELD(Tooltip = "For a decal under an animated character: it goes on its skin and bends with it, and on nothing else. It stays where it is when it starts or is added")
    bool onCharacter = false; // D-460
    AYANA_FIELD(Advanced, Tooltip = "Over decals with a lower order")
    i32 order = 0;
    AYANA_FIELD(Advanced, DisplayName = "Fade Distance", Min = 0, Step = 1, Tooltip = "World units from the camera where it's gone, which saves time with many small ones. 0: never")
    float fadeDistance = 0.0f;
    AYANA_IGNORE()
    ecs::Entity stuckTo{}; // the character it's on, once it is,
    AYANA_IGNORE()
    math::mat4 stuckFrom;         // where it was under it then,
    AYANA_IGNORE()
    math::mat4 stuckAt;           // and its place on the skin as the model was made
};

// What smooth surfaces in a box mirror (TODO 5.7, D-358): the scene as it's seen from the middle of the box, put where the box's walls are.
// So the box should be as large as the room. Boxes may overlap; without one, surfaces mirror only the sky.
AYANA_COMPONENT(DisplayName = "Reflection Probe", Category = "Rendering", Icon = "box",
                Tooltip = "What shiny surfaces in its box mirror. Make the box as large as the room. Without one, they mirror only the sky.")
struct ReflectionProbe {
    bool enabled = true;
    AYANA_FIELD(Min = 0.1, Step = 0.1, Tooltip = "The room it's for, around the object: its sides belong where the walls are")
    math::vec3 size{10.0f, 5.0f, 10.0f};
    AYANA_FIELD(Min = 0, Max = 4, Step = 0.01, Tooltip = "How bright its reflections are")
    float strength = 1.0f;
    AYANA_FIELD(Advanced, Min = 0, Step = 0.05, Tooltip = "World units past its sides over which it fades into the sky, and inside them into another probe")
    float blend = 0.5f;
    AYANA_FIELD(DisplayName = "Keep Up to Date", Tooltip = "Taken again and again while the game runs, for light and things that move. Else only when the scene starts")
    bool always = false;
};

// What's around a 3D scene (D-255): the sky's colors and clouds, the light that comes from everywhere, and fog. The first one
// counts; without any, there's a plain blue sky.
AYANA_COMPONENT(DisplayName = "Sky and Fog", Category = "Rendering", Icon = "sun",
                Tooltip = "The sky, the clouds, the light from all around and the fog of a 3D scene. A scene uses the first one.")
struct Environment3D {
    bool enabled = true;
    AYANA_FIELD(DisplayName = "Sky Picture", Asset = Sky, Tooltip = "A .hdr picture of all that's around, in place of the sky's colors and clouds. It lights the scene too, times Ambient Strength")
    std::string skyPicture;
    AYANA_FIELD(Advanced, DisplayName = "Picture Turn", Step = 1, Tooltip = "Degrees to the left")
    float pictureTurn = 0.0f;
    AYANA_FIELD(Advanced, DisplayName = "Picture Strength", Min = 0, Max = 100, Step = 0.05, Tooltip = "How bright the picture looks")
    float pictureStrength = 1.0f;
    AYANA_FIELD(Color)
    math::vec3 skyTop{0.24f, 0.46f, 0.78f}; // sRGB, as all its colors
    AYANA_FIELD(Color)
    math::vec3 skyHorizon{0.66f, 0.76f, 0.84f};
    AYANA_FIELD(Color, Tooltip = "Below the horizon")
    math::vec3 skyGround{0.36f, 0.37f, 0.38f};
    AYANA_FIELD(Min = 0, Max = 1, Step = 0.01, Tooltip = "How much of the sky they cover")
    float clouds = 0.35f;
    AYANA_FIELD(Advanced, Color)
    math::vec3 cloudColor{1.0f, 1.0f, 1.0f};
    AYANA_FIELD(Advanced, Step = 0.05)
    float cloudSpeed = 1.0f;
    AYANA_FIELD(Advanced, Color, Tooltip = "The light from above, also in the sun's shadow")
    math::vec3 ambientSky{0.51f, 0.57f, 0.65f};
    AYANA_FIELD(Advanced, Color, Tooltip = "The light from below")
    math::vec3 ambientGround{0.35f, 0.33f, 0.31f};
    AYANA_FIELD(Min = 0, Max = 10, Step = 0.05, Tooltip = "How bright those two are")
    float ambientStrength = 1.0f;
    AYANA_FIELD(Color)
    math::vec3 fogColor{0.74f, 0.81f, 0.87f};
    AYANA_FIELD(Min = 0, Max = 1, Step = 0.001, Tooltip = "0: no fog. At 0.02, what's 50 units away is two thirds hidden")
    float fogDensity = 0.004f;
    AYANA_FIELD(Advanced, Min = 0, Step = 0.5, Tooltip = "How far around the camera there is none")
    float fogStart = 0.0f;
    AYANA_FIELD(Advanced, Step = 0.1, Tooltip = "The height where the fog is as dense as set")
    float fogFloor = 0.0f;
    AYANA_FIELD(Advanced, Min = 0, Max = 10, Step = 0.01, Tooltip = "How fast it thins above that, for mist that lies low. 0: the same at every height")
    float fogFalloff = 0.0f;
    AYANA_FIELD(DisplayName = "Fog on Effects", Tooltip = "Particles, hair and unlit sprites fade into the fog too, as everything else does. Off in scenes made before there was this")
    bool fogOnEffects = false; // D-448; new ones have it on
    AYANA_FIELD(Advanced, DisplayName = "Sun Glow", Min = 0, Max = 4, Step = 0.05, Tooltip = "How much of the sun's color the fog takes when looking towards it")
    float sunGlow = 0.5f;
    AYANA_FIELD(DisplayName = "Light in Fog", Min = 0, Max = 20, Step = 0.05, Tooltip = "How strongly the sun and the lamps light the fog, with their shadows in it. 0: the fog has only its own color")
    float fogLight = 0.0f; // D-359
    AYANA_FIELD(Advanced, DisplayName = "Light Distance", Min = 1, Max = 1000, Step = 1, Tooltip = "How far from the camera there's light in the fog. Less makes it finer")
    float fogLightRange = 60.0f;
    AYANA_FIELD(DisplayName = "Fog Patches", Min = 0, Max = 1, Step = 0.05, Tooltip = "How uneven the fog is, where there's light in it: 1 leaves clear gaps")
    float fogPatches = 0.0f;
    AYANA_FIELD(Advanced, DisplayName = "Patch Size", Min = 0.1, Step = 0.1, Tooltip = "World units")
    float fogPatchSize = 6.0f;
    AYANA_FIELD(Advanced, DisplayName = "Fog Drift", Step = 0.05, Tooltip = "Where the patches move to, in units a second")
    math::vec3 fogDrift{0.4f, 0.0f, 0.1f};
    AYANA_FIELD(DisplayName = "Sun Shafts", Min = 0, Max = 4, Step = 0.05, Tooltip = "Rays of sunlight between what stands before the sun")
    float sunShafts = 0.0f;
};

AYANA_ENUM()
enum class WeatherKind : u8 { Clear, Cloudy, Overcast, Fog, Rain, Storm, Snow };
AYANA_ENUM()
enum class WeatherView : u8 { Side, Above }; // D-447

// Where a Weather is while the game runs (Weather.h).
class SnowTracks;
class Roofs2D;
struct WeatherState {
    struct Now {
        float clouds = 0.0f, dark = 0.0f; // how much of the sky they cover, and how much of the light they take
        float fog = 0.0f, rain = 0.0f, snow = 0.0f;
        float wind = 1.0f, gusts = 0.4f, storm = 0.0f;
        bool operator==(const Now&) const = default;
    };
    Now now, from, to;
    float t = 1.0f; // from one to the other
    float wet = 0.0f, white = 0.0f, flash = 0.0f, flashIn = 2.0f;
    math::vec3 rainCome{}, snowCome{}; // how far it has fallen
    u32 seed = 7;
    bool started = false;
    std::shared_ptr<SnowTracks> tracks; // while the game runs (D-445)
    std::shared_ptr<Roofs2D> roofs;     // in a 2D scene (D-447)
};

// The time of day and the weather (TODO 5.18, D-369): it turns the sun, and changes the light, the sky and the fog that the scene set. The first one counts. For 3D scenes, and 2D ones (D-447).
AYANA_COMPONENT(DisplayName = "Weather and Time", Category = "Rendering", Icon = "sun",
                Tooltip = "The time of day and the weather. In 3D it turns the sun and changes the light, the sky and the fog; in 2D it changes the camera's ambient light. Rain and snow fall in both.")
struct Weather {
    bool enabled = true;
    AYANA_FIELD(Category = "Time", DisplayName = "Time of Day", Min = 0, Max = 24, Step = 0.05, Tooltip = "In hours: 6 is sunrise, 12 noon, 18 sunset. It turns the scene's Directional Light")
    float hour = 10.0f;
    AYANA_FIELD(DisplayName = "Day Length", Min = 0, Step = 0.5, Tooltip = "Minutes that a whole day takes while the game runs. 0: time stands still")
    float dayLength = 0.0f;
    AYANA_FIELD(Advanced, DisplayName = "Noon Height", Min = 1, Max = 90, Step = 1, Tooltip = "Degrees: how high the sun gets. Low in winter and far north")
    float noonHeight = 55.0f;
    AYANA_FIELD(Advanced, DisplayName = "Sun Turn", Min = -180, Max = 180, Step = 1, Tooltip = "Degrees. At 0 the sun rises along the X axis")
    float sunTurn = 0.0f;
    AYANA_FIELD(Category = "Weather", DisplayName = "Weather", Tooltip = "What it's like. While the game runs, a new one comes slowly")
    WeatherKind kind = WeatherKind::Clear;
    AYANA_FIELD(Min = 0, Max = 1, Step = 0.05, Tooltip = "0: clear after all. 1: as much as there is")
    float strength = 1.0f;
    AYANA_FIELD(DisplayName = "Change Time", Min = 0, Step = 0.5, Tooltip = "Seconds until new weather is there. 0: at once")
    float changeTime = 10.0f;
    AYANA_FIELD(Step = 0.1, Tooltip = "The wind's velocity when it's clear, in units a second. Rain and storms make it stronger. It's also that of every Foliage")
    math::vec3 wind{3.0f, 0.0f, 1.0f};
    AYANA_FIELD(Tooltip = "Flashes in a storm. Scripts read Flash, for the thunder")
    bool lightning = true;
    AYANA_FIELD(Category = "Ground", DisplayName = "Wet Ground", Min = 0, Max = 1, Step = 0.05, Tooltip = "At least this wet, whatever the weather: after a rain")
    float wetGround = 0.0f;
    AYANA_FIELD(DisplayName = "Snow on Ground", Min = 0, Max = 1, Step = 0.05, Tooltip = "At least this white, whatever the weather: in winter")
    float snowOnGround = 0.0f;
    AYANA_FIELD(DisplayName = "Track Depth", Min = 0, Max = 1, Step = 0.01, Tooltip = "How deep what walks and rolls sinks into the snow, in units: characters leave footprints, bodies with a Rigidbody 3D furrows. 0: no tracks")
    float trackDepth = 0.0f;
    AYANA_FIELD(Advanced, DisplayName = "Track Time", Min = 1, Step = 5, Tooltip = "Seconds of the heaviest snow until a track is filled. It stays while no snow falls")
    float trackTime = 60.0f;
    AYANA_FIELD(Advanced, DisplayName = "Soak Time", Min = 0, Step = 1, Tooltip = "Seconds of the heaviest rain or snow until the ground is wet, or white")
    float soakTime = 15.0f;
    AYANA_FIELD(Advanced, DisplayName = "Dry Time", Min = 0, Step = 1, Tooltip = "Seconds until it's dry again, or the snow has melted")
    float dryTime = 60.0f;
    AYANA_FIELD(Category = "In 2D", DisplayName = "Seen From", Tooltip = "In a 2D scene. Side: rain falls down the picture and stops on what's solid. Above: it lands everywhere")
    WeatherView view2D = WeatherView::Side;
    AYANA_FIELD(DisplayName = "Drop Size", Min = 0.05, Max = 100, Step = 0.05, Tooltip = "How large drops, flakes and the snow on the ground are, and how fast they fall. 1 suits a character about 1 unit high")
    float size2D = 1.0f;
    AYANA_FIELD(SortingLayer, DisplayName = "Sorting Layer", Tooltip = "The layer it falls in. Empty is Default")
    std::string sortingLayer;
    AYANA_FIELD(Tooltip = "What falls, and fog, are before the sprites up to this order in the layer")
    i32 order = 1000;
    AYANA_FIELD(Advanced, DisplayName = "Ground Order", Tooltip = "Snow and water on the ground are before the sprites up to this order: the ground's own")
    i32 groundOrder = 0;
    AYANA_FIELD(Category = "Now", ReadOnly, Tooltip = "0 at night, 1 when the sun is well up")
    float daylight = 1.0f;
    AYANA_FIELD(ReadOnly, Tooltip = "How much rain falls")
    float raining = 0.0f;
    AYANA_FIELD(ReadOnly, Tooltip = "How much snow falls")
    float snowing = 0.0f;
    AYANA_FIELD(ReadOnly, Tooltip = "How wet the ground is under the open sky")
    float wetness = 0.0f;
    AYANA_FIELD(ReadOnly, Tooltip = "How much snow lies there")
    float whiteness = 0.0f;
    AYANA_FIELD(ReadOnly, Tooltip = "How bright a flash of lightning is, for a moment")
    float flash = 0.0f;
    AYANA_IGNORE()
    WeatherState state;
};

// What's done to the finished picture (TODO 3.4, D-270). The first one counts; without any, nothing is. In a 2D scene: the
// exposure, the color and the finish (TODO 5.2, D-353); the rest is for 3D.
AYANA_COMPONENT(DisplayName = "Post Processing", Category = "Rendering", Icon = "sliders",
                Tooltip = "Finishes the whole picture: exposure, color, glow and more. In a 2D scene, only exposure, color and the finish count.")
struct PostProcessing3D {
    // The looks to be seen (runtime), while the game runs: how much of each now, and when the last one was asked for.
    struct Looks {
        struct Shown {
            std::string look;
            float from = 0.0f, now = 0.0f;
        };
        std::vector<Shown> shown; // the wanted one last; what they leave of 1 is the picture without a look
        std::string wanted;
        float done = 1.0f; // of the fade
        bool began = false;
    };
    bool enabled = true;
    AYANA_FIELD(Min = -10, Max = 10, Step = 0.05, Tooltip = "Stops: 1 is twice as bright, -1 half")
    float exposure = 0.0f;
    AYANA_FIELD(DisplayName = "Auto Exposure", Tooltip = "The exposure follows how bright the picture is, as eyes do. Exposure is then added to that")
    bool autoExposure = false;
    AYANA_FIELD(Advanced, DisplayName = "Auto Range", Min = 0, Max = 10, Step = 0.1, Tooltip = "Stops: the most it goes up or down by itself")
    float autoRange = 2.0f;
    AYANA_FIELD(Advanced, DisplayName = "Auto Speed", Min = 0, Max = 20, Step = 0.1, Tooltip = "How fast it gets used to new light. 0: at once")
    float autoSpeed = 1.5f;
    AYANA_FIELD(Category = "Color", Min = 0, Max = 2, Step = 0.01, Tooltip = "1: as it is. Middle gray stays where it is")
    float contrast = 1.0f;
    AYANA_FIELD(Min = 0, Max = 2, Step = 0.01, Tooltip = "0: gray. 1: as it is")
    float saturation = 1.0f;
    AYANA_FIELD(Advanced, Min = -1, Max = 1, Step = 0.01, Tooltip = "Colder, bluer below 0; warmer, yellower above")
    float temperature = 0.0f;
    AYANA_FIELD(Advanced, Min = -1, Max = 1, Step = 0.01, Tooltip = "Greener below 0, pinker above")
    float tint = 0.0f;
    AYANA_FIELD(Color, Tooltip = "Times the whole picture")
    math::vec3 filter{1.0f, 1.0f, 1.0f}; // sRGB
    AYANA_FIELD(DisplayName = "Tone Curve", Tooltip = "How light brighter than white fits in the picture. Filmic rolls it off as film does; Soft keeps colors as they are, for painted art; None cuts it off. Auto: Filmic in 3D, None in 2D")
    render::ToneCurve toneCurve = render::ToneCurve::Auto;
    AYANA_FIELD(Asset = Texture, Tooltip = "A lookup table that says what each color becomes: a .cube file from a color grading tool, or a strip of colors graded in any image editor. Assets > New Look makes a strip that changes nothing yet")
    std::string look;
    AYANA_FIELD(DisplayName = "Look Amount", Min = 0, Max = 1, Step = 0.01)
    float lookAmount = 1.0f;
    AYANA_FIELD(DisplayName = "Look Fade", Min = 0, Max = 60, Step = 0.1, Tooltip = "Seconds that a new Look takes to come in when it's changed while the game runs. 0: at once")
    float lookFade = 0.0f; // D-449
    AYANA_FIELD(Category = "Lens", Min = 0, Max = 1, Step = 0.01, Tooltip = "Darker, or its color, towards the corners")
    float vignette = 0.0f;
    AYANA_FIELD(Advanced, DisplayName = "Vignette Softness", Min = 0.05, Max = 1, Step = 0.01, Tooltip = "How far in from the corners it begins")
    float vignetteSoftness = 0.6f;
    AYANA_FIELD(Advanced, Color, DisplayName = "Vignette Color")
    math::vec3 vignetteColor{0.0f, 0.0f, 0.0f}; // sRGB
    AYANA_FIELD(Min = 0, Max = 1, Step = 0.01, Tooltip = "Film grain, new 24 times a second")
    float grain = 0.0f;
    AYANA_FIELD(DisplayName = "Color Fringes", Min = 0, Max = 2, Step = 0.01, Tooltip = "Red and blue come apart towards the edges, as in an old lens")
    float fringes = 0.0f;
    AYANA_FIELD(Category = "Occlusion", DisplayName = "Ambient Occlusion", Min = 0, Max = 4, Step = 0.05, Tooltip = "Darker corners, and where things touch, in the light from around. 0: off")
    float ambientOcclusion = 0.0f;
    AYANA_FIELD(Advanced, DisplayName = "Occlusion Radius", Min = 0.01, Max = 20, Step = 0.05, Tooltip = "World units: how far away something still takes light")
    float occlusionRadius = 0.6f;
    AYANA_FIELD(Category = "Reflections", DisplayName = "Screen Reflections", Min = 0, Max = 1, Step = 0.05, Tooltip = "How much smooth surfaces mirror of what's in the picture. What isn't in it comes from Reflection Probes and the sky. 0: off")
    float screenReflections = 0.0f; // D-358
    AYANA_FIELD(DisplayName = "Traced Reflections", Min = 0, Max = 1, Step = 0.05, Tooltip = "How much smooth surfaces mirror of the whole scene, also what isn't in the picture, by rays that the graphics card traces. Edges are then smoothed over several pictures. Where the card can't, it's Screen Reflections instead. 0: off")
    float tracedReflections = 0.0f; // D-385
    AYANA_FIELD(Category = "Smoothing", DisplayName = "Temporal Smoothing", Tooltip = "Smooths edges over several pictures, in place of the project's anti-aliasing: also what shimmers inside surfaces. A little softer")
    bool temporalSmoothing = false;
    AYANA_FIELD(DisplayName = "3D Size", Min = 0.5, Max = 1, Step = 0.05, Tooltip = "How large the 3D picture is drawn before it's brought to full size from several frames: 0.5 is half as wide and high, a quarter of the pixels. Faster where the graphics card has much to do for each pixel. Below 1 it smooths edges too")
    float renderScale = 1.0f; // D-363
    AYANA_FIELD(Advanced, Min = 0, Max = 1, Step = 0.05, Tooltip = "How much a picture that was drawn smaller is sharpened")
    float sharpness = 0.5f;
    AYANA_FIELD(DisplayName = "Target FPS", Min = 0, Max = 240, Step = 5, Tooltip = "Frames a second to hold: when the graphics card needs longer, the 3D picture is drawn smaller, and larger again when there's room. 3D Size is then the largest. 0: always as 3D Size says")
    float targetFps = 0.0f; // D-459
    AYANA_FIELD(DisplayName = "Smallest Size", Min = 0.5, Max = 1, Step = 0.05, Tooltip = "With a Target FPS: it's never drawn smaller than this")
    float smallestSize = 0.5f;
    AYANA_FIELD(Category = "Far Away", DisplayName = "Far Pictures", Min = 0, Max = 64, Step = 1, Tooltip = "Models that are this many pixels high or less are drawn as pictures of them, taken from all sides: many times faster for forests and other models with many triangles. Animated ones too while they play one clip, from 40 pixels down. Not for those with a shader of the project's. 48 is a good start. 0: off")
    float farPictures = 0.0f; // D-464
    AYANA_FIELD(Category = "Focus", DisplayName = "Depth of Field", Min = 0, Max = 4, Step = 0.05, Tooltip = "How blurred what's out of focus gets; 1 is a hundredth of the picture's height. 0: off")
    float depthOfField = 0.0f; // D-281
    AYANA_FIELD(DisplayName = "Focus Distance", Min = 0, Step = 0.1, Tooltip = "World units from the camera to what's sharpest")
    float focusDistance = 10.0f;
    AYANA_FIELD(DisplayName = "Focus Range", Min = 0, Step = 0.1, Tooltip = "World units around the focus distance that stay sharp")
    float focusRange = 4.0f;
    AYANA_FIELD(Category = "Motion", DisplayName = "Motion Blur", Min = 0, Max = 2, Step = 0.05, Tooltip = "What moves fast, or everything when the camera does, leaves a trail. 1 is as in films, whose shutter is open for 1/48 of a second. Not in the Scene view, and not for players who asked for less motion. 0: off")
    float motionBlur = 0.0f; // D-450
    AYANA_IGNORE()
    Looks looks;
};

// A frame of a look fading into another (D-449). `simulate`: the game runs; otherwise the look is as set.
void updateLooks(PostProcessing3D& p, float dt, bool simulate);

// A game camera. 3D cameras, perspective or orthographic, use the entity's transform; 2D cameras
// look down -Z at the entity's (x, y) and show `viewHeight` world units
// vertically (pixel-perfect: the nearest integer art-pixel scale).
AYANA_COMPONENT(DisplayName = "Camera", Category = "Rendering", Icon = "video",
                Tooltip = "What the player sees. A game needs at least one: perspective or orthographic in 3D, or a flat 2D view.")
struct CameraComponent {
    AYANA_ENUM()
    enum class Mode : u8 { Perspective, Orthographic2D, Orthographic3D };

    bool enabled = true;
    Mode mode = Mode::Perspective;
    AYANA_FIELD(Min = 0.5, Tooltip = "Orthographic: world units visible vertically")
    float viewHeight = 11.0f;
    AYANA_FIELD(Advanced, Min = 1, Tooltip = "2D: art pixels per world unit")
    float pixelsPerUnit = 16.0f;
    AYANA_FIELD(Advanced)
    bool pixelPerfect = true; // 2D
    AYANA_FIELD(DisplayName = "Resolution", Min = 0, Max = 4096, Step = 1, Tooltip = "2D: a picture of this many art pixels, such as 320 x 180, whatever the window: as large as fits, with black bars around it. Pixel Perfect keeps it to whole steps. It takes View Height's place; 0 fills the window")
    math::vec2 resolution{0.0f, 0.0f}; // D-458
    AYANA_FIELD(DisplayName = "Draw Small", Tooltip = "Draws the picture at that resolution and enlarges it: turned and scaled art, shapes and light have the same large pixels as the rest")
    bool drawSmall = false;
    AYANA_FIELD(DisplayName = "Field of View", Min = 1, Max = 179)
    float fovYDegrees = 60.0f;
    AYANA_FIELD(Advanced, Min = 0.001)
    float nearPlane = 0.05f;
    AYANA_FIELD(Advanced)
    float farPlane = 500.0f;
    AYANA_FIELD(Color, Tooltip = "2D: the light everywhere without a Light 2D; white = unlit")
    math::vec3 ambientColor{1.0f, 1.0f, 1.0f}; // sRGB
    AYANA_FIELD(Advanced, Min = 0, Max = 4, Step = 0.05, Tooltip = "A halo around what's brighter than white; 0 = off")
    float bloomStrength = 0.0f;
    AYANA_FIELD(Advanced, Min = 0, Max = 1, Step = 0.01, Tooltip = "How far the halo reaches")
    float bloomSpread = 0.7f;
    AYANA_FIELD(DisplayName = "Screen Position", Min = 0, Max = 1, Step = 0.01, Tooltip = "Where its part of the screen begins, from the top left: 0.5 is the middle")
    math::vec2 screenPosition{0.0f, 0.0f}; // D-452
    AYANA_FIELD(DisplayName = "Screen Size", Min = 0, Max = 1, Step = 0.01, Tooltip = "How much of the screen it has, across and down. Less than all of it splits the screen: then every enabled camera that has a part is drawn in it")
    math::vec2 screenSize{1.0f, 1.0f};
    AYANA_FIELD(Category = "Picture", Asset = Texture, DisplayName = "Draws Into", Tooltip = "A Camera Picture that this camera draws into, in place of the screen. Materials, sprites and UI Images show it like any texture. Create > Camera Picture in the Assets panel makes one")
    std::string drawsInto; // D-451
    AYANA_FIELD(DisplayName = "Picture Width", Min = 16, Max = 4096, Tooltip = "Pixels")
    i32 pictureWidth = 512;
    AYANA_FIELD(DisplayName = "Picture Height", Min = 16, Max = 4096, Tooltip = "Pixels")
    i32 pictureHeight = 288;
    AYANA_FIELD(DisplayName = "Pictures a Second", Min = 0, Max = 120, Step = 1, Tooltip = "How often it's drawn. A few are enough for a security camera, and cost less. 0: every frame")
    float picturesPerSecond = 0.0f;
};

// Moves a 2D camera after an object (TODO 1.8, D-218), once scripts and physics have moved it.
AYANA_COMPONENT(DisplayName = "Camera Follow 2D", Category = "Rendering", Icon = "camera",
                Tooltip = "Keeps a 2D camera on an object, such as the player.")
struct CameraFollow2D {
    bool enabled = true;
    AYANA_FIELD(Tooltip = "The object to follow")
    ecs::Entity target{};
    AYANA_FIELD(Step = 0.1, Tooltip = "World units from the target to the middle of the view")
    math::vec2 offset{};
    AYANA_FIELD(Min = 0, Step = 0.01, Tooltip = "Seconds to come about two thirds closer; 0 follows at once")
    math::vec2 smoothing{0.15f, 0.15f};
    AYANA_FIELD(DisplayName = "Dead Zone", Min = 0, Step = 0.1, Tooltip = "World units, width and height: the target moves this much around the middle before the camera follows")
    math::vec2 deadZone{};
    AYANA_FIELD(DisplayName = "Use Bounds", Tooltip = "Never show anything outside the bounds")
    bool useBounds = false;
    AYANA_FIELD(DisplayName = "Bounds Min", Step = 0.5, Tooltip = "The level's bottom left corner, in the world")
    math::vec2 boundsMin{-20.0f, -10.0f};
    AYANA_FIELD(DisplayName = "Bounds Max", Step = 0.5, Tooltip = "The level's top right corner, in the world")
    math::vec2 boundsMax{20.0f, 10.0f};
    AYANA_FIELD(Hidden, Transient)
    bool started = false; // runtime: it goes straight to its target the first time
    AYANA_FIELD(Hidden, Transient)
    math::vec2 exact{}; // runtime: where it is before rounding to pixels
    AYANA_FIELD(Hidden, Transient)
    math::vec2 placed{}; // runtime: where it was put last
};

// Draws its object, and the objects under it, as if farther from or nearer to the 2D game camera (TODO 1.8, D-219). Only
// the picture moves: the Transform, physics and the Scene view stay where they were placed.
AYANA_COMPONENT(DisplayName = "Parallax 2D", Category = "Rendering", Icon = "layers",
                Tooltip = "Makes its object, and those under it, move slower or faster than the camera, so a 2D background looks far away.")
struct Parallax2D {
    bool enabled = true;
    AYANA_FIELD(Step = 0.05, Tooltip = "How much it passes by as the camera moves: 1 like the level, less for far away, 0 stays in view, more than 1 for the foreground")
    math::vec2 scroll{0.5f, 1.0f};
    AYANA_FIELD(DisplayName = "Repeat X", Tooltip = "Repeat its sprites and tiles sideways, without end")
    bool repeatX = false;
    AYANA_FIELD(DisplayName = "Repeat Y", Tooltip = "Repeat its sprites and tiles up and down, without end")
    bool repeatY = false;
    AYANA_FIELD(DisplayName = "Repeat Size", Min = 0, Step = 0.5, Tooltip = "World units from one copy to the next; 0 = the size of this object's own sprite or tiles")
    math::vec2 repeatSize{};
};

// A 2D point light (D-088). It lights sprites and tiles in the 2D view; emissive sprites ignore it.
AYANA_COMPONENT(DisplayName = "Light 2D", Category = "Rendering", Icon = "lightbulb",
                Tooltip = "Lights the sprites and tiles around it in a 2D scene.")
struct Light2D {
    bool enabled = true;
    AYANA_FIELD(Color)
    math::vec3 color{1.0f, 0.72f, 0.4f}; // sRGB
    AYANA_FIELD(Min = 0, Max = 16, Step = 0.05)
    float intensity = 1.0f;
    AYANA_FIELD(Min = 0, Step = 0.1, Tooltip = "World units")
    float radius = 4.0f;
    AYANA_FIELD(Advanced, Min = 0.25, Max = 8, Step = 0.05, Tooltip = "1 is broad; higher keeps the light near the center")
    float falloff = 2.0f;
    AYANA_FIELD(Tooltip = "Shadow Caster 2D objects and tile layers that cast shadows block this light")
    bool shadows = false; // D-141
    AYANA_FIELD(Advanced, Min = 0, Max = 1, Step = 0.01, Tooltip = "0 is sharp; the edge softens with distance from the caster")
    float softness = 0.4f;
    AYANA_FIELD(Advanced, DisplayName = "Shadow Strength", Min = 0, Max = 1, Step = 0.01, Tooltip = "1 is black; less lets some light through")
    float shadowStrength = 1.0f;
    AYANA_FIELD(Advanced, Min = 0.01, Step = 0.05, Tooltip = "World units in front of the sprites: how sprites with a normal map are lit. Lower lights them more from the side")
    float height = 1.0f; // D-278
    // A cone, a pattern and beams (D-356).
    AYANA_FIELD(Category = "Shape", Min = 1, Max = 360, Step = 1, Tooltip = "Degrees: 360 shines all around, less is a cone that points to the object's right. Turn the object to aim it")
    float angle = 360.0f;
    AYANA_FIELD(Advanced, DisplayName = "Edge Softness", Min = 0, Max = 1, Step = 0.01, Tooltip = "How gently a cone ends to its sides")
    float edge = 0.3f;
    AYANA_FIELD(Asset = Texture, Tooltip = "A picture it shines through: a window, leaves, colored glass. Over the whole light, or across and along a cone")
    std::string pattern;
    AYANA_FIELD(Category = "In the Air", DisplayName = "Beam", Min = 0, Max = 2, Step = 0.01, Tooltip = "How much of the light shows in the air. With Shadows it stops at walls")
    float beam = 0.0f;
    AYANA_FIELD(Advanced, SortingLayer, DisplayName = "Beam Layer", Tooltip = "The sorting layer the beam is in: over what's behind that and in it, up to its order")
    std::string beamLayer;
    AYANA_FIELD(Advanced, DisplayName = "Beam Order")
    i32 beamOrder = 1000;
};

// Haze in the 2D view (TODO 5.5, D-356): air with a color, over what's behind its sorting layer and in it, up to its order. What's in front stays
// clear, so far things look far. Its object's place is where it starts to thin.
AYANA_COMPONENT(DisplayName = "Haze 2D", Category = "Rendering", Icon = "waves",
                Tooltip = "Colored air over what's far away in a 2D scene, so distant layers fade.")
struct Haze2D {
    bool enabled = true;
    AYANA_FIELD(Color)
    math::vec3 color{0.55f, 0.65f, 0.8f}; // sRGB
    AYANA_FIELD(Min = 0, Max = 1, Step = 0.01, Tooltip = "How much it covers what's behind it")
    float amount = 0.35f;
    AYANA_FIELD(SortingLayer, DisplayName = "Sorting Layer", Tooltip = "It covers this layer and those behind it")
    std::string sortingLayer;
    AYANA_FIELD(Tooltip = "Of its layer, it covers what has this order or a lower one")
    i32 order = -1;
    AYANA_FIELD(DisplayName = "Every Layer Behind", Tooltip = "Again in front of each sorting layer behind it, so what's further back is hazier")
    bool everyLayer = false;
    AYANA_FIELD(Min = 0, Step = 0.1, DisplayName = "Height", Tooltip = "For mist on the ground: how far above the object it's gone, in world units. 0: it's everywhere")
    float thins = 0.0f;
    AYANA_FIELD(Min = 0, Max = 1, Step = 0.01, Tooltip = "0 is even; 1 has gaps, as mist does")
    float patches = 0.0f;
    AYANA_FIELD(Advanced, DisplayName = "Patch Size", Min = 0.1, Step = 0.1, Tooltip = "World units")
    float patchSize = 4.0f;
    AYANA_FIELD(Advanced, Step = 0.05, Tooltip = "How fast the patches move, world units a second")
    math::vec2 drift{0.3f, 0.0f};
    AYANA_FIELD(Advanced, DisplayName = "Takes Light", Min = 0, Max = 1, Step = 0.01, Tooltip = "1: the 2D light colors it, so it's dark at night and glows around lamps. 0: always its own color")
    float lit = 1.0f;
};

// A 2D water surface (D-143): its rectangle shows what's above its top edge, mirrored, moved by ripples, tinted and
// fading with depth. Put it on the water's sprite or an empty object; the rectangle scales with the object.
AYANA_ENUM()
enum class Water2DShape : u8 { Rectangle, Ellipse };

AYANA_COMPONENT(DisplayName = "Water 2D", Category = "Rendering", Icon = "waves",
                Tooltip = "A pool of water for 2D scenes.")
struct Water2D {
    bool enabled = true;
    AYANA_FIELD(Tooltip = "Ellipse: the oval inside the rectangle, for round ponds")
    Water2DShape shape = Water2DShape::Rectangle;
    AYANA_FIELD(Step = 0.05, Tooltip = "Width x depth, world units; the top edge is the waterline")
    math::vec2 size{4.0f, 1.5f};
    AYANA_FIELD(Step = 0.05)
    math::vec2 offset{};
    AYANA_FIELD(Color, Tooltip = "Multiplies the reflection; alpha is its opacity")
    math::vec4 tint{0.55f, 0.75f, 0.95f, 1.0f};
    AYANA_FIELD(Min = 0, Max = 1, Step = 0.01, Tooltip = "How clear the reflection is at the waterline")
    float strength = 0.6f;
    AYANA_FIELD(Advanced, Min = 0, Step = 0.05, Tooltip = "How quickly the reflection thins with depth, per world unit (0: not at all)")
    float fade = 0.4f;
    AYANA_FIELD(DisplayName = "Ripple Size", Min = 0, Step = 0.005, Tooltip = "World units of sideways movement")
    float rippleAmplitude = 0.03f;
    AYANA_FIELD(Advanced, DisplayName = "Ripple Length", Min = 0.01, Step = 0.05, Tooltip = "World units between ripples")
    float rippleWavelength = 0.4f;
    AYANA_FIELD(Advanced, DisplayName = "Ripple Speed", Step = 0.05, Tooltip = "Ripples per second")
    float rippleSpeed = 0.5f;
    AYANA_FIELD(Advanced, SortingLayer, DisplayName = "Sorting Layer", Tooltip = "Project Settings lists the layers, from back to front; empty is Default")
    std::string sortingLayer; // a layer of the project's, by name (D-214)
    AYANA_FIELD(Advanced, Tooltip = "Drawn over sprites with this order or lower, under the rest")
    i32 order = 0;
    AYANA_FIELD(Advanced, DisplayName = "Reflect From Order",
                Tooltip = "Only sprites with this order or higher are reflected: raise it to leave out the ground under a top-down pond")
    i32 reflectFromOrder = -1000;
};

AYANA_ENUM()
enum class ShadowShape2D : u8 { Box, Circle, Capsule, Polygon };

// Blocks Light 2D light that has Shadows on (D-141). The shape is in the object's space, scaled and turned with
// it. The far half of the caster, as seen from a light, is in its own shadow (D-137).
AYANA_COMPONENT(DisplayName = "Shadow Caster 2D", Category = "Rendering", Icon = "hexagon",
                Tooltip = "Blocks the light of 2D lights that have Shadows on, so the object casts a shadow.")
struct ShadowCaster2D {
    bool enabled = true;
    AYANA_FIELD(DisplayName = "Use Collider", Tooltip = "Take the shape from the object's Collider 2D")
    bool useCollider = true;
    ShadowShape2D shape = ShadowShape2D::Box;
    AYANA_FIELD(Step = 0.05, Tooltip = "Box: width x height; capsule: width x total height")
    math::vec2 size{1.0f, 1.0f};
    AYANA_FIELD(Min = 0, Step = 0.05, Tooltip = "Circle radius")
    float radius = 0.5f;
    AYANA_FIELD(Step = 0.05)
    math::vec2 offset{};
    AYANA_FIELD(Tooltip = "Polygon: its corners, in order (edit them with the Edit Shape tool)")
    std::vector<math::vec2> points;
};

// Makes the shadow of the object's Shadow Caster 2D solid while the game runs (TODO 5.1, D-351): characters and bodies stand
// on it, on its collision layer. As the light or the object moves, the shadow turns about the object's corners and lifts
// what's on it. It doesn't drag it along: a shadow has nothing to hold on to. LightQueries.h.
AYANA_COMPONENT(DisplayName = "Solid Shadow 2D", Category = "Physics 2D", Icon = "layers",
                Tooltip = "Makes the object's 2D shadow solid while the game runs, so characters can stand on it. Needs a Shadow Caster 2D.")
struct SolidShadow2D {
    bool enabled = true;
    AYANA_FIELD(Tooltip = "The Light 2D that throws it. None: the one with Shadows that's brightest on the object")
    ecs::Entity light{};
    AYANA_FIELD(CollisionLayer, Tooltip = "The collision layer the shadow is on: Project Settings says which layers it holds. None: the object's own, for every layer but that one")
    std::string layer;
    AYANA_FIELD(Min = 0, Step = 0.1, Tooltip = "World units past the object, at most. 0: as far as the light reaches")
    float length = 0.0f;
    AYANA_FIELD(Min = 0, Step = 0.05, Tooltip = "How little bodies slide on it")
    float friction = 0.6f;
};

// A 2D sprite drawn from a texture asset. The texture is a sprite sheet of
// columns x rows equal cells; `frameCount` cells starting at `firstFrame`
// (row-major) play at `fps` (0 = a still image of `firstFrame`). With a 1 x 1 grid they count the frames in the
// texture's import settings, when it has any (D-210).
// Gameplay rewind (TODO 4.10, D-285): an object's recent past, kept while its scripts ask (record), to go back to (rewind)
// and to show as fading copies of its sprite behind it (ghosts). Runtime only: scripts add it; it isn't in the Inspector.
struct RewindSample {
    double time = 0.0;      // game seconds
    math::vec3 position{};  // in the world
    math::quat rotation{};
    math::vec3 scale{1.0f, 1.0f, 1.0f};
    math::vec3 velocity{};
};
AYANA_COMPONENT(Hidden, NoScript)
struct Rewind {
    float seconds = 0.0f;    // kept; 0: not recording
    i32 ghosts = 0;          // copies shown behind it
    float ghostEvery = 0.1f; // seconds between them
    float ghostAlpha = 0.5f; // the nearest's; each further one fades more
    AYANA_IGNORE()
    std::vector<RewindSample> samples; // oldest first
    AYANA_IGNORE()
    i64 rewoundAt = -1; // the frame it was last rewound in: not recorded then
};
// Where an object's ghosts go, from the newest sample back: each sample `every` seconds apart, how far it is from where
// the object is now, its turn about z, and how see-through.
struct RewindGhost {
    math::vec3 offset;
    float angle = 0.0f; // radians
    float alpha = 1.0f;
};
std::vector<RewindGhost> rewindGhosts(const Rewind& rewind, math::vec3 now);

// How a sprite stands in a 3D scene (D-280): as a flat picture that ignores the light, or lit (it takes the light and
// casts shadows, cut out where it's see-through) as placed or turned upright toward the camera.
AYANA_ENUM()
enum class Sprite3D : u8 { Unlit, Lit, FacingCamera };
AYANA_COMPONENT(DisplayName = "Sprite Renderer", Category = "Rendering", Icon = "square",
                Tooltip = "Draws a picture in a 2D scene.")
struct SpriteRenderer {
    bool enabled = true;
    AYANA_FIELD(Asset = Texture)
    std::string texture; // asset path, e.g. "Textures/player.png"
    AYANA_FIELD(Advanced, Category = "Animation", Min = 1)
    i32 columns = 1;
    AYANA_FIELD(Advanced, Min = 1)
    i32 rows = 1;
    AYANA_FIELD(Advanced, Min = 0, Tooltip = "A cell of the grid; with 1 column and 1 row, a frame set up in the texture's import settings")
    i32 firstFrame = 0;
    AYANA_FIELD(Advanced, Min = 1)
    i32 frameCount = 1;
    AYANA_FIELD(Advanced, DisplayName = "FPS", Min = 0, Max = 60, Step = 0.1)
    float fps = 0.0f;
    AYANA_FIELD(Hidden, Transient)
    float time = 0.0f; // animation clock (advanced by Scene::update)
    AYANA_FIELD(Category = "Look", Color)
    math::vec4 color{1, 1, 1, 1}; // sRGB tint, alpha
    AYANA_FIELD(SortingLayer, DisplayName = "Sorting Layer", Tooltip = "Project Settings lists the layers, from back to front; empty is Default")
    std::string sortingLayer; // a layer of the project's, by name (D-214)
    i32 order = 0; // draw order within the layer: lower first
    AYANA_FIELD(Advanced, DisplayName = "Y Sort Offset", Step = 0.05, Tooltip = "In a sorting layer sorted by Y: where its feet are, up or down from the object")
    float ySortOffset = 0.0f;
    bool flipX = false;
    AYANA_FIELD(Advanced, Tooltip = "Additive adds light to what's underneath: glows, flames")
    render::SpriteBlend blend = render::SpriteBlend::Alpha;
    AYANA_FIELD(Advanced, Min = 0, Max = 1, Tooltip = "2D lighting: 0 takes the scene's light, 1 ignores it")
    float emissive = 0.0f;
    AYANA_FIELD(Advanced, Asset = Texture, DisplayName = "Normal Map", Tooltip = "2D lighting: which way each pixel faces, laid out as the texture is. Its import settings say it holds a normal map")
    std::string normalMap; // D-278
    AYANA_FIELD(Asset = Material, SpriteStyles, Tooltip = "Draws it with a style of the engine's, or with a material's shader: outlines, dissolves, water. A material's other settings are for meshes")
    std::string material; // D-354
    AYANA_FIELD(Advanced, DisplayName = "In 3D", Tooltip = "Lit: it takes the 3D light and casts shadows, cut out where it's see-through. Facing Camera: lit, and turned upright toward the camera, as characters in HD-2D games")
    Sprite3D in3D = Sprite3D::Unlit; // D-280
    AYANA_FIELD(Advanced, Min = 0, Max = 16, Step = 0.05, Tooltip = "Multiplies the color; above 1 is brighter than white")
    float brightness = 1.0f;
    AYANA_FIELD(Advanced, DisplayName = "Pixels/Unit", Min = 1, Step = 0.5)
    float pixelsPerUnit = 16.0f; // art pixels per world unit

    i32 currentFrame(i32 frames) const; // of `frames` there are (render::frameCount)
};

// Vector shapes (TODO 6.6, D-379).
AYANA_ENUM()
enum class ShapeKind : u8 { Rectangle, Ellipse, Star, Path };

// How a shape's color changes into its second one (D-461): not, along a direction, or from its middle outwards.
AYANA_ENUM()
enum class ShapeGradient : u8 { None, Linear, Radial };

// How a path goes through one of its points.
AYANA_ENUM()
enum class PathJoint : u8 {
    Corner, // straight to its neighbors
    Smooth, // in a curve that follows its neighbors
    Free,   // in a curve by handles of its own
};

// A point of a path, in the object's own space.
AYANA_STRUCT()
struct PathPoint {
    math::vec2 at{};
    AYANA_FIELD(Tooltip = "Corner: straight lines. Smooth: a curve that follows the points next to it. Free: a curve by its two handles")
    PathJoint joint = PathJoint::Corner;
    AYANA_FIELD(Advanced, Tooltip = "Free: from the point, where the curve comes from")
    math::vec2 handleIn{};
    AYANA_FIELD(Advanced, Tooltip = "Free: from the point, where the curve goes to")
    math::vec2 handleOut{};
    AYANA_FIELD(Min = 0, Max = 100, Step = 0.05, Tooltip = "How wide the outline is here, times Outline: 0 ends it in a tip. In between it changes evenly")
    float width = 1.0f; // D-461
    bool operator==(const PathPoint&) const = default;
};

// A picture that repeats along a path, where the path faces a certain way: grass on top of the ground.
AYANA_STRUCT()
struct PathEdge {
    AYANA_FIELD(Asset = Texture, Tooltip = "A strip that repeats along the edge, with its upper side out")
    std::string texture;
    AYANA_FIELD(Min = 0.01, Step = 0.05, Tooltip = "How high the strip is, in units")
    float height = 0.5f;
    AYANA_FIELD(Step = 0.05, Tooltip = "How far out it is: 0 puts its middle on the edge")
    float offset = 0.0f;
    AYANA_FIELD(Min = -180, Max = 180, Step = 5, Tooltip = "Where the edge faces, degrees: 90 is up, 0 right. The strip is on what faces between From and To")
    float from = 30.0f;
    AYANA_FIELD(Min = -180, Max = 360, Step = 5)
    float to = 150.0f;
    bool operator==(const PathEdge&) const = default;
};

struct ShapeMesh;   // Shape2D.h
struct ShapeRegion; // the same

// A shape drawn from its description, not from a picture (TODO 6.6, D-379): sharp however large it's seen. A path can be the ground of
// a level: filled with a texture, with grass along its top, and solid with a Collider 2D of the shape Outline.
AYANA_COMPONENT(DisplayName = "Shape 2D", Category = "Rendering", Icon = "hexagon",
                Tooltip = "Draws a shape from points and curves instead of a picture. It stays sharp at any size, and can be the ground of a level.")
struct Shape2D {
    bool enabled = true;
    ShapeKind kind = ShapeKind::Rectangle;
    AYANA_FIELD(Min = 0, Step = 0.05, Tooltip = "How large it is, in units. A path is as large as its points say")
    math::vec2 size{2.0f, 2.0f};
    AYANA_FIELD(Min = 0, Step = 0.01, Tooltip = "How round its corners are, in units")
    float rounding = 0.0f;
    AYANA_FIELD(Min = 3, Max = 64, Tooltip = "Star: how many tips it has")
    i32 tips = 5;
    AYANA_FIELD(Min = 0.05, Max = 1, Step = 0.01, Tooltip = "Star: how far out it is between its tips. 1 makes a polygon with straight sides")
    float inner = 0.5f;
    AYANA_FIELD(Tooltip = "A path's points, in order (edit them with the Edit Shape tool)")
    std::vector<PathPoint> points;
    AYANA_FIELD(Tooltip = "A path that ends where it starts, and can be filled")
    bool closed = true;
    bool filled = true;
    AYANA_FIELD(DisplayName = "Cuts a Hole", Tooltip = "For a shape right under another one: it isn't drawn, but cut out of that one, which needs to be filled. Its collision and its shadow have the hole too")
    bool hole = false; // D-461
    AYANA_FIELD(Color)
    math::vec4 color{1, 1, 1, 1}; // sRGB
    AYANA_FIELD(Tooltip = "Linear: the color changes along a direction. Radial: from the middle outwards")
    ShapeGradient gradient = ShapeGradient::None;
    AYANA_FIELD(Color, DisplayName = "Second Color", Tooltip = "What the color changes into")
    math::vec4 gradientColor{0, 0, 0, 1}; // sRGB
    AYANA_FIELD(DisplayName = "Direction", Step = 5, Tooltip = "Which way it goes from Color to Second Color, degrees: 0 is right, 90 up, -90 down")
    float gradientAngle = -90.0f;
    AYANA_FIELD(Asset = Texture, Tooltip = "Repeats over the inside, times the color")
    std::string texture;
    AYANA_FIELD(DisplayName = "Texture Size", Min = 0.01, Step = 0.1, Tooltip = "How large the texture is each time, in units")
    math::vec2 textureSize{1.0f, 1.0f};
    AYANA_FIELD(Min = 0, Step = 0.01, Tooltip = "A line along its edge, this wide, in units. 0: none")
    float outline = 0.0f;
    AYANA_FIELD(Color, DisplayName = "Outline Color")
    math::vec4 outlineColor{0, 0, 0, 1}; // sRGB
    AYANA_FIELD(Min = 0, Step = 0.05, Tooltip = "Fades out over this many units past its edge: a glow, or a soft shadow")
    float glow = 0.0f;
    AYANA_FIELD(Tooltip = "Path: strips of pictures along the edge, such as grass on what faces up")
    std::vector<PathEdge> edges;
    AYANA_FIELD(SortingLayer, DisplayName = "Sorting Layer", Tooltip = "Layers are drawn in their order in Project Settings, whatever Order says. Default is where everything starts")
    std::string sortingLayer;
    AYANA_FIELD(Tooltip = "Within its layer: drawn over lower orders")
    i32 order = 0;
    AYANA_FIELD(Advanced, DisplayName = "Y Sort Offset", Step = 0.05, Tooltip = "In a layer sorted by Y: where the object's feet are, in its own units above its position")
    float ySortOffset = 0.0f;
    AYANA_FIELD(Advanced, Tooltip = "Additive adds its light to what's behind it")
    render::SpriteBlend blend = render::SpriteBlend::Alpha;
    AYANA_FIELD(Advanced, Min = 0, Max = 1, Tooltip = "2D lighting: 0 takes the scene's light, 1 ignores it")
    float emissive = 0.0f;
    AYANA_FIELD(Advanced, Min = 0, Max = 16, Step = 0.05, Tooltip = "Multiplies the color; above 1 is brighter than white")
    float brightness = 1.0f;

    AYANA_IGNORE()
    mutable std::shared_ptr<const ShapeMesh> mesh; // runtime: a path's triangles, made again when it changes
    AYANA_IGNORE()
    mutable std::shared_ptr<const ShapeRegion> regions[2]; // what's left of it by its holes: as it's drawn, and as it collides
};

// A bone of a Sprite Skin, as it lies at rest on the picture: in the sprite's own units (its pixels over Pixels/Unit),
// from the sprite's middle, +Y up.
AYANA_STRUCT()
struct SpriteBone {
    std::string name = "Bone";
    AYANA_FIELD(Min = -1, Tooltip = "The bone it hangs from, by its place in this list, counted from 0; it comes before this one. -1: none")
    i32 parent = -1;
    AYANA_FIELD(Step = 0.01, Tooltip = "Where it starts, from the sprite's middle")
    math::vec2 start{};
    AYANA_FIELD(Step = 1, Tooltip = "Which way it points, degrees from +X, counter-clockwise")
    float angle = 90.0f;
    AYANA_FIELD(Min = 0.01, Step = 0.01)
    float length = 0.5f;
    // How it's scaled and slanted at rest, for bones that were made in Spine (D-378).
    AYANA_FIELD(Hidden)
    math::vec2 size{1.0f, 1.0f};
    AYANA_FIELD(Hidden)
    float slant = 0.0f;
};

// A Sprite Skin made of parts (D-378), as Spine's are: places that show one shape at a time, from the back to the front.
AYANA_STRUCT(NoScript)
struct SpriteSlot {
    std::string name;
    std::string shape; // at rest; none: empty
    std::string outfits; // it's there only while one of these is worn, with commas between them; none: always
    math::vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
    bool additive = false;
};

// What a slot shows by the name `shape`, in an outfit or, without one, in all of them: some of the skin's points and triangles.
AYANA_STRUCT(NoScript)
struct SpritePart {
    i32 slot = 0;
    std::string shape;
    std::string outfit;
    math::vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
    i32 firstPoint = 0;
    i32 points = 0;
    i32 firstTriangle = 0; // both counted in corners, three to a triangle
    i32 triangles = 0;
};

// Which way a limb of two bones bends, seen along it from where it starts.
AYANA_ENUM()
enum class SpriteBend : u8 {
    AsPosed, // as it's bent already, in its clip or at rest
    Left,
    Right,
};

// Inverse kinematics (TODO 6.5, D-378): a bone's end goes to a place, by turning it and the bones it hangs from.
AYANA_STRUCT()
struct SpriteReach {
    AYANA_FIELD(SpriteBone, Tooltip = "The bone whose end reaches, such as a forearm or a shin")
    std::string bone;
    AYANA_FIELD(Tooltip = "The object it reaches for")
    ecs::Entity target{};
    AYANA_FIELD(SpriteBone, DisplayName = "Or Bone", Tooltip = "Without a target object: a bone of this sprite, whose start it reaches for")
    std::string toBone;
    AYANA_FIELD(Min = 1, Max = 32, Tooltip = "How many bones turn: 1 only points it at the target, 2 an arm or a leg, more a tail")
    i32 bones = 2;
    AYANA_FIELD(Tooltip = "Which way an elbow or a knee goes, when two bones turn")
    SpriteBend bend = SpriteBend::AsPosed;
    AYANA_FIELD(Min = 0, Max = 1, Step = 0.05, Tooltip = "How much of it shows, over what the clips do")
    float weight = 1.0f;
};

// Sprite mesh deformation (TODO 4.24, D-299): a mesh made from the outline of the object's Sprite Renderer picture, and
// bones that bend it, each point following up to four of them. Make Mesh, Auto Weights and the Scene view's bone and
// weight tools are in the Inspector; the Animator 2D plays clips whose bone tracks pose it, and scripts turn bones.
AYANA_COMPONENT(DisplayName = "Sprite Skin", Category = "Rendering", Icon = "user",
                Tooltip = "Bends a sprite with bones, so one picture can walk or wave. Needs a Sprite Renderer.")
struct SpriteSkin {
    bool enabled = true;
    AYANA_FIELD(Min = 2, Max = 64, Step = 1, Tooltip = "Pixels between the mesh's points when it's made: smaller bends more smoothly, with more triangles")
    float detail = 8.0f;
    AYANA_FIELD(DisplayName = "Outline Alpha", Min = 0, Max = 1, Step = 0.05, Tooltip = "Pixels more opaque than this are inside the outline")
    float outlineAlpha = 0.1f;
    AYANA_FIELD(Tooltip = "Bones that reach for objects, in this order, over what the clips do")
    std::vector<SpriteReach> reaches;
    AYANA_FIELD(Tooltip = "Which of its outfits it wears (Spine's skins): a name, or several with commas between them. What's in none of them always shows")
    std::string outfit;
    // Edited in the Scene view and in the Inspector's own list, which keeps the weights with their bones.
    AYANA_FIELD(Hidden)
    std::vector<SpriteBone> bones;
    // The mesh, at rest, in the bones' units; three points to a triangle.
    AYANA_FIELD(Hidden)
    std::vector<math::vec2> points;
    AYANA_FIELD(Hidden)
    std::vector<i32> triangles;
    // Four for each point: the bones it follows (by their place in `bones`), and how much, adding up to 1.
    AYANA_FIELD(Hidden)
    std::vector<u8> influences;
    AYANA_FIELD(Hidden)
    std::vector<float> weights;
    // Whether weights were painted. Until they are, they follow the bones as they're placed (autoWeights).
    AYANA_FIELD(Hidden)
    bool painted = false;
    // From a character made in Spine (D-378; scene/SpineImport.h). Where each point is in the picture, 0 to 1 and down: empty,
    // where it rests on it.
    AYANA_FIELD(Hidden)
    std::vector<math::vec2> uvs;
    // Four for each point, for each bone it follows: where it is when only that bone holds it. Empty: where it rests.
    AYANA_FIELD(Hidden)
    std::vector<math::vec2> holds;
    AYANA_FIELD(Hidden)
    std::vector<SpriteSlot> slots;
    AYANA_FIELD(Hidden)
    std::vector<SpritePart> parts;
    AYANA_FIELD(Hidden)
    float unit = 1.0f; // how large one of its clips' units is, in the sprite's
    // The pose (runtime): what moves each bone, from where it rests, in the sprite's units. Empty: at rest. Set by the
    // Animator 2D and by scripts' turns, in degrees, on top of its clips.
    AYANA_IGNORE()
    std::vector<math::mat4> pose;
    AYANA_IGNORE()
    std::vector<std::pair<std::string, float>> turns;
    // What scripts asked for this frame (reach_for and look_toward), after `reaches`; then forgotten.
    struct Aim {
        bool look = false; // else it's a reach
        std::string bone;
        math::vec2 point{}; // in the world
        float weight = 1.0f;
        float limit = math::kPi;
        std::optional<math::vec2> pole{};
    };
    AYANA_IGNORE()
    std::vector<Aim> aims;
    // What its clip has the slots show now. Empty: as they are at rest.
    struct Showing {
        std::string shape;
        math::vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
    };
    AYANA_IGNORE()
    std::vector<Showing> showing;
    AYANA_IGNORE()
    std::vector<i32> order; // the slots from the back; empty: as they're listed
    AYANA_IGNORE()
    std::vector<math::vec2> bent; // added to `holds`; empty: nothing
};

// CPU particles in the 2D view (D-088): flames, sparks, smoke, fireflies. Visual only. Scripts can emit
// with Emit(count), and turn Emitting on and off.
AYANA_COMPONENT(DisplayName = "Particle Emitter 2D", Category = "Rendering", Icon = "sparkles",
                Tooltip = "Makes many small moving pictures in 2D: flames, sparks, smoke, fireflies.")
struct ParticleEmitter2D {
    AYANA_ENUM()
    enum class ParticleSpace : u8 {
        Local, // particles move with the object
        World, // particles stay where they are when the object moves
    };
    AYANA_ENUM()
    enum class ParticleFrames : u8 {
        OverLife, // play the sheet's frames once over each particle's life
        Random,   // each particle keeps one frame, picked at random
    };
    AYANA_ENUM()
    enum class ParticleShape : u8 {
        Box,    // inside the spawn area
        Circle, // inside the spawn radius
        Ring,   // on the edge of the spawn radius
    };
    AYANA_ENUM()
    enum class ParticleDone : u8 {
        Nothing, // stays, ready to restart
        Disable, // the object is switched off
        Destroy, // the object is removed
    };

    bool enabled = true;
    AYANA_FIELD(Tooltip = "Emit by the rate and bursts; off still lets live particles finish")
    bool emitting = true;
    AYANA_FIELD(Min = 0, Max = 1000, Step = 0.5, Tooltip = "Particles per second")
    float rate = 10.0f;
    AYANA_FIELD(Min = 0, Max = 4096, Tooltip = "Particles emitted at once when it starts")
    i32 burst = 0;
    AYANA_FIELD(Advanced, Min = 0, Step = 0.05, Tooltip = "Seconds between repeats of the burst; 0 = only at the start")
    float burstInterval = 0.0f;
    AYANA_FIELD(Advanced, DisplayName = "Max Particles", Min = 0, Max = 4096)
    i32 maxParticles = 64;
    AYANA_FIELD(Advanced)
    i32 seed = 1;
    AYANA_FIELD(Advanced, Tooltip = "Start as if it had been running (looping emitters)")
    bool prewarm = false;
    AYANA_FIELD(Tooltip = "Off: emit for Duration seconds, then stop (a one-shot effect)")
    bool loop = true;
    AYANA_FIELD(Advanced, Min = 0, Step = 0.05, Tooltip = "Seconds of emitting, when Loop is off")
    float duration = 1.0f;
    AYANA_FIELD(Advanced, DisplayName = "When Done", Tooltip = "When Loop is off: what happens once the last particle is gone (in Play)")
    ParticleDone whenDone = ParticleDone::Nothing;
    AYANA_FIELD(Advanced, Tooltip = "Local: particles move, turn and scale with the object. World: they stay where they are")
    ParticleSpace space = ParticleSpace::Local;
    AYANA_FIELD(Category = "Spawning", DisplayName = "Spawn Shape")
    ParticleShape shape = ParticleShape::Box;
    AYANA_FIELD(DisplayName = "Spawn Area", Step = 0.05, Tooltip = "Box: width and height of the box particles start in")
    math::vec2 spawnArea{0.0f, 0.0f};
    AYANA_FIELD(DisplayName = "Spawn Radius", Min = 0, Step = 0.05, Tooltip = "Circle and Ring: world units")
    float spawnRadius = 0.5f;
    AYANA_FIELD(Advanced, Tooltip = "Leave away from the middle of the spawn shape, instead of along Direction")
    bool outward = false;
    AYANA_FIELD(Category = "Motion", Step = 0.05, Tooltip = "Seconds: shortest and longest")
    math::vec2 lifetime{0.6f, 1.2f};
    AYANA_FIELD(Step = 0.05, Tooltip = "World units per second: slowest and fastest")
    math::vec2 speed{0.5f, 1.0f};
    AYANA_FIELD(Min = -360, Max = 360, Tooltip = "Degrees; 90 is up. The object's rotation turns it")
    float direction = 90.0f;
    AYANA_FIELD(Min = 0, Max = 360, Tooltip = "Degrees around the direction")
    float spread = 30.0f;
    AYANA_FIELD(Step = 0.05)
    math::vec2 gravity{0.0f, 0.0f};
    AYANA_FIELD(Advanced, Min = 0, Step = 0.05, Tooltip = "Slows particles down")
    float drag = 0.0f;
    AYANA_FIELD(Advanced, DisplayName = "Start Angle", Step = 1, Tooltip = "Degrees: smallest and largest")
    math::vec2 startAngle{0.0f, 0.0f};
    AYANA_FIELD(Advanced, Step = 1, Tooltip = "Degrees per second: slowest and fastest (negative turns clockwise)")
    math::vec2 spin{0.0f, 0.0f};
    AYANA_FIELD(Advanced, DisplayName = "Align to Direction", Tooltip = "The particle's top points where it's going (rain, sparks)")
    bool alignToDirection = false;
    AYANA_FIELD(Category = "Look", Asset = Texture, Tooltip = "Empty: a plain square")
    std::string texture;
    AYANA_FIELD(Advanced, Min = 1)
    i32 columns = 1;
    AYANA_FIELD(Advanced, Min = 1)
    i32 rows = 1;
    AYANA_FIELD(Advanced)
    ParticleFrames frames = ParticleFrames::OverLife;
    AYANA_FIELD(DisplayName = "Start Color", Color)
    math::vec4 startColor{1.0f, 1.0f, 1.0f, 1.0f}; // sRGB, alpha
    AYANA_FIELD(DisplayName = "End Color", Color)
    math::vec4 endColor{1.0f, 1.0f, 1.0f, 0.0f};
    AYANA_FIELD(DisplayName = "Start Size", Min = 0, Step = 0.01, Tooltip = "Width in world units")
    float startSize = 0.125f;
    AYANA_FIELD(DisplayName = "End Size", Min = 0, Step = 0.01)
    float endSize = 0.0625f;
    AYANA_FIELD(Advanced, DisplayName = "Use Middle", Tooltip = "Color and size go start, middle, end (fade in, glow, fade out)")
    bool useMiddle = false;
    AYANA_FIELD(Advanced, DisplayName = "Middle At", Min = 0, Max = 1, Step = 0.01, Tooltip = "Where the middle is: 0 is birth, 1 is death")
    float middleAt = 0.5f;
    AYANA_FIELD(Advanced, DisplayName = "Middle Color", Color)
    math::vec4 middleColor{1.0f, 1.0f, 1.0f, 1.0f};
    AYANA_FIELD(Advanced, DisplayName = "Middle Size", Min = 0, Step = 0.01)
    float middleSize = 0.125f;
    AYANA_FIELD(Advanced)
    render::SpriteBlend blend = render::SpriteBlend::Alpha;
    AYANA_FIELD(Advanced, Min = 0, Max = 1, Tooltip = "2D lighting: 0 takes the scene's light, 1 ignores it")
    float emissive = 1.0f;
    AYANA_FIELD(Advanced, Min = 0, Max = 16, Step = 0.05, Tooltip = "Multiplies the color; above 1 is brighter than white")
    float brightness = 1.0f;
    AYANA_FIELD(Advanced, SortingLayer, DisplayName = "Sorting Layer", Tooltip = "Project Settings lists the layers, from back to front; empty is Default")
    std::string sortingLayer; // a layer of the project's, by name (D-214)
    AYANA_FIELD(Advanced)
    i32 order = 0; // draw order, like a sprite's
    AYANA_FIELD(Advanced, DisplayName = "Y Sort Offset", Step = 0.05, Tooltip = "In a sorting layer sorted by Y: where its feet are, up or down from the object")
    float ySortOffset = 0.0f;
    AYANA_IGNORE()
    ParticleState state; // runtime
};

// World streaming (TODO 4.13, D-288): a world too large to load whole, in square cells, each a scene of its own in
// `folder` named cell_X_Z.scene (X and Z count cells from the origin, along x and z), placed in world coordinates.
// While the game runs, the cells within Load Distance of what it streams around come in, read on worker threads, and
// those past Unload Distance go, keeping how their objects were for when they come back.
AYANA_COMPONENT(DisplayName = "World Streamer", Category = "Scene", Icon = "map",
                Tooltip = "Loads a large world in square pieces around the player while the game runs, and lets go of those far away.")
struct WorldStreamer {
    bool enabled = true;
    AYANA_FIELD(Tooltip = "The folder of its cells: scenes named cell_X_Z.scene")
    std::string folder = "World";
    AYANA_FIELD(DisplayName = "Cell Size", Min = 1, Step = 1, Tooltip = "World units, along x and z")
    float cellSize = 64.0f;
    AYANA_FIELD(DisplayName = "Load Distance", Min = 0, Step = 1, Tooltip = "Cells whose middle is nearer come in")
    float loadDistance = 150.0f;
    AYANA_FIELD(DisplayName = "Unload Distance", Min = 0, Step = 1, Tooltip = "Cells further go; more than Load Distance, so one at the edge doesn't come and go")
    float unloadDistance = 200.0f;
    AYANA_FIELD(DisplayName = "Far Distance", Min = 0, Step = 10, Tooltip = "Cells beyond Load Distance and up to this far are seen, but not loaded: only their models and terrains are shown, without scripts, physics, lights or sounds. Turn on Far Pictures in Post Processing 3D as well. 0: off")
    float farDistance = 0.0f; // D-467
    AYANA_FIELD(Tooltip = "The object it streams around, by name; empty: the main camera")
    std::string around;
};

// GPU particles in 3D (TODO 4.12, D-287): sparks, embers, smoke and dust by the hundred thousand, simulated on the GPU,
// lit by the sun and the sky, colliding with what the camera sees. The 2D emitter's presets make them too.
AYANA_COMPONENT(DisplayName = "Particle Emitter 3D", Category = "Rendering", Icon = "sparkles",
                Tooltip = "Makes many small moving pictures in 3D: sparks, embers, smoke, dust.")
struct ParticleEmitter3D {
    AYANA_ENUM()
    enum class Shape : u8 { Point, Sphere, Box };
    bool enabled = true;
    AYANA_FIELD(Tooltip = "Emit by the rate and bursts; off still lets live particles finish")
    bool emitting = true;
    AYANA_FIELD(Min = 0, Max = 1000000, Step = 10, Tooltip = "Particles per second")
    float rate = 500.0f;
    AYANA_FIELD(Min = 0, Max = 1000000, Tooltip = "Particles emitted at once when it starts")
    i32 burst = 0;
    AYANA_FIELD(Advanced, Min = 0, Step = 0.05, Tooltip = "Seconds between repeats of the burst; 0 = only at the start")
    float burstInterval = 0.0f;
    AYANA_FIELD(Advanced, DisplayName = "Max Particles", Min = 1, Max = 1048576, Tooltip = "Alive at once; the oldest make room for new ones")
    i32 maxParticles = 20000;
    AYANA_FIELD(Tooltip = "Off: emit for Duration seconds, then stop (a one-shot effect)")
    bool loop = true;
    AYANA_FIELD(Advanced, Min = 0, Step = 0.05)
    float duration = 1.0f;
    AYANA_FIELD(Category = "Spawning", DisplayName = "Spawn Shape")
    Shape shape = Shape::Sphere;
    AYANA_FIELD(DisplayName = "Spawn Size", Step = 0.05, Tooltip = "Box: its size. Sphere: its radius is the x")
    math::vec3 spawnSize{0.5f, 0.5f, 0.5f};
    AYANA_FIELD(Category = "Motion", Step = 0.05, Tooltip = "Seconds: shortest and longest")
    math::vec2 lifetime{1.0f, 2.0f};
    AYANA_FIELD(Step = 0.05, Tooltip = "World units per second: slowest and fastest")
    math::vec2 speed{1.0f, 3.0f};
    AYANA_FIELD(Step = 0.05, Tooltip = "Where they leave toward, in the object's space")
    math::vec3 direction{0.0f, 1.0f, 0.0f};
    AYANA_FIELD(Min = 0, Max = 180, Tooltip = "Degrees around the direction: 180 is every way")
    float spread = 30.0f;
    AYANA_FIELD(Step = 0.05)
    math::vec3 gravity{0.0f, -2.0f, 0.0f};
    AYANA_FIELD(Advanced, Min = 0, Step = 0.05, Tooltip = "Slows particles down")
    float drag = 0.0f;
    AYANA_FIELD(Category = "Look", Asset = Texture, Tooltip = "Empty: a soft round dot")
    std::string texture;
    AYANA_FIELD(DisplayName = "Start Color", Color)
    math::vec4 startColor{1.0f, 0.9f, 0.6f, 1.0f};
    AYANA_FIELD(DisplayName = "End Color", Color)
    math::vec4 endColor{1.0f, 0.3f, 0.1f, 0.0f};
    AYANA_FIELD(DisplayName = "Start Size", Min = 0, Step = 0.01, Tooltip = "World units")
    float startSize = 0.08f;
    AYANA_FIELD(DisplayName = "End Size", Min = 0, Step = 0.01)
    float endSize = 0.02f;
    AYANA_FIELD(Advanced, Tooltip = "Additive adds light: fire, sparks, magic. Alpha covers: smoke, dust")
    render::SpriteBlend blend = render::SpriteBlend::Additive;
    AYANA_FIELD(Advanced, Tooltip = "Lit by the sun and the sky; off shows their own color (glowing things)")
    bool lit = false;
    AYANA_FIELD(Advanced, DisplayName = "Scene Lights", Tooltip = "With Lit: lamps light them too, and they're dark where something stands in the light")
    bool lamps = false;
    AYANA_FIELD(Advanced, DisplayName = "Shadow", Min = 0, Max = 1, Step = 0.05, Tooltip = "How dark a shadow they throw, for smoke and dust: Alpha only. 0: none")
    float shadow = 0.0f;
    AYANA_FIELD(Advanced, Min = 0, Max = 16, Step = 0.05, Tooltip = "Multiplies the color; above 1 glows with bloom")
    float brightness = 1.0f;
    AYANA_FIELD(Advanced, Category = "Collision", Tooltip = "Bounce off what the camera sees (its depth): floors, walls")
    bool collide = false;
    AYANA_FIELD(Advanced, Min = 0, Max = 1, Step = 0.05, Tooltip = "How much speed a bounce keeps")
    float bounce = 0.3f;
    AYANA_FIELD(Advanced, Tooltip = "Same seed, same particles")
    u32 seed = 1;
    // Runtime: what the GPU is told each frame. The particles themselves live on the GPU.
    AYANA_IGNORE()
    u32 pending = 0; // asked for at once (emit(), a Breakable's dust): emitted next frame, whatever the rate
    AYANA_IGNORE()
    u32 spawn = 0; // to emit this frame
    AYANA_IGNORE()
    u32 head = 0; // where the next goes in the ring of maxParticles
    AYANA_IGNORE()
    u64 emitted = 0; // since it started: each one's own random numbers
    AYANA_IGNORE()
    float time = 0.0f, carry = 0.0f, nextBurst = 0.0f, dt = 0.0f;
    AYANA_IGNORE()
    u32 nextHead = 0;
    AYANA_IGNORE()
    u64 nextEmitted = 0;
    AYANA_IGNORE()
    u32 generation = 0; // a new one empties the GPU's particles (it started again)
    AYANA_IGNORE()
    bool started = false;
};


// 3D physics body (TODO 2.8). Entities with a Collider3D but no RigidBody3D are static.
AYANA_COMPONENT(DisplayName = "Rigidbody 3D", Category = "Physics 3D", Icon = "activity",
                Tooltip = "Lets 3D physics move the object: it falls, bounces and is pushed. Give it a Collider 3D as its shape.")
struct RigidBody3D {
    bool enabled = true;
    AYANA_FIELD(DisplayName = "Body Type")
    physics::BodyType type = physics::BodyType::Dynamic;
    AYANA_FIELD(Min = 0, Step = 0.1, Tooltip = "In kilograms. 0: from the collider's size and density")
    float mass = 0.0f;
    AYANA_FIELD(Step = 0.02)
    float gravityScale = 1.0f;
    AYANA_FIELD(Advanced, Min = 0, Step = 0.01)
    float linearDamping = 0.05f;
    AYANA_FIELD(Advanced, Min = 0, Step = 0.01, Tooltip = "Slows its turning, like Linear Damping slows its moving")
    float angularDamping = 0.05f;
    bool fixedRotation = false;
    // One by one (D-364), along and about the world's axes.
    AYANA_FIELD(Advanced, DisplayName = "Lock X", Tooltip = "It doesn't move along the world's X axis, whatever pushes it")
    bool lockX = false;
    AYANA_FIELD(Advanced, DisplayName = "Lock Y", Tooltip = "It doesn't move up or down: not by gravity either")
    bool lockY = false;
    AYANA_FIELD(Advanced, DisplayName = "Lock Z", Tooltip = "It doesn't move along the world's Z axis: for games seen from the side, with X and Y left")
    bool lockZ = false;
    AYANA_FIELD(Advanced, DisplayName = "Lock Turn X", Tooltip = "It doesn't turn about the world's X axis")
    bool lockTurnX = false;
    AYANA_FIELD(Advanced, DisplayName = "Lock Turn Y", Tooltip = "It doesn't turn about the world's Y axis")
    bool lockTurnY = false;
    AYANA_FIELD(Advanced, DisplayName = "Lock Turn Z", Tooltip = "It doesn't turn about the world's Z axis")
    bool lockTurnZ = false;
    AYANA_FIELD(Advanced, Tooltip = "For small fast objects (bullets, arrows, balls): never passes through others. Costs more")
    bool continuous = false;
    AYANA_FIELD(Advanced, Tooltip = "Draw between physics steps, for smooth motion on fast screens")
    bool interpolate = true;
};

// Fixed: holds as if glued. Ball: turns every way about the anchor (a chain's link, a shoulder). Hinge: turns about an axis (a door, a wheel).
// Slider: moves along an axis (a lift, a drawer). Distance: keeps a length (a rod). Spring: springs back to it. Rope: never further, slack when closer.
AYANA_ENUM()
enum class JointKind3D : u8 { Fixed, Ball, Hinge, Slider, Distance, Spring, Rope };

// Joins this object's body to another's, or to a place in the world (TODO 5.13, D-364), as a Joint 2D does. Both need a Rigidbody 3D or a
// Collider 3D, and at least one a Dynamic body.
AYANA_COMPONENT(DisplayName = "Joint 3D", Category = "Physics 3D", Icon = "rotate-cw",
                Tooltip = "Joins the object to another one, or to a place, in 3D physics: a hinge, a rod, a spring.")
struct Joint3D {
    bool enabled = true;
    JointKind3D kind = JointKind3D::Hinge;
    AYANA_FIELD(DisplayName = "Connected To", Tooltip = "The object it's joined to; none: a place in the world")
    ecs::Entity connected{};
    AYANA_FIELD(Step = 0.05, Tooltip = "Where it holds this object, in the object's own space")
    math::vec3 anchor{};
    AYANA_FIELD(Step = 0.1, Tooltip = "Hinge: what it turns about. Slider: the way it moves. In the object's own space")
    math::vec3 axis{0.0f, 1.0f, 0.0f};
    AYANA_FIELD(DisplayName = "Auto Connect", Tooltip = "It holds the other object where the anchor is when the joint is made, so nothing jumps")
    bool autoConnect = true;
    AYANA_FIELD(DisplayName = "Connected Anchor", Step = 0.05, Tooltip = "Where it holds the other object, in its space; without one, how far from the anchor the place in the world is")
    math::vec3 connectedAnchor{};
    AYANA_FIELD(DisplayName = "Auto Length", Tooltip = "The anchors' distance when the joint is made")
    bool autoLength = true;
    AYANA_FIELD(Min = 0, Step = 0.05, Tooltip = "Distance and Spring: the length it keeps; Rope: the longest it gets")
    float length = 1.0f;
    AYANA_FIELD(DisplayName = "Collide Connected", Tooltip = "The two objects also collide with each other")
    bool collideConnected = false;
    AYANA_FIELD(DisplayName = "Use Limits", Tooltip = "Hinge: between Lower and Upper Angle. Ball: leans up to Upper Angle from its Axis. Slider: between Lower and Upper Move. From where it started")
    bool useLimits = false;
    AYANA_FIELD(DisplayName = "Lower Angle", Min = -180, Max = 0, Step = 1, Tooltip = "Degrees")
    float lowerAngle = -45.0f;
    AYANA_FIELD(DisplayName = "Upper Angle", Min = 0, Max = 180, Step = 1, Tooltip = "Degrees")
    float upperAngle = 45.0f;
    AYANA_FIELD(DisplayName = "Lower Move", Max = 0, Step = 0.05, Tooltip = "World units along the axis")
    float lowerMove = -1.0f;
    AYANA_FIELD(DisplayName = "Upper Move", Min = 0, Step = 0.05, Tooltip = "World units along the axis")
    float upperMove = 1.0f;
    AYANA_FIELD(DisplayName = "Use Motor", Tooltip = "Hinge: turns by itself. Slider: moves by itself")
    bool useMotor = false;
    AYANA_FIELD(DisplayName = "Motor Speed", Step = 1, Tooltip = "Hinge: degrees a second. Slider: world units a second. Less than 0: the other way")
    float motorSpeed = 90.0f;
    AYANA_FIELD(DisplayName = "Max Motor Force", Min = 0, Tooltip = "How hard the motor pushes: newtons, or for a Hinge newton meters")
    float maxMotorForce = 100.0f;
    AYANA_FIELD(DisplayName = "Spring Back", Tooltip = "Hinge and Slider: goes back to where it started, as a swing door does. Not while a motor is on")
    bool springBack = false;
    AYANA_FIELD(Min = 0, Step = 0.1, Tooltip = "The spring's stiffness, in cycles a second")
    float frequency = 2.0f;
    AYANA_FIELD(DisplayName = "Damping Ratio", Min = 0, Max = 2, Step = 0.05, Tooltip = "0 bounces on, 1 settles without bouncing")
    float dampingRatio = 0.5f;
    AYANA_FIELD(DisplayName = "Break Force", Min = 0, Tooltip = "Newtons; a kilogram that hangs still pulls with about 10. Above it, the joint breaks and switches itself off. 0: never")
    float breakForce = 0.0f;
};

AYANA_ENUM()
enum class ColliderShape3D : u8 { Box, Sphere, Capsule, Convex, Mesh, Terrain };

// 3D collision shape, in the entity's local space (scaled by its transform).
AYANA_COMPONENT(DisplayName = "Collider 3D", Category = "Physics 3D", Icon = "shield",
                Tooltip = "The object's solid shape in 3D physics. Without a Rigidbody 3D it stands still, as a wall or a floor does.")
struct Collider3D {
    bool enabled = true;
    AYANA_FIELD(Tooltip = "Convex: the smallest shape without dents around a mesh. Mesh: its triangles, for what doesn't move. Terrain: the ground of the object's Terrain")
    ColliderShape3D shape = ColliderShape3D::Box;
    AYANA_FIELD(Min = 0, Step = 0.05)
    math::vec3 size{1.0f, 1.0f, 1.0f};
    AYANA_FIELD(Min = 0, Step = 0.01)
    float radius = 0.5f;
    AYANA_FIELD(Min = 0, Step = 0.01, Tooltip = "Capsule: from end to end")
    float height = 2.0f;
    AYANA_FIELD(Step = 0.05)
    math::vec3 offset{};
    AYANA_FIELD(Asset = Model, Tooltip = "Convex and Mesh: the shape's model. None: the mesh the object shows")
    std::string model;
    AYANA_FIELD(Tooltip = "One part of the model, by its name. Empty: all of it")
    std::string part;
    AYANA_FIELD(Advanced, Min = 0)
    float friction = 0.6f;
    AYANA_FIELD(Advanced, DisplayName = "Bounciness", Min = 0, Max = 1)
    float restitution = 0.0f;
    AYANA_FIELD(Advanced, Min = 0, Tooltip = "Kilograms for a cube of one unit")
    float density = 1.0f;
    AYANA_FIELD(DisplayName = "Is Trigger", Tooltip = "Trigger: reports overlaps, doesn't collide")
    bool sensor = false;
    AYANA_FIELD(PhysicsMaterial, Tooltip = "A physics material from Project Settings: its friction, bounciness and density instead of these")
    std::string material;
};

// A character that scripts move in 3D (TODO 2.9), as the Character Controller 2D: walls stop it, it climbs steps and gentle
// slopes, rides platforms and pushes things. It needs a Collider 3D that isn't a Mesh, and takes the place of a Rigidbody 3D.
AYANA_COMPONENT(DisplayName = "Character Controller 3D", Category = "Physics 3D", Icon = "user",
                Tooltip = "Lets a script walk a character in 3D: walls stop it, and it climbs steps and gentle slopes. Needs a Collider 3D, and replaces a Rigidbody 3D.")
struct CharacterController3D {
    bool enabled = true;
    AYANA_FIELD(Step = 0.1, Tooltip = "World units a second, relative to what it stands on. Scripts set it; walls and the ground take away what they stop")
    math::vec3 velocity{};
    AYANA_FIELD(DisplayName = "Gravity Scale", Step = 0.05, Tooltip = "Times the project's 3D gravity. 0: it flies")
    float gravityScale = 1.0f;
    AYANA_FIELD(Advanced, DisplayName = "Max Slope", Min = 0, Max = 89, Step = 1, Tooltip = "Degrees: it can't stand on or climb steeper ground")
    float maxSlope = 50.0f;
    AYANA_FIELD(Advanced, DisplayName = "Step Height", Min = 0, Step = 0.01, Tooltip = "World units: climbs ledges up to this, and stays on the ground going down them")
    float stepHeight = 0.35f;
    AYANA_FIELD(Advanced, DisplayName = "Push Force", Min = 0, Step = 1, Tooltip = "How hard it can push Dynamic bodies it walks into; 0: not at all")
    float pushForce = 100.0f;
    AYANA_FIELD(DisplayName = "On Ground", ReadOnly)
    bool onGround = false; // as of the last physics step, like the rest
    AYANA_FIELD(DisplayName = "On Ceiling", ReadOnly)
    bool onCeiling = false; // it hit its head
    AYANA_FIELD(DisplayName = "On Wall", ReadOnly)
    bool onWall = false; // something steep stopped it
    AYANA_FIELD(DisplayName = "Ground Normal", ReadOnly)
    math::vec3 groundNormal{0.0f, 1.0f, 0.0f}; // away from the ground: straight up when it's level
    AYANA_FIELD(ReadOnly)
    ecs::Entity ground{}; // what it stands on
    AYANA_FIELD(Hidden, Transient)
    bool led = false; // another computer moves it (D-400): it's where its Transform says, and velocity and onGround are what was heard
};

// 2D physics body. Entities with a Collider2D but no RigidBody2D are static.
AYANA_COMPONENT(DisplayName = "Rigidbody 2D", Category = "Physics 2D", Icon = "activity",
                Tooltip = "Lets 2D physics move the object: it falls, bounces and is pushed. Give it a Collider 2D as its shape.")
struct RigidBody2D {
    bool enabled = true; // off: no body is created (the entity doesn't move)
    AYANA_FIELD(DisplayName = "Body Type")
    physics::BodyType type = physics::BodyType::Dynamic;
    AYANA_FIELD(Step = 0.02)
    float gravityScale = 1.0f;
    AYANA_FIELD(Advanced, Min = 0)
    float linearDamping = 0.0f;
    AYANA_FIELD(Advanced, Min = 0, Tooltip = "Slows its turning, like Linear Damping slows its moving")
    float angularDamping = 0.0f; // M3-G step 15
    bool fixedRotation = true;
    AYANA_FIELD(Advanced, Tooltip = "For small fast objects (bullets, arrows, balls): never passes through moving objects. Costs more")
    bool continuous = false; // D-134
    AYANA_FIELD(Advanced, Tooltip = "Draw between physics steps, for smooth motion on fast screens. Off: exact step positions (pixel-art snapping)")
    bool interpolate = true; // D-133
    AYANA_IGNORE()
    physics::BodyId body; // runtime handle while physics runs
};

AYANA_ENUM()
enum class ColliderShape2D : u8 { Box, Circle, Capsule, Polygon, Outline };
const char* toString(ColliderShape2D shape);

// 2D collision shape, in the entity's local space (scaled by its transform).
AYANA_COMPONENT(DisplayName = "Collider 2D", Category = "Physics 2D", Icon = "shield",
                Tooltip = "The object's solid shape in 2D physics. Without a Rigidbody 2D it stands still, as a wall or a floor does.")
struct Collider2D {
    bool enabled = true;
    ColliderShape2D shape = ColliderShape2D::Box;
    AYANA_FIELD(Tooltip = "Box: width x height; capsule: width x total height")
    math::vec2 size{1.0f, 1.0f};
    AYANA_FIELD(Min = 0, Tooltip = "Circle radius")
    float radius = 0.5f;
    math::vec2 offset{};
    AYANA_FIELD(Tooltip = "Polygon: its corners, in order; it may be concave, but its edges can't cross (edit them with the Edit Shape tool)")
    std::vector<math::vec2> points; // D-212
    AYANA_FIELD(Advanced, Min = 0)
    float friction = 0.6f;
    AYANA_FIELD(Advanced, DisplayName = "Bounciness", Min = 0, Max = 1)
    float restitution = 0.0f;
    AYANA_FIELD(Advanced, Min = 0)
    float density = 1.0f;
    AYANA_FIELD(DisplayName = "Is Trigger", Tooltip = "Trigger: reports overlaps, doesn't collide")
    bool sensor = false;
    AYANA_FIELD(DisplayName = "One Way", Tooltip = "A platform you jump up through and land on: collides only from its up side (it turns with the object)")
    bool oneWay = false; // D-134
    AYANA_FIELD(PhysicsMaterial, Tooltip = "A physics material from Project Settings: its friction, bounciness and density instead of these")
    std::string material; // M3-G step 15, D-187: "" uses the fields above
    AYANA_IGNORE()
    std::shared_ptr<const ShapeRegion> region; // colliderAsMade: of a shape with holes (D-461), in place of `points`
    AYANA_IGNORE()
    std::vector<float> radii; // colliderAsMade: an Outline's at each of `points`, when they aren't all `radius`
};

// Joins this object's body to another's, or to a point in the world (M3-G step 15, D-187). Both need a Rigidbody 2D
// or a Collider 2D. Hinge: turns about the anchor (a door, a wheel). Distance: keeps a length (a rod). Spring:
// springs back to its length. Rope: never further than its length, slack when closer.
AYANA_COMPONENT(DisplayName = "Joint 2D", Category = "Physics 2D", Icon = "rotate-cw",
                Tooltip = "Joins the object to another one, or to a point, in 2D physics: a hinge, a rod, a spring or a rope.")
struct Joint2D {
    bool enabled = true;
    physics::JointKind kind = physics::JointKind::Hinge;
    AYANA_FIELD(DisplayName = "Connected To", Tooltip = "The object it's joined to; none: a point in the world")
    ecs::Entity connected{};
    AYANA_FIELD(Tooltip = "Where it holds this object, in the object's own space")
    math::vec2 anchor{};
    AYANA_FIELD(DisplayName = "Connected Anchor", Tooltip = "Where it holds the other object, in its space; without one, a point in the world")
    math::vec2 connectedAnchor{};
    AYANA_FIELD(DisplayName = "Auto Length", Tooltip = "Distance, Spring and Rope: the anchors' distance when the joint is made")
    bool autoLength = true;
    AYANA_FIELD(Min = 0.01, Tooltip = "Distance and Spring: the length it keeps; Rope: the longest it gets")
    float length = 1.0f;
    AYANA_FIELD(DisplayName = "Collide Connected", Tooltip = "The two objects also collide with each other")
    bool collideConnected = false;
    AYANA_FIELD(DisplayName = "Use Limits", Tooltip = "Hinge: turns only between Lower and Upper Angle (degrees, from where it started)")
    bool useLimits = false;
    AYANA_FIELD(DisplayName = "Lower Angle")
    float lowerAngle = -45.0f;
    AYANA_FIELD(DisplayName = "Upper Angle")
    float upperAngle = 45.0f;
    AYANA_FIELD(DisplayName = "Use Motor", Tooltip = "Hinge: turns at Motor Speed (degrees a second), with up to Max Motor Torque")
    bool useMotor = false;
    AYANA_FIELD(DisplayName = "Motor Speed")
    float motorSpeed = 90.0f;
    AYANA_FIELD(DisplayName = "Max Motor Torque", Min = 0)
    float maxMotorTorque = 100.0f;
    AYANA_FIELD(Min = 0, Tooltip = "Spring: its stiffness, in cycles a second")
    float frequency = 4.0f;
    AYANA_FIELD(DisplayName = "Damping Ratio", Min = 0, Max = 2, Tooltip = "Spring: 0 bounces on, 1 settles without bouncing")
    float dampingRatio = 0.5f;
    AYANA_FIELD(DisplayName = "Break Force", Min = 0, Tooltip = "0: never breaks. Above it, the joint breaks and switches itself off")
    float breakForce = 0.0f;
    AYANA_IGNORE()
    physics::JointId joint; // runtime handle while physics runs
};

// A character moved by the game instead of by forces (TODO 1.5, D-215): set its velocity and it slides along walls,
// climbs slopes and steps, stays on the ground and rides platforms. Needs a Collider 2D and a Rigidbody 2D, whose
// Body Type counts as Kinematic. A box gets slightly rounded corners, and a polygon moves as the box around it.
AYANA_COMPONENT(DisplayName = "Character Controller 2D", Category = "Physics 2D", Icon = "user",
                Tooltip = "Lets a script move a character in 2D: it slides along walls, climbs slopes and steps, and rides platforms. Needs a Collider 2D and a Rigidbody 2D.")
struct CharacterController2D {
    bool enabled = true;
    AYANA_FIELD(Step = 0.1, Tooltip = "World units a second, relative to what it stands on. Scripts set it; walls and the ground take away what they stop")
    math::vec2 velocity{};
    AYANA_FIELD(DisplayName = "Gravity Scale", Step = 0.05, Tooltip = "Times the project's gravity. 0: no ground or falling, for top-down games")
    float gravityScale = 1.0f;
    AYANA_FIELD(Advanced, DisplayName = "Max Slope", Min = 0, Max = 89, Step = 1, Tooltip = "Degrees: steeper ground is a wall")
    float maxSlope = 50.0f;
    AYANA_FIELD(Advanced, DisplayName = "Step Height", Min = 0, Step = 0.01, Tooltip = "World units: climbs ledges up to this, and stays on the ground going down them")
    float stepHeight = 0.25f;
    AYANA_FIELD(Advanced, DisplayName = "Push Force", Min = 0, Step = 1, Tooltip = "How hard it can push Dynamic bodies it walks into; 0: not at all")
    float pushForce = 20.0f;
    AYANA_FIELD(DisplayName = "Fall Through", Tooltip = "While on, One Way platforms don't hold it")
    bool fallThrough = false;
    AYANA_FIELD(DisplayName = "On Ground", ReadOnly)
    bool onGround = false; // as of the last physics step, like the rest
    AYANA_FIELD(DisplayName = "On Ceiling", ReadOnly)
    bool onCeiling = false; // it hit its head
    AYANA_FIELD(DisplayName = "On Wall", ReadOnly, Tooltip = "The side of a wall it moved into: -1 left, 1 right, 0 none")
    i32 onWall = 0; // the side of the wall it moved into: -1 left, 1 right, 0 none
    AYANA_FIELD(DisplayName = "Ground Normal", ReadOnly)
    math::vec2 groundNormal{0.0f, 1.0f}; // away from the ground: (0, 1) when it's level
    AYANA_FIELD(ReadOnly)
    ecs::Entity ground{}; // what it stands on
    AYANA_FIELD(Hidden, Transient)
    bool led = false; // another computer moves it (D-400): it's where its Transform says, and velocity and onGround are what was heard
};

// Plays an animator (an .animator asset: a state machine of clips, M3-G step 18, D-190) on the object's Sprite
// Renderer during Play. Scripts set its parameters (set_anim_float, trigger_anim, ...) and hear its clips' events
// (on_animation_event). Edit animators and clips in the Animator panel.
AYANA_COMPONENT(DisplayName = "Animator 2D", Category = "Rendering", Icon = "play",
                Tooltip = "Plays animations on the object's Sprite Renderer during Play. Make them in the Animator panel.")
struct Animator2D {
    bool enabled = true;
    AYANA_FIELD(Asset = Animator, Tooltip = "The animator it plays: states, their clips and the transitions between them")
    std::string animator;
    AYANA_FIELD(Min = 0, Step = 0.05, Tooltip = "How fast it plays: 1 as made, 0 stopped")
    float speed = 1.0f;
    // What's playing (runtime): the state, the seconds in it, the clip step last shown, the parameters' values and
    // the animator they belong to.
    AYANA_IGNORE()
    std::string state;
    AYANA_IGNORE()
    float time = 0.0f;
    AYANA_IGNORE()
    i32 clipIndex = -1;
    AYANA_IGNORE()
    std::vector<std::pair<std::string, float>> params;
    AYANA_IGNORE()
    std::string loaded;
    // A Sprite Skin's bones fade from the state before (D-299): it, its seconds in, and the seconds of fading left.
    AYANA_IGNORE()
    std::string fadeFrom;
    AYANA_IGNORE()
    float fadeTime = 0.0f;
    AYANA_IGNORE()
    float fadeLeft = 0.0f;
    // What a timeline has it show this frame, in place of its own (D-365): a state, and the seconds in it.
    AYANA_IGNORE()
    std::string shown;
    AYANA_IGNORE()
    float shownTime = 0.0f;
};

// Where one can walk in a 3D level (TODO 3.9, D-264): made from the 3D colliders that stand still, for walkers of one size, with Build in the
// Inspector. Scripts send objects along it: walk_to and path.find take the object with this, as they take one with a Tilemap in 2D.
AYANA_COMPONENT(DisplayName = "Navigation Mesh", Category = "Physics 3D", Icon = "map",
                Tooltip = "Works out where characters can walk in a 3D level, from the colliders that stand still. Press Build after the level changes.")
struct NavigationMesh {
    bool enabled = true;
    AYANA_FIELD(Asset = NavMesh, Tooltip = "What Build has made. None: it's made when the game first needs it, which takes a moment")
    std::string file;
    AYANA_FIELD(Min = 0, Step = 0.05, Tooltip = "How wide walkers are, from the middle: it keeps this far from walls")
    float agentRadius = 0.4f;
    AYANA_FIELD(Min = 0.1, Step = 0.05, Tooltip = "How high they are: it doesn't go where the ceiling is lower")
    float agentHeight = 1.8f;
    AYANA_FIELD(Advanced, Min = 0, Max = 89, Step = 1, Tooltip = "Degrees: the steepest ground they walk on")
    float maxSlope = 45.0f;
    AYANA_FIELD(Advanced, Min = 0, Step = 0.05, Tooltip = "The highest step they climb")
    float stepHeight = 0.4f;
    AYANA_FIELD(Advanced, Min = 0.02, Step = 0.01, Tooltip = "How finely the level is looked at. Smaller follows it closer, and takes longer")
    float cellSize = 0.15f;
    AYANA_FIELD(Min = 0, Step = 0.5, Tooltip = "A box around this object to keep to. 0: the whole level")
    math::vec3 area{};
};

// How an object walks on a Navigation Mesh (walk_to). Without it, as the mesh says.
AYANA_COMPONENT(DisplayName = "Navigation Agent", Category = "Physics 3D", Icon = "user",
                Tooltip = "How this object walks on a Navigation Mesh when a script sends it somewhere. Without one, it walks as the mesh says.")
struct NavigationAgent {
    bool enabled = true;
    AYANA_FIELD(Min = 0.01, Step = 0.05)
    float radius = 0.4f;
    AYANA_FIELD(Min = 0.1, Step = 0.05)
    float height = 1.8f;
    AYANA_FIELD(Min = 0.1, Step = 0.5, Tooltip = "How fast it gets to its speed and turns")
    float acceleration = 16.0f;
    AYANA_FIELD(Advanced, Min = 0, Step = 0.05, Tooltip = "It has arrived when it's this close")
    float stopDistance = 0.15f;
    AYANA_FIELD(Advanced, Tooltip = "Whether it walks around the others")
    bool avoid = true;
    AYANA_FIELD(Advanced, Tooltip = "Whether it faces where it's going")
    bool turns = true;
};

// What an object notices of others (TODO 7.3, D-410): by sight, by sound and by harm. Scripts ask with senses.*, behavior trees with their conditions.
AYANA_COMPONENT(DisplayName = "Senses", Category = "AI", Icon = "eye",
                Tooltip = "Notices others: it sees those in front of it that no wall hides, hears noises, and feels who hurts it. It remembers them for a while.")
struct SensesComponent {
    bool enabled = true;
    AYANA_FIELD(Tooltip = "The tag of those it looks for")
    std::string looksFor = "Player";
    AYANA_FIELD(Min = 0, Step = 0.5, Tooltip = "How far it sees. 0: it's blind")
    float sight = 12.0f;
    AYANA_FIELD(Min = 0, Max = 360, Step = 5, Tooltip = "Degrees: how wide it sees, both sides together")
    float angle = 110.0f;
    AYANA_FIELD(Min = 0, Step = 0.1, Tooltip = "Those as close as this it notices all around")
    float nearby = 1.5f;
    AYANA_FIELD(Min = 0, Step = 0.1, Tooltip = "How well it hears: 1 as far as a noise carries, 2 twice that, 0 it's deaf")
    float hearing = 1.0f;
    AYANA_FIELD(Min = 0, Step = 0.05, Tooltip = "Seconds it has to see someone at the edge of its sight to be sure. Up close it takes a third of that")
    float noticeAfter = 0.6f;
    AYANA_FIELD(Min = 0, Step = 0.5, Tooltip = "Seconds it remembers someone it doesn't see, hear or feel anymore")
    float memory = 8.0f;
    AYANA_FIELD(Advanced, Tooltip = "Where its eyes are, from its position")
    math::vec3 eyes{0.0f, 1.6f, 0.0f};
    AYANA_FIELD(Advanced, Min = -180, Max = 180, Step = 5, Tooltip = "Degrees between where the object faces and where it looks. 180 for a model that looks backwards")
    float facing = 0.0f;
    AYANA_FIELD(Advanced, DisplayName = "In 2D", Tooltip = "It looks to its right side, or its left when its sprite is flipped, and 2D colliders are the walls")
    bool flat = false;
};

// What an object does by itself (TODO 7.3 b, D-411): a .behavior file, run while the game plays. Scripts reach it with ai.*.
AYANA_COMPONENT(DisplayName = "Behavior Tree", Category = "AI", Icon = "network",
                Tooltip = "Decides what the object does: walk to its posts, look into a noise, chase the player. Its steps can call the object's scripts.")
struct BehaviorTree {
    bool enabled = true;
    AYANA_FIELD(Asset = Behavior, Tooltip = "What it does")
    std::string behavior;
    AYANA_FIELD(Tooltip = "Whether it starts from the top again once it has ended")
    bool again = true;
};

// How others' Senses notice this object (D-410). Without it, they see it as it is.
AYANA_COMPONENT(DisplayName = "Noticeable", Category = "AI", Icon = "eye-off",
                Tooltip = "How easily others see this object. Scripts lower it while it crouches or stands in the dark.")
struct Noticeable {
    bool enabled = true;
    AYANA_FIELD(Min = 0, Max = 1, Step = 0.05, Tooltip = "1: as far as they see. 0.5: from half as far, and it takes them twice as long. 0: not at all")
    float visibility = 1.0f;
    AYANA_FIELD(Tooltip = "The point they look at, from its position")
    math::vec3 middle{0.0f, 0.9f, 0.0f};
};

// Plays the animations inside the model that this object's Mesh Renderer shows (TODO 3.6, D-261), during Play. Setting Clip, here or from a
// script, fades to it.
AYANA_COMPONENT(DisplayName = "Animator 3D", Category = "Rendering", Icon = "play",
                Tooltip = "Plays the animations inside the model that the object's Mesh Renderer shows, during Play.")
struct Animator3D {
    bool enabled = true;
    AYANA_FIELD(ModelClip, Tooltip = "One of the model's animations. None: its first")
    std::string clip;
    AYANA_FIELD(Step = 0.05, Tooltip = "How fast it plays: 1 as made, 0 stopped, below 0 backwards")
    float speed = 1.0f;
    AYANA_FIELD(Tooltip = "Whether it starts again at its end")
    bool loop = true;
    AYANA_FIELD(Min = 0, Step = 0.01, Tooltip = "Seconds it takes to change from one clip to another")
    float fade = 0.2f;
    AYANA_FIELD(Tooltip = "Starts somewhere in its first clip instead of at the beginning, each object at a place of its own: a crowd then doesn't walk in step")
    bool startAnywhere = false; // D-386
    AYANA_FIELD(Asset = Animator, Tooltip = "Plays states and the transitions between them, instead of Clip (D-262)")
    std::string animator;
    AYANA_FIELD(Tooltip = "The way its root joint walks and turns in the clips moves the object, or its Character Controller 3D, instead of the model in its place")
    bool rootMotion = false;
    AYANA_FIELD(ModelJoint, Tooltip = "Root Motion: the joint that walks. None: the first one that the model's vertices follow")
    std::string rootJoint;
    // What's playing (runtime). A track is a clip, or an animator's state, from when it started; while it fades in, the ones before it show.
    struct Track {
        std::string name;    // of the clip, or the state
        float time = 0.0f;   // seconds of playing, at its speed, not wrapped around
        float phase = 0.0f;  // how often it has gone round
        float part = 1.0f;   // how much of the pose so far it has taken over
        float fade = 0.0f;   // seconds until that's all
    };
    struct Run { // the body's, then each layer's
        std::string state;
        std::vector<Track> tracks;
    };
    AYANA_IGNORE()
    std::vector<Run> runs;
    AYANA_IGNORE()
    std::vector<std::pair<std::string, float>> params;
    AYANA_IGNORE()
    std::string loaded;        // the animator they belong to
    // What scripts asked for this frame (reach_for and look_toward): done on top of the clips, then forgotten.
    struct Aim {
        bool look = false; // else it's a reach
        std::string joint;
        math::vec3 point{}; // in the world
        float weight = 1.0f;
        float limit = math::kPi;
        std::optional<math::vec3> pole{};
    };
    AYANA_IGNORE()
    std::vector<Aim> aims;
    // What a timeline has it show this frame (D-365), each over the one before: a clip of the model, the seconds it has played, and how much it
    // counts. A clip without a name is what the component itself plays.
    struct Shown {
        std::string clip;
        float seconds = 0.0f, part = 1.0f;
        bool loop = true;
    };
    AYANA_IGNORE()
    std::vector<Shown> shown;
    AYANA_IGNORE()
    std::string model;         // what they're from
    AYANA_IGNORE()
    std::vector<math::mat4> joints; // the pose, as the renderer takes it. Empty: at rest
    AYANA_IGNORE()
    std::vector<math::mat4> nodes;  // where the model's nodes are in its own space
    AYANA_IGNORE()
    std::vector<float> morphs;      // how much of each of the model's morph targets its clips have (D-454). Empty: as at rest
    AYANA_IGNORE()
    math::vec3 boxMin{}, boxMax{};  // around it
    // What it shows when that's one clip and nothing else, for pictures of it far away (D-465): which of the rig's (-1: more than that), and how often it
    // has gone round. And that clip's moments, when the scene has far pictures.
    AYANA_IGNORE()
    i32 onlyClip = -1;
    AYANA_IGNORE()
    float onlyPhase = 0.0f;
    AYANA_IGNORE()
    bool onlyLoop = true;
    AYANA_IGNORE()
    std::shared_ptr<const render::ClipMoments> moments;
};

// Motion matching (TODO 4.16, D-291), next to an Animator 3D: the character moves by picking, every tenth of a second,
// the moment of a library of motion that best matches its pose and where Desired Velocity asks it to go. The library is
// made from its model's idle, walk and run clips (an hour of starts, stops and turns, by default); it moves the object.
AYANA_COMPONENT(DisplayName = "Motion Matching", Category = "Rendering", Icon = "user",
                Tooltip = "Moves a character by picking the best matching moment from a library of motion. Needs an Animator 3D.")
struct MotionMatcher {
    bool enabled = true;
    AYANA_FIELD(Tooltip = "Where to go, in units a second, in the world (up and down don't count). Scripts set it, from the gamepad say")
    math::vec3 desiredVelocity{};
    AYANA_FIELD(ModelClip, Tooltip = "The model's clip of standing still")
    std::string idleClip = "Idle";
    AYANA_FIELD(ModelClip, Tooltip = "Its walk, in place: a whole number of steps")
    std::string walkClip = "Walk";
    AYANA_FIELD(ModelClip, Tooltip = "Its run, in place")
    std::string runClip = "Run";
    AYANA_FIELD(Min = 0.1, Step = 0.05, Tooltip = "How fast the walk goes, in units a second")
    float walkSpeed = 1.4f;
    AYANA_FIELD(Min = 0.2, Step = 0.05, Tooltip = "How fast the run goes")
    float runSpeed = 3.6f;
    AYANA_FIELD(Advanced, ModelJoint)
    std::string hips = "Hips";
    AYANA_FIELD(Advanced, ModelJoint)
    std::string leftFoot = "Foot Left";
    AYANA_FIELD(Advanced, ModelJoint)
    std::string rightFoot = "Foot Right";
    AYANA_FIELD(Advanced, Min = 10, Max = 7200, Step = 10, Tooltip = "Seconds of motion made from the clips, to choose from")
    float librarySeconds = 3600.0f;
    AYANA_FIELD(Advanced, Min = 0.05, Max = 1, Step = 0.01, Tooltip = "Seconds it takes to go halfway to a new Desired Velocity")
    float responsiveness = 0.2f;
    // What it's doing (runtime): the library's frame, the one it's fading from, and the path it expects.
    AYANA_IGNORE()
    float frame = -1.0f;
    AYANA_IGNORE()
    float before = -1.0f;
    AYANA_IGNORE()
    float fade = 1.0f;
    AYANA_IGNORE()
    float untilSearch = 0.0f;
    AYANA_IGNORE()
    math::vec3 velocity{}; // where it's heading, as it eases toward Desired Velocity
    AYANA_IGNORE()
    math::vec3 asked{};    // Desired Velocity at the last search
    AYANA_IGNORE()
    float searchMs = 0.0f; // the last search's cost, and how many frames it compared
    AYANA_IGNORE()
    u32 compared = 0;
    AYANA_IGNORE()
    u32 searches = 0, jumps = 0;
};

// A lake (TODO 4.19, D-294): a height field of water across the entity's X and Z, at its height, whose waves spread,
// reflect from its edges and die down. What has a Collider 3D and moves through it pushes the water: it rings out
// where a ball drops in, and wakes follow what crosses it.
AYANA_COMPONENT(DisplayName = "Water 3D", Category = "Rendering", Icon = "waves",
                Tooltip = "A lake with waves. Objects with a Collider 3D make rings and wakes in it.")
struct Water3D {
    bool enabled = true;
    AYANA_FIELD(Tooltip = "Its width (X) and depth (Z), in units")
    math::vec2 size{16.0f, 16.0f};
    AYANA_FIELD(Min = 8, Max = 256, Tooltip = "Points along each side: finer waves, more to work out")
    u32 resolution = 96;
    AYANA_FIELD(Min = 0.1, Max = 20, Step = 0.1, Tooltip = "How fast waves cross it, in units a second")
    float waveSpeed = 3.0f;
    AYANA_FIELD(Min = 0, Max = 5, Step = 0.01, Tooltip = "How soon waves die down")
    float damping = 0.5f;
    AYANA_FIELD(Min = 0, Max = 4, Step = 0.05, Tooltip = "How much what moves through it pushes the water")
    float push = 1.0f;
    render::Material material{.baseColor = {0.08f, 0.24f, 0.3f}, .metallic = 0.0f, .roughness = 0.06f};
    AYANA_FIELD(Min = 0, Max = 1, Step = 0.01, Tooltip = "How much of what's under it it hides")
    float opacity = 0.8f;
    AYANA_FIELD(Min = 0, Max = 1, Step = 0.05, Tooltip = "White water along shores and around what stands in it, and behind what moves through it. 0: none")
    float foam = 0.0f;
    AYANA_FIELD(Min = 0.01, Max = 20, Step = 0.05, Tooltip = "How far foam reaches from a shore, in units")
    float foamWidth = 0.6f;
    AYANA_FIELD(Min = 0.1, Max = 30, Step = 0.1, Tooltip = "How long the foam behind what moves lasts, in seconds")
    float foamTime = 3.0f;
    // Its surface (runtime): each point's height and how fast it moves, how deep things were in it at each, and the foam left there.
    AYANA_IGNORE()
    std::vector<float> heights, speeds, sunk, left;
    AYANA_IGNORE()
    u32 grid = 0; // points along a side that those are for
};

// Fluid particles (TODO 4.19, D-294): water poured from a spout into a basin, tens of thousands of particles moved on the
// GPU (position-based fluids) and drawn as one smooth surface. The basin is a box open at the top, its floor at the
// entity, across its X and Z.
AYANA_COMPONENT(DisplayName = "Fluid", Category = "Rendering", Icon = "waves",
                Tooltip = "Water poured from a spout into a basin, made of thousands of drops drawn as one surface.")
struct Fluid {
    bool enabled = true;
    AYANA_FIELD(Tooltip = "The basin's inside: width, height and depth, in units")
    math::vec3 basin{2.0f, 1.2f, 2.0f};
    AYANA_FIELD(Advanced, Min = 64, Max = 200000, Tooltip = "Particles at most: it stops pouring then")
    u32 maxParticles = 50000;
    AYANA_FIELD(Advanced, Min = 0.005, Max = 0.2, Step = 0.005, Tooltip = "How big a particle is: smaller, a finer surface from more of them")
    float particleSize = 0.018f;
    AYANA_FIELD(Min = 0, Step = 100, Tooltip = "Particles a second from the spout. They start apart as water at rest is: a faster stream, or a wider spout, carries more")
    float pourRate = 8000.0f;
    AYANA_FIELD(Step = 0.05, Tooltip = "Where it pours from, from the entity")
    math::vec3 spout{0.0f, 1.8f, 0.0f};
    AYANA_FIELD(Advanced, Min = 0, Step = 0.01, Tooltip = "How wide the stream is")
    float spoutRadius = 0.18f;
    AYANA_FIELD(Step = 0.1, Tooltip = "How fast, and which way, it leaves the spout")
    math::vec3 pourVelocity{0.0f, -3.0f, 0.0f};
    AYANA_FIELD(Color)
    math::vec3 color{0.2f, 0.45f, 0.65f};
    AYANA_FIELD(DisplayName = "Meets Colliders", Tooltip = "It flows around and rests on what has a Collider 3D (Box, Sphere or Capsule) in the basin, still or moving: up to 64 of them. Make the basin as large as the place it may flow in")
    bool colliders = false;
    // While it runs (runtime): how many there are, how many start this frame, and a new generation when it starts again.
    AYANA_IGNORE()
    u32 active = 0, emit = 0, generation = 0;
    AYANA_IGNORE()
    float carry = 0.0f, dt = 0.0f;
    AYANA_IGNORE()
    bool started = false;
};

// Destruction (TODO 4.18, D-293): an object with a Collider 3D that breaks into pieces where it's hit hard enough, or
// where a script breaks it. It's cut into Voronoi pieces when 3D physics starts; until it breaks it's one body as usual.
// A body that stands still (a wall) keeps standing but for the pieces near the hit, which fall; each later hard hit
// breaks more. One that moves (a crate) comes apart whole.
AYANA_COMPONENT(DisplayName = "Breakable", Category = "Physics", Icon = "hexagon",
                Tooltip = "Makes the object break into pieces when it's hit hard, or when a script breaks it. Needs a Collider 3D.")
struct Breakable {
    bool enabled = true;
    AYANA_FIELD(Min = 2, Max = 128, Tooltip = "How many pieces it breaks into")
    u32 pieces = 16;
    AYANA_FIELD(Tooltip = "Another number cuts it another way")
    u32 seed = 1;
    AYANA_FIELD(Min = 0, Step = 0.1, Tooltip = "How fast something must hit it to break it, in units a second")
    float strength = 5.0f;
    AYANA_FIELD(Min = 0, Step = 0.05, Tooltip = "How far around a hit pieces come loose, in units")
    float reach = 0.8f;
    AYANA_FIELD(Tooltip = "An object with a Particle Emitter 3D that puffs where it breaks: dust. None: no dust")
    ecs::Entity dust{};
    AYANA_FIELD(Min = 0, Tooltip = "How many particles each break puffs")
    u32 dustAmount = 150;
    // While 3D physics runs: whether it broke, and where each piece is (its place takes the object's own space, scaled,
    // to the world), where it was when it broke, and whether it came loose.
    struct Piece {
        math::mat4 place;
        math::vec3 origin{};
        bool loose = false;
    };
    AYANA_IGNORE()
    bool broken = false;
    AYANA_IGNORE()
    std::vector<Piece> state;
    AYANA_IGNORE()
    std::shared_ptr<const Fracture> fracture; // its pieces' shapes
};

// Cloth (TODO 4.17, D-292; TODO 9.14, D-462): a sheet, or a model, that hangs from its object, a cape, a flag or a curtain, moved by 3D physics while
// the game runs: it falls, swings, catches on colliders and on characters, and blows in the wind. It hangs from the object
// down its -Y, across its X; its top edge (or its top corners, or its left edge, for a flag) stays where the object puts
// it. Under a Joint Follower on an animated model, that's where the joint is: the cloth follows the animation.
AYANA_COMPONENT(DisplayName = "Cloth", Category = "Physics", Icon = "waves",
                Tooltip = "A sheet that hangs from the object and moves with it and the wind: a flag, a cape, a curtain.")
struct Cloth {
    AYANA_ENUM()
    enum class Pin : u8 { TopEdge, TopCorners, LeftEdge, Painted };

    bool enabled = true;
    AYANA_FIELD(Asset = Model, Tooltip = "A model that hangs instead of a plain sheet: a modeled cape, a banner, a towel")
    std::string model; // D-462
    AYANA_FIELD(ClothPart, Tooltip = "One part of the model, by its name. Without a Model: a part of the animated character it's under, such as its cape or skirt. That part then hangs from the character's skin")
    std::string part;
    AYANA_FIELD(Tooltip = "Width (along the object's X) and length (down its -Y), in units")
    math::vec2 size{1.0f, 1.2f};
    AYANA_FIELD(Advanced, Min = 2, Max = 48, Tooltip = "Points across. More bend more finely, and cost more")
    u32 columns = 10;
    AYANA_FIELD(Advanced, Min = 2, Max = 48, Tooltip = "Points down")
    u32 rows = 12;
    AYANA_FIELD(DisplayName = "Pinned", Tooltip = "What stays on the object: the top edge (a cape), its two corners (a curtain on hooks), or the left edge (a flag on a pole). Painted: the points that the model's maker painted black")
    Pin pin = Pin::TopEdge;
    AYANA_FIELD(DisplayName = "Pinned Depth", Min = 0, Step = 0.01, Tooltip = "How far from that edge of the model its points are still pinned, in the model's units")
    float pinDepth = 0.05f; // D-462
    render::Material material{.baseColor = {0.7f, 0.12f, 0.1f}, .metallic = 0.0f, .roughness = 0.9f};
    AYANA_FIELD(Asset = Material, DisplayName = "Material File", Tooltip = "A material file, used instead of the color here and the model's own")
    std::string materialAsset; // D-462
    AYANA_FIELD(Min = 0, Max = 1, Step = 0.01, Tooltip = "How much it keeps its shape: 0 hangs like silk, 1 like canvas")
    float stiffness = 0.6f;
    AYANA_FIELD(Step = 0.1, Tooltip = "The wind's velocity in the world, in units a second")
    math::vec3 wind{};
    AYANA_FIELD(Min = 0, Max = 1, Step = 0.01, Tooltip = "How much the wind comes and goes")
    float gusts = 0.4f;
    AYANA_FIELD(Min = 0, Step = 0.05, Tooltip = "How far it can get from where the character's animation has it, in units: keeps a skirt out of the legs. 0: as far as it likes")
    float staysWithin = 0.0f; // D-462
    AYANA_FIELD(DisplayName = "Tears At", Min = 0, Max = 10, Step = 0.05, Tooltip = "It tears where it's stretched to more than this times its length, such as 1.5. 0: never. Scripts can cut it either way")
    float tearsAt = 0.0f; // D-462
    AYANA_FIELD(Advanced, Min = 0.001, Max = 0.2, Step = 0.005, Tooltip = "How far from colliders it stays")
    float thickness = 0.02f;
    // Where each point is in the world, row by row from the top (or as `mesh` has them), while physics moves it (runtime).
    AYANA_IGNORE()
    std::vector<math::vec3> points;
    AYANA_IGNORE()
    std::shared_ptr<const render::ClothMesh> mesh; // while physics moves it: what it's made of, when that's a model or it's torn. Null: a sheet
};

// --- Simulated pixel worlds (TODO 4.23, D-298) ---

AYANA_ENUM()
enum class PixelMaterial : u8 { Empty, Stone, Sand, Water, Wood, Fire, Smoke };
AYANA_ENUM()
enum class PixelTerrain : u8 {
    Hills, // stone hills under dunes of sand, a lake, and trees of wood
    Empty, // nothing: for scripts to paint
};

// A world where every cell is sand, water, fire, wood, stone or smoke, and behaves like it (PixelWorld.h). Its bottom-left
// corner is where the object is; it's Width x Height cells of Cell Size each. Bodies with 2D physics collide with its
// stone, wood and sand, and one that hits them faster than Break Speed breaks them. Scripts paint cells
// (paint_cells) and read them (cell_at).
AYANA_COMPONENT(DisplayName = "Pixel World", Category = "2D", Icon = "box",
                Tooltip = "A 2D world of cells that behave like sand, water, fire, wood, stone or smoke.")
struct PixelWorld {
    bool enabled = true;
    AYANA_FIELD(Min = 64, Max = 4096, Tooltip = "Cells across")
    u32 width = 1024;
    AYANA_FIELD(Min = 64, Max = 4096, Tooltip = "Cells up")
    u32 height = 1024;
    AYANA_FIELD(Min = 0.005, Step = 0.005, Tooltip = "How large a cell is, in world units")
    float cellSize = 0.0625f;
    PixelTerrain terrain = PixelTerrain::Hills;
    u32 seed = 1;
    AYANA_FIELD(Min = 0, Step = 0.5, Tooltip = "How fast a body must hit stone or wood to break it, units a second")
    float breakSpeed = 8.0f;
    AYANA_FIELD(Min = 0, Max = 1, Step = 0.01, Tooltip = "How likely fire is to catch on wood next to it, each step")
    float fireSpread = 0.06f;
    AYANA_FIELD(Tooltip = "Its order among the sprites: higher is drawn over lower")
    i32 order = 0;
    // Runtime: the cells and what's going on in them.
    AYANA_IGNORE()
    std::vector<u8> cells; // PixelMaterial, row by row from the bottom
    AYANA_IGNORE()
    std::vector<u8> life; // fire's and smoke's steps left
    AYANA_IGNORE()
    std::vector<u8> stamps; // the step each cell last moved in: a cell moves once a step
    AYANA_IGNORE()
    std::vector<u32> pixels; // their colors, RGBA8, row by row from the top: as drawn
    AYANA_IGNORE()
    std::vector<u32> drawn; // for each chunk: how many times its pixels changed (the renderer uploads those that did)
    AYANA_IGNORE()
    std::vector<u32> solids; // and its solid cells (physics remakes their colliders)
    AYANA_IGNORE()
    std::vector<u8> awake; // and whether something in it may move this step
    AYANA_IGNORE()
    u32 tick = 0;
    AYANA_IGNORE()
    u32 generation = 0; // changed: made afresh
    AYANA_IGNORE()
    u64 madeFor = 0; // the settings it was made from
    AYANA_IGNORE()
    float carry = 0.0f; // time not yet stepped
};

// Light that spreads and bounces in 2D (D-297): emissive sprites light what's around them, through the open space and not
// through walls (the Shadow Casters 2D, tiles' and objects'), and the walls give back some of the direct light that falls
// on them, in their own color. On top of the 2D lights; the first one counts.
AYANA_COMPONENT(DisplayName = "Global Illumination 2D", Category = "Rendering", Icon = "sun",
                Tooltip = "Light that spreads and bounces in 2D: glowing sprites light what's around them, and walls stop it. A scene uses the first one.")
struct GlobalIllumination2D {
    bool enabled = true;
    AYANA_FIELD(Min = 0, Max = 8, Step = 0.05, Tooltip = "How bright the light it adds is")
    float intensity = 1.0f;
    AYANA_FIELD(Min = 0, Max = 1, Step = 0.01, Tooltip = "How much of the direct light on them the walls give back")
    float bounce = 0.6f;
};

// --- Procedural content (TODO 4.21, D-296): rules that place objects, evaluated into ordinary objects under their owner ---

// One kind of thing a Scatter places: a model, or a built-in mesh in a color; how many to a square unit; where it may
// stand (the ground's slope and height); how far from the others; how large; and whether it leans with the ground.
AYANA_STRUCT()
struct ScatterRule {
    AYANA_FIELD(Tooltip = "What it places, by a name for it in the Hierarchy")
    std::string name = "Tree";
    AYANA_FIELD(Asset = Model, Tooltip = "A model to place. None: Mesh, in Color")
    std::string model;
    render::MeshId mesh = render::MeshId::Cube;
    AYANA_FIELD(Color)
    math::vec3 color{0.35f, 0.55f, 0.3f};
    AYANA_FIELD(Min = 0, Max = 10, Step = 0.01, Tooltip = "How many to a square unit, before the other rules leave some out")
    float density = 0.05f;
    AYANA_FIELD(Min = 0, Step = 0.05, Tooltip = "How near another placed thing it may be, at least")
    float spacing = 1.5f;
    AYANA_FIELD(Min = 0, Max = 90, Tooltip = "Degrees: it stands only where the ground is at least this steep")
    float minSlope = 0.0f;
    AYANA_FIELD(Min = 0, Max = 90, Tooltip = "Degrees: and no steeper than this")
    float maxSlope = 30.0f;
    AYANA_FIELD(Step = 0.1, Tooltip = "It stands only where the ground is at least this high")
    float minHeight = -1000.0f;
    AYANA_FIELD(Step = 0.1, Tooltip = "And no higher")
    float maxHeight = 1000.0f;
    AYANA_FIELD(Step = 0.05, Tooltip = "Its size, before Scale")
    math::vec3 size{1.0f, 1.0f, 1.0f};
    AYANA_FIELD(Step = 0.05, Tooltip = "Each is made larger by between these two, at random")
    math::vec2 scale{0.8f, 1.2f};
    AYANA_FIELD(Tooltip = "It leans with the ground, as grass does, rather than standing upright, as trees do")
    bool alignToSlope = false;
    AYANA_FIELD(Step = 0.01, Tooltip = "How far into the ground it stands")
    float sink = 0.0f;
};

// Places things over the ground in a box about the object (Size, across its X and Z), by its rules, in order: where
// there's ground below (any mesh), where it's painted (when Painted Only is on: paint with the Scene view's Scatter
// brush), and as each rule allows. The same rules and seed always place the same things. What it placed is ordinary
// objects under it, made again whenever its rules change (one undo step with the change), and in a game when a script
// changes them.
AYANA_COMPONENT(DisplayName = "Scatter", Category = "Level", Icon = "box",
                Tooltip = "Places many things over the ground by rules, such as trees and rocks. It places them again when a rule changes.")
struct Scatter {
    bool enabled = true;
    AYANA_FIELD(Step = 0.5, Tooltip = "The box it places things in, across the object's X and Z")
    math::vec2 size{30.0f, 30.0f};
    u32 seed = 1;
    std::vector<ScatterRule> rules;
    AYANA_FIELD(Tooltip = "Only in the cells painted with the Scene view's Scatter brush")
    bool paintedOnly = false;
    AYANA_FIELD(Min = 0.25, Step = 0.25, Tooltip = "How large a painted cell is")
    float cell = 1.0f;
    AYANA_FIELD(Hidden)
    std::vector<u8> painted; // a cell each, row by row across the box from its -X, -Z corner: 1 painted
    AYANA_FIELD(Hidden)
    u64 built = 0; // what its rules were when it last placed things (rulesHash)
};

// A road along a curve through Points (in the object's space), laid on the ground as it goes, with fences along it.
// What it makes is ordinary objects under it, made again whenever it changes, as a Scatter's are.
AYANA_COMPONENT(DisplayName = "Road", Category = "Level", Icon = "box",
                Tooltip = "Makes a road along a curve, laid on the ground, with fences if you like.")
struct Road {
    bool enabled = true;
    AYANA_FIELD(Tooltip = "Where it goes, in order, in the object's own space: a smooth curve through them")
    std::vector<math::vec3> points{{-10, 0, 0}, {0, 0, 4}, {10, 0, 0}};
    AYANA_FIELD(Min = 0.2, Step = 0.1)
    float width = 3.0f;
    AYANA_FIELD(Advanced, Min = 0.01, Step = 0.01)
    float thickness = 0.1f;
    AYANA_FIELD(Color)
    math::vec3 color{0.42f, 0.38f, 0.33f};
    AYANA_FIELD(Advanced, Min = 0.2, Step = 0.1, Tooltip = "How long each piece of it is: shorter follows the curve and the ground more closely")
    float step = 1.0f;
    AYANA_FIELD(Tooltip = "Fences along both sides")
    bool fences = true;
    AYANA_FIELD(Advanced, Min = 0.5, Step = 0.1, Tooltip = "How far apart the fence posts are")
    float fenceSpacing = 2.5f;
    AYANA_FIELD(Advanced, Min = 0, Step = 0.05, Tooltip = "How far from the road's edge the fences stand")
    float fenceOffset = 0.4f;
    AYANA_FIELD(Advanced, Min = 0.1, Step = 0.05)
    float fenceHeight = 1.0f;
    AYANA_FIELD(Color)
    math::vec3 fenceColor{0.45f, 0.32f, 0.2f};
    AYANA_FIELD(Asset = Model, Tooltip = "A model for each post. None: a post of the fence's color")
    std::string post;
    AYANA_FIELD(Hidden)
    u64 built = 0;
};

// Marks an object that a Scatter or a Road made: it's made again with them, and isn't ground for them.
AYANA_COMPONENT(Hidden)
struct Generated {
    u32 index = 0; // its place among what its owner made
};

// Hair (TODO 4.20, D-295): strands that grow from a cap on the object, the top of a ball of Scalp Radius about it (+Y up),
// moved on the GPU as the game runs: they hang, swing as the object moves, blow in the wind and stay off the scalp; and
// they're lit along their length. Put it on what follows the head (a Joint Follower) to give a character hair.
AYANA_COMPONENT(DisplayName = "Hair", Category = "Rendering", Icon = "user",
                Tooltip = "Grows hair from the top of the object, which swings as it moves and blows in the wind.")
struct Hair {
    bool enabled = true;
    AYANA_FIELD(Min = 1, Max = 100000, Tooltip = "How many strands")
    u32 strands = 20000;
    AYANA_FIELD(Min = 3, Max = 32, Tooltip = "Points along each strand: more bend more smoothly, and cost more")
    u32 points = 16;
    AYANA_FIELD(Min = 0.01, Step = 0.01, Tooltip = "How long the strands are")
    float length = 0.3f;
    AYANA_FIELD(Advanced, Min = 0.01, Step = 0.005, Tooltip = "The ball the strands grow from and stay out of")
    float scalpRadius = 0.12f;
    AYANA_FIELD(Advanced, Min = -1, Max = 1, Step = 0.05, Tooltip = "How far down the scalp they grow: 1 only at the top, 0 down to its middle, -1 all of it")
    float coverage = -0.2f;
    AYANA_FIELD(Min = 0, Max = 1, Step = 0.01, Tooltip = "How much a strand keeps the shape it grew in")
    float stiffness = 0.35f;
    AYANA_FIELD(Min = 0.0002, Max = 0.05, Step = 0.0005, Tooltip = "How wide a strand is at its root")
    float width = 0.003f;
    AYANA_FIELD(Color)
    math::vec3 rootColor{0.24f, 0.14f, 0.08f};
    AYANA_FIELD(Color)
    math::vec3 tipColor{0.55f, 0.36f, 0.2f};
    AYANA_FIELD(Min = 0, Max = 1, Step = 0.01, Tooltip = "How wavy the strands are")
    float curl = 0.1f;
    AYANA_FIELD(DisplayName = "Scene Lights", Tooltip = "Lamps light it too, and it's dark where something stands in the light, its own strands included if it casts shadows")
    bool lamps = false;
    AYANA_FIELD(DisplayName = "Casts Shadows", Tooltip = "It throws a shadow on the head, the shoulders and the ground")
    bool shadows = false;
    AYANA_FIELD(Advanced, Step = 0.1, Tooltip = "The wind's velocity in the world, in units a second")
    math::vec3 wind{};
    AYANA_FIELD(Advanced, Min = 0, Max = 1, Step = 0.01, Tooltip = "How much the wind comes and goes")
    float gusts = 0.3f;
    AYANA_FIELD(Advanced)
    u32 seed = 1;
    // Runtime: the step of this frame, and a number that changes when the strands start again.
    AYANA_IGNORE()
    float dt = 0.0f;
    AYANA_IGNORE()
    u32 generation = 0;
    AYANA_IGNORE()
    bool started = false;
};

// Puts the feet of an animated model on the ground there is: on steps and slopes, with the knees bending (TODO 3.8, D-263). Next to an Animator 3D.
// It looks for 3D colliders under each foot, and takes the object's own height as the ground its clips were made on.
AYANA_COMPONENT(DisplayName = "Foot Placement", Category = "Rendering", Icon = "user",
                Tooltip = "Puts a walking character's feet on steps and slopes, bending its knees. Needs an Animator 3D.")
struct FootPlacement {
    bool enabled = true;
    AYANA_FIELD(ModelJoint, Tooltip = "The joint at the left ankle. The knee and the hip are the two above it")
    std::string leftFoot;
    AYANA_FIELD(ModelJoint, Tooltip = "The joint at the right ankle")
    std::string rightFoot;
    AYANA_FIELD(Min = 0, Step = 0.01, Tooltip = "How far above or below the object a foot may go, in world units")
    float reach = 0.4f;
    AYANA_FIELD(Min = 0, Max = 1, Step = 0.05, Tooltip = "How much of it shows")
    float weight = 1.0f;
    AYANA_FIELD(Min = 0, Step = 0.5, Tooltip = "How fast feet find a new height. 0: at once")
    float speed = 14.0f;
    AYANA_FIELD(Tooltip = "Whether the feet lie flat on slopes")
    bool turnFeet = true;
    AYANA_IGNORE()
    float heights[2]{}; // of the ground under each foot, from the object's own
    AYANA_IGNORE()
    math::vec3 slopes[2]{{0, 1, 0}, {0, 1, 0}};
    AYANA_IGNORE()
    float hips = 0.0f;  // how far down they are
};

// Keeps an object at a joint of an animated model (TODO 3.6): a sword in a hand. The model is on this object's parent, or above it. The
// object's own place is then from the joint.
AYANA_COMPONENT(DisplayName = "Joint Follower", Category = "Rendering", Icon = "box",
                Tooltip = "Keeps the object at a joint of an animated model, such as a sword in a hand. Put the object under the model.")
struct JointFollower {
    bool enabled = true;
    AYANA_FIELD(ModelJoint, Tooltip = "Where it is: one of the animated model's joints")
    std::string joint;
    AYANA_FIELD(Step = 0.01, Tooltip = "How far from the joint, in its own directions")
    math::vec3 offset{};
    AYANA_FIELD(Tooltip = "Whether it turns with the joint, or keeps its own rotation: a lantern that hangs from a hand")
    bool turns = true;
    AYANA_FIELD(Step = 1, Tooltip = "Degrees around the joint's X, Y and Z")
    math::vec3 turn{};
};

// The volume group a sound plays in (M3-G step 13, D-185): a settings menu sets each group's volume.
AYANA_ENUM()
enum class SoundGroup : u8 { Effects, Music, Voice };

// Where an Audio Source is heard from (D-209): the same everywhere, or from its object, flat (2D games: depth doesn't
// count) or in all three dimensions.
AYANA_ENUM()
enum class SoundSpace : u8 { Everywhere, Position2D, Position3D };

// How a placed sound gets quieter between its near and far distances: evenly, or quickly at first like real sound.
AYANA_ENUM()
enum class SoundFalloff : u8 { Natural, Linear };

// Plays a sound asset (engine/audio). Started by the script system on Play when
// `playOnStart` is set, or from Lua with self:play_sound().
AYANA_COMPONENT(DisplayName = "Audio Source", Category = "Audio", Icon = "volume",
                Tooltip = "Plays a sound, when the game starts or when a script asks for it.")
struct AudioSource {
    bool enabled = true;
    AYANA_FIELD(Asset = Audio)
    std::string clip; // asset path, e.g. "Audio/music.wav"
    AYANA_FIELD(Tooltip = "What players who turn captions on read while it plays: what's said, or [door creaks]. A localization key works too")
    std::string caption;
    AYANA_FIELD(Min = 0, Max = 1)
    float volume = 1.0f;
    AYANA_FIELD(Advanced, Min = 0.1, Max = 4)
    float pitch = 1.0f;
    bool loop = false;
    bool playOnStart = true;
    AYANA_FIELD(Tooltip = "The volume group it plays in: scripts set each group's volume (audio.set_volume)")
    SoundGroup group = SoundGroup::Effects;
    AYANA_FIELD(Tooltip = "Everywhere: always the same. Position 2D / 3D: by where the object is from the Audio Listener, or the camera without one")
    SoundSpace space = SoundSpace::Everywhere;
    AYANA_FIELD(Advanced, Min = -1, Max = 1, Step = 0.01, Tooltip = "Everywhere: -1 is left, 1 is right")
    float pan = 0.0f;
    AYANA_FIELD(Advanced, Min = 0, Step = 0.1, Tooltip = "2D / 3D: full volume up to this distance, in world units")
    float nearDistance = 2.0f;
    AYANA_FIELD(Advanced, Min = 0, Step = 0.1, Tooltip = "2D / 3D: silent from this distance on, in world units")
    float farDistance = 20.0f;
    AYANA_FIELD(Advanced, Tooltip = "2D / 3D: how it gets quieter in between")
    SoundFalloff falloff = SoundFalloff::Natural;
    AYANA_FIELD(Advanced, Min = 0, Max = 1, Step = 0.05, Tooltip = "2D / 3D: how far to one side a sound right beside the listener goes. 1 is one ear only, 0 always the middle")
    float panStrength = 0.8f;
    AYANA_FIELD(Min = 0, Max = 1, Step = 0.05, Tooltip = "2D / 3D: how muffled it is when a collider stands between it and the listener. 0: walls don't matter")
    float wallMuffle = 0.0f;
    AYANA_FIELD(Advanced, Min = 0, Max = 1, Step = 0.05, Tooltip = "2D / 3D: how much of it the Audio Zone around the listener echoes")
    float echo = 1.0f;
    AYANA_FIELD(Hidden, Transient)
    u32 voice = 0; // runtime: playing voice id (0 = none)
    AYANA_FIELD(Hidden, Transient)
    float behind = -1.0f; // runtime: how far behind a wall, 0..1, on its way there; -1 before the first look
};

AYANA_ENUM()
enum class AudioZoneShape : u8 { Box, Ball, Rectangle2D };

// A place with a sound of its own (TODO 5.15, D-366): while the listener is in it, placed sounds echo, or are muffled as under water.
AYANA_COMPONENT(DisplayName = "Audio Zone", Category = "Audio", Icon = "volume",
                Tooltip = "Changes how sounds are heard inside it: they echo, or are muffled as under water.")
struct AudioZone {
    bool enabled = true;
    AYANA_FIELD(Tooltip = "Rectangle 2D: for 2D games, where depth doesn't count")
    AudioZoneShape shape = AudioZoneShape::Box;
    AYANA_FIELD(Min = 0, Step = 0.1, Tooltip = "Its sides, in world units at scale 1")
    math::vec3 size{10.0f, 5.0f, 10.0f};
    AYANA_FIELD(Min = 0, Step = 0.1)
    float radius = 5.0f;
    AYANA_FIELD(Min = 0, Step = 0.1, Tooltip = "How far outside it is still heard, less and less, in world units")
    float fade = 2.0f;
    AYANA_FIELD(Min = 0, Max = 1, Step = 0.05, Tooltip = "How loud the echo is. 0: none")
    float echo = 0.5f;
    AYANA_FIELD(DisplayName = "Echo Time", Min = 0.1, Max = 20, Step = 0.1, Tooltip = "Seconds until the echo is gone: 0.4 a room, 1.5 a hall, 4 a cave or a cathedral")
    float echoSeconds = 1.5f;
    AYANA_FIELD(Min = 0, Max = 1, Step = 0.05, Tooltip = "0: dull, as with carpets and curtains. 1: bright, as with tiles")
    float brightness = 0.5f;
    AYANA_FIELD(Min = 0, Max = 1, Step = 0.05, Tooltip = "How muffled every placed sound is, as under water")
    float muffle = 0.0f;
    AYANA_FIELD(Advanced, Step = 1, Tooltip = "Where zones overlap, a higher one covers the others")
    i32 priority = 0;
};

// What a Terrain is made of in the places painted with it.
AYANA_STRUCT()
struct TerrainLayer {
    AYANA_FIELD(Tooltip = "Scripts get it from terrain_layer(), for footsteps and dust")
    std::string name = "Layer";
    AYANA_FIELD(Asset = Texture, Tooltip = "A picture that repeats. None: only the color")
    std::string texture;
    AYANA_FIELD(Color)
    math::vec3 color{1, 1, 1};
    AYANA_FIELD(DisplayName = "Normal Map", Asset = Texture)
    std::string normalMap;
    AYANA_FIELD(DisplayName = "Normal Strength", Min = 0, Max = 4, Step = 0.05)
    float bump = 1.0f;
    AYANA_FIELD(Min = 0.01, Step = 0.1, Tooltip = "How large the picture is, in units")
    float size = 4.0f;
    AYANA_FIELD(Min = 0, Max = 1, Step = 0.05)
    float roughness = 0.9f;

    bool operator==(const TerrainLayer&) const = default;
};

// A landscape's ground (TODO 5.16, D-367): hills shaped with brushes, and up to eight layers painted on them. Its middle is where the object is.
AYANA_COMPONENT(DisplayName = "Terrain", Category = "Rendering", Icon = "mountain",
                Tooltip = "The ground of a landscape. Shape its hills and paint its layers with brushes in the Scene view.")
struct Terrain3D {
    bool enabled = true;
    AYANA_FIELD(DisplayName = "Ground", Asset = Terrain, Tooltip = "The file with its shape and what's painted on it")
    std::string asset;
    AYANA_FIELD(Min = 1, Step = 1, Tooltip = "Its sides, in units")
    math::vec2 size{256.0f, 256.0f};
    AYANA_FIELD(Min = 0, Step = 1, Tooltip = "How far above the object its hills can go. Changing it stretches them")
    float height = 50.0f;
    AYANA_FIELD(Min = 0, Step = 1, Tooltip = "How far below the object it can be dug. Changing it stretches it")
    float depth = 10.0f;
    AYANA_FIELD(Tooltip = "The first eight count. The brushes paint them")
    std::vector<TerrainLayer> layers{{.name = "Grass", .color = {0.36f, 0.48f, 0.2f}}, {.name = "Rock", .color = {0.45f, 0.42f, 0.39f}, .roughness = 0.8f},
                                     {.name = "Snow", .color = {0.93f, 0.95f, 0.98f}, .roughness = 0.6f}, {.name = "Sand", .color = {0.76f, 0.66f, 0.46f}}};
    AYANA_FIELD(Min = 0, Max = 1, Step = 0.05, Tooltip = "How softly layers meet. 0: along the bright parts of their pictures, such as stones in the grass")
    float blend = 0.5f;
    AYANA_FIELD(Min = 0, Max = 1, Step = 0.05, Tooltip = "Large lighter and darker patches, which hide that the pictures repeat")
    float variation = 0.12f;
    AYANA_FIELD(DisplayName = "Cave Walls", Tooltip = "The layer that caves show inside, by its name. Empty, or none of that name: the second")
    std::string caveWalls = "Rock";
    AYANA_FIELD(DisplayName = "Cast Shadows")
    bool castShadows = true;
};

AYANA_ENUM()
enum class PlantLook : u8 { Grass, Flower };

// One kind of plant of a Foliage: what it looks like, where it grows by itself, and how it moves.
AYANA_STRUCT()
struct PlantKind {
    AYANA_FIELD(Tooltip = "A name for it, to paint it with")
    std::string name = "Grass";
    AYANA_FIELD(Tooltip = "What it looks like without a Model")
    PlantLook shape = PlantLook::Grass;
    AYANA_FIELD(Asset = Model, Tooltip = "A model to grow, standing on its origin. None: Shape")
    std::string model;
    AYANA_FIELD(Color)
    math::vec3 color{0.27f, 0.42f, 0.13f};
    AYANA_FIELD(DisplayName = "Tip Color", Color, Tooltip = "Of blades towards their ends, and of flowers' heads. Models have their own")
    math::vec3 tipColor{0.56f, 0.68f, 0.27f};
    AYANA_FIELD(DisplayName = "Grows On", Tooltip = "The Terrain's layer that it grows on by itself, by its name. Empty: only where it's painted")
    std::string growsOn = "Grass";
    AYANA_FIELD(Min = 0, Max = 100, Step = 0.1, Tooltip = "How many to a square unit, where it grows best")
    float density = 3.0f;
    AYANA_FIELD(Min = 0.01, Step = 0.01, Tooltip = "How high the shapes are, in units. Models: how much larger they're made")
    float size = 0.45f;
    AYANA_FIELD(Min = 0, Max = 1, Step = 0.05, Tooltip = "How much one differs from another, in size and shade")
    float variation = 0.35f;
    AYANA_FIELD(DisplayName = "Max Slope", Min = 0, Max = 90, Step = 1, Tooltip = "Degrees: it doesn't grow where the ground is steeper")
    float maxSlope = 38.0f;
    AYANA_FIELD(Min = 0, Max = 3, Step = 0.05, Tooltip = "How much the wind moves it. 0: not at all")
    float sway = 1.0f;
    AYANA_FIELD(Min = 0, Max = 1, Step = 0.05, Tooltip = "How far it bends away from characters and moving bodies that walk through it")
    float bend = 1.0f;
    AYANA_FIELD(Min = 1, Step = 1, Tooltip = "How far from the camera it's drawn. It gets thinner from two thirds of the way")
    float distance = 60.0f;
    AYANA_FIELD(DisplayName = "Lean With Ground", Tooltip = "It stands as the ground does, rather than upright, as trees do")
    bool leans = false;
    AYANA_FIELD(DisplayName = "Cast Shadows", Tooltip = "In the sun. It costs more")
    bool castShadows = false;

    bool operator==(const PlantKind&) const = default;
};

// Plants on the object's Terrain (TODO 5.17, D-368): a hundred thousand and more, that grow on its layers and where they're painted, sway in the wind, and bend away
// from what walks through. They're only to look at: nothing collides with them.
AYANA_COMPONENT(DisplayName = "Foliage", Category = "Rendering", Icon = "layers",
                Tooltip = "Grass and plants on the object's Terrain, that sway in the wind. Nothing collides with them.")
struct Foliage {
    bool enabled = true;
    AYANA_FIELD(Tooltip = "The first four count")
    std::vector<PlantKind> kinds{PlantKind{}};
    AYANA_FIELD(Step = 0.1, Tooltip = "The wind's velocity in the world, in units a second")
    math::vec3 wind{3.0f, 0.0f, 1.0f};
    AYANA_FIELD(Min = 0, Max = 1, Step = 0.01, Tooltip = "How much the wind comes and goes")
    float gusts = 0.5f;
    AYANA_FIELD(Advanced, Tooltip = "Another one puts each plant somewhere else")
    u32 seed = 1;
};

// Placed Audio Sources are heard from this object, such as the player, instead of from the camera (D-209). The first
// enabled one counts.
AYANA_COMPONENT(DisplayName = "Audio Listener", Category = "Audio", Icon = "volume",
                Tooltip = "Where placed sounds are heard from, such as the player. Without one, that's the camera.")
struct AudioListener {
    bool enabled = true;
};

// Plays a timeline (TODO 5.14, D-365): a cutscene or a scripted moment, as the Timeline panel laid it out.
AYANA_COMPONENT(DisplayName = "Timeline", Category = "Scene", Icon = "film",
                Tooltip = "Plays a cutscene or a scripted moment made in the Timeline panel.")
struct TimelinePlayer {
    bool enabled = true;
    AYANA_FIELD(Asset = Timeline, Tooltip = "What it plays: cameras, movement, animations, sounds and events. Edit it in the Timeline panel")
    std::string timeline;
    AYANA_FIELD(Tooltip = "Plays when the game starts, or when the object appears. Off: a script plays it (play_timeline)")
    bool playOnStart = true;
    AYANA_FIELD(Tooltip = "Whether it starts again at its end")
    bool loop = false;
    AYANA_FIELD(Min = 0, Step = 0.05, Tooltip = "How fast it plays: 1 as made, 0 stopped")
    float speed = 1.0f;
    // Runtime: whether it's playing, whether it ever has, whether its first moment is still to be shown, and the seconds into it.
    AYANA_IGNORE()
    bool playing = false;
    AYANA_IGNORE()
    bool begun = false;
    AYANA_IGNORE()
    bool fresh = false;
    AYANA_IGNORE()
    float time = 0.0f;
    AYANA_IGNORE()
    std::vector<u32> voices; // the sounds it has begun, to stop with it
};

AYANA_ENUM()
enum class ScriptValueType : u8 { Number, Bool, String, Vector };

// A script property value: the script declares it with a default in its
// `properties = { ... }` table; the Inspector stores per-entity overrides here.
AYANA_STRUCT()
struct ScriptProperty {
    std::string name;
    ScriptValueType type = ScriptValueType::Number;
    double number = 0.0;
    bool flag = false;
    std::string text;
    math::vec3 vector{};

    bool operator==(const ScriptProperty&) const = default;
};

AYANA_ENUM()
enum class ScriptLanguage : u8 { Lua, CSharp, Cpp };

// One script on an object: an entry of its Scripts list (D-095).
AYANA_STRUCT(NoScript)
struct ScriptEntry {
    // Permanent: prefab overrides follow an entry by it, wherever the entry moves. Unique within its list.
    Guid id;
    ScriptLanguage language = ScriptLanguage::Lua;
    AYANA_FIELD(DisplayName = "Script", Asset = Script)
    std::string path;      // Lua: the script asset, e.g. "Scripts/player.lua"
    std::string className; // C# and C++: the behaviour class
    bool enabled = true;
    // Values that differ from the script's defaults.
    std::vector<ScriptProperty> properties;

    const ScriptProperty* findProperty(std::string_view propertyName) const {
        for (const ScriptProperty& p : properties)
            if (p.name == propertyName) return &p;
        return nullptr;
    }
};

// The scripts on an object, in the order they run (D-095). Hidden: the Inspector draws one card per script
// rather than a component. Scripts get their own API for it in polish step 2.6.
AYANA_COMPONENT(Hidden, NoScript, DisplayName = "Scripts", Category = "Scripting", Icon = "file-code")
struct Scripts {
    std::vector<ScriptEntry> entries;
};

// The three script components that Scripts replaced (D-095). They only appear in files saved before it:
// loading turns them into entries of the list (convertLegacyScripts).
AYANA_COMPONENT(Hidden, NoScript, DisplayName = "Lua Script", Category = "Scripting", Icon = "file-code")
struct LuaScript {
    AYANA_FIELD(DisplayName = "Script", Asset = Script)
    std::string path; // asset path, e.g. "Scripts/player.lua"
    bool enabled = true;
    // Values that differ from the script's defaults (edited in the Inspector, D-035).
    AYANA_FIELD(Hidden)
    std::vector<ScriptProperty> properties;

    const ScriptProperty* findProperty(std::string_view propertyName) const {
        for (const ScriptProperty& p : properties)
            if (p.name == propertyName) return &p;
        return nullptr;
    }
};

AYANA_COMPONENT(Hidden, NoScript, DisplayName = "C# Script", Category = "Scripting", Icon = "file-code")
struct CSharpScript {
    AYANA_FIELD(DisplayName = "Class", Tooltip = "A class deriving from Ayana.Behaviour", Hidden) // the Inspector shows a picker
    std::string className;
    bool enabled = true;
    // Values that differ from the class's defaults (edited in the Inspector, like Lua script properties).
    AYANA_FIELD(Hidden)
    std::vector<ScriptProperty> properties;

    const ScriptProperty* findProperty(std::string_view propertyName) const {
        for (const ScriptProperty& p : properties)
            if (p.name == propertyName) return &p;
        return nullptr;
    }
};

AYANA_COMPONENT(Hidden, NoScript, DisplayName = "C++ Script", Category = "Scripting", Icon = "file-code")
struct NativeScript {
    AYANA_FIELD(DisplayName = "Class", Tooltip = "A class registered with AYANA_BEHAVIOUR", Hidden) // a picker
    std::string className;
    bool enabled = true;
    // Values that differ from the class's defaults (edited in the Inspector, like Lua and C# script properties).
    AYANA_FIELD(Hidden)
    std::vector<ScriptProperty> properties;
};

// What becomes of a player's objects when they leave the game.
AYANA_ENUM()
enum class OwnerLeft : u8 {
    Remove,
    Keep, // they're the host's then
};

// An object that everyone in a multiplayer game sees (D-399): the host's copy is the true one, and the others follow it.
AYANA_COMPONENT(DisplayName = "Network Object", Category = "Multiplayer", Icon = "users",
                Tooltip = "Shares the object in a multiplayer game: the host decides, and every player sees where it is and what it's like.")
struct NetworkObject {
    AYANA_FIELD(DisplayName = "Share Movement", Tooltip = "Its position, rotation and scale. Off for what never moves")
    bool movement = true;
    AYANA_FIELD(DisplayName = "Also Share", Tooltip = "Components, or fields of them, as in SpriteRenderer or SpriteRenderer.color. What scripts set with net.set is always shared")
    std::vector<std::string> shared;
    AYANA_FIELD(DisplayName = "When Its Player Leaves")
    OwnerLeft ownerLeft = OwnerLeft::Remove;
    AYANA_FIELD(ReadOnly, Transient, Tooltip = "The player whose it is while the game runs: 1 is the host")
    i32 owner = 1;
    AYANA_FIELD(Hidden, Transient)
    std::vector<ScriptProperty> values; // net.set
};

// Spins the entity around `axis` (placeholder for scripting).
AYANA_COMPONENT(Category = "Scripting",
                Tooltip = "Turns the object around an axis, without a script.")
struct Rotator {
    bool enabled = true;
    math::vec3 axis{0.0f, 1.0f, 0.0f};
    AYANA_FIELD(DisplayName = "Speed (°/s)", Step = 0.5)
    float degreesPerSecond = 30.0f;
};

// Registers the scene's reflected types (and render's and physics' ones its
// components use) with reflect::registry(). Called by Scene; safe to repeat.
void registerReflection();

} // namespace ayana::scene
