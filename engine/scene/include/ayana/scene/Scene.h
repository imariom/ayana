#pragma once

#include "ayana/core/Guid.h"
#include "ayana/ecs/World.h"
#include "ayana/math/Math.h"
#include "ayana/render/Camera.h"
#include "ayana/render/Camera2D.h"
#include "ayana/render/MaterialCache.h"
#include "ayana/render/ModelCache.h"
#include "ayana/render/RenderWorld.h"
#include "ayana/render/TextureCache.h"
#include "ayana/scene/Components.h"
#include "ayana/scene/Tilemap.h"

#include <string>
#include <vector>

// A scene: a tree of entities stored in an ecs::World (D-033).
//
// Every entity has EntityInfo (name, tag, active), Hierarchy (parent and
// ordered children) and Transform; everything else is an optional component
// in its own ECS pool (Components.h). The Scene keeps the hierarchy
// consistent, so change parents only through setParent().

namespace ayana::scene {

// A handle into the scene's World. It stays valid across copies of the Scene
// (undo snapshots, Play mode); use guid() to refer to an entity in files.
using EntityId = ecs::Entity;
inline constexpr EntityId kNoEntity = ecs::kNullEntity;

enum class EntityKind : u8 { Empty, Folder, Camera, Light, Mesh, Sprite, Tilemap, Particles, Ui };

struct ParticleOrigin;
struct ParallaxView;

struct FarCell; // FarCells.h

class Scene {
public:
    explicit Scene(std::string name = "Untitled");

    const std::string& name() const { return m_name; }
    void setName(std::string name) { m_name = std::move(name); }

    // ---- Entities ----

    EntityId create(std::string name, EntityId parent = kNoEntity);
    // With a known Guid (loading). Returns kNoEntity if the Guid is null or already used.
    EntityId create(std::string name, EntityId parent, const Guid& guid);
    bool exists(EntityId id) const { return m_world.alive(id); }
    usize size() const { return m_world.size(); }
    Guid guid(EntityId id) const { return m_world.guid(id); }
    EntityId find(const Guid& guid) const { return m_world.find(guid); }

    // Removes the entity and all its descendants.
    void destroy(EntityId id);

    // ---- Components ----

    template <ecs::Component T>
    T* get(EntityId id) {
        return m_world.tryGet<T>(id);
    }
    template <ecs::Component T>
    const T* get(EntityId id) const {
        return m_world.tryGet<T>(id);
    }
    template <ecs::Component T>
    bool has(EntityId id) const {
        return m_world.has<T>(id);
    }
    // Adds the component, or replaces the existing one.
    template <ecs::Component T>
    T& set(EntityId id, T value = {}) {
        if (T* existing = m_world.tryGet<T>(id)) {
            *existing = std::move(value);
            return *existing;
        }
        return m_world.add<T>(id, std::move(value));
    }
    template <ecs::Component T>
    bool remove(EntityId id) {
        return m_world.remove<T>(id);
    }

    // The three components every entity has. The entity must exist.
    EntityInfo& info(EntityId id) { return m_world.get<EntityInfo>(id); }
    const EntityInfo& info(EntityId id) const { return m_world.get<EntityInfo>(id); }
    Transform& transform(EntityId id) { return m_world.get<Transform>(id); }
    const Transform& transform(EntityId id) const { return m_world.get<Transform>(id); }
    const std::string& name(EntityId id) const { return info(id).name; }
    EntityKind kind(EntityId id) const;

    // The underlying World, for systems that iterate components (views).
    ecs::World& world() { return m_world; }
    const ecs::World& world() const { return m_world; }

    // ---- Hierarchy ----

    EntityId parent(EntityId id) const;
    // Children in display order; kNoEntity -> the root entities.
    const std::vector<EntityId>& children(EntityId parent) const;
    const std::vector<EntityId>& roots() const { return m_roots; }
    // Every entity in display order: depth-first, parents before children.
    std::vector<EntityId> all() const;
    // True when `id` is `ancestor` or below it.
    bool isDescendantOf(EntityId id, EntityId ancestor) const;
    // Moves `id` under `parent` (kNoEntity = root), placed just before the
    // sibling `before` (kNoEntity = last). Keeps the world transform when
    // `keepWorld` is set. Returns false (no change) if it would create a cycle.
    bool setParent(EntityId id, EntityId parent, EntityId before = kNoEntity, bool keepWorld = true);
    // A copy of the entity and its descendants as a new Scene with one root
    // (clipboard, spawn templates). The copies get new Guids.
    Scene subtree(EntityId id) const;
    // Adds copies of `tree`'s root entities (and their children) under `parent`,
    // placed before `before`. Returns the first new root.
    // `keepGuids`: the copies have the originals' Guids, where those aren't taken (a scene that is loaded: D-401).
    EntityId instantiate(const Scene& tree, EntityId parent, EntityId before = kNoEntity, bool keepGuids = false);
    // Copies the entity with its children next to it, named "Name (1)" etc.
    EntityId duplicate(EntityId id);
    // A name not used by any sibling under `parent`: "Cube", "Cube (1)", ...
    std::string uniqueName(const std::string& base, EntityId parent) const;

