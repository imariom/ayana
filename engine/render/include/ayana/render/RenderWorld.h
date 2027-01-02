#pragma once

#include "ayana/assets/Planting.h"
#include "ayana/assets/Project.h"
#include "ayana/math/Math.h"
#include "ayana/reflect/Annotations.h"
#include "ayana/render/PlantShapes.h"
#include "ayana/render/Sprite.h"

namespace ayana::render {
struct GpuMesh;
struct MeshData;
struct GpuMaterial;
struct GpuSky;
struct ClothMesh;
}

#include <algorithm>
#include <optional>
#include <array>
#include <cmath>
#include <memory>
#include <span>
#include <vector>

namespace ayana::render {

AYANA_ENUM()
enum class MeshId : u32 { None = 0, Cube = 1, Sphere = 2, Quad = 3, Rock = 4, Plane = 5, Cylinder = 6, Capsule = 7, Cone = 8 }; // Rock: 1.3 million triangles, as virtualized geometry (D-289)

AYANA_STRUCT()
struct Material {
    AYANA_FIELD(Color)
    math::vec3 baseColor{0.8f, 0.8f, 0.8f};
    AYANA_FIELD(Min = 0, Max = 1)
    float metallic = 0.0f;
    AYANA_FIELD(Min = 0, Max = 1)
    float roughness = 0.5f;
};

// An animation as pictures of it need it (D-465): how the joints are at some moments of it, one after the other, and the box around all of them.
struct ClipMoments {
    u64 id = 0; // no other's
    u32 count = 0, joints = 0;
    bool loop = true;
    std::vector<math::mat4> places; // `joints` for each
    math::vec3 boxMin{}, boxMax{};
    u32 at(float phase) const { // the nearest one. `phase`: how often it has gone round
        if (count < 2) return 0;
        if (!loop) return static_cast<u32>(std::lround(math::clamp(phase, 0.0f, 1.0f) * static_cast<float>(count - 1)));
        return static_cast<u32>(std::lround((phase - std::floor(phase)) * static_cast<float>(count))) % count;
    }
};

struct DrawItem {
    MeshId mesh = MeshId::None;
    const GpuMesh* gpuMesh = nullptr; // an uploaded mesh (e.g. from ModelCache); overrides `mesh`
    math::mat4 model;
    Material material;
    const GpuMaterial* gpuMaterial = nullptr; // a material asset (from MaterialCache); overrides `material`
    math::vec3 tint{1, 1, 1};                 // multiplies a gpuMaterial's color
    bool castsShadow = true;
    // A mesh that's posed (TODO 3.6): its joints in RenderWorld::joints, from this one on; -1: it stands as it was made. The box is around
    // it as posed, in its own space.
    i32 firstJoint = -1;
    u32 jointCount = 0;
    math::vec3 boxMin{}, boxMax{};
    u64 id = 0; // the same from frame to frame, and no other's: how it moved is known by it. 0: as if it stood still
    bool decals = true; // whether decals show on it (D-360); on one that's posed, only its own:
    u32 firstDecal = 0, decalCount = 0; // in RenderWorld::ownDecals (D-460), kMostOwnDecals at most
    // A lit sprite (TODO 4.1, D-280): a Quad with this texture's part `uvRect` (u0, v0, u1, v1; v down), cut out where
    // it's see-through and seen from both sides, with its normal map. The renderer gives it a material; `tint` is its
    // color. With `faceCamera` it's turned upright toward the camera that draws it, about its own up axis.
    rhi::TextureHandle sprite, spriteNormal;
    math::vec4 uvRect{0, 0, 1, 1};
    math::vec4 normalRegion{0, 0, 1, 1}; // as SpriteDraw's
    bool pixelated = true;
    bool faceCamera = false;
    math::vec2 foam{}; // water's (D-443): how much, and how far from a shore; its uv are ClothDraw::foamAt
    bool thin = false; // a sheet, a cloth (D-292): global illumination doesn't take it for a solid block
    // A mesh made while the game runs (a broken object's piece, D-293), uploaded the first time it's seen and kept by
    // `shapeKey` while it's drawn; it must stay as it is while it has that key. Used when there's no gpuMesh.
    const MeshData* shape = nullptr;
    u64 shapeKey = 0;
    u32 shapeRevision = 0; // another one: it changed, and is uploaded again (a terrain being shaped, D-367)
    // A gpuMesh whose shape is changed (morph targets, D-454), for an item with an `id`: by how much of each of the model's shapes, in
    // RenderWorld::shapes from `firstShape` on.
    std::shared_ptr<const MeshMorph> morph;
    u32 firstShape = 0, shapeCount = 0;
    std::shared_ptr<const std::vector<MaterialSetting>> values; // this object's own, for its material's shader (D-354)
    std::shared_ptr<const ClipMoments> moments; // a posed one that only plays a clip: what its pictures are of, and which of them shows it now
    u32 moment = 0;
    u32 parts = 0; // on the first of a model's, how many it has, one after the other: far away, one picture may stand for all of them (D-464). 0: none does
};

// A 3D particle emitter (TODO 4.12, D-287): the GPU keeps its particles by `id`, emits `spawn` new ones from slot `head` of
// its ring each frame it's simulated, moves them all by `dt`, and draws them. Colors are linear.
struct ParticleDraw3D {
    u64 id = 0;
    u32 generation = 0; // changed: its particles start afresh
    math::mat4 model;   // where they're emitted from, and which way
    u32 maxParticles = 1, spawn = 0, head = 0;
    u64 emitted = 0; // how many came before: each particle's own random numbers
    float dt = 0.0f;
    u32 seed = 1;
    u32 shape = 1; // 0 point, 1 sphere, 2 box
    math::vec3 spawnSize{0.5f, 0.5f, 0.5f};
    math::vec2 lifetime{1, 2}, speed{1, 3};
    math::vec3 direction{0, 1, 0};
    float spread = 30.0f; // degrees
    math::vec3 gravity{0, -2, 0};
    float drag = 0.0f;
    math::vec4 startColor{1, 1, 1, 1}, endColor{1, 1, 1, 0};
    float startSize = 0.08f, endSize = 0.02f;
    SpriteBlend blend = SpriteBlend::Additive;
    bool lit = false, collide = false;
    bool lamps = false;  // with lit: by lamps too, and dark where others stand in the light (D-456)
    float shadow = 0.0f; // how dark a shadow it throws
    float brightness = 1.0f, bounce = 0.3f;
    rhi::TextureHandle texture; // none: a soft round dot
};

struct DirectionalLight {
    math::vec3 direction{-0.4f, -1.0f, -0.3f}; // direction light travels
    math::vec3 color{1.0f, 0.96f, 0.9f};
    float intensity = 3.0f;
    bool shadows = false;
    u32 cascades = 3;              // 1 to 4: more are sharper near the camera, and each draws the scene once more
    float shadowDistance = 60.0f;  // from the camera; further off there are none
    float shadowStrength = 1.0f;   // how much of the sun's light they take
    float inFog = 1.0f;            // how strong it is in the fog (D-359)
};

// What's around a 3D scene (D-255): the sky, and the fog in front of it. Colors are linear.
struct Environment {
    math::vec3 skyTop{0.07f, 0.16f, 0.38f};
    math::vec3 skyHorizon{0.38f, 0.46f, 0.56f};
    math::vec3 skyGround{0.11f, 0.115f, 0.125f};
    float clouds = 0.0f; // how much of the sky they cover, 0 to 1
    math::vec3 cloudColor{1.0f, 1.0f, 1.0f};
    float cloudSpeed = 1.0f;
    math::vec3 fogColor{0.6f, 0.66f, 0.72f};
    float fogDensity = 0.0f;   // how much thicker each unit further away makes it; 0: none
    float fogStart = 0.0f;     // units from the camera that stay clear
    float fogFloor = 0.0f;     // the height where it has that density
    float fogFalloff = 0.0f;   // how fast it thins above that (and thickens below), per unit of height; 0: the same everywhere
    float sunGlow = 0.0f;      // how much of the sun's color it takes when looking towards the sun
    float sunShafts = 0.0f;    // rays from the sun between what stands before it
    // Light in the fog (D-359): how strong the sun and the lamps are in it, 0 for none, and how far from the camera.
    float fogLight = 0.0f, fogLightRange = 60.0f;
    float fogPatches = 0.0f, fogPatchSize = 6.0f; // how uneven it is there, 0 to 1, and how large its patches are
    math::vec3 fogDrift{0.4f, 0.0f, 0.1f};        // where to, in units a second
    bool fogOnEffects = false; // particles, hair and unlit sprites fade into it too (D-448)
    // A picture of all that's around (D-259), in place of the colors and clouds above, and of skyAmbient and groundAmbient.
    const GpuSky* picture = nullptr;
    float pictureTurn = 0.0f;     // radians, to the left
    float pictureStrength = 1.0f; // how bright it looks
    float pictureLight = 1.0f;    // and how much it lights
};

// What's done to the finished picture of a 3D view (D-270). As it is here, nothing.
AYANA_ENUM()
enum class ToneCurve : u8 {
    Auto,   // Filmic in 3D, None in 2D
    Filmic, // bright light rolls off as on film; colors shift a little
    Soft,   // colors as they are, and only the brightest bend to white: for painted and drawn art
    None,   // brighter than white is cut off
};

struct PostProcess {
    float exposure = 0.0f;  // stops
    bool autoExposure = false;
    float autoRange = 2.0f; // stops
    float autoSpeed = 1.5f; // 0: at once
    float contrast = 1.0f, saturation = 1.0f;
    float temperature = 0.0f, tint = 0.0f;
    math::vec3 filter{1, 1, 1}; // linear
    float occlusion = 0.0f;       // ambient occlusion's strength (D-271); 0: none
    float occlusionRadius = 0.6f; // world units
    float reflections = 0.0f;     // how much smooth surfaces mirror of what's on the screen (D-358); 0: none
    float tracedReflections = 0.0f; // and of the whole scene, by rays (D-385); where the device has none, of the screen in their place
    bool temporal = false;        // smooth edges from several frames, in place of RenderWorld::antiAlias
    // Upscaling (D-363): how large a 3D view is drawn, 0.5 to 1 of its width and height, before it's brought to full size from several frames.
    // Below 1 that smooths its edges too, whatever `temporal` is. And how much it's sharpened then, 0 to 1.
    float scale = 1.0f, sharpness = 0.5f;
    // Above 0: as small as it takes for the GPU to draw this many frames a second, from `scale` down to `smallest` (D-459). In 3D views only.
    float frameRate = 0.0f, smallest = 0.5f;
    bool upscales() const { return scale < 0.995f || frameRate > 0.0f; } // one way at every size, so that a change isn't seen
    bool smooths() const { return temporal || upscales(); }
    // Depth of field (TODO 4.1, D-281): sharp within focusRange around focusDistance (world units from the camera), more
    // blurred further from it, up to `blur` times a hundredth of the picture's height. 0: none.
    float blur = 0.0f, focusDistance = 10.0f, focusRange = 4.0f;
    float motionBlur = 0.0f; // D-450; 1: the shutter is open for 1/48 of a second. 0: none
    // The finish (TODO 5.2, D-353), in 2D views too, as is the color above.
    ToneCurve curve = ToneCurve::Auto;
    rhi::TextureHandle look;       // a lookup table: a strip of squares, `lookSize` of them, each as many pixels wide and high
    math::vec2 lookAt{};           // where it is in the texture, which it may share: 0 to 1
    u32 lookSize = 0;              // 0: none
    float lookAmount = 1.0f;
    float vignette = 0.0f, vignetteSoftness = 0.6f;
    math::vec3 vignetteColor{};    // linear
    float grain = 0.0f, fringes = 0.0f;
    // Looks that are fading into it or out of it (D-449): each amount is a share of the whole picture, with lookAmount at most 1 together.
    struct FadingLook {
        rhi::TextureHandle texture;
        math::vec2 at{};
        u32 size = 0; // 0: none
        float amount = 0.0f;
    };
    static constexpr usize kMostFadingLooks = 3;
    std::array<FadingLook, kMostFadingLooks> fading{};
    bool grades() const {
        return curve != ToneCurve::Auto || (lookSize > 1 && lookAmount > 0.0f) || std::ranges::any_of(fading, [](const FadingLook& f) { return f.size > 1 && f.amount > 0.0f; }) || vignette > 0.0f || grain > 0.0f || fringes > 0.0f || exposure != 0.0f || autoExposure || contrast != 1.0f || saturation != 1.0f || temperature != 0.0f || tint != 0.0f || filter != math::vec3{1, 1, 1};
    }
};

// A light in a 3D scene that shines from a point, in every direction or in a cone (TODO 2.4).
struct LocalLight {
    math::vec3 position{};
    float range = 8.0f;        // nothing reaches further
    math::vec3 color{1, 1, 1}; // linear, times the intensity: how bright it is one unit away
    math::vec3 direction{0, 0, -1}; // of the cone's middle
    float cosOuter = -2.0f;    // of the angle from the middle where the cone ends; -2: no cone
    float cosInner = -1.0f;    // and where it begins to fade
    bool shadows = false;      // when there's a shadow map left for it (LocalShadows)
    float shadowStrength = 1.0f;
    float shadowStart = 0.1f;  // what's nearer casts none: the lamp itself
    u64 id = 0;                // the same from frame to frame, so it keeps its maps; 0: its place in the list
    float inFog = 1.0f;        // how strong it is in the fog (D-359)
};

// A picture put onto the surfaces inside a box (TODO 5.9, D-360), along its -Z: seen from +Z, its +Y is up.
struct DecalDraw {
    math::mat4 box; // from the unit cube around zero to the world
    rhi::TextureHandle picture, normal; // of a material; null: a plain color, no bumps
    math::vec3 color{1, 1, 1};          // linear
    float opacity = 1.0f;
    float metallic = 0.0f, roughness = 0.5f, normalStrength = 1.0f;
    float cover = 1.0f;           // how much of the surface's own metal and roughness these replace
    math::vec3 glow{};            // light it gives off
    float minCosine = 0.17f;      // of the angle between its way and a surface's: not on steeper ones
    float fadeDistance = 0.0f;    // from the camera; 0: seen at any
    i32 order = 0;                // over those with less
    math::vec3 at{};              // one of a character's own (RenderWorld::ownDecals): where it is now, to fade by
};

inline constexpr u32 kMostOwnDecals = 32; // that one character has (D-460)

// A cloth (TODO 4.17, D-292): a grid of `columns` x `rows` points in the world, row by row from the top, drawn as a
// sheet seen from both sides. The renderer works out its normals.
struct ClothDraw {
    u64 id = 0; // the same from frame to frame
    u32 columns = 2, rows = 2;
    std::vector<math::vec3> points;
    Material material;
    bool castsShadow = true;
    float opacity = 1.0f; // below 1: see-through (water, D-294)
    // Water's foam (D-443): how much, how far from a shore, and for each point what was left there and how near something is that stands in it (0 to 1).
    float foam = 0.0f, foamWidth = 0.5f;
    std::vector<math::vec2> foamAt;
    // When it isn't a sheet (D-462): what it's made of. `points` are then the mesh's, and it has a material for each of the mesh's looks.
    std::shared_ptr<const ClothMesh> mesh;
    std::vector<const GpuMaterial*> looks; // null, or none: `material`. They're seen from both sides, whatever they say
};

// Fluid particles (TODO 4.19, D-294): kept on the GPU by `id`, moved there; `emit` start this frame at the spout.
// Something solid that a fluid meets (D-444): a box, or a capsule along its own Y (a ball is one without a length).
struct FluidSolid {
    static constexpr usize kMost = 64;
    u64 id = 0;
    math::vec4 toLocal[3]{}; // the world to its own space, without a scale: each row's axis, and in w how far along it the world's middle is
    math::vec3 half{};       // a box: half its size; a capsule: y, half the line its ends are around
    float radius = 0.0f;     // a capsule's; 0: a box
};

struct FluidDraw {
    u64 id = 0;
    u32 generation = 0; // changed: it starts again, empty
    math::vec3 low{}, high{}; // the basin's inside, in the world (open at the top: high.y only bounds the grid)
    float rim = 0.0f;         // the height of the basin's top
    math::vec3 spout{}, velocity{};
    float spoutRadius = 0.08f;
    u32 maxParticles = 0, active = 0, emit = 0;
    float radius = 0.03f;
    float dt = 0.0f;
    math::vec3 color{0.2f, 0.45f, 0.65f};
    std::vector<FluidSolid> solids; // what it meets, kMost at most
};

// A simulated pixel world (TODO 4.23, D-298): its cells' colors, kept on the GPU by `id` as one texture, and the chunks
// (kChunk x kChunk cells) whose pixels changed since the renderer last took them, by a count each. Drawn as a sprite.
struct PixelWorldDraw {
    static constexpr u32 kChunk = 64;
    u64 id = 0;
    u32 generation = 0; // changed: a new texture
    u32 width = 0, height = 0;
    const u32* pixels = nullptr; // RGBA8, row by row from the top; valid until the scene changes
    const u32* chunkCounts = nullptr; // a count for each chunk, row by row from the bottom
    math::vec2 center{}, size{};
    i64 order = 0;
};

// 2D global illumination (TODO 4.22, D-297): emissive sprites light what's around them, and the walls (the shadow
// casters) give back their color times the direct light on them, once.
struct GlobalLight2D {
    bool enabled = false;
    float intensity = 1.0f; // of the light it adds
    float bounce = 0.6f;    // how much of the light on them the walls give back
};

// Hair (TODO 4.20, D-295): kept on the GPU by `id`, moved there each frame by `dt`. Sizes in the scalp's own space,
// which `model` puts in the world; colors linear.
struct HairDraw {
    u64 id = 0;
    u32 generation = 0; // changed: the strands start again, as they grew
    math::mat4 model;
    u32 strands = 1, points = 16;
    float length = 0.3f, scalpRadius = 0.12f, reach = -0.2f, stiffness = 0.35f, width = 0.003f, curl = 0.1f;
    math::vec3 rootColor{0.05f, 0.02f, 0.01f}, tipColor{0.25f, 0.1f, 0.03f};
    math::vec3 wind{};
    float gusts = 0.3f;
    u32 seed = 1;
    float dt = 0.0f;
    bool lamps = false, shadows = false; // lit by lamps and dark in shadows; throws its own (D-456)
};

// A landscape's plants (TODO 5.17, D-368). `model`: the ground's. Colors linear.
struct FoliageDraw {
    struct Part {
        const GpuMesh* mesh = nullptr;
        const GpuMaterial* look = nullptr; // or
        Material material;
    };
    struct Kind {
        PlantShape shape = PlantShape::Grass;
        std::vector<Part> parts; // of its model, in place of the shape
        math::vec3 color{1, 1, 1}, tip{1, 1, 1};
        float variation = 0.15f, sway = 1.0f, bend = 1.0f, distance = 60.0f;
        bool shadows = false;
        bool leans = false;      // stands as the ground does
    };
    u64 id = 0;
    u64 revision = 0; // of `plants`
    std::shared_ptr<const std::vector<assets::Plant>> plants;
    math::mat4 model;
    math::vec3 boxMin{}, boxMax{}; // the ground's, up to its tallest plant that casts a shadow
    std::vector<Kind> kinds;
    math::vec3 wind{};
    float gusts = 0.5f;
};

// The weather (TODO 5.18, D-369), for a 3D view: what falls, and what it does to surfaces under the open sky. All 0 to 1.
inline constexpr math::vec3 kWeatherBox{28.0f, 18.0f, 28.0f}; // around the camera: what falls there is drawn. weather.slang has it too
struct WeatherDraw {
    float wet = 0.0f, white = 0.0f, rain = 0.0f, snow = 0.0f, stars = 0.0f;
    math::vec3 rainWay{0, -13, 0}, snowWay{0, -1.4f, 0};  // units a second
    math::vec3 rainCome{}, snowCome{};                    // how far it has fallen, around the box
    // Tracks in the snow (D-445): the ground around `tracksMiddle` (x, z), 32 points a unit, each at its place in the world around the picture's sides. A pixel's
    // lower half is how high the lowest thing was that went over it, in 1/1024 units around every 64; its upper half when, 1 to 65535 (0: nothing), 256 to a filling.
    PixelWorldDraw tracks;
    math::vec2 tracksMiddle{};
    float trackDepth = 0.0f, trackTime = 0.0f; // units; what time it is now
    bool any() const { return wet > 0.0f || white > 0.0f || rain > 0.0f || snow > 0.0f; }
};

// The weather of a 2D view (TODO 9.3 c, D-447). In front of the sprites up to `order`; what lies on the ground, up to `groundOrder`.
struct Weather2DDraw {
    float wet = 0.0f, white = 0.0f, rain = 0.0f, snow = 0.0f;
    float size = 1.0f;                       // of drops, flakes and snow on the ground
    bool above = false;                      // seen from above rather than from the side
    math::vec2 rainCome{}, snowCome{};       // how far it has fallen, around kWeatherBox
    float rainLean = 0.0f, snowLean = 0.0f;  // as it falls, a drop keeps x + lean * y
    // How high the highest thing is in each column of the view: x along the rain's way, y along the snow's, z straight up and only of what stands still.
    std::vector<math::vec4> heights;
    math::vec3 from{}, columnsPerUnit{};     // each one's first column (x + lean * y), and how many there are in a unit
    i64 order = 0, groundOrder = 0;
    bool falls() const { return rain > 0.0f || snow > 0.0f; }
    bool lies() const { return !above && !heights.empty() && (wet > 0.0f || white > 0.0f); }
};

// A reflection probe (TODO 5.7, D-358): what's around its middle, for the smooth surfaces in its box to mirror.
struct ReflectionProbeDraw {
    u64 id = 0;                 // the same from frame to frame
    math::vec3 center{};
    math::vec3 half{5, 2.5f, 5}; // the box
    math::quat rotation;
    float blend = 1.0f;         // world units from its sides over which it fades
    float strength = 1.0f;
    bool always = false;        // taken again and again, for what moves
};

// Real-time global illumination (TODO 4.15, D-290): probes in a box, `spacing` apart, that light what's in it.
struct GlobalLight {
    bool enabled = false;
    math::vec3 center{}, size{16.0f, 8.0f, 16.0f};
    float spacing = 1.0f;
    float intensity = 1.0f;
};

// A line in a 3D view, as wide on the screen however far away (debug drawing, TODO 2.11). Not lit.
struct LineDraw {
    math::vec3 a, b;
    math::vec4 color{1, 1, 1, 1}; // linear, straight alpha
    float width = 2.0f;           // pixels
    bool onTop = false;           // shows through what's in front of it
};

// A 2D point light (D-088). Position and radius in world units.
struct Light2DDraw {
    math::vec2 center{};
    float radius = 4.0f;
    float falloff = 2.0f;           // 1 = broad, higher = tighter around the center
    math::vec3 color{1, 1, 1};      // linear, already multiplied by the intensity
    i32 shadowRow = -1;             // its row in RenderWorld::shadowMap2D; -1 = no shadows (D-141)
    float softness = 0.4f;          // 0 = sharp; the edge widens with distance
    float shadowStrength = 1.0f;    // 1 = black
    float height = 1.0f;            // how far in front of the sprites it stands: what normal maps are lit from (D-278)
    // A cone, a pattern and beams (D-356).
    float direction = 0.0f;         // the way a cone points, radians from +x
    float halfAngle = math::kPi;    // of it, radians; pi: it shines all around
    float edge = 0.0f;              // 0..1: how much of the cone's angle its edge takes
    rhi::TextureHandle pattern;     // what it shines through; none: nothing
    math::vec4 patternRect{0, 0, 1, 1};
    float beam = 0.0f;              // how much of it shows in the air
    i64 beamOrder = 0;              // over the sprites up to this order
};

// Haze between the sprites (D-356): a color over all that's behind it.
struct Haze2DDraw {
    math::vec4 color{};      // linear; a = how much it covers
    float bottom = 0.0f;     // where it starts to thin, world y
    float thins = 0.0f;      // over how much height; 0: it doesn't
    float patches = 0.0f;    // 0..1
    float patchSize = 4.0f;  // world units
    math::vec2 drift{};      // how fast they move, units a second
    math::vec2 moved{};      // and how far they're off by now, for a layer with parallax
    float lit = 1.0f;        // how much of the 2D light it takes
    i64 order = 0;           // over the sprites up to this order
};

// A 1D shadow map row (D-141): for each of kShadowDirections directions around a light, starting at angle 0 (the
// +x axis) and going counterclockwise, the distance as a fraction of the light's radius past which that
// direction is in shadow. 1 means nothing is in the way.
inline constexpr u32 kShadowDirections = 720;

// A 2D water surface (D-143): its rectangle in the world reflects what's above its top edge, mirrored.
struct Water2DDraw {
    math::vec4 rect{};                 // min x, min y, max x, max y (world); the top edge is rect.w
    float band = 1.0f;                 // world units above the edge that it shows: its depth, or less with fade
    math::vec4 tint{1, 1, 1, 1};       // linear rgb; a = opacity
    float strength = 0.6f;             // the reflection's opacity at the edge
    float fade = 0.0f;                 // opacity lost per world unit of depth (0: none)
    float rippleAmplitude = 0.0f;      // world units
    float rippleWavelength = 0.5f;     // world units
    float rippleSpeed = 1.0f;          // waves per second
    i64 order = 0;                     // drawn after sprites with order <= this, before the rest
    i64 reflectFromOrder = -1000;      // only sprites with this order or higher are reflected
    bool ellipse = false;              // the oval inside `rect` (a round pond)
};

// The ripple's sideways shift (world units) at `depth` below the edge at `time` seconds, as water2d.slang does.
inline float waterRipple(const Water2DDraw& w, float depth, float time) {
    if (w.rippleAmplitude == 0.0f || w.rippleWavelength <= 0.0f) return 0.0f;
    constexpr float kTau = 6.28318531f;
    return w.rippleAmplitude * std::sin(kTau * (depth / w.rippleWavelength - w.rippleSpeed * time));
}

// A game UI quad (D-102), in screen pixels with the origin at the top-left. Drawn after everything else, over
// the final image, in the order given.
struct UiQuad {
    rhi::TextureHandle texture;
    math::vec4 rect{};             // x, y, width, height
    math::vec4 uv{0, 0, 1, 1};     // u0, v0, u1, v1 (v down)
    math::vec4 color{1, 1, 1, 1};  // linear, straight alpha
    math::vec4 clip{0, 0, -1, -1}; // a scissor rectangle; width < 0: none
    SpriteFilter filter = SpriteFilter::Linear;
    float rotation = 0.0f; // radians around its middle, clockwise as seen (9.1, D-440)
    u8 edges = 0;          // which of its edges end a shape, for smooth ones when it's turned: 1 left, 2 top, 4 right, 8 bottom
    math::vec4 turnedClip{0, 0, -1, -1};       // a second clip that's turned; width < 0: none
    math::vec4 clipTurn{1.0f, 0.0f, 0.0f, 0.0f}; // its cosine and sine, then its move: from the clip's own place to the screen
};

// How a 3D view shows its meshes (D-336): the editor's Scene view can leave the light out, or show only the triangles' edges.
enum class Shading : u8 { Lit, Unlit, Wireframe };

// Everything the renderer needs for one view, produced by the scene each
// frame. The renderer never sees scene/entity types (render sits below scene).
// What an editor's view draws a line around (D-471).
struct OutlineDraw {
    // Asked for before the world is filled; clear() keeps these.
    std::vector<u64> objects; // ecs::Entity::bits, in order
    math::vec4 color{1.0f, 0.63f, 0.2f, 1.0f}; // sRGB, as it's shown
    float width = 2.0f; // in pixels
    // What they are in the world, as the scene fills it in.
    struct Range {
        u32 first = 0, count = 0;
    };
    std::vector<Range> draws, sprites;
    std::vector<u64> cloths; // ClothDraw::id
};

struct RenderWorld {
    std::vector<DrawItem> draws;
    std::vector<SpriteDraw> sprites; // 2D sprites (also drawn as world-space quads in 3D)
    std::vector<std::shared_ptr<const SpriteChunk>> chunks; // what SpriteDraw::chunk points into
    std::vector<ParticleDraw3D> particles3D;                // 3D only (D-287)
    std::vector<math::mat4> joints; // what DrawItem::firstJoint points into
    std::vector<float> shapes;      // and DrawItem::firstShape
    DirectionalLight sun;
    std::vector<LineDraw> lines;    // 3D only
    std::vector<LocalLight> lights; // point and spot lights, 3D only
    // 2D lighting: every sprite's color is multiplied by ambient2D plus the lights at that pixel,
    // unless the sprite is emissive. White ambient and no lights draw exactly as without lighting.
    std::vector<Light2DDraw> lights2D;
    std::vector<float> shadowMap2D; // kShadowDirections floats per row (Light2DDraw::shadowRow)
    std::vector<Water2DDraw> water2D;
    std::vector<Haze2DDraw> haze2D;
    std::vector<UiQuad> ui; // over everything, unlit
    std::span<const assets::SortingLayer> sortingLayers; // the project's, set before it's filled; clear() keeps it (D-214)
    math::vec3 ambient2D{1.0f, 1.0f, 1.0f}; // linear
    bool lighting2D = true;                 // off: full brightness, no bloom (the Scene view's toggle)
    float bloomStrength = 0.0f;             // 2D: a halo around what's brighter than white; 0 = off
    float bloomSpread = 0.7f;               // 0..1: how far the halo reaches
    float bloomStrength3D = 0.0f;           // the same for the 3D view, whose camera has its own
    float bloomSpread3D = 0.7f;
    // Whether a sprite in the world has a normal map: the 2D light is then worked out at full size (D-278).
    bool normalMaps2D() const {
        for (const SpriteDraw& s : sprites)
            if (s.normalMap) return true;
        return false;
    }
    bool lit2D() const {
        return lighting2D && (!lights2D.empty() || ambient2D.x != 1.0f || ambient2D.y != 1.0f || ambient2D.z != 1.0f);
    }
    Environment environment; // 3D only
    PostProcess post;        // 3D only
    math::vec3 skyAmbient{0.22f, 0.28f, 0.38f};
    math::vec3 groundAmbient{0.10f, 0.09f, 0.08f};
    GlobalLight globalLight; // 3D only
    std::vector<DecalDraw> decals;
    std::vector<DecalDraw> ownDecals; // characters' (D-460), those of one together: `box` is where its vertices are before its joints move them
    std::vector<ReflectionProbeDraw> reflectionProbes; // D-358
    bool reflectionsLive = false; // all of them again and again: the editor, where anything may change
    std::vector<ClothDraw> cloths; // 3D only (and Water 3D's surfaces)
    std::vector<FluidDraw> fluids; // 3D only
    std::vector<HairDraw> hair;    // 3D only
    std::vector<FoliageDraw> foliage; // 3D only
    std::vector<math::vec4> pushers;  // what plants bend away from: where it is, and w how wide
    WeatherDraw weather;              // 3D only
    Weather2DDraw weather2D;
    GlobalLight2D globalLight2D;
    std::vector<PixelWorldDraw> pixelWorlds; // 2D (D-298)
    std::vector<math::vec2> occluders2D; // 2D: the shadow casters, as fans of triangles (three corners each), for it
    float detailPixels = 0.5f; // 3D: models use a simpler version when it's off by no more than this on the screen; 0: never (D-267)
    float farPictures = 0.0f;  // 3D: models that are this many pixels wide and high or less are drawn as pictures of them (D-464); 0: never
    bool occlusion = true;     // 3D: meshes that are all behind others are left out, where it's worth looking (D-269)
    Shading shading = Shading::Lit; // 3D; set with shadeAs
    math::vec3 wireColor{0.5f, 0.5f, 0.5f}; // linear
    OutlineDraw outline;    // the editor's selection
    bool antiAlias = false; // 3D: smooth edges, with 4 samples a pixel
    bool drawGrid = true;
    bool drawSky = true;
    math::vec3 clearColor{0.1f, 0.1f, 0.12f}; // linear; visible when drawSky is false (and in 2D)
    math::vec4 gridColor2D{0.55f, 0.62f, 0.75f, 0.55f}; // 2D grid lines (rgb, opacity)
    float gridCell2D = 1.0f;                            // 2D grid cell size in world units
    float pixelGrid2D = 0.0f; // how strongly lines between the camera's art pixels show too: 0 = not, 1 = fully
    float time = 0.0f;
    // What the finished picture's linear colors are multiplied by, its UI too: three rows (D-382). None: they stay.
    std::optional<std::array<math::vec3, 3>> colorFilter;