    // ---- Transforms ----

    // Kept from one call to the next (TODO 3.13, D-257). Transforms are written through references, at any time, so each call
    // still looks whether this one or one above it has changed: that's quick, multiplying matrices isn't.
    math::mat4 worldMatrix(EntityId id) const;
    // How many matrices have been worked out so far (tests).
    u64 worldMatricesMade() const { return m_matrices.made; }
    // Sets the entity's world position (xy) and z-rotation, keeping its world z and its tilt (the rotation around x
    // and y), by solving for the local transform under its parents.
    void setWorldPose2D(EntityId id, math::vec2 position, float angle);
    // The z-rotation that setWorldPose2D sets, in radians: the roll of worldRotation.
    float worldAngle2D(EntityId id) const;
    // The rotation in world space: the parents' rotations and its own, without their scales.
    math::quat worldRotation(EntityId id) const;
    void setWorldRotation(EntityId id, math::quat rotation);
    bool isActiveInHierarchy(EntityId id) const;

    // ---- Runtime ----

    // Advances sprite animation clocks and particles, and with `simulate` the behaviours
    // (Rotator). The editor passes simulate = false outside Play mode, so
    // editing never changes the scene on its own (and undo sees only edits).
    // `particles` false holds every emitter where it is (the editor's paused preview).
    void update(float dt, bool simulate = true, bool particles = true);

    // Particle Emitter 2D (D-088): emit now, where the emitter is; drop every live particle (Play starts
    // from nothing, so it looks the same each time).
    void emitParticles(EntityId id, i32 count);
    void resetParticles();
    // Starts one emitter again from nothing: its burst, duration and prewarm (D-138).
    void restartParticles(EntityId id);
    // One-shot emitters (Loop off) whose last particle went during a simulated update, and whose When Done is
    // Disable or Destroy. The script system takes them and acts on them, so scripts and physics let go first.
    std::vector<EntityId> takeFinishedEffects();

    // Fills `out` with draw items, sprites and the main light. Sprite textures
    // are resolved through `textures` (sprites are skipped without it).
    // Models are resolved through `models` (skipped without it), and material assets through `materials`.
    // With `tileView` (a world rectangle: min x, min y, max x, max y), tiles are emitted only inside it, plus a
    // tile of margin (D-140): a view of a large map costs what it shows.
    // With `parallax` (the game camera), Parallax 2D moves and repeats what it's on (D-219); repeating needs `tileView`.
    void buildRenderWorld(render::RenderWorld& out, render::TextureCache* textures = nullptr,
                          render::ModelCache* models = nullptr, const math::vec4* tileView = nullptr,
                          const ParallaxView* parallax = nullptr, render::MaterialCache* materials = nullptr) const;

    // What scripts do to the game camera during Play (M3-G step 11, D-183); not saved. `main` picks the camera
    // (camera.set_main; none: the first enabled one); `offset` (world units, the shake) and `zoom` apply to it.
    struct CameraEffects {
        EntityId main = kNoEntity;
        math::vec2 offset{};
        float zoom = 1.0f;
        // A timeline's shot (D-365), before `main`: the view of `to`, or on the way there from `from`. kNoEntity is the game's own camera.
        // These two needn't be enabled, so a shot's camera can be off and never be the game's.
        struct Shot {
            EntityId from = kNoEntity, to = kNoEntity;
            float part = 1.0f;
            bool on = false;
        } shot;
    };
    // Cells of a large world that are seen but not loaded (D-467). Only while a game runs; not saved.
    std::vector<std::shared_ptr<const FarCell>>& farCells() { return m_farCells; }
    CameraEffects& cameraEffects() { return m_cameraEffects; }
    const CameraEffects& cameraEffects() const { return m_cameraEffects; }
    // The game camera: cameraEffects().main when it's an enabled camera in an active object, else the first
    // enabled one (either mode). kNoEntity if there's none.
    EntityId mainCamera() const;
    bool hasCamera() const { return mainCamera() != kNoEntity; }

    // Copies the main 3D camera's place, turn and lens into `camera` (with the camera effects).
    bool applyMainCamera(render::Camera& camera) const;
    void camera3D(EntityId id, render::Camera& camera) const; // one object's, whichever is the main one
    // Where placed sounds are heard from: the first enabled Audio Listener in an active object, else the game camera
    // (D-209). kNoEntity with neither.
    EntityId audioListener() const;
    // The main 2D camera as a render camera for a viewport of `viewportHeightPoints` (zoom = height / viewHeight),
    // with the camera effects. False if there is none.
    bool mainCamera2D(render::Camera2D& out, float viewportHeightPoints) const;
    // The same for one object's camera; false when it has none in 2D mode.
    bool camera2D(EntityId id, render::Camera2D& out, float viewportHeightPoints) const;
    // --- Split screen (TODO 9.6, D-452) ---

    // A camera's part of the screen: x, y, width and height, from 0 to 1 and from the top left.
    struct ScreenPart {
        EntityId camera = kNoEntity;
        math::vec4 area{0.0f, 0.0f, 1.0f, 1.0f};
        // A fixed resolution (D-458): its picture is the largest that fits in the middle of the area. 0: all of the area.
        math::vec2 resolution{};
        bool wholeSteps = true; // no pixel is wider than another
        bool drawSmall = false;
        math::vec4 pixels(math::vec2 screen) const; // whole ones, so that parts meet
        math::vec2 drawnSize(math::vec2 screen) const; // the picture's own pixels: fewer than on the screen with drawSmall
    };
    // The parts, in the order they're drawn. Empty when one camera has all of the screen, as most often, and while a timeline shows a camera of its own; one with a fixed resolution always is there.
    std::vector<ScreenPart> screenParts() const;
    // Where a camera is on the screen: all of it, unless the screen is split and it has a part.
    ScreenPart screenPartOf(EntityId camera) const;
    // What's at a point of the screen, 0 to 1: the topmost part there. The game camera's with none.
    ScreenPart screenPartAt(math::vec2 point) const;

    // True when the scene's game camera is 2D (the player and Game view render in 2D).
    bool hasCamera2D() const;

    // The M0 demo scene: camera, sun, spinning cube.
    static Scene makeDefault();

private:
    void updateWater(float dt); // Water 3D's waves (D-294)
    void fluidSolids(EntityId id, render::FluidDraw& out) const; // what a Fluid meets (D-444)
    // How deep what has a Collider 3D is in the water at each of its n x n points, and which of them it stands on: it comes out of the water there (D-443).
    void foamAlong(EntityId id, const Water3D& w, u32 n, std::vector<math::vec2>& out) const;
    void waterSolids(EntityId id, const Water3D& w, u32 n, std::vector<float>& sunk, std::vector<u8>& stands) const;
    bool isFlat(EntityId id) const; // turned around z only, with its parents
    ParticleOrigin particleOrigin(EntityId id) const;
    std::vector<EntityId>& siblingsOf(EntityId parent);
    void unlink(EntityId id);
    void link(EntityId id, EntityId parent, EntityId before);
    // `remap`: point references between the copied objects at the copies (D-194); instantiate does it once for all
    // the roots it copies.
    EntityId copyTree(const Scene& src, EntityId srcId, EntityId parent, EntityId before, bool remap = true, bool keepGuids = false);
    void pointReferencesAtCopies(const Scene& src, const std::vector<std::pair<EntityId, EntityId>>& roots);
    EntityId copyTreeRec(const Scene& src, EntityId srcId, EntityId parent, EntityId before,
                         std::vector<std::pair<Guid, EntityId>>& made, bool keepGuids);

    std::string m_name;
    ecs::World m_world;
    std::vector<EntityId> m_roots; // root entities in display order
    // all()'s order, kept until the hierarchy changes (polish 6.5: rebuilt by many callers every frame, it was a
    // third of the frame with 50,000 sprites). The count catches entities destroyed through world().
    mutable std::vector<EntityId> m_allOrder;
    mutable bool m_allValid = false;
    // The last world matrix of each object, by its handle's index. A copied scene starts without any.
    struct WorldMatrices {
        struct Entry {
            Transform local;     // what `world` was made of:
            u64 above = 0;       // the parent's `version`; 0: no parent
            u64 version = 0;     // of `world`: another one each time it changes; 0: never made
            u64 seen = 0;        // the pass that has checked it already
            math::mat4 world;
        };
        std::vector<Entry> entries;
        u64 made = 0;
        u64 pass = 0, passes = 0; // pass: while nothing can change, one look at each object is enough; 0: not now

        WorldMatrices() = default;
        WorldMatrices(const WorldMatrices&) {}
        WorldMatrices& operator=(const WorldMatrices&) {
            entries.clear(); // versions go on, so nothing made from the old ones passes for the new
            return *this;
        }
        WorldMatrices(WorldMatrices&&) noexcept = default;
        WorldMatrices& operator=(WorldMatrices&&) noexcept = default;
    };
    const WorldMatrices::Entry& matrixOf(EntityId id) const;
    mutable WorldMatrices m_matrices;
    std::vector<EntityId> m_finishedEffects;
    CameraEffects m_cameraEffects;
    std::vector<std::shared_ptr<const FarCell>> m_farCells;
};

} // namespace ayana::scene