    // After the scene filled it: without what only makes sense in the light.
    void shadeAs(Shading how) {
        shading = how;
        if (how == Shading::Lit) return;
        sun.shadows = false;
        lights.clear();
        globalLight.enabled = false;
        environment.fogDensity = 0.0f;
        environment.sunShafts = 0.0f;
        bloomStrength3D = 0.0f;
        post = {};
        if (how == Shading::Wireframe) drawSky = occlusion = false; // nothing is behind anything else
    }

    void clear() {
        shading = Shading::Lit;
        draws.clear();
        cloths.clear();
        outline.draws.clear();
        outline.sprites.clear();
        outline.cloths.clear();
        fluids.clear();
        hair.clear();
        foliage.clear();
        pushers.clear();
        weather = {};
        weather2D = {};
        occluders2D.clear();
        pixelWorlds.clear();
        joints.clear();
        shapes.clear();
        lights.clear();
        lines.clear();
        sprites.clear();
        chunks.clear();
        particles3D.clear();
        lights2D.clear();
        reflectionProbes.clear();
        decals.clear();
        ownDecals.clear();
        haze2D.clear();
        shadowMap2D.clear();
        water2D.clear();
        ui.clear();
        colorFilter.reset();
        ambient2D = {1.0f, 1.0f, 1.0f};
        bloomStrength = 0.0f;
        bloomSpread = 0.7f;
        bloomStrength3D = 0.0f;
        bloomSpread3D = 0.7f;
    }
};

} // namespace ayana::render
