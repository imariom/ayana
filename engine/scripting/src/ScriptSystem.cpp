#include "ayana/scripting/ScriptSystem.h"

#include "ayana/scene/FarCells.h"
#include "ayana/scene/Behavior.h"
#include "ayana/scene/Senses.h"
#include "ayana/scene/Procedural.h"
#include "ayana/scene/SceneFile.h"

#include "ayana/scene/Navigation.h"
#include "ayana/scene/Physics3D.h"
#include "ayana/scene/PhysicsSystem2D.h"

#include "ayana/scripting/Api.h"
#include "ayana/scripting/Analytics.h"
#include "ayana/scripting/SaveData.h"
#include "LuaGlue.h"
#include "Online.h"
#include <ayana/generated/reflect_scripting.h>

#include "ayana/audio/AudioEngine.h"
#include "ayana/audio/Placement.h"
#include "ayana/scene/Sound.h"
#include "ayana/core/LoadTime.h"
#include "ayana/core/Log.h"
#include "ayana/core/Profile.h"
#include "ayana/scene/CameraFollow.h"
#include "ayana/platform/InputActions.h"
#include "ayana/platform/InputState.h"
#include "ayana/reflect/Registry.h"
#include "ayana/scene/Accessibility.h"
#include "ayana/scene/Localization.h"
#include "ayana/scene/Prefab.h"
#include "ayana/scene/ScriptList.h"

#include <Luau/Common.h>
#include <lua.h>
#include <luacode.h>
#include <lualib.h>

#include <algorithm>
#include <cstdio>
#include <future>
#include <chrono>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <format>
#include <initializer_list>
#include <optional>
#include <random>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

// Luau's fix for its garbage collector's pacing, off by default in the pinned version: when the heap had shrunk since
// the last cycle, an unsigned subtraction wrapped and the next collection was planned from a huge number. A Luau update
// that has made it permanent no longer has the flag, and this line can go.
LUAU_DYNAMIC_FASTFLAG(LuauGcHeapShrinkFix)

namespace ayana::scripting {

using scene::EntityId;
using scene::kNoEntity;

namespace {

constexpr const char* kEntityMeta = "Entity";
constexpr const char* kComponentMeta = "Component";
constexpr double kCallBudgetSeconds = 1.0;
// Without what the engine reads for a script meanwhile: a model on a slow disk isn't an endless loop.
double budgetClock() { return lua_clock() - LoadTime::seconds(); }

using Backend = ScriptSystem::Backend;

// One script that exists in the running game: an entry of an object's Scripts list.
struct Instance {
    u64 handle = 0;
    EntityId entity = kNoEntity;
    Guid id; // the entry
    scene::ScriptLanguage language = scene::ScriptLanguage::Lua;
    std::string source;         // the Lua file, or the C# / C++ class
    Backend* backend = nullptr; // null for Lua
    usize order = 0;            // where it runs: its place as of the last sync
    bool created = false;       // false: the backend couldn't make it
    bool on = false;            // enabled on an active object: on_enable ran (D-094)
    bool removed = false;       // taken off its list by a script: destroyed at the end of the phase
    bool leaving = false;       // being destroyed
    bool gone = false;          // destroyed: dropped from the list at the next chance
    // Lua
    lua_State* thread = nullptr;
    int threadRef = LUA_NOREF;
    bool loaded = false;
    bool started = false;
    bool wasOn = false;  // at some point: only then is there an on_destroy
    bool failed = false; // paused after an error until the file changes
    bool outOfMemory = false; // it hit the memory limit: its thread goes at the end of the phase
    bool isLua() const { return language == scene::ScriptLanguage::Lua; }
};

struct EntityRef {
    EntityId id;
};

// The Lua heap, shared by every script (D-098). The limit applies only while script code runs: refused there,
// an allocation is a script error; refused anywhere else, it would take the process down.
struct LuaHeap {
    usize used = 0;
    usize limit = ScriptSystem::kLuaMemoryLimit;
    bool enforce = false;
    // After a script hits the limit, until its memory is freed: room for the other scripts to go on.
    bool freeing = false;

    usize allowed() const { return freeing ? limit + limit / 16 : limit; }

    static void* allocate(void* userData, void* block, size_t oldSize, size_t newSize) {
        LuaHeap& heap = *static_cast<LuaHeap*>(userData);
        if (newSize == 0) {
            std::free(block);
            heap.used -= oldSize;
            return nullptr;
        }
        if (heap.enforce && newSize > oldSize && heap.used - oldSize + newSize > heap.allowed()) return nullptr;
        void* out = std::realloc(block, newSize);
        if (out) heap.used = heap.used - oldSize + newSize;
        return out;
    }

    // For the engine's own Lua allocations inside a script's call (a spawn that makes a thread, ...).
    struct Unlimited {
        LuaHeap& heap;
        bool saved;
        explicit Unlimited(LuaHeap& h) : heap(h), saved(h.enforce) { heap.enforce = false; }
        ~Unlimited() { heap.enforce = saved; }
        Unlimited(const Unlimited&) = delete;
        Unlimited& operator=(const Unlimited&) = delete;
    };
};

} // namespace

struct ScriptSystem::Impl final : api::Host, OnlineGame {
    LuaHeap heap;
    bool lastCallOutOfMemory = false;
    u64 sceneWrites = 0;
    bool collectMemory = false; // a call ran out: free what can be freed at the end of the phase
    lua_State* L = nullptr;
    api::Context ctx; // what the script API acts on (Api.h)
    SaveData saveData; // save.* (M3-G step 8): in memory until setSaveFolder
    Analytics analytics; // D-383
    std::vector<Backend*> backends; // C# (D-057), C++ modules (D-060)
    Backend* backendFor(scene::ScriptLanguage language) const {
        for (Backend* b : backends)
            if (b->language() == language) return b;
        return nullptr;
    }
    u64 nextHandle = 1;
    // While a reload runs: the errors it raises (ScriptSystem::reload's result) and the file they belong to.
    std::vector<Diagnostic>* collect = nullptr;
    std::string collectPath;
    scene::Scene* scene = nullptr;
    scene::SimulationSystem* simulation = nullptr; // every physics there is
    scene::PhysicsSystem2D* physics = nullptr;     // the 2D one: velocities, for walking objects
    const platform::InputState* input = nullptr;
    SourceLoader loader;
    audio::AudioEngine* audio = nullptr;
    std::vector<std::unique_ptr<Instance>> instances; // every language's, in running order
    std::vector<EntityId> pendingDestroy;
    std::vector<scene::UiEvent> uiEvents; // delivered at the start of the next update
    std::vector<std::string> uiWarned;    // "object.method" with no script to take it, said once
    lua_State* console = nullptr;
    int consoleRef = LUA_NOREF;
    double deadline = 0.0; // budgetClock() limit for the running call (0 = none)
    std::function<void()> restartHandler;
    bool restartRequested = false;
    std::function<void()> quitHandler;
    bool quitRequested = false;
    int updates = 0;             // since init: how long this run has played
    bool restartRefused = false; // a restart loop: no more restarts this run

    // --- api::Host ---------------------------------------------------------------------
    // --- Multiplayer (D-401) ------------------------------------------------------
    std::string sharedScene;   // the host's, on its way in
    bool makingShared = false; // the host's object, not a script's idea
    std::optional<Guid> sharedGuid;

    EntityId makeShared(const std::string& prefab, const Guid& guid) override {
        makingShared = true;
        sharedGuid = guid;
        const EntityId e = instantiate(prefab, std::nullopt, std::nullopt, kNoEntity);
        makingShared = false;
        sharedGuid.reset();
        if (ctx.failed()) log::error("{}", ctx.takeError());
        return e;
    }
    void removeShared(EntityId e) override {
        pendingDestroy.push_back(e);
        flushDestroyed();
    }
    void sharedMoved(EntityId e) override {
        if (simulation) simulation->syncTransform(*scene, e);
    }
    bool loadShared(const std::string& path, std::string& error) override {
        sharedScene = path;
        if (loadScene(path, false)) return true;
        sharedScene.clear();
        error = ctx.takeError();
        return false;
    }
    void tellScripts(const std::string& event, const api::CallbackValue& value) override {
        emit(event, value);
        if (ctx.failed()) log::error("{}", ctx.takeError());
    }
    api::Context& onlineContext() override { return ctx; }
    // Someone who joined can't make or remove what everyone has: that's the host's.
    bool joined() const { return ctx.online && ctx.online->session.state() == net::State::Joined; }

    // While a player's object runs, input is that player's.
    struct InputOf {
        Impl& m;
        const platform::InputState* input;
        platform::InputActions* actions;
        bool enabled;
        InputOf(Impl& impl, EntityId e, bool fixed) : m(impl), input(impl.ctx.input), actions(impl.ctx.actions), enabled(impl.ctx.inputEnabled) {
            if (PlayerInput* theirs = m.ctx.online ? m.ctx.online->inputFor(e, fixed) : nullptr) {
                m.ctx.input = &theirs->state;
                m.ctx.actions = &theirs->actions;
                m.ctx.inputEnabled = true;
                m.ctx.pointerWorld = theirs->pointer;
            }
        }
        ~InputOf() {
            m.ctx.input = input;
            m.ctx.actions = actions;
            m.ctx.inputEnabled = enabled;
            m.ctx.pointerWorld.reset();
        }
        InputOf(const InputOf&) = delete;
        InputOf& operator=(const InputOf&) = delete;
    };

    EntityId spawn(EntityId templ, std::optional<math::vec3> position) override { return spawnCopy(templ, position); }
    void destroy(EntityId e) override {
        if (joined() && ctx.online->shared.shares(e)) return; // the host will, if it's so
        if (std::find(pendingDestroy.begin(), pendingDestroy.end(), e) == pendingDestroy.end()) pendingDestroy.push_back(e);
    }
    void playSound(EntityId e) override { playSource(e); }
    void stopSound(EntityId e) override { stopSource(e); }
    void restart() override { restartRequested = true; }
    void quit() override { quitRequested = true; }

    // --- Scenes (M3-G step 6, D-178) ------------------------------------------------------
    SceneLoader sceneLoader;
    scene::AssetPreloader* preloader = nullptr;
    scene::TerrainLibrary terrains;
    scene::Grounds grounds;
    std::string mainScene;                         // scene.current()
    std::function<void()> sceneChangedHandler;
    ScriptSystem::RumbleHandler rumbleHandler;
    platform::InputActions actions; // input.action_* (M3-G step 10)
    scene::DebugDraw debug;          // draw.* (M3-G step 14)
    scene::AnimatorSystem2D animators; // Animator 2D (M3-G step 18)
    scene::SenseSystem senses;           // who notices whom (D-410)
    scene::BehaviorSystem behaviors;     // what characters do by themselves (D-411)
    scene::NavigationSystem navigation;  // walks on Navigation Meshes (TODO 3.9)
    scene::AnimatorSystem3D animators3D; // Animator 3D (TODO 3.6)
    scene::TimelineSystem timelines;     // Timeline (TODO 5.14)
    std::string languageAtStart;       // text.set_language is undone at shutdown (the editor's Stop, D-191)

    // An animator reached a clip's event: on_animation_event on the object's started scripts that are on.
    void animationEvents(const std::vector<scene::AnimatorSystem2D::Event>& events) {
        for (const auto& ev : events) {
            for (Instance* inst : existing()) {
                if (inst->entity != ev.entity || !usable(inst) || !inst->on) continue;
                if (!inst->isLua()) inst->backend->animationEvent(inst->handle, ev.name); // it checks its own start
                else if (inst->started)
                    call(*inst, "on_animation_event", 1, [&ev](lua_State* T) {
                        lua_pushlstring(T, ev.name.data(), ev.name.size());
                    });
            }
            flushDestroyed();
        }
    }
    struct SceneRequest {
        enum class Kind : u8 { Load, Additive, Unload } kind;
        std::string path;
        scene::Scene scene; // Load / Additive: read when the script asked
    };
    std::vector<SceneRequest> sceneRequests;       // done after the update, in order
    std::unordered_map<u64, std::string> addedBy;  // a root object scene.load_additive made -> its scene
    std::unordered_set<u64> keptRoots;             // keep_on_load

    // World streaming (TODO 4.13, D-288): each cell by its scene's path. One that's in came from a request like
    // scene.load_additive's; one that went keeps how its objects were, for when it comes back.
    const assets::AssetDatabase* assets = nullptr;
    struct Cell {
        enum class State : u8 { Out, Reading, In, Missing } state = State::Out;
        std::future<std::optional<scene::Scene>> reading; // on a worker thread
        std::optional<scene::Scene> kept;
    };
    std::unordered_map<std::string, Cell> cells;
    StreamingStats streaming;
    // What's seen of the cells that aren't in, up to Far Distance (D-467), by their scene's path too.
    struct FarRead {
        std::future<std::optional<scene::FarCell>> reading;
        std::shared_ptr<const scene::FarCell> seen; // null: not read yet, or it can't be
    };
    std::unordered_map<std::string, FarRead> farCells;
    struct FarPlan { // of a World Streamer: which cells there are, and which are near enough, the nearest first
        struct Place {
            i32 x, z;
            std::string path;
            float away;
        };
        std::string folder;
        std::vector<Place> there, wanted;
        math::vec3 from{};
        float reach = -1.0f, size = 0.0f;
    };
    std::unordered_map<u64, FarPlan> farPlans;
    static constexpr usize kFarReads = 4; // at once, so that those to be loaded don't wait for them

    void showFarCells(EntityId id, const scene::WorldStreamer& w, math::vec3 c, float load) {
        const std::string prefix = w.folder + "/cell_";
        FarPlan& plan = farPlans[id.bits()];
        if (plan.reach < 0.0f || plan.folder != w.folder) {
            plan = {.folder = w.folder, .there = {}, .wanted = {}};
            for (const assets::AssetInfo* a : assets->all()) {
                i32 x = 0, z = 0;
                if (a->path.starts_with(prefix) && a->path.ends_with(".scene") && std::sscanf(a->path.c_str() + prefix.size(), "%d_%d", &x, &z) == 2) plan.there.push_back({x, z, a->path, 0.0f});
            }
        }
        if (plan.reach != w.farDistance || plan.size != w.cellSize || math::length(c - plan.from) > w.cellSize * 0.25f) {
            plan.reach = w.farDistance;
            plan.size = w.cellSize;
            plan.from = c;
            plan.wanted.clear();
            for (FarPlan::Place& p : plan.there) {
                p.away = math::length(math::vec2{(static_cast<float>(p.x) + 0.5f) * w.cellSize - c.x, (static_cast<float>(p.z) + 0.5f) * w.cellSize - c.z});
                if (p.away <= w.farDistance) plan.wanted.push_back(p);
                else if (p.away > w.farDistance + w.cellSize * 2.0f)
                    if (const auto it = farCells.find(p.path); it != farCells.end() && !it->second.reading.valid()) farCells.erase(it);
            }
            std::ranges::sort(plan.wanted, {}, &FarPlan::Place::away);
        }
        auto reads = static_cast<usize>(std::ranges::count_if(farCells, [](const auto& f) { return f.second.reading.valid(); }));
        for (const FarPlan::Place& p : plan.wanted) {
            const auto cell = cells.find(p.path);
            auto far = farCells.find(p.path);
            if (far != farCells.end() && far->second.reading.valid() && far->second.reading.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
                if (std::optional<scene::FarCell> read = far->second.reading.get()) far->second.seen = std::make_shared<const scene::FarCell>(std::move(*read));
            if (cell != cells.end() && cell->second.state == Cell::State::In) {
                if (far != farCells.end() && !far->second.reading.valid()) farCells.erase(far);
                continue;
            }
            if (far == farCells.end()) {
                if (p.away <= load || reads >= kFarReads) continue; // it's about to come in itself
                far = farCells.emplace(p.path, FarRead{}).first;
                ++reads;
                if (cell != cells.end() && cell->second.kept) { // as it was left
                    far->second.seen = std::make_shared<const scene::FarCell>(scene::farCellOf(*cell->second.kept));
                } else {
                    far->second.reading = std::async(std::launch::async, [db = assets, file = assets->absolutePath(p.path)]() -> std::optional<scene::FarCell> {
                        std::string error;
                        const std::optional<scene::Scene> read = scene::loadSceneFile(file, &error, db);
                        return read ? std::optional(scene::farCellOf(*read)) : std::nullopt;
                    });
                }
            }
            if (far->second.seen) scene->farCells().push_back(far->second.seen);
        }
    }

    bool streamWorlds() { // whether a cell came in or went
        if (!assets) return false;
        bool merged = false; // one cell into the scene a frame, so no frame does much
        bool changed = false;
        scene->farCells().clear();
        scene->world().view<scene::WorldStreamer>().each([&](EntityId id, scene::WorldStreamer& w) {
            if (!w.enabled || !(w.cellSize > 0.0f) || !scene->isActiveInHierarchy(id)) return;
            // What it streams around: the object named, else the main camera, else itself.
            EntityId around = kNoEntity;
            if (!w.around.empty())
                for (const EntityId e : scene->all())
                    if (scene->name(e) == w.around) around = e;
            if (around == kNoEntity) around = scene->mainCamera();
            if (around == kNoEntity) around = id;
            const math::vec3 c = scene->worldMatrix(around).cols[3].xyz();
            const float load = std::max(w.loadDistance, 0.0f), unload = std::max(w.unloadDistance, load);
            const auto away = [&](i32 x, i32 z) {
                const float mx = (static_cast<float>(x) + 0.5f) * w.cellSize - c.x, mz = (static_cast<float>(z) + 0.5f) * w.cellSize - c.z;
                return std::sqrt(mx * mx + mz * mz);
            };
            const std::string prefix = w.folder + "/cell_";
            const auto cellPath = [&](i32 x, i32 z) { return std::format("{}{}_{}.scene", prefix, x, z); };
            // The cells in reach come in.
            const i32 x0 = static_cast<i32>(std::floor((c.x - load) / w.cellSize)), x1 = static_cast<i32>(std::floor((c.x + load) / w.cellSize));
            const i32 z0 = static_cast<i32>(std::floor((c.z - load) / w.cellSize)), z1 = static_cast<i32>(std::floor((c.z + load) / w.cellSize));
            for (i32 z = z0; z <= z1; ++z)
                for (i32 x = x0; x <= x1; ++x) {
                    if (away(x, z) > load) continue;
                    const std::string path = cellPath(x, z);
                    Cell& cell = cells[path];
                    if (cell.state == Cell::State::Out && !cell.kept) {
                        if (!assets->find(path)) {
                            cell.state = Cell::State::Missing;
                            continue;
                        }
                        cell.state = Cell::State::Reading;
                        cell.reading = std::async(std::launch::async, [db = assets, file = assets->absolutePath(path)] {
                            std::string error;
                            return scene::loadSceneFile(file, &error, db);
                        });
                    }
                    if (merged) continue;
                    std::optional<scene::Scene> ready;
                    if (cell.state == Cell::State::Out && cell.kept) {
                        ready = std::move(cell.kept);
                        cell.kept.reset();
                    } else if (cell.state == Cell::State::Reading && cell.reading.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
                        ready = cell.reading.get();
                        if (!ready) log::warn("World: {} can't be read", path);
                    } else {
                        continue;
                    }
                    cell.state = ready ? Cell::State::In : Cell::State::Missing;
                    if (!ready) continue;
                    sceneRequests.push_back({SceneRequest::Kind::Additive, path, std::move(*ready)});
                    ++streaming.loaded;
                    merged = true;
                }
            // The cells out of reach go, keeping how their objects are.
            for (auto& [path, cell] : cells) {
                if (cell.state != Cell::State::In || !path.starts_with(prefix)) continue;
                i32 x = 0, z = 0;
                if (std::sscanf(path.c_str() + prefix.size(), "%d_%d", &x, &z) != 2 || away(x, z) <= unload) continue;
                scene::Scene keep;
                for (const auto& [root, from] : addedBy)
                    if (from == path && scene->exists(EntityId::fromBits(root))) keep.instantiate(scene->subtree(EntityId::fromBits(root)), kNoEntity);
                if (w.farDistance > load) farCells[path] = {{}, std::make_shared<const scene::FarCell>(scene::farCellOf(keep))}; // still seen, in the same frame
                cell.kept = std::move(keep);
                cell.state = Cell::State::Out;
                sceneRequests.push_back({SceneRequest::Kind::Unload, path, scene::Scene()});
                ++streaming.unloaded;
                changed = true;
            }
            if (w.farDistance > load) showFarCells(id, w, c, load);
        });
        streaming.in = 0;
        streaming.seen = static_cast<u32>(scene->farCells().size());
        for (const auto& [path, cell] : cells) streaming.in += cell.state == Cell::State::In;
        return changed || merged;
    }

    EntityId rootOf(EntityId e) const {
        while (scene->parent(e) != kNoEntity) e = scene->parent(e);
        return e;
    }
    bool loadScene(std::string_view path, bool additive) override {
        const char* what = additive ? "scene.load_additive" : "scene.load";
        if (!sceneLoader) {
            ctx.fail(std::format("{}: scenes can't be loaded here", what));
            return false;
        }
        if (joined() && path != sharedScene) {
            ctx.fail(std::format("{}: in a multiplayer game the host loads scenes; ask net.is_host() first", what));
            return false;
        }
        std::string error;
        std::optional<scene::Scene> loaded = sceneLoader(std::string(path), error);
        if (!loaded) {
            ctx.fail(std::format("{}: can't open '{}': {}", what, path, error.empty() ? "no such scene" : error));
            return false;
        }
        if (!additive) sceneRequests.clear(); // the last load of a frame wins
        sceneRequests.push_back({additive ? SceneRequest::Kind::Additive : SceneRequest::Kind::Load, std::string(path),
                                 std::move(*loaded)});
        return true;
    }
    bool unloadScene(std::string_view path) override {
        if (path == mainScene) {
            ctx.fail(std::format("scene.unload: '{}' is the main scene; replace it with scene.load", path));
            return false;
        }
        if (!sceneLoaded(path)) return false;
        sceneRequests.push_back({SceneRequest::Kind::Unload, std::string(path), scene::Scene()});
        return true;
    }
    std::string currentScene() override { return mainScene; }
    bool sceneLoaded(std::string_view path) override {
        if (path == mainScene) return true;
        for (const auto& [root, from] : addedBy)
            if (from == path && scene->exists(EntityId::fromBits(root))) return true;
        bool queued = false; // added this frame, not yet there
        for (const SceneRequest& r : sceneRequests)
            if (r.path == path) queued = r.kind != SceneRequest::Kind::Unload;
        return queued;
    }
    bool preload(std::string_view path) override {
        std::string error = "assets can't be loaded ahead here";
        if (preloader && preloader->start(path, error)) return true;
        ctx.fail(std::format("assets.preload: can't load '{}': {}", path, error));
        return false;
    }
    float preloadProgress(std::string_view path) override { return preloader ? preloader->progress(path) : 0.0f; }
    void setKeepOnLoad(EntityId e, bool keep) override {
        const u64 root = rootOf(e).bits();
        if (keep) keptRoots.insert(root);
        else keptRoots.erase(root);
    }
    bool keepsOnLoad(EntityId e) override { return keptRoots.contains(rootOf(e).bits()); }

    // The scene requests of the frame. Requests the new scripts make wait for the next frame.
    void applySceneRequests() {
        std::vector<SceneRequest> requests;
        requests.swap(sceneRequests);
        for (SceneRequest& r : requests) {
            if (r.kind == SceneRequest::Kind::Unload) {
                for (const auto& [root, from] : addedBy)
                    if (from == r.path) destroy(EntityId::fromBits(root));
                flushDestroyed();
                std::erase_if(addedBy, [&r](const auto& entry) { return entry.second == r.path; });
                if (sceneChangedHandler) sceneChangedHandler();
                continue;
            }
            if (r.kind == SceneRequest::Kind::Load) {
                for (const EntityId root : std::vector<EntityId>(scene->roots()))
                    if (!keptRoots.contains(root.bits())) destroy(root);
                flushDestroyed();
                addedBy.clear();
                cells.clear(); // a world's cells went with the scene (D-288)
                farCells.clear();
                farPlans.clear();
                scene->farCells().clear();
                mainScene = r.path;
                scene->setName(r.scene.name());
                scene->cameraEffects().main = kNoEntity; // camera.set_main lasts until the scene changes
            }
            std::erase_if(keptRoots, [this](u64 bits) { return !scene->exists(EntityId::fromBits(bits)); });
            const std::vector<EntityId> before = scene->roots();
            const std::unordered_set<u64> old = [&before] {
                std::unordered_set<u64> out;
                for (const EntityId e : before) out.insert(e.bits());
                return out;
            }();
            if (!r.scene.roots().empty()) scene->instantiate(r.scene, kNoEntity, kNoEntity, true); // the same Guids on every computer (D-401)
            std::vector<EntityId> created;
            for (const EntityId root : scene->roots()) {
                if (old.contains(root.bits())) continue;
                if (r.kind == SceneRequest::Kind::Additive) addedBy[root.bits()] = r.path;
                const std::vector<EntityId> ids = subtreeIds(root);
                created.insert(created.end(), ids.begin(), ids.end());
            }
            if (simulation)
                for (const EntityId id : created) simulation->addEntity(*scene, id);
            startSources(created);
            syncScripts(); // the new scene's scripts: made, enabled, then started, in Hierarchy order
            flushDestroyed();
            if (ctx.online && r.kind == SceneRequest::Kind::Load) {
                sharedScene.clear();
                ctx.online->loaded(r.path);
            }
            if (sceneChangedHandler) sceneChangedHandler();
            for (Instance* inst : existing()) {
                if (!usable(inst) || !inst->on || !scene->exists(inst->entity)) continue;
                if (!inst->isLua()) inst->backend->sceneLoaded(inst->handle, r.path);
                else if (inst->started)
                    call(*inst, "on_scene_loaded", 1, [&r](lua_State* T) {
                        lua_pushlstring(T, r.path.data(), r.path.size());
                    });
            }
            flushDestroyed();
        }
    }

    // --- Loading and calling -------------------------------------------------------

    // How scripts are compiled. `game` is mutable for the compiler (D-192): Luau resolves chains of globals such as
    // game.state.lives once, when a script loads in a sandboxed environment, which would freeze game.state's
    // fields at the values they had then.
    static lua_CompileOptions* compileOptions() {
        static const char* const mutableGlobals[] = {"game", nullptr};
        static lua_CompileOptions options = [] {
            lua_CompileOptions o{};
            o.optimizationLevel = 1; // luau_compile's default
            o.debugLevel = 1;
            o.mutableGlobals = mutableGlobals;
            return o;
        }();
        return &options;
    }

    // Compiles `source` and pushes the chunk function onto `T`. On failure returns
    // false and sets `error`.
    static bool loadChunk(lua_State* T, const std::string& chunkName, std::string_view source, std::string& error) {
        usize size = 0;
        char* bytecode = luau_compile(source.data(), source.size(), compileOptions(), &size);
        const int status = luau_load(T, chunkName.c_str(), bytecode, size, 0);
        std::free(bytecode);
        if (status == 0) return true;
        error = lua_tostring(T, -1);
        lua_pop(T, 1);
        return false;
    }

    // Script files compiled once, by their text (polish 6.1): every copy of a spawned object used to compile its script
    // again, which was slow and, with spawns inside spawns, deep on the stack. Keyed by the text, so a reload that
    // changed the file compiles it again; a file whose text is unchanged keeps its bytecode.
    std::unordered_map<std::string, std::string> bytecodeCache;

    bool loadCachedChunk(lua_State* T, const std::string& chunkName, const std::string& source, std::string& error) {
        auto it = bytecodeCache.find(source);
        if (it == bytecodeCache.end()) {
            usize size = 0;
            char* bytecode = luau_compile(source.data(), source.size(), compileOptions(), &size);
            it = bytecodeCache.emplace(source, std::string(bytecode, size)).first;
            std::free(bytecode);
        }
        const int status = luau_load(T, chunkName.c_str(), it->second.data(), it->second.size(), 0);
        if (status == 0) return true;
        error = lua_tostring(T, -1);
        lua_pop(T, 1);
        return false;
    }

    // pcall with the time budget; logs and returns false on error. The error
    // message is left in `error` when given.
    bool protectedCall(lua_State* T, int nargs, int nresults, std::string* error = nullptr) {
        const double saved = deadline;
        deadline = budgetClock() + kCallBudgetSeconds;
        const bool enforced = std::exchange(heap.enforce, true);
        const int status = lua_pcall(T, nargs, nresults, 0);
        heap.enforce = enforced;
        deadline = saved;
        lastCallOutOfMemory = status == LUA_ERRMEM;
        if (status == LUA_OK) return true;
        const char* msg = lua_tostring(T, -1);
        std::string text = msg ? msg : "unknown error";
        lua_pop(T, 1);
        if (lastCallOutOfMemory) {
            text = std::format("out of memory: Lua scripts may use {} MB between them", heap.limit >> 20);
            heap.freeing = collectMemory = true;
        }
        if (error) *error = text;
        else reportError(text);
        return false;
    }

    // Logs a Luau error (located when it names a file) and, during a reload, records it.
    void reportError(const std::string& text) {
        log::scriptError(text);
        if (!collect) return;
        Diagnostic d = parseLuaError(text).value_or(Diagnostic{collectPath, 0, 0, DiagnosticSeverity::Error, {}, text});
        if (std::find(collect->begin(), collect->end(), d) == collect->end()) collect->push_back(std::move(d));
    }

    // Runs the script file in the instance's thread (defines its callbacks).
    bool loadInstance(Instance& inst) {
        const std::optional<std::string> source = loader ? loader(inst.source) : std::nullopt;
        if (!source) {
            log::error("Script {} not found", inst.source);
            inst.failed = true;
            return false;
        }
        std::string error;
        if (!loadCachedChunk(inst.thread, "=" + inst.source, *source, error)) {
            reportError(error);
            inst.failed = true;
            return false;
        }
        if (!protectedCall(inst.thread, 0, 0)) {
            pause(inst);
            return false;
        }
        inst.loaded = true;
        inst.failed = false;
        applyPropertyOverrides(inst);
        return true;
    }

    // After an error in the script's own code.
    void pause(Instance& inst) {
        inst.failed = true;
        if (lastCallOutOfMemory) inst.outOfMemory = true;
        log::warn("{} is paused until the file changes", inst.source);
    }

    void makeThread(Instance& inst) {
        const LuaHeap::Unlimited unlimited(heap);
        inst.thread = lua_newthread(L);
        inst.threadRef = lua_ref(L, -1);
        lua_pop(L, 1);
        luaL_sandboxthread(inst.thread); // own globals, falling back to the read-only engine globals
        // Which script the thread (and the coroutines it makes, which share its globals) belongs to: timers and
        // event handlers it starts are its own. A light userdata key no script can spell.
        lua_pushlightuserdata(inst.thread, &kScriptKey);
        lua_pushnumber(inst.thread, static_cast<double>(inst.handle));
        lua_rawset(inst.thread, LUA_GLOBALSINDEX);
    }

    static inline char kScriptKey = 0;

    // The script running `T`'s code; 0 for the Console.
    static u64 scriptOf(lua_State* T) {
        lua_pushlightuserdata(T, &kScriptKey);
        lua_rawget(T, LUA_GLOBALSINDEX);
        const u64 handle = lua_isnumber(T, -1) ? static_cast<u64>(lua_tonumber(T, -1)) : 0;
        lua_pop(T, 1);
        return handle;
    }

    // Frees what a script that ran out of memory held. Only between calls: its thread must not be running.
    void freeMemory() {
        if (!collectMemory) return;
        collectMemory = false;
        for (const std::unique_ptr<Instance>& inst : instances)
            if (inst->outOfMemory && !inst->gone) {
                inst->outOfMemory = false;
                releaseInstance(*inst);
                inst->loaded = inst->started = inst->wasOn = false; // a fixed file starts afresh
            }
        lua_gc(L, LUA_GCCOLLECT, 0);
        heap.freeing = false;
    }

    // The entry an instance stands for, or null once it is off its object's list.
    const scene::ScriptEntry* entryOf(const Instance& inst) const {
        if (!scene->exists(inst.entity)) return nullptr;
        const scene::Scripts* list = scene->get<scene::Scripts>(inst.entity);
        return list ? scene::findScript(*list, inst.id) : nullptr;
    }

    // The entry's Inspector overrides replace the defaults in the script's
    // `properties` table (D-035). Runs after every (re)load, before on_start.
    void applyPropertyOverrides(Instance& inst) {
        const scene::ScriptEntry* entry = entryOf(inst);
        if (!entry || entry->properties.empty()) return;
        setProperties(inst, entry->properties);
    }

    void setProperties(Instance& inst, std::span<const scene::ScriptProperty> values) {
        lua_State* T = inst.thread;
        lua_getglobal(T, "properties");
        if (!lua_istable(T, -1)) {
            lua_pop(T, 1);
            return;
        }
        for (const scene::ScriptProperty& p : values) {
            switch (p.type) {
            case scene::ScriptValueType::Number: lua_pushnumber(T, p.number); break;
            case scene::ScriptValueType::Bool: lua_pushboolean(T, p.flag); break;
            case scene::ScriptValueType::String: lua_pushlstring(T, p.text.data(), p.text.size()); break;
            case scene::ScriptValueType::Vector: lua_pushvector(T, p.vector.x, p.vector.y, p.vector.z); break;
            }
            lua_setfield(T, -2, p.name.c_str());
        }
        lua_pop(T, 1);
    }

    // Records the script and makes it (switched off). The record comes first: a constructor, or the top level
    // of a Lua file, may spawn, and come back here.
    Instance& createInstance(EntityId entity, const scene::ScriptEntry& entry, usize order) {
        auto owned = std::make_unique<Instance>();
        Instance& inst = *owned;
        inst.handle = nextHandle++;
        inst.entity = entity;
        inst.id = entry.id;
        inst.language = entry.language;
        inst.source = scene::scriptSource(entry);
        inst.backend = inst.isLua() ? nullptr : backendFor(entry.language);
        inst.order = order;
        instances.push_back(std::move(owned));
        byEntity[entity.bits()].push_back(&inst);
        if (inst.isLua()) {
            makeThread(inst);
            inst.created = true;
            loadInstance(inst);
        } else {
            const scene::ScriptEntry copy = entry; // the list may move while the constructor runs
            const bool made = inst.backend->createScript(inst.handle, entity, copy);
            inst.created = made;
        }
        return inst;
    }

    void releaseInstance(Instance& inst) {
        if (inst.threadRef != LUA_NOREF) lua_unref(L, inst.threadRef);
        inst.threadRef = LUA_NOREF;
        inst.thread = nullptr;
    }

    // Every record of an object's scripts, found without walking them all.
    std::unordered_map<u64, std::vector<Instance*>> byEntity;

    // The object's scripts that exist, in running order.
    std::vector<Instance*> scriptsOn(EntityId e) const {
        const auto it = byEntity.find(e.bits());
        if (it == byEntity.end()) return {};
        std::vector<Instance*> out = it->second;
        std::stable_sort(out.begin(), out.end(), [](const Instance* a, const Instance* b) { return a->order < b->order; });
        return out;
    }

    Instance* find(EntityId e, const Guid& id) const {
        const auto it = byEntity.find(e.bits());
        if (it != byEntity.end())
            for (Instance* inst : it->second)
                if (inst->id == id) return inst;
        return nullptr;
    }

    // Takes the record out of use. The memory stays until forgetReleased(): a loop may be holding it.
    void drop(Instance& inst) {
        if (inst.gone) return;
        inst.gone = true;
        dropCallbacks(inst.handle);
        releaseInstance(inst);
        if (const auto it = byEntity.find(inst.entity.bits()); it != byEntity.end()) {
            std::erase(it->second, &inst);
            if (it->second.empty()) byEntity.erase(it);
        }
    }

    // Calls `fn(self, args...)` if the Lua script defines it. `pushArgs` pushes the extra arguments.
    // `leaving`: on_disable and on_destroy, which reach a script already switched off or removed.
    template <typename PushArgs>
    void call(Instance& inst, const char* fn, int nargs, PushArgs&& pushArgs, bool leaving = false) {
        if (!inst.loaded || inst.failed || !inst.thread || !scene->exists(inst.entity)) return;
        if (const scene::ScriptEntry* entry = entryOf(inst); !leaving && (!entry || !entry->enabled)) return;
        lua_State* T = inst.thread;
        lua_getglobal(T, fn);
        if (!lua_isfunction(T, -1)) {
            lua_pop(T, 1);
            return;
        }
        {
            const LuaHeap::Unlimited unlimited(heap);
            pushEntity(T, inst.entity);
            pushArgs(T);
        }
        if (!protectedCall(T, 1 + nargs, 0)) pause(inst);
    }
    void call(Instance& inst, const char* fn) {
        call(inst, fn, 0, [](lua_State*) {});
    }

    void setOn(Instance& inst, bool on) {
        if (inst.gone || !inst.created || inst.on == on) return;
        inst.on = on;
        if (!inst.isLua()) {
            inst.backend->setScriptEnabled(inst.handle, on);
        } else if (on) {
            inst.wasOn = true;
            call(inst, "on_enable");
        } else {
            call(inst, "on_disable", 0, [](lua_State*) {}, true);
        }
    }

    // The script is going (its object destroyed, or the entry removed or pointed at another script).
    void retire(Instance& inst) {
        if (inst.gone || inst.leaving) return;
        inst.leaving = true;
        if (inst.isLua()) {
            setOn(inst, false);
            if (inst.wasOn) call(inst, "on_destroy", 0, [](lua_State*) {}, true);
        } else if (inst.created) {
            inst.on = false;
            inst.backend->destroyScript(inst.handle);
        }
        drop(inst);
    }

    // Runs one phase on `targets`, in order. Neighbouring scripts of the same backend go to it in one call.
    void run(const std::vector<Instance*>& targets, Backend::Phase phase, float dt) {
        std::vector<u64> batch;
        Backend* batchBackend = nullptr;
        EntityId batchFor = kNoEntity; // whose input they read is this one's
        const bool fixed = phase == Backend::Phase::FixedUpdate;
        const bool online = ctx.online && ctx.online->session.online();
        scene::ScriptLanguage batchLanguage = scene::ScriptLanguage::CSharp;
        std::optional<ProfileScope> lua; // one for each row of Lua scripts
        const auto flush = [&] {
            if (!batch.empty() && batchBackend) {
                const ProfileScope profile(batchLanguage == scene::ScriptLanguage::CSharp ? "Scripts (C#)" : "Scripts (C++)",
                                           ProfileGroup::Game);
                const InputOf reading(*this, batchFor, fixed);
                batchBackend->runScripts(phase, batch, dt);
            }
            batch.clear();
            batchBackend = nullptr;
        };
        for (Instance* inst : targets) {
            if (inst->gone || !inst->created) continue;
            if (!inst->isLua()) {
                lua.reset();
                if (inst->backend != batchBackend || (online && ctx.online->inputFor(inst->entity, fixed) != ctx.online->inputFor(batchFor, fixed))) flush();
                if (batch.empty()) batchFor = inst->entity;
                batchBackend = inst->backend;
                batchLanguage = inst->language;
                batch.push_back(inst->handle);
                continue;
            }
            flush();
            if (!lua) lua.emplace("Scripts (Lua)", ProfileGroup::Game);
            if (inst->gone || !inst->on || !scene->exists(inst->entity)) continue;
            const InputOf reading(*this, inst->entity, fixed);
            if (phase == Backend::Phase::Start) {
                if (inst->started || !inst->loaded) continue;
                inst->started = true;
                call(*inst, "on_start");
                continue;
            }
            if (!inst->started || !scene->isActiveInHierarchy(inst->entity)) continue;
            const char* fn = phase == Backend::Phase::Update        ? "on_update"
                             : phase == Backend::Phase::FixedUpdate ? "on_fixed_update"
                                                                    : "on_late_update";
            call(*inst, fn, 1, [dt](lua_State* T) { lua_pushnumber(T, dt); });
        }
        flush();
    }

    // Every script there is now; ones created while a phase runs wait for the next call.
    std::vector<Instance*> existing() const {
        std::vector<Instance*> out;
        out.reserve(instances.size());
        for (const std::unique_ptr<Instance>& i : instances)
            if (!i->gone) out.push_back(i.get());
        return out;
    }

    // Only between phases: nothing may be holding a record.
    void forgetReleased() {
        std::erase_if(instances, [](const std::unique_ptr<Instance>& i) { return i->gone; });
    }

    // Whether the entry should have a script: switched on, naming one, on an active object, in a language
    // that is here.
    bool wants(EntityId e, const scene::ScriptEntry& entry) const {
        return entry.enabled && !scene::scriptSource(entry).empty() &&
               (entry.language == scene::ScriptLanguage::Lua || backendFor(entry.language)) &&
               scene->isActiveInHierarchy(e);
    }

    // sync(): the running scripts match the scene's lists.
    void syncScripts() {
        // Removed from its list, or now naming another script.
        for (Instance* inst : existing()) {
            const scene::ScriptEntry* entry = entryOf(*inst);
            if (!entry || entry->language != inst->language || scene::scriptSource(*entry) != inst->source)
                retire(*inst);
        }
        forgetReleased();
        // Where everything runs now, and what is new (activated, or added during Play).
        struct Wanted {
            EntityId entity;
            Guid id;
            usize order;
        };
        std::vector<Wanted> wanted;
        usize order = 0;
        for (const EntityId e : scene->all()) {
            const scene::Scripts* list = scene->get<scene::Scripts>(e);
            if (!list) continue;
            for (const scene::ScriptEntry& entry : list->entries) {
                if (Instance* inst = find(e, entry.id)) inst->order = order;
                else if (wants(e, entry)) wanted.push_back({e, entry.id, order});
                ++order;
            }
        }
        nextOrder = order;
        for (const Wanted& w : wanted) { // an earlier one's constructor may have changed things
            if (!scene->exists(w.entity)) continue;
            if (Instance* made = find(w.entity, w.id)) { // looked up by an earlier one: it keeps its place
                made->order = w.order;
                continue;
            }
            const scene::Scripts* list = scene->get<scene::Scripts>(w.entity);
            const scene::ScriptEntry* entry = list ? scene::findScript(*list, w.id) : nullptr;
            if (entry && wants(w.entity, *entry)) createInstance(w.entity, *entry, w.order);
        }
        std::stable_sort(instances.begin(), instances.end(),
                         [](const std::unique_ptr<Instance>& a, const std::unique_ptr<Instance>& b) {
                             return a->order < b->order;
                         });
        // Switched on or off: every on_enable before any on_start, so scripts can find each other.
        for (Instance* inst : existing()) {
            const scene::ScriptEntry* entry = entryOf(*inst);
            if (entry) setOn(*inst, entry->enabled && scene->isActiveInHierarchy(inst->entity));
        }
        run(existing(), Backend::Phase::Start, 0.0f);
    }

    // A function's name as a language writes it: open_door, OpenDoor, openDoor.
    static std::string nameIn(scene::ScriptLanguage language, std::string_view name) {
        const auto upper = [](char c) { return c >= 'A' && c <= 'Z'; };
        const auto lower = [](char c) { return c >= 'a' && c <= 'z'; };
        std::string out;
        bool word = true; // the next letter begins one
        for (usize i = 0; i < name.size(); ++i) {
            const char c = name[i];
            if (c == '_') {
                word = true;
                continue;
            }
            if (upper(c) && i > 0 && !upper(name[i - 1])) word = true;
            const bool big = word && (language == scene::ScriptLanguage::CSharp || (language == scene::ScriptLanguage::Cpp && !out.empty()));
            if (word && language == scene::ScriptLanguage::Lua && !out.empty()) out += '_';
            out += big && lower(c) ? static_cast<char>(c - 'a' + 'A') : !big && upper(c) ? static_cast<char>(c - 'A' + 'a') : c;
            word = false;
        }
        return out;
    }

    bool callOn(Instance& inst, const std::string& method, EntityId sender) {
        if (!inst.isLua()) return inst.backend->callMethod(inst.handle, method, sender);
        lua_State* T = inst.thread;
        lua_getglobal(T, method.c_str());
        const bool has = lua_isfunction(T, -1);
        lua_pop(T, 1);
        if (has) call(inst, method.c_str(), 1, [sender](lua_State* L2) { pushEntity(L2, sender); });
        return has;
    }

    // Calls `method` on every script of `target` that has it (UI events, D-108), by this name or as its language writes it. Returns how many had it.
    int callMethod(EntityId target, const std::string& method, EntityId sender) {
        int found = 0;
        for (Instance* inst : scriptsOn(target)) {
            if (!usable(inst) || !inst->on) continue;
            const std::string own = nameIn(inst->language, method);
            if (callOn(*inst, method, sender) || (own != method && !own.empty() && callOn(*inst, own, sender))) ++found;
        }
        return found;
    }

    bool callMethod(EntityId e, std::string_view method) override { return callMethod(e, std::string(method), e) > 0; } // a behavior tree's step

    void deliverUiEvents() {
        std::vector<scene::UiEvent> events;
        events.swap(uiEvents);
        for (const scene::UiEvent& ev : events) {
            // Resolved first: a call may change or remove the components (polish 3.17: every event kind, the
            // element's own slots and its UI Events handlers).
            const std::vector<scene::UiResolvedCall> calls = scene::uiCallsFor(*scene, ev);
            const char* what = scene::uiEventName(scene::uiEventKind(ev.kind));
            for (const scene::UiResolvedCall& call : calls) {
                if (!scene->exists(call.target) || !scene->exists(ev.element)) continue;
                if (callMethod(call.target, call.method, ev.element) == 0) {
                    const std::string key = scene->name(call.target) + "." + call.method;
                    if (std::find(uiWarned.begin(), uiWarned.end(), key) == uiWarned.end()) {
                        uiWarned.push_back(key);
                        log::warn("{}: {} calls {}, but no script on '{}' has a method of that name", scene->name(ev.element),
                                  what, call.method, scene->name(call.target));
                    }
                }
            }
        }
        flushDestroyed();
    }

    // Trigger / collision callbacks for the scripts on `entity`.
    void notify(EntityId entity, const char* fn, EntityId other, Backend::PhysicsEvent kind) {
        for (Instance* inst : scriptsOn(entity)) {
            if (inst->gone || !inst->on) continue;
            if (inst->isLua())
                call(*inst, fn, 1, [other](lua_State* T) { pushEntity(T, other); });
            else
                inst->backend->scriptPhysicsEvent(inst->handle, other, kind);
        }
    }

    // --- Scripts finding, adding and removing scripts (D-097) --------------------------

    bool running = false; // from startScripts on: only a running game makes scripts

    // The entry's script. One that doesn't exist yet (added this frame, switched off, on an inactive object)
    // is made now, switched off: sync() enables and starts it when its turn comes.
    Instance* ensure(EntityId e, const Guid& id) {
        if (Instance* inst = find(e, id)) return inst;
        if (!running || !scene->exists(e)) return nullptr;
        const scene::Scripts* list = scene->get<scene::Scripts>(e);
        const scene::ScriptEntry* entry = list ? scene::findScript(*list, id) : nullptr;
        if (!entry || scene::scriptSource(*entry).empty() ||
            (entry->language != scene::ScriptLanguage::Lua && !backendFor(entry->language)))
            return nullptr;
        const scene::ScriptEntry copy = *entry;
        const LuaHeap::Unlimited unlimited(heap);
        return &createInstance(e, copy, nextOrder++);
    }

    // A script others can use: it exists and isn't on its way out (a Lua file must have loaded).
    static bool usable(const Instance* inst) {
        return inst && !inst->gone && !inst->leaving && !inst->removed && inst->created &&
               (!inst->isLua() || inst->loaded);
    }

    // The object's scripts of a language, in its list's order.
    std::vector<Instance*> scriptsOf(EntityId e, scene::ScriptLanguage language) {
        std::vector<Guid> ids;
        if (const scene::Scripts* list = scene->get<scene::Scripts>(e))
            for (const scene::ScriptEntry& entry : list->entries)
                if (entry.language == language) ids.push_back(entry.id);
        std::vector<Instance*> out;
        for (const Guid& id : ids) // making one may change the list
            if (Instance* inst = ensure(e, id); usable(inst)) out.push_back(inst);
        return out;
    }

    u64 scriptHandle(EntityId e, scene::ScriptLanguage language, i32 index) override {
        const std::vector<Instance*> found = scriptsOf(e, language);
        return index >= 0 && static_cast<usize>(index) < found.size() ? found[static_cast<usize>(index)]->handle : 0;
    }

    // Like spawn, the new script is made, enabled and started at once.
    u64 addScript(EntityId e, scene::ScriptLanguage language, std::string_view source) override {
        const LuaHeap::Unlimited unlimited(heap);
        if (source.empty()) {
            ctx.fail("add_script: no script named");
            return 0;
        }
        if (language == scene::ScriptLanguage::Lua && loader && !loader(std::string(source))) {
            ctx.fail(std::format("add_script: script '{}' not found", source));
            return 0;
        }
        if (!mayNest("add_script", "add_script calls", "Is a script adding a script that adds it again as soon as it starts?")) return 0;
        const Nested nested(spawnDepth);
        const Guid id = scene::addScript(*scene, e, language, std::string(source)).id;
        Instance* inst = ensure(e, id);
        if (!inst) return 0; // not running (the editor's Console): it's on the list for Play
        if (!inst->created) { // no such class, or its constructor threw (reported)
            drop(*inst);
            scene::removeScript(*scene, e, id);
            return 0;
        }
        if (usable(inst) && scene->isActiveInHierarchy(e)) {
            setOn(*inst, true);
            run({inst}, Backend::Phase::Start, 0.0f);
        }
        return usable(inst) ? inst->handle : 0;
    }

    std::vector<u64> pendingRemoval; // handles

    // Off its list and switched off at once; on_destroy and the rest wait for the end of the phase, so a
    // script may remove itself.
    void remove(Instance& inst) {
        inst.removed = true;
        scene::removeScript(*scene, inst.entity, inst.id);
        pendingRemoval.push_back(inst.handle);
        setOn(inst, false);
    }

    bool removeScript(EntityId e, u64 handle) override {
        for (Instance* inst : scriptsOn(e))
            if (inst->handle == handle) {
                if (inst->removed || inst->leaving) return false;
                remove(*inst);
                return true;
            }
        return false;
    }

    // --- Timers and events (M3-G step 4, D-170, D-176) --------------------------------------
    // The engine keeps them; the owner's language keeps the function: Lua under `token` (a registry reference,
    // released here), C# and C++ under the id (they forget it themselves: on cancel / off, after a one-shot timer's
    // last call, and when the script goes). Dead entries are swept between calls, never while a loop holds one.

    struct TimerEntry {
        i64 id = 0;
        u64 owner = 0; // a script's handle; 0: the Lua Console
        i64 token = 0;
        double due = 0.0;      // game time
        double interval = 0.0; // 0: once
        i64 dueFrame = -1;     // a frame timer (timer_frames): due at this game.frame(), whatever the time
        bool lua = false;
        bool dead = false;
    };
    struct HandlerEntry {
        i64 id = 0;
        u64 owner = 0;
        std::string name;
        i64 token = 0;
        bool lua = false;
        bool dead = false;
    };
    std::vector<TimerEntry> timers;     // in start order
    struct TweenEntry {                 // M3-G step 12
        i64 id = 0;
        u64 owner = 0;
        i64 token = 0; // 0: no "when done"
        bool lua = false;
        api::TweenSpec spec;
        double start = 0.0; // game time, after the delay
        bool begun = false; // `from` read (when the delay is over)
        double fromNumber = 0.0;
        math::vec3 fromVector{};
        bool dead = false;
    };
    std::vector<TweenEntry> tweens; // in start order: two tweens of one field, the later wins
    struct Walker {                 // M3-G step 17: an object going through a path's points
        std::vector<math::vec3> points;
        usize next = 0;
        float speed = 1.0f;
    };
    std::vector<std::pair<EntityId, Walker>> walkers; // in start order
    std::vector<HandlerEntry> handlers; // in the order they were added
    i64 nextCallbackId = 1;
    int emitDepth = 0;
    static constexpr int kMaxEmitDepth = 32;
    static constexpr double kTimeSlack = 1e-9; // game time is a sum of frame steps

    Instance* byHandle(u64 handle) const {
        for (const std::unique_ptr<Instance>& i : instances)
            if (i->handle == handle && !i->gone) return i.get();
        return nullptr;
    }

    // The owner of a new callback: a running script, or 0 (Lua's Console). False (and an error) otherwise.
    bool ownerOk(u64 script, std::string_view what, bool& lua) {
        lua = true;
        if (script == 0) return true;
        const Instance* inst = byHandle(script);
        if (!inst || inst->leaving || inst->removed) {
            ctx.fail(std::format("{}: only a running script can do this", what));
            return false;
        }
        lua = inst->isLua();
        return true;
    }

    void releaseToken(bool lua, i64 token) {
        if (lua && L && token > 0) lua_unref(L, static_cast<int>(token));
    }

    i64 startTimer(u64 script, double seconds, bool repeat, i64 token) override {
        bool lua = false;
        if (!ownerOk(script, repeat ? "timer.every" : "timer.after", lua)) return 0;
        const i64 id = nextCallbackId++;
        timers.push_back({id, script, token, ctx.gameTime + seconds, repeat ? seconds : 0.0, -1, lua, false});
        return id;
    }

    i64 startFrameTimer(u64 script, i64 frames, i64 token) override {
        bool lua = false;
        if (!ownerOk(script, "timer.frames", lua)) return 0;
        const i64 id = nextCallbackId++;
        TimerEntry t{id, script, token, ctx.gameTime, 0.0, -1, lua, false};
        t.dueFrame = ctx.frame + frames;
        timers.push_back(t);
        return id;
    }

    bool cancelTimer(i64 id) override {
        for (TimerEntry& t : timers)
            if (t.id == id && !t.dead) {
                t.dead = true;
                releaseToken(t.lua, t.token);
                return true;
            }
        return false;
    }

    i64 subscribe(u64 script, std::string_view name, i64 token) override {
        bool lua = false;
        if (!ownerOk(script, "events.on", lua)) return 0;
        const i64 id = nextCallbackId++;
        handlers.push_back({id, script, std::string(name), token, lua, false});
        return id;
    }

    bool unsubscribe(i64 id) override {
        for (HandlerEntry& h : handlers)
            if (h.id == id && !h.dead) {
                h.dead = true;
                releaseToken(h.lua, h.token);
                return true;
            }
        return false;
    }

    // --- Tweens (M3-G step 12, D-184) ---------------------------------------------------------------

    i64 startTween(u64 script, const api::TweenSpec& spec, i64 token) override {
        bool lua = false;
        if (!ownerOk(script, "tween.to", lua)) return 0;
        const i64 id = nextCallbackId++;
        TweenEntry t;
        t.id = id;
        t.owner = script;
        t.token = token;
        t.lua = lua;
        t.spec = spec;
        t.start = ctx.gameTime + spec.delay;
        tweens.push_back(std::move(t));
        return id;
    }

    TweenEntry* findTween(i64 id) {
        for (TweenEntry& t : tweens)
            if (t.id == id && !t.dead) return &t;
        return nullptr;
    }

    // Puts the tween's field where it is `elapsed` seconds after its start; true when it's over.
    bool applyTween(TweenEntry& t, double elapsed) {
        const api::TweenSpec& s = t.spec;
        if (!t.begun) {
            bool isVector = false;
            std::string error;
            if (!api::tweenRead(ctx, s.target, s.field, isVector, t.fromNumber, t.fromVector, error)) return true;
            t.begun = true;
        }
        bool done = false;
        double p = 1.0;
        if (s.seconds <= 0.0) done = true;
        else {
            const double plays = elapsed / s.seconds;
            if (s.plays > 0 && plays >= s.plays - kTimeSlack / s.seconds) done = true;
            else {
                const double play = std::floor(plays);
                p = plays - play;
                if (s.yoyo && static_cast<i64>(play) % 2 == 1) p = 1.0 - p;
            }
        }
        if (done) p = s.yoyo && s.plays % 2 == 0 ? 0.0 : 1.0; // a yoyo with an even count ends where it began
        const double k = scene::uiEase(s.ease, static_cast<float>(p));
        if (s.vector) {
            const math::vec3 a = t.fromVector, b = s.to;
            const float kf = static_cast<float>(k);
            api::tweenWrite(ctx, s.target, s.field, 0.0, {a.x + (b.x - a.x) * kf, a.y + (b.y - a.y) * kf, a.z + (b.z - a.z) * kf});
        } else {
            api::tweenWrite(ctx, s.target, s.field, t.fromNumber + (s.number - t.fromNumber) * k, {});
        }
        return done;
    }

    // Ends a tween: its "when done" runs if `call` (and it has one).
    void endTween(i64 id, bool call) {
        TweenEntry* t = findTween(id);
        if (!t) return;
        t->dead = true;
        const TweenEntry fire = *t; // the list may grow during the call
        if (call && fire.token != 0) invoke(fire.owner, fire.id, fire.token, fire.lua, api::CallbackValue{}, true);
        releaseToken(fire.lua, fire.token);
    }

    // After the timers, before on_update: every tween moves to where it is now, in start order.
    void runTweens() {
        const double now = ctx.gameTime + kTimeSlack;
        std::vector<i64> ids;
        for (const TweenEntry& t : tweens)
            if (!t.dead) ids.push_back(t.id);
        for (const i64 id : ids) {
            TweenEntry* t = findTween(id);
            if (!t) continue;
            if (!scene->exists(t->spec.target)) { // its object is gone: it ends quietly
                endTween(id, false);
                continue;
            }
            if (t->start > now) continue; // its delay
            if (applyTween(*t, std::max(0.0, ctx.gameTime - t->start))) endTween(id, true);
        }
        flushDestroyed();
        std::erase_if(tweens, [](const TweenEntry& t) { return t.dead; });
    }

    // --- Walking (M3-G step 17, D-189) -----------------------------------------------------------------

    void walk(EntityId e, std::vector<math::vec3> points, float speed) override {
        std::erase_if(walkers, [e](const auto& w) { return w.first == e; });
        walkers.push_back({e, {std::move(points), 0, speed}});
    }

    bool walking(EntityId e) override {
        return std::any_of(walkers.begin(), walkers.end(), [e](const auto& w) { return w.first == e; });
    }

    void stopWalking(EntityId e) override {
        if (!walking(e)) return;
        std::erase_if(walkers, [e](const auto& w) { return w.first == e; });
        if (walkingBody(e)) physics->setVelocity(*scene, e, {0.0f, 0.0f});
    }

    // A moving body walks by velocity (physics keeps it out of walls and other objects).
    const physics::BodyId* walkingBody(EntityId e) const {
        const scene::RigidBody2D* rb = scene->exists(e) ? scene->get<scene::RigidBody2D>(e) : nullptr;
        if (!physics || !physics->world() || !rb || !physics->world()->isValid(rb->body) ||
            rb->type == physics::BodyType::Static)
            return nullptr;
        return &rb->body;
    }

    // After the tweens, before on_update: each walker moves on by this frame's game time.
    void runWalkers(float dt) {
        std::vector<EntityId> done;
        for (auto& [e, w] : walkers) {
            if (!scene->exists(e)) {
                done.push_back(e);
                continue;
            }
            const physics::BodyId* body = walkingBody(e);
            math::vec3 pos = api::entity_position(ctx, e);
            float step = w.speed * dt;
            // Waypoints already reached (within this frame's step for a body: it can't land on them exactly).
            const auto distance = [&](const math::vec3& p) { return std::hypot(p.x - pos.x, p.y - pos.y); };
            if (body) {
                while (w.next < w.points.size() && distance(w.points[w.next]) <= std::max(step, 1e-3f)) ++w.next;
                if (w.next >= w.points.size()) {
                    physics->setVelocity(*scene, e, {0.0f, 0.0f});
                    done.push_back(e);
                    continue;
                }
                const math::vec3 p = w.points[w.next];
                const float d = distance(p);
                physics->setVelocity(*scene, e, {(p.x - pos.x) / d * w.speed, (p.y - pos.y) / d * w.speed});
                continue;
            }
            while (step > 0.0f && w.next < w.points.size()) {
                const math::vec3 p = w.points[w.next];
                const float d = distance(p);
                if (d <= step) {
                    pos = {p.x, p.y, pos.z};
                    step -= d;
                    ++w.next;
                } else {
                    pos = {pos.x + (p.x - pos.x) / d * step, pos.y + (p.y - pos.y) / d * step, pos.z};
                    step = 0.0f;
                }
            }
            api::entity_set_position(ctx, e, pos);
            if (w.next >= w.points.size()) done.push_back(e);
        }
        for (const EntityId e : done) std::erase_if(walkers, [e](const auto& w) { return w.first == e; });
    }

    bool stopTween(i64 id, bool finish) override {
        TweenEntry* t = findTween(id);
        if (!t) return false;
        if (finish && scene->exists(t->spec.target)) {
            t->spec.plays = std::max(1, t->spec.plays); // a looping tween finishes its last play
            applyTween(*t, t->spec.seconds * t->spec.plays + 1.0);
        }
        endTween(id, finish);
        return true;
    }

    bool tweenRunning(i64 id) override { return findTween(id) != nullptr; }

    i32 stopTweens(EntityId target) override {
        i32 n = 0;
        for (TweenEntry& t : tweens)
            if (!t.dead && t.spec.target == target) {
                t.dead = true;
                releaseToken(t.lua, t.token);
                ++n;
            }
        return n;
    }

    // The script is gone: so are its timers and handlers (its language forgets its own).
    void dropCallbacks(u64 owner) {
        for (TimerEntry& t : timers)
            if (t.owner == owner && !t.dead) {
                t.dead = true;
                releaseToken(t.lua, t.token);
            }
        for (HandlerEntry& h : handlers)
            if (h.owner == owner && !h.dead) {
                h.dead = true;
                releaseToken(h.lua, h.token);
            }
        for (TweenEntry& t : tweens) // its tweens stop where they are
            if (t.owner == owner && !t.dead) {
                t.dead = true;
                releaseToken(t.lua, t.token);
            }
    }

    // A backend's code was replaced (C++ hot reload): its functions are gone with the old build.
    void dropCallbacks(const Backend* backend) {
        usize n = 0;
        for (const std::unique_ptr<Instance>& inst : instances) {
            if (inst->backend != backend) continue;
            for (const TimerEntry& t : timers) n += t.owner == inst->handle && !t.dead;
            for (const HandlerEntry& h : handlers) n += h.owner == inst->handle && !h.dead;
            dropCallbacks(inst->handle);
        }
        if (n > 0) log::warn("{} timer(s) and event handler(s) were dropped by the reload: start them again", n);
    }

    void pushValue(lua_State* T, const api::CallbackValue& v) {
        using K = api::CallbackValue::Kind;
        switch (v.kind) {
        case K::Nil: lua_pushnil(T); break;
        case K::Bool: lua_pushboolean(T, v.number != 0.0); break;
        case K::Number: lua_pushnumber(T, v.number); break;
        case K::String: lua_pushlstring(T, v.text.data(), v.text.size()); break;
        case K::Vector: lua_pushvector(T, v.vector.x, v.vector.y, v.vector.z); break;
        case K::Entity: pushEntity(T, v.entity); break;
        }
    }

    // Calls a callback back. Unknown: its owner can't take it any more (gone, or its code was reloaded); Skipped:
    // the owner is paused after an error (the callback is kept).
    using CallbackResult = Backend::CallbackResult;
    CallbackResult invoke(u64 owner, i64 id, i64 token, bool lua, const api::CallbackValue& value, bool last) {
        Instance* inst = owner ? byHandle(owner) : nullptr;
        if (owner && (!inst || inst->leaving)) return CallbackResult::Unknown;
        if (!lua) {
            const CallbackResult r =
                inst->created ? inst->backend->invokeCallback(owner, id, value, last) : CallbackResult::Unknown;
            if (r == CallbackResult::Unknown)
                log::warn("A timer or event handler of a script on '{}' was dropped: its code was reloaded",
                          scene->exists(inst->entity) ? scene->name(inst->entity) : std::string("a destroyed object"));
            return r;
        }
        lua_State* T = inst ? inst->thread : (console ? console : L);
        if (inst && (!inst->loaded || inst->failed || !T)) return CallbackResult::Skipped;
        {
            const LuaHeap::Unlimited unlimited(heap);
            lua_getref(T, static_cast<int>(token));
            if (lua_isthread(T, -1)) { // a run() coroutine waiting (M3-G step 5): it goes on
                lua_State* co = lua_tothread(T, -1);
                lua_pop(T, 1);
                if (lua_status(co) == LUA_YIELD) resume(co, inst, 0);
                return CallbackResult::Ran;
            }
            if (!lua_isfunction(T, -1)) {
                lua_pop(T, 1);
                return CallbackResult::Unknown;
            }
            pushValue(T, value);
        }
        if (!protectedCall(T, 1, 0) && inst) pause(*inst);
        return CallbackResult::Ran;
    }

    // --- Waiting in Lua (M3-G step 5): run(fn) is a coroutine; wait() parks it on a timer -------------

    int runsRef = LUA_NOREF; // a weak-keyed table of the coroutines run() made: only they may wait

    bool isRun(lua_State* co) {
        lua_getref(co, runsRef);
        lua_pushthread(co);
        lua_rawget(co, -2);
        const bool yes = lua_toboolean(co, -1);
        lua_pop(co, 2);
        return yes;
    }

    // Starts or continues a run() coroutine with the time budget; an error is a script error, and pauses the
    // script, like one in a callback.
    void resume(lua_State* co, Instance* inst, int nargs) {
        const double saved = deadline;
        deadline = budgetClock() + kCallBudgetSeconds;
        const bool enforced = std::exchange(heap.enforce, true);
        const int status = lua_resume(co, nullptr, nargs);
        heap.enforce = enforced;
        deadline = saved;
        if (status == LUA_YIELD) return; // waiting: a timer holds it
        lastCallOutOfMemory = status == LUA_ERRMEM;
        if (status == LUA_OK) {
            lua_settop(co, 0);
            return;
        }
        const char* msg = lua_tostring(co, -1);
        std::string text = msg ? msg : "unknown error";
        lua_settop(co, 0);
        if (lastCallOutOfMemory) {
            text = std::format("out of memory: Lua scripts may use {} MB between them", heap.limit >> 20);
            heap.freeing = collectMemory = true;
        }
        reportError(text);
        if (inst) pause(*inst);
    }

    void sweepCallbacks() {
        if (emitDepth > 0) return;
        std::erase_if(timers, [](const TimerEntry& t) { return t.dead; });
        std::erase_if(handlers, [](const HandlerEntry& h) { return h.dead; });
    }

    TimerEntry* findTimer(i64 id) {
        for (TimerEntry& t : timers)
            if (t.id == id) return &t;
        return nullptr;
    }

    // At the start of the update, before on_update: the timers due by now, earliest first (then in start order).
    // A repeating timer fires at most once a frame; one that fell behind skips to a whole interval from now.
    void runTimers() {
        sweepCallbacks();
        const double now = ctx.gameTime + kTimeSlack;
        std::vector<std::pair<double, i64>> due;
        for (const TimerEntry& t : timers) {
            if (t.dead) continue;
            if (t.dueFrame >= 0 ? ctx.frame >= t.dueFrame : t.due <= now)
                due.emplace_back(t.dueFrame >= 0 ? ctx.gameTime : t.due, t.id);
        }
        std::sort(due.begin(), due.end());
        for (const auto& [when, id] : due) {
            TimerEntry* t = findTimer(id);
            if (!t || t->dead) continue; // cancelled by an earlier one
            const bool last = t->interval <= 0.0;
            if (last) t->dead = true; // first: cancelling it from inside its call does nothing
            else {
                t->due += t->interval;
                if (t->due <= now) t->due = ctx.gameTime + t->interval;
            }
            const TimerEntry fire = *t; // the list may grow during the call
            const CallbackResult r = invoke(fire.owner, fire.id, fire.token, fire.lua, api::CallbackValue{}, last);
            if (last) releaseToken(fire.lua, fire.token);
            else if (r == CallbackResult::Unknown) cancelTimer(fire.id);
        }
        runDelayedDestroys(); // with the timers: an object destroyed after 2 s goes when a 2 s timer fires
        flushDestroyed();
        sweepCallbacks();
    }

    i32 emit(std::string_view name, const api::CallbackValue& value) override {
        if (emitDepth >= kMaxEmitDepth) {
            ctx.fail(std::format("events.emit('{}'): {} events inside one another. Is a handler emitting the event it "
                                 "handles?",
                                 name, kMaxEmitDepth));
            return 0;
        }
        std::vector<HandlerEntry> calls; // the handlers on now; ones added during the calls wait for the next emit
        for (const HandlerEntry& h : handlers)
            if (!h.dead && h.name == name) calls.push_back(h);
        i32 ran = 0;
        {
            const Nested nested(emitDepth);
            for (const HandlerEntry& h : calls) {
                const auto still = std::find_if(handlers.begin(), handlers.end(),
                                                [&](const HandlerEntry& x) { return x.id == h.id && !x.dead; });
                if (still == handlers.end()) continue; // turned off by an earlier handler
                const CallbackResult r = invoke(h.owner, h.id, h.token, h.lua, value, false);
                if (r == CallbackResult::Ran) ++ran;
                else if (r == CallbackResult::Unknown) unsubscribe(h.id);
            }
        }
        sweepCallbacks();
        return ran;
    }

    // --- Audio sources ---------------------------------------------------------------

    // What the listener (an entity, or kNoEntity) hears of a source: its volume and its side (D-209), and its surroundings (D-366).
    struct Heard {
        audio::Placed placed;
        float muffle = 0.0f, echo = 0.0f;
    };
    scene::Surroundings heardIn; // of the listener, this frame
    void look(EntityId listener) {
        heardIn = listener == kNoEntity ? scene::Surroundings{} : scene::surroundingsAt(*scene, scene->worldMatrix(listener).cols[3].xyz());
        audio->setEcho({.level = heardIn.echo, .seconds = heardIn.echoSeconds, .brightness = heardIn.brightness});
    }
    Heard heard(EntityId e, scene::AudioSource& src, EntityId listener, float dt) const {
        if (src.space == scene::SoundSpace::Everywhere) return {{.gain = src.volume, .pan = src.pan}};
        if (listener == kNoEntity) return {{.gain = src.volume, .pan = 0.0f}}; // nobody to be far from
        const math::mat4 ear = scene->worldMatrix(listener);
        math::vec3 to = scene->worldMatrix(e).cols[3].xyz() - ear.cols[3].xyz();
        math::vec3 right{1.0f, 0.0f, 0.0f}; // 2D: the screen's, however the listener is turned or flipped
        const bool flat = src.space == scene::SoundSpace::Position2D;
        if (flat) to.z = 0.0f;
        else if (const math::vec3 x = ear.cols[0].xyz(); math::length(x) > 0.0f) right = math::normalize(x);
        Heard h;
        h.placed = audio::place(math::length(to), math::dot(to, right),
                                {.inner = src.nearDistance, .outer = src.farDistance,
                                 .falloff = src.falloff == scene::SoundFalloff::Linear ? audio::Falloff::Linear : audio::Falloff::Natural,
                                 .panStrength = src.panStrength});
        const float loud = h.placed.gain;
        h.placed.gain *= src.volume;
        const float walls = std::clamp(src.wallMuffle, 0.0f, 1.0f);
        if (walls == 0.0f || loud <= 0.0f) {
            src.behind = -1.0f;
        } else if (flat ? ctx.physics && ctx.physics->world() : ctx.physics3D != nullptr) {
            const float is = (flat ? scene::wallBetween2D(*scene, ctx.physics, e, listener) : scene::wallBetween(*scene, ctx.physics3D, e, listener)) ? 1.0f : 0.0f;
            const float step = dt / 0.25f; // a quarter of a second from open to muffled, as one walks past a corner
            src.behind = src.behind < 0.0f ? is : std::clamp(is, src.behind - step, src.behind + step);
        }
        // Before there's physics to ask, as if behind one: opening up is heard less than closing.
        const float wall = walls * (src.behind < 0.0f && loud > 0.0f ? 1.0f : std::max(src.behind, 0.0f));
        h.muffle = 1.0f - (1.0f - wall) * (1.0f - heardIn.muffle);
        // Far away, one hears more of the room than of the sound itself.
        h.echo = std::clamp(src.echo, 0.0f, 1.0f) * std::min(1.0f / std::sqrt(std::max(loud, 1e-4f)), 3.0f);
        return h;
    }

    void playSource(EntityId e) {
        scene::AudioSource* a = scene->get<scene::AudioSource>(e);
        if (!a || !a->enabled || a->clip.empty()) return;
        scene::AudioSource& src = *a;
        if (!src.caption.empty() && src.volume > 0.0f) { // also without a sound device; not for what's too far to hear (D-382)
            const Heard h = heard(e, src, src.space == scene::SoundSpace::Everywhere ? kNoEntity : scene->audioListener(), 0.0f);
            if (h.placed.gain > 0.01f) scene::accessibility().caption(src.caption, 0.0f, {}, e.bits());
        }
        if (!audio) return;
        audio->stop({src.voice});
        static constexpr audio::Group kGroups[] = {audio::Group::Effects, audio::Group::Music, audio::Group::Voice};
        const usize g = static_cast<usize>(src.group);
        src.behind = -1.0f;
        const Heard h = heard(e, src, src.space == scene::SoundSpace::Everywhere ? kNoEntity : scene->audioListener(), 0.0f);
        src.voice = audio->play(src.clip, {.volume = h.placed.gain, .pitch = src.pitch, .pan = h.placed.pan, .loop = src.loop,
                                           .group = g < 3 ? kGroups[g] : audio::Group::Effects, .muffle = h.muffle, .echo = h.echo}).id;
    }

    void stopSource(EntityId e) {
        scene::AudioSource* a = scene->get<scene::AudioSource>(e);
        scene::accessibility().silence(e.bits());
        if (!audio || !a) return;
        audio->stop({a->voice});
        a->voice = 0;
    }

    void startSources(const std::vector<EntityId>& ids) {
        for (EntityId id : ids)
            if (const scene::AudioSource* a = scene->get<scene::AudioSource>(id);
                a && a->enabled && a->playOnStart && scene->isActiveInHierarchy(id))
                playSource(id);
    }

    // --- Spawn / destroy ------------------------------------------------------------

    // Scripts on a spawned copy start inside the spawn, so a script that spawns from on_start another that does
    // the same never ends. Both limits are far above what a game needs.
    static constexpr int kMaxSpawnDepth = 32;
    static constexpr int kMaxNestedSpawnsPerFrame = 1000;
    int spawnDepth = 0;
    int nestedSpawns = 0; // spawns made while another spawn was starting scripts, this frame

    // Counts one more spawn or add_script that may be nested in another; fails it (`what`, with `why`) past
    // the limits.
    bool mayNest(std::string_view what, std::string_view calls, std::string_view why) {
        if (spawnDepth > 0) ++nestedSpawns;
        if (spawnDepth < kMaxSpawnDepth && nestedSpawns <= kMaxNestedSpawnsPerFrame) return true;
        ctx.fail(std::format("{}: stopped after {}. {}", what,
                             spawnDepth >= kMaxSpawnDepth
                                 ? std::format("{} {} inside one another", kMaxSpawnDepth, calls)
                                 : std::format("{} {} from starting scripts in one frame", kMaxNestedSpawnsPerFrame,
                                               calls),
                             why));
        return false;
    }
    struct Nested {
        int& depth;
        explicit Nested(int& d) : depth(d) { ++depth; }
        ~Nested() { --depth; }
    };

    EntityId spawnCopy(EntityId templ, std::optional<math::vec3> position) {
        const LuaHeap::Unlimited unlimited(heap);
        if (!scene->exists(templ)) return kNoEntity;
        if (!mayNest("spawn", "spawns",
                     "Is a script that spawns when it starts spawning an object whose script spawns again?"))
            return kNoEntity;
        const Nested nested(spawnDepth);
        const EntityId parent = scene->parent(templ);
        const EntityId root = placeCopy(scene->subtree(templ), parent, scene->name(templ), position, std::nullopt);
        if (parent == kNoEntity) // a copy of an added scene's object goes when that scene is unloaded
            if (const auto it = addedBy.find(templ.bits()); it != addedBy.end()) addedBy[root.bits()] = it->second;
        startCopy(root);
        return root;
    }

    // `tree`'s copy under `parent`: named, active, placed (world position, 2D degrees). Not started yet.
    // `name` by value: a reference into the scene would dangle once the copy is made.
    EntityId placeCopy(const scene::Scene& tree, EntityId parent, std::string name,
                       std::optional<math::vec3> position, std::optional<float> degrees, const std::string& sharedPrefab = {}) {
        // A shared one keeps its link to the prefab, and gets the Guids that everyone else's has (D-399).
        const EntityId root = sharedPrefab.empty() ? scene->instantiate(tree, parent)
                                                   : scene::instantiatePrefab(*scene, tree, sharedPrefab, parent, sharedGuid ? *sharedGuid : Guid::generate());
        scene->info(root).name.clear(); // the copy doesn't take its own name: a prefab's first copy is "Bullet"
        scene->info(root).name = scene->uniqueName(name, parent);
        scene->info(root).active = true; // templates are often kept inactive
        if (position || degrees) {
            const math::mat4 w = scene->worldMatrix(root);
            const math::vec3 at = position.value_or(math::vec3{w.cols[3].x, w.cols[3].y, w.cols[3].z});
            if (degrees) scene->setWorldPose2D(root, {at.x, at.y}, math::radians(*degrees));
            const math::mat4 pw = parent != kNoEntity ? scene->worldMatrix(parent) : math::mat4::identity();
            scene->transform(root).position = math::transformPoint(math::inverse(pw), at); // keeps z
        }
        return root;
    }

    // A new copy's bodies, sounds and scripts: made, enabled, then started, right away.
    void startCopy(EntityId root) {
        std::vector<EntityId> created = subtreeIds(root);
        if (simulation)
            for (EntityId id : created) simulation->addEntity(*scene, id);
        startSources(created);
        // Scripts on the copy start right away: all made, all enabled, then all started.
        std::vector<std::pair<EntityId, Guid>> wanted;
        for (EntityId id : created)
            if (const scene::Scripts* list = scene->get<scene::Scripts>(id))
                for (const scene::ScriptEntry& entry : list->entries)
                    if (wants(id, entry)) wanted.emplace_back(id, entry.id);
        std::vector<Instance*> fresh;
        for (const auto& [id, script] : wanted) {
            if (!scene->exists(id) || find(id, script)) continue;
            const scene::Scripts* list = scene->get<scene::Scripts>(id);
            const scene::ScriptEntry* entry = list ? scene::findScript(*list, script) : nullptr;
            // Until the next sync places it, a new script runs after the ones that were here.
            if (entry && wants(id, *entry)) fresh.push_back(&createInstance(id, *entry, nextOrder++));
        }
        for (Instance* inst : fresh)
            if (!inst->gone && scene->exists(inst->entity)) setOn(*inst, scene->isActiveInHierarchy(inst->entity));
        run(fresh, Backend::Phase::Start, 0.0f);
    }

    // --- Prefabs and objects (M3-G step 7, D-179) -------------------------------------
    std::unordered_map<std::string, scene::Scene> prefabs; // read once per run
    std::vector<std::pair<double, EntityId>> delayedDestroy; // game time it goes at, the object

    EntityId instantiate(std::string_view path, std::optional<math::vec3> position, std::optional<float> degrees,
                         EntityId parent) override {
        const LuaHeap::Unlimited unlimited(heap);
        const std::string key(path);
        auto it = prefabs.find(key);
        if (it == prefabs.end()) {
            if (!key.ends_with(".prefab")) {
                ctx.fail(std::format("scene.instantiate: '{}' isn't a prefab (a .prefab asset)", path));
                return kNoEntity;
            }
            if (!sceneLoader) {
                ctx.fail("scene.instantiate: prefabs can't be loaded here");
                return kNoEntity;
            }
            std::string error;
            std::optional<scene::Scene> loaded = sceneLoader(key, error);
            if (!loaded || loaded->roots().empty()) {
                ctx.fail(std::format("scene.instantiate: can't open '{}': {}", path,
                                     !loaded ? (error.empty() ? "no such prefab" : error) : "it's empty"));
                return kNoEntity;
            }
            it = prefabs.emplace(key, std::move(*loaded)).first;
        }
        if (!mayNest("instantiate", "instantiates",
                     "Is a script that instantiates when it starts instantiating a prefab whose script does it again?"))
            return kNoEntity;
        const Nested nested(spawnDepth);
        const scene::Scene& prefab = it->second;
        // One root (a prefab has one); its name, the prefab's root's.
        const scene::Scene tree = prefab.roots().size() == 1 ? prefab : prefab.subtree(prefab.roots().front());
        const bool shared = std::ranges::any_of(tree.all(), [&tree](EntityId e) { return tree.has<scene::NetworkObject>(e); });
        if (shared && joined() && !makingShared) {
            ctx.fail(std::format("scene.instantiate: '{}' has a Network Object, and those are the host's to make; ask net.is_host() first", path));
            return kNoEntity;
        }
        const EntityId root = placeCopy(tree, parent, prefab.name(tree.roots().front()), position, degrees, shared ? key : std::string());
        startCopy(root);
        return root;
    }

    void destroyAfter(EntityId e, double seconds) override { delayedDestroy.emplace_back(ctx.gameTime + seconds, e); }

    bool rumble(u32 gamepadId, float low, float high, float seconds) override {
        return rumbleHandler && rumbleHandler(gamepadId, std::clamp(low, 0.0f, 1.0f), std::clamp(high, 0.0f, 1.0f), seconds);
    }

    void runDelayedDestroys() {
        if (delayedDestroy.empty()) return;
        const double now = ctx.gameTime + kTimeSlack;
        std::erase_if(delayedDestroy, [this, now](const std::pair<double, EntityId>& d) {
            if (!scene->exists(d.second)) return true;
            if (d.first > now) return false;
            destroy(d.second);
            return true;
        });
    }

    // The entity and its descendants, parents first.
    std::vector<EntityId> subtreeIds(EntityId root) const {
        std::vector<EntityId> out{root};
        for (usize i = 0; i < out.size(); ++i) {
            const std::vector<EntityId>& kids = scene->children(out[i]);
            out.insert(out.end(), kids.begin(), kids.end());
        }
        return out;
    }

    usize nextOrder = 0; // past every place sync() gave
    bool flushing = false;
    void flushDestroyed() {
        if (flushing) return; // the outer call takes what its callbacks add
        flushing = true;
        while (!pendingDestroy.empty() || !pendingRemoval.empty()) {
            std::vector<u64> removals;
            removals.swap(pendingRemoval);
            for (const u64 handle : removals)
                for (Instance* inst : existing())
                    if (inst->handle == handle) retire(*inst);
            std::vector<EntityId> ids;
            ids.swap(pendingDestroy);
            for (EntityId id : ids) {
                if (!scene->exists(id)) continue;
                for (EntityId d : subtreeIds(id)) {
                    for (Instance* inst : scriptsOn(d)) retire(*inst);
                    if (simulation) simulation->removeEntity(*scene, d);
                    stopSource(d);
                }
                scene->destroy(id);
            }
        }
        forgetReleased();
        freeMemory();
        flushing = false;
    }

    // --- Lua helpers ----------------------------------------------------------------

    static Impl* from(lua_State* L) { return static_cast<Impl*>(lua_callbacks(L)->userdata); }

    static void pushEntity(lua_State* L, EntityId id) {
        if (id == kNoEntity) {
            lua_pushnil(L);
            return;
        }
        auto* ref = static_cast<EntityRef*>(lua_newuserdata(L, sizeof(EntityRef)));
        ref->id = id;
        luaL_getmetatable(L, kEntityMeta);
        lua_setmetatable(L, -2);
    }

    static EntityId checkEntityId(lua_State* L, int idx) {
        return static_cast<EntityRef*>(luaL_checkudata(L, idx, kEntityMeta))->id;
    }

    // The entity at `idx`; raises a Lua error if it was destroyed.
    static EntityId checkEntity(lua_State* L, int idx) {
        const EntityId id = checkEntityId(L, idx);
        if (!from(L)->scene->exists(id)) luaL_error(L, "the entity was destroyed");
        return id;
    }

    static math::vec3 checkVec(lua_State* L, int idx) {
        const float* v = luaL_checkvector(L, idx);
        return {v[0], v[1], v[2]};
    }
};

namespace {

using Impl = ScriptSystem::Impl;

// --- Entity userdata ------------------------------------------------------------------


// --- Components (D-035): any reflected component, field by field -------------------------

// A component of an entity, or a struct inside one (`path` walks nested struct
// fields). Every access looks the component up again, so a reference never
// dangles: it errors once the entity or the component is gone.
struct ComponentRef {
    EntityId entity;
    const reflect::TypeInfo* type;
    u8 depth;
    const reflect::FieldInfo* path[6];
};

// The component types scripts may use: reflected components, except the
// Scene-managed Hierarchy (Transient).
const reflect::TypeInfo* scriptableComponent(const char* name) { return api::scriptableComponent(name); }

void pushComponent(lua_State* L, EntityId e, const reflect::TypeInfo* type, const ComponentRef* parent = nullptr,
                   const reflect::FieldInfo* field = nullptr) {
    auto* ref = static_cast<ComponentRef*>(lua_newuserdata(L, sizeof(ComponentRef)));
    *ref = parent ? *parent : ComponentRef{e, type, 0, {}};
    if (field) ref->path[ref->depth++] = field;
    luaL_getmetatable(L, kComponentMeta);
    lua_setmetatable(L, -2);
}

ComponentRef& checkComponent(lua_State* L, int idx) {
    return *static_cast<ComponentRef*>(luaL_checkudata(L, idx, kComponentMeta));
}

// The object a reference points at, and its type.
std::pair<void*, const reflect::TypeInfo*> resolve(lua_State* L, const ComponentRef& ref) {
    scene::Scene& s = *Impl::from(L)->scene;
    if (!s.exists(ref.entity)) luaL_error(L, "the entity was destroyed");
    void* obj = ref.type->component->get(s.world(), ref.entity);
    if (!obj)
        luaL_error(L, "'%s' no longer has a %s", s.name(ref.entity).c_str(), std::string(ref.type->name).c_str());
    const reflect::TypeInfo* type = ref.type;
    for (u8 i = 0; i < ref.depth; ++i) {
        obj = ref.path[i]->get(obj);
        type = reflect::registry().find(ref.path[i]->type->type);
    }
    return {obj, type};
}

void pushValue(lua_State* L, const reflect::TypeDesc& t, void* v, const ComponentRef* owner, const reflect::FieldInfo* f);

void pushStructTable(lua_State* L, const reflect::TypeInfo& type, void* obj) {
    lua_createtable(L, 0, static_cast<int>(type.fields.size()));
    for (const reflect::FieldInfo& f : type.fields) {
        pushValue(L, *f.type, f.get(obj), nullptr, &f);
        const std::string key(f.name);
        lua_setfield(L, -2, key.c_str());
    }
}

void pushQuad(lua_State* L, const float* q) {
    lua_createtable(L, 0, 4);
    const char* keys[4] = {"x", "y", "z", "w"};
    for (int i = 0; i < 4; ++i) {
        lua_pushnumber(L, q[i]);
        lua_setfield(L, -2, keys[i]);
    }
}

// Pushes a field value. Nested structs inside a component are pushed as live
// references when `owner` is given, otherwise (inside lists) as plain tables.
void pushValue(lua_State* L, const reflect::TypeDesc& t, void* v, const ComponentRef* owner, const reflect::FieldInfo* f) {
    using reflect::Kind;
    switch (t.kind) {
    case Kind::Bool: lua_pushboolean(L, *static_cast<bool*>(v)); return;
    case Kind::Int: lua_pushnumber(L, static_cast<double>(reflect::readInt(t, v))); return;
    case Kind::Float: lua_pushnumber(L, reflect::readFloat(t, v)); return;
    case Kind::String: lua_pushstring(L, static_cast<std::string*>(v)->c_str()); return;
    case Kind::Vec2: {
        const auto& a = *static_cast<math::vec2*>(v);
        lua_pushvector(L, a.x, a.y, 0.0f);
        return;
    }
    case Kind::Vec3: {
        const auto& a = *static_cast<math::vec3*>(v);
        lua_pushvector(L, a.x, a.y, a.z);
        return;
    }
    case Kind::Vec4: pushQuad(L, &static_cast<math::vec4*>(v)->x); return;
    case Kind::Quat: pushQuad(L, &static_cast<math::quat*>(v)->x); return;
    case Kind::Guid: lua_pushstring(L, static_cast<Guid*>(v)->toString().c_str()); return;
    case Kind::Entity: Impl::pushEntity(L, *static_cast<EntityId*>(v)); return;
    case Kind::Enum: {
        const i64 n = reflect::readInt(t, v);
        const reflect::EnumInfo* info = reflect::registry().findEnum(t.type);
        const std::string_view name = info ? info->nameOf(n) : std::string_view{};
        if (name.empty()) lua_pushnumber(L, static_cast<double>(n));
        else lua_pushlstring(L, name.data(), name.size());
        return;
    }
    case Kind::Struct: {
        const reflect::TypeInfo* st = reflect::registry().find(t.type);
        if (!st) {
            lua_pushnil(L);
        } else if (owner && f && owner->depth < std::size(owner->path)) {
            pushComponent(L, owner->entity, owner->type, owner, f);
        } else {
            pushStructTable(L, *st, v);
        }
        return;
    }
    case Kind::Vector: { // a copy: assign the whole list to change it
        const usize n = t.vector.size(v);
        lua_createtable(L, static_cast<int>(n), 0);
        for (usize i = 0; i < n; ++i) {
            pushValue(L, *t.element, t.vector.at(v, i), nullptr, f);
            lua_rawseti(L, -2, static_cast<int>(i + 1));
        }
        return;
    }
    }
}

void setValue(lua_State* L, int idx, const reflect::TypeDesc& t, void* v, const char* what);

void setStructFromTable(lua_State* L, int idx, const reflect::TypeInfo& type, void* obj) {
    luaL_checktype(L, idx, LUA_TTABLE);
    for (const reflect::FieldInfo& f : type.fields) {
        const std::string key(f.name);
        lua_getfield(L, idx, key.c_str());
        if (!lua_isnil(L, -1)) setValue(L, lua_gettop(L), *f.type, f.get(obj), key.c_str());
        lua_pop(L, 1);
    }
}

void readQuad(lua_State* L, int idx, float* out, const char* what) {
    if (!lua_istable(L, idx)) luaL_error(L, "%s: expected a table {x=, y=, z=, w=}", what);
    const char* keys[4] = {"x", "y", "z", "w"};
    for (int i = 0; i < 4; ++i) {
        lua_getfield(L, idx, keys[i]);
        if (lua_isnil(L, -1)) {
            lua_pop(L, 1);
            lua_rawgeti(L, idx, i + 1); // or {a, b, c, d}
        }
        if (!lua_isnumber(L, -1)) luaL_error(L, "%s: missing component %s", what, keys[i]);
        out[i] = static_cast<float>(lua_tonumber(L, -1));
        lua_pop(L, 1);
    }
}

void setValue(lua_State* L, int idx, const reflect::TypeDesc& t, void* v, const char* what) {
    using reflect::Kind;
    switch (t.kind) {
    case Kind::Bool:
        if (!lua_isboolean(L, idx)) luaL_error(L, "%s: expected a boolean", what);
        *static_cast<bool*>(v) = lua_toboolean(L, idx) != 0;
        return;
    case Kind::Int:
        if (!lua_isnumber(L, idx)) luaL_error(L, "%s: expected a number", what);
        reflect::writeInt(t, v, static_cast<i64>(std::llround(lua_tonumber(L, idx))));
        return;
    case Kind::Float:
        if (!lua_isnumber(L, idx)) luaL_error(L, "%s: expected a number", what);
        reflect::writeFloat(t, v, lua_tonumber(L, idx));
        return;
    case Kind::String:
        if (!lua_isstring(L, idx)) luaL_error(L, "%s: expected a string", what);
        *static_cast<std::string*>(v) = lua_tostring(L, idx);
        return;
    case Kind::Vec2: {
        const float* a = luaL_checkvector(L, idx);
        *static_cast<math::vec2*>(v) = {a[0], a[1]};
        return;
    }
    case Kind::Vec3: {
        const float* a = luaL_checkvector(L, idx);
        *static_cast<math::vec3*>(v) = {a[0], a[1], a[2]};
        return;
    }
    case Kind::Vec4: readQuad(L, idx, &static_cast<math::vec4*>(v)->x, what); return;
    case Kind::Quat: readQuad(L, idx, &static_cast<math::quat*>(v)->x, what); return;
    case Kind::Guid: {
        const auto g = Guid::parse(luaL_checkstring(L, idx));
        if (!g) luaL_error(L, "%s: not a Guid", what);
        *static_cast<Guid*>(v) = *g;
        return;
    }
    case Kind::Entity:
        *static_cast<EntityId*>(v) = lua_isnil(L, idx) ? kNoEntity : Impl::checkEntityId(L, idx);
        return;
    case Kind::Enum: {
        const reflect::EnumInfo* info = reflect::registry().findEnum(t.type);
        if (lua_type(L, idx) == LUA_TNUMBER) {
            reflect::writeInt(t, v, static_cast<i64>(lua_tonumber(L, idx)));
            return;
        }
        const char* name = luaL_checkstring(L, idx);
        const auto e = info ? info->valueOf(name) : std::nullopt;
        if (!e) luaL_error(L, "%s: unknown value '%s'", what, name);
        reflect::writeInt(t, v, *e);
        return;
    }
    case Kind::Struct: {
        const reflect::TypeInfo* st = reflect::registry().find(t.type);
        if (!st) luaL_error(L, "%s: unreflected struct", what);
        setStructFromTable(L, idx, *st, v);
        return;
    }
    case Kind::Vector: {
        luaL_checktype(L, idx, LUA_TTABLE);
        const usize n = static_cast<usize>(lua_objlen(L, idx));
        t.vector.resize(v, 0); // elements start from their defaults
        t.vector.resize(v, n);
        for (usize i = 0; i < n; ++i) {
            lua_rawgeti(L, idx, static_cast<int>(i + 1));
            setValue(L, lua_gettop(L), *t.element, t.vector.at(v, i), what);
            lua_pop(L, 1);
        }
        return;
    }
    }
}

int componentIndex(lua_State* L) {
    const ComponentRef& ref = checkComponent(L, 1);
    const char* key = luaL_checkstring(L, 2);
    auto [obj, type] = resolve(L, ref);
    const reflect::FieldInfo* f = type ? type->field(key) : nullptr;
    if (!f) luaL_error(L, "%s has no field '%s'", type ? std::string(type->name).c_str() : "?", key);
    pushValue(L, *f->type, f->get(obj), &ref, f);
    return 1;
}

int componentNewIndex(lua_State* L) {
    const ComponentRef& ref = checkComponent(L, 1);
    const char* key = luaL_checkstring(L, 2);
    auto [obj, type] = resolve(L, ref);
    const reflect::FieldInfo* f = type ? type->field(key) : nullptr;
    if (!f) luaL_error(L, "%s has no field '%s'", type ? std::string(type->name).c_str() : "?", key);
    if (f->attributes.flag("ReadOnly")) luaL_error(L, "%s.%s is read-only", std::string(type->name).c_str(), key);
    setValue(L, 3, *f->type, f->get(obj), key);
    ++Impl::from(L)->sceneWrites;
    return 0;
}

int componentToString(lua_State* L) {
    const ComponentRef& ref = checkComponent(L, 1);
    const scene::Scene& s = *Impl::from(L)->scene;
    const std::string type(ref.type->name);
    lua_pushfstring(L, "%s(%s)", type.c_str(), s.exists(ref.entity) ? s.name(ref.entity).c_str() : "destroyed");
    return 1;
}

// --- Entity metatable ---------------------------------------------------------------------------------------
// API properties and methods come from the generated bindings (LuaApi.g.cpp, D-054); components by name from the
// registry (D-035).

// --- Lua: scripts finding each other (D-097) ---------------------------------------------------------------

// "Scripts/health.lua" is also "health".
bool namesScript(std::string_view source, std::string_view name) {
    if (source == name) return true;
    std::string_view file = source.substr(source.find_last_of('/') + 1);
    return file.substr(0, file.find_last_of('.')) == name;
}

// A script is, to another, its environment: its top-level variables and functions.
void pushScript(lua_State* L, const Instance& inst) {
    lua_rawcheckstack(inst.thread, 1);
    lua_pushvalue(inst.thread, LUA_GLOBALSINDEX);
    lua_xmove(inst.thread, L, 1);
}

// e:script(name): the object's first Lua script of that name, or nil.
int entityScript(lua_State* L) {
    Impl* m = Impl::from(L);
    const EntityId e = Impl::checkEntity(L, 1);
    const std::string name = luaL_checkstring(L, 2);
    for (const Instance* inst : m->scriptsOf(e, scene::ScriptLanguage::Lua))
        if (namesScript(inst->source, name)) {
            pushScript(L, *inst);
            return 1;
        }
    lua_pushnil(L);
    return 1;
}

// e:add_script(path): adds and starts it; returns it (nil if it didn't load, or outside Play).
int entityAddScript(lua_State* L) {
    Impl* m = Impl::from(L);
    const EntityId e = Impl::checkEntity(L, 1);
    const std::string path = luaL_checkstring(L, 2);
    const u64 handle = m->addScript(e, scene::ScriptLanguage::Lua, path);
    lua::raise(L);
    if (handle)
        for (const Instance* inst : m->scriptsOn(e))
            if (inst->handle == handle) {
                pushScript(L, *inst);
                return 1;
            }
    lua_pushnil(L);
    return 1;
}

// e:remove_script(script or name): true if the object had it.
int entityRemoveScript(lua_State* L) {
    Impl* m = Impl::from(L);
    const EntityId e = Impl::checkEntity(L, 1);
    if (lua_istable(L, 2)) {
        for (Instance* inst : m->scriptsOn(e)) {
            if (!Impl::usable(inst) || !inst->isLua()) continue;
            pushScript(L, *inst);
            const bool same = lua_rawequal(L, 2, -1) != 0;
            lua_pop(L, 1);
            if (same) {
                m->remove(*inst);
                lua_pushboolean(L, 1);
                return 1;
            }
        }
        lua_pushboolean(L, 0);
        return 1;
    }
    const std::string name = luaL_checkstring(L, 2);
    if (const scene::Scripts* list = m->scene->get<scene::Scripts>(e))
        for (const scene::ScriptEntry& entry : list->entries) {
            if (entry.language != scene::ScriptLanguage::Lua || !namesScript(entry.path, name)) continue;
            if (Instance* inst = m->find(e, entry.id)) m->remove(*inst);
            else scene::removeScript(*m->scene, e, Guid(entry.id)); // never made: only the list has it
            lua_pushboolean(L, 1);
            return 1;
        }
    lua_pushboolean(L, 0);
    return 1;
}

// --- timer and events (M3-G step 4, D-176): Lua's shape over the Internal timer_* / events_* functions --------

int timerStart(lua_State* L, bool repeat) {
    Impl* m = Impl::from(L);
    const double seconds = luaL_checknumber(L, 1);
    luaL_checktype(L, 2, LUA_TFUNCTION);
    const int ref = lua_ref(L, 2);
    const i64 id = api::timer_start(m->ctx, static_cast<i64>(Impl::scriptOf(L)), seconds, repeat, ref);
    if (id == 0) {
        lua_unref(L, ref);
        lua::raise(L);
    }
    lua_pushnumber(L, static_cast<double>(id));
    return 1;
}

int timerAfter(lua_State* L) { return timerStart(L, false); }
int timerEvery(lua_State* L) { return timerStart(L, true); }

int timerCancel(lua_State* L) {
    lua_pushboolean(L, api::timer_cancel(Impl::from(L)->ctx, static_cast<i64>(luaL_checknumber(L, 1))));
    return 1;
}

int eventsOn(lua_State* L) {
    Impl* m = Impl::from(L);
    const char* name = luaL_checkstring(L, 1);
    luaL_checktype(L, 2, LUA_TFUNCTION);
    const int ref = lua_ref(L, 2);
    const i64 id = api::events_on(m->ctx, static_cast<i64>(Impl::scriptOf(L)), name, ref);
    if (id == 0) {
        lua_unref(L, ref);
        lua::raise(L);
    }
    lua_pushnumber(L, static_cast<double>(id));
    return 1;
}

int eventsOff(lua_State* L) {
    lua_pushboolean(L, api::events_off(Impl::from(L)->ctx, static_cast<i64>(luaL_checknumber(L, 1))));
    return 1;
}

int eventsEmit(lua_State* L) {
    Impl* m = Impl::from(L);
    size_t length = 0;
    const char* name = luaL_checklstring(L, 1, &length);
    using K = api::CallbackValue::Kind;
    K kind = K::Nil;
    double number = 0.0;
    math::vec3 vector{};
    EntityId entity = kNoEntity;
    std::string_view text;
    switch (lua_type(L, 2)) {
    case LUA_TNONE:
    case LUA_TNIL: break;
    case LUA_TBOOLEAN:
        kind = K::Bool;
        number = lua_toboolean(L, 2) ? 1.0 : 0.0;
        break;
    case LUA_TNUMBER:
        kind = K::Number;
        number = lua_tonumber(L, 2);
        break;
    case LUA_TSTRING: {
        kind = K::String;
        size_t n = 0;
        const char* str = lua_tolstring(L, 2, &n);
        text = std::string_view(str, n);
        break;
    }
    case LUA_TVECTOR:
        kind = K::Vector;
        vector = Impl::checkVec(L, 2);
        break;
    case LUA_TUSERDATA:
        kind = K::Entity;
        entity = Impl::checkEntityId(L, 2);
        break;
    default:
        luaL_error(L, "events.emit: a value is nil, a boolean, a number, a string, a vector or an entity (got a %s; "
                      "send a table's parts, or a string)",
                   luaL_typename(L, 2));
    }
    const i32 ran = api::events_emit(m->ctx, std::string_view(name, length), static_cast<i32>(kind), number, vector,
                                     entity, text);
    lua::raise(L);
    lua_pushnumber(L, ran);
    return 1;
}

// --- run / wait (M3-G step 5): Lua's waiting, on run() coroutines parked on timers ------------------------------

// run(fn, ...): calls fn(...) as a coroutine that may wait; it runs at once, up to its first wait.
int luaRun(lua_State* L) {
    Impl* m = Impl::from(L);
    luaL_checktype(L, 1, LUA_TFUNCTION);
    const int nargs = lua_gettop(L) - 1;
    lua_State* co = lua_newthread(L); // shares L's globals, so the same script owns what it starts
    lua_getref(L, m->runsRef);
    lua_pushvalue(L, -2);
    lua_pushboolean(L, 1);
    lua_rawset(L, -3);
    lua_pop(L, 1);
    lua_insert(L, 1);              // the thread stays on L's stack while it first runs
    lua_xmove(L, co, nargs + 1);   // the function and its arguments
    m->resume(co, m->byHandle(Impl::scriptOf(L)), nargs);
    return 0;
}

// The coroutine `L` parks on a timer (`id`, from starting it with `ref`) and yields; an error outside run().
int parkRun(lua_State* L, int ref, i64 id) {
    if (id == 0) {
        lua_unref(L, ref);
        lua::raise(L);
    }
    return lua_yield(L, 0);
}

void checkRun(lua_State* L, Impl* m, const char* what) {
    if (!lua_isyieldable(L) || !m->isRun(L)) luaL_error(L, "%s: only inside run(function() ... end)", what);
}

// wait(seconds): game time; 0 or none: until the next frame.
int luaWait(lua_State* L) {
    Impl* m = Impl::from(L);
    const double seconds = luaL_optnumber(L, 1, 0.0);
    checkRun(L, m, "wait");
    lua_pushthread(L);
    const int ref = lua_ref(L, -1);
    lua_pop(L, 1);
    return parkRun(L, ref, api::timer_start(m->ctx, static_cast<i64>(Impl::scriptOf(L)), seconds, false, ref));
}

// wait_frames(n): n updates (whatever the time scale). A second argument names the caller in errors (wait_until).
int luaWaitFrames(lua_State* L) {
    Impl* m = Impl::from(L);
    const double frames = luaL_checknumber(L, 1);
    checkRun(L, m, luaL_optstring(L, 2, "wait_frames"));
    lua_pushthread(L);
    const int ref = lua_ref(L, -1);
    lua_pop(L, 1);
    return parkRun(L, ref,
                   api::timer_frames(m->ctx, static_cast<i64>(Impl::scriptOf(L)), static_cast<i64>(frames), ref));
}

// timer.frames(n, fn): fn at the start of the update n frames from now.
// path.find(map, from, to, diagonal?) (M3-G step 17, D-189): the points as a table, or nil; on the Internal
// path_find / path_point.
int pathFind(lua_State* L) {
    Impl* m = Impl::from(L);
    const EntityId map = Impl::checkEntity(L, 1);
    const math::vec3 from = Impl::checkVec(L, 2), to = Impl::checkVec(L, 3);
    const bool diagonal = lua_isnoneornil(L, 4) ? true : lua_toboolean(L, 4);
    const i32 n = api::path_find(m->ctx, map, from, to, diagonal);
    if (m->ctx.failed()) lua::raise(L);
    if (n == 0) {
        lua_pushnil(L);
        return 1;
    }
    lua_createtable(L, n, 0);
    for (i32 i = 1; i <= n; ++i) {
        const math::vec3 p = api::path_point(m->ctx, i);
        lua_pushvector(L, p.x, p.y, p.z);
        lua_rawseti(L, -2, i);
    }
    return 1;
}

// tween.to(target, field, value, seconds, {ease, delay, plays, yoyo, on_done}) (M3-G step 12, D-184): Lua's shape
// over the Internal tween_start.
int tweenTo(lua_State* L) {
    Impl* m = Impl::from(L);
    const EntityId target = Impl::checkEntity(L, 1);
    const char* field = luaL_checkstring(L, 2);
    const bool isVector = lua_isvector(L, 3);
    if (!isVector && !lua_isnumber(L, 3)) luaL_typeerrorL(L, 3, "number or vector");
    const double number = isVector ? 0.0 : lua_tonumber(L, 3);
    const math::vec3 vector = isVector ? Impl::checkVec(L, 3) : math::vec3{};
    const double seconds = luaL_checknumber(L, 4);
    std::string ease = "linear";
    double delay = 0.0;
    i32 plays = 1;
    bool yoyo = false;
    int ref = 0;
    if (!lua_isnoneornil(L, 5)) {
        luaL_checktype(L, 5, LUA_TTABLE);
        lua_getfield(L, 5, "ease");
        if (!lua_isnil(L, -1)) ease = luaL_checkstring(L, -1);
        lua_getfield(L, 5, "delay");
        if (!lua_isnil(L, -1)) delay = luaL_checknumber(L, -1);
        lua_getfield(L, 5, "plays");
        if (!lua_isnil(L, -1)) plays = static_cast<i32>(luaL_checkinteger(L, -1));
        lua_getfield(L, 5, "yoyo");
        yoyo = lua_toboolean(L, -1);
        lua_pop(L, 4);
        lua_getfield(L, 5, "on_done");
        if (lua_isfunction(L, -1)) ref = lua_ref(L, -1);
        else if (!lua_isnil(L, -1)) luaL_error(L, "tween.to: on_done must be a function");
        lua_pop(L, 1);
    }
    const i64 id = api::tween_start(m->ctx, static_cast<i64>(Impl::scriptOf(L)), target, field, isVector, number, vector,
                                    seconds, ease, delay, plays, yoyo, ref);
    if (id == 0) {
        if (ref) lua_unref(L, ref);
        lua::raise(L);
    }
    lua_pushnumber(L, static_cast<double>(id));
    return 1;
}

int timerFrames(lua_State* L) {
    Impl* m = Impl::from(L);
    const double frames = luaL_checknumber(L, 1);
    luaL_checktype(L, 2, LUA_TFUNCTION);
    const int ref = lua_ref(L, 2);
    const i64 id = api::timer_frames(m->ctx, static_cast<i64>(Impl::scriptOf(L)), static_cast<i64>(frames), ref);
    if (id == 0) {
        lua_unref(L, ref);
        lua::raise(L);
    }
    lua_pushnumber(L, static_cast<double>(id));
    return 1;
}

// Written in Luau: a loop across waits.
constexpr const char* kWaitUntil = R"(
local wait_frames = ...
return function(condition)
    if type(condition) ~= "function" then error("wait_until: give it a function that returns true when done", 2) end
    while not condition() do wait_frames(1, "wait_until") end
end
)";

// pool.new(source) (M3-G step 7, D-179): objects reused instead of made and destroyed (bullets, coins, effects).
// The same as C#'s Pool (Ayana.Engine/Pool.cs) and C++'s Pool (Module.h).
constexpr const char* kPool = R"(
local Pool = {}
Pool.__index = Pool

-- An object: a released one switched back on (moved to `at`), else a new one.
function Pool.get(self, at)
    local free = self._free
    while #free > 0 do
        local e = table.remove(free)
        if e.exists then
            if at ~= nil then e.position = at end
            e.active = true
            return e
        end
    end
    if type(self._source) == "string" then return scene.instantiate(self._source, at) end
    return scene.spawn(self._source, at)
end

-- Switches the object off and keeps it for the next get().
function Pool.release(self, e)
    if typeof(e) ~= "Entity" then error("pool:release: give it an object", 2) end
    if not e.exists then return end
    for _, f in self._free do
        if f == e then return end -- already released
    end
    e.active = false
    table.insert(self._free, e)
end

-- How many released objects wait for get().
function Pool.available(self)
    local n = 0
    for _, e in self._free do
        if e.exists then n += 1 end
    end
    return n
end

table.freeze(Pool)

return table.freeze({
    new = function(source)
        if type(source) ~= "string" and typeof(source) ~= "Entity" then
            error("pool.new: give it a prefab path or a template object", 2)
        end
        return setmetatable({_source = source, _free = {}}, Pool)
    end,
})
)";

int entityIndex(lua_State* L) {
    Impl* m = Impl::from(L);
    const char* key = luaL_checkstring(L, 2);
    if (!std::strcmp(key, "exists")) { // the one member a destroyed object still has (M3-G step 7)
        lua_pushboolean(L, m->scene->exists(Impl::checkEntityId(L, 1)));
        return 1;
    }
    const EntityId e = Impl::checkEntity(L, 1);
    if (lua::entityIndex(L, e, key)) return 1;
    for (const luaL_Reg& r : {luaL_Reg{"script", entityScript}, luaL_Reg{"add_script", entityAddScript},
                              luaL_Reg{"remove_script", entityRemoveScript}})
        if (!std::strcmp(key, r.name)) {
            lua_pushcfunction(L, r.func, r.name);
            return 1;
        }
    if (const reflect::TypeInfo* ct = scriptableComponent(key)) { // e.SpriteRenderer: the component or nil
        if (ct->component->has(m->scene->world(), e)) pushComponent(L, e, ct);
        else lua_pushnil(L);
        return 1;
    }
    luaL_error(L, "Entity has no member '%s'", key); // doesn't return
}

int entityNewIndex(lua_State* L) {
    const EntityId e = Impl::checkEntity(L, 1);
    const char* key = luaL_checkstring(L, 2);
    if (!lua::entityNewIndex(L, e, key)) luaL_error(L, "Entity member '%s' can't be set", key);
    ++Impl::from(L)->sceneWrites;
    return 0;
}

int entityEq(lua_State* L) {
    lua_pushboolean(L, Impl::checkEntityId(L, 1) == Impl::checkEntityId(L, 2));
    return 1;
}

int entityToString(lua_State* L) {
    const EntityId id = Impl::checkEntityId(L, 1);
    const scene::Scene& s = *Impl::from(L)->scene;
    lua_pushfstring(L, "Entity(%s #%d)", s.exists(id) ? s.name(id).c_str() : "destroyed", static_cast<int>(id.index));
    return 1;
}

// vec(x, y, z): Luau's vector type (a Lua helper, not part of the API).
// range(value, min, max, step?): the value. The rest is for the Inspector's slider, which reads it from the source (D-317).
int luaRange(lua_State* L) {
    luaL_checknumber(L, 1);
    luaL_checknumber(L, 2);
    luaL_checknumber(L, 3);
    lua_settop(L, 1);
    return 1;
}

int luaVec(lua_State* L) {
    lua_pushvector(L, static_cast<float>(luaL_optnumber(L, 1, 0.0)), static_cast<float>(luaL_optnumber(L, 2, 0.0)),
                   static_cast<float>(luaL_optnumber(L, 3, 0.0)));
    return 1;
}


void interrupt(lua_State* L, int gc) {
    if (gc >= 0) return; // GC safepoints
    Impl* m = Impl::from(L);
    if (m->deadline > 0.0 && budgetClock() > m->deadline) {
        m->deadline = 0.0;
        luaL_error(L, "script ran for more than %.0f s (endless loop?)", kCallBudgetSeconds);
    }
}

} // namespace

// --- What the generated Lua bindings use (LuaGlue.h) -----------------------------------------------------------

namespace lua {

api::Context& context(lua_State* L) { return Impl::from(L)->ctx; }
EntityId checkEntity(lua_State* L, int idx) { return Impl::checkEntity(L, idx); }
math::vec3 checkVec(lua_State* L, int idx) { return Impl::checkVec(L, idx); }
math::vec2 checkVec2(lua_State* L, int idx) {
    const math::vec3 v = Impl::checkVec(L, idx);
    return {v.x, v.y};
}
void pushEntity(lua_State* L, EntityId e) { Impl::pushEntity(L, e); }
void pushVec(lua_State* L, const math::vec3& v) { lua_pushvector(L, v.x, v.y, v.z); }
void pushVec2(lua_State* L, const math::vec2& v) { lua_pushvector(L, v.x, v.y, 0.0f); }

void raise(lua_State* L) {
    api::Context& c = context(L);
    if (!c.failed()) return;
    const std::string error = c.takeError();
    luaL_error(L, "%s", error.c_str());
}

std::string joinArgs(lua_State* L, int first) {
    std::string out;
    const int n = lua_gettop(L);
    for (int i = first; i <= n; ++i) {
        usize len = 0;
        const char* s = luaL_tolstring(L, i, &len);
        if (i > first) out += ' ';
        out.append(s, len);
        lua_pop(L, 1);
    }
    return out;
}

// e:add("Light"): the component (the existing one if there is one). Lua returns the component itself.
int custom_entity_add(lua_State* L) {
    const EntityId e = Impl::checkEntity(L, 1);
    const char* name = luaL_checkstring(L, 2);
    api::entity_add(context(L), e, name);
    raise(L);
    pushComponent(L, e, scriptableComponent(name));
    return 1;
}

} // namespace lua

// --- ScriptSystem ----------------------------------------------------------------------

ScriptSystem::ScriptSystem() = default;
ScriptSystem::~ScriptSystem() { shutdown(); }

bool ScriptSystem::initialized() const { return m && m->L; }

void ScriptSystem::init(scene::Scene& scene, scene::SimulationSystem* simulation, const platform::InputState* input,
                        SourceLoader loader, audio::AudioEngine* audio) {
    shutdown(true);
    m = std::make_unique<Impl>();
    m->scene = &scene;
    if (simulation) { // a running game, not the Console
        if (!m_online || !m_online->boundTo(scene)) m_online = std::make_unique<Online>(scene);
        m_online->bind(m.get());
        m_online->setGame({"Ayana", versionString()});
        m->ctx.online = m_online.get();
    }
    m->simulation = simulation;
    m->physics = scene::systemOf<scene::PhysicsSystem2D>(simulation);
    m->input = input;
    m->loader = std::move(loader);
    m->audio = audio;
    m->ctx.scene = &scene;
    m->ctx.random = scene::PlanRandom((static_cast<u64>(std::random_device{}()) << 32) | std::random_device{}());
    m->ctx.simulation = simulation;
    m->ctx.physics = m->physics;
    m->ctx.physics3D = scene::systemOf<scene::Physics3D>(simulation);
    m->ctx.input = input;
    m->ctx.audio = audio;
    m->ctx.host = m.get();
    m->ctx.save = &m->saveData;
    m->ctx.analytics = &m->analytics;
    m->ctx.actions = &m->actions;
    m->ctx.debug = &m->debug;
    m->languageAtStart = scene::strings().language();
    m->animators.setLoader(m->loader);
    m->ctx.animators = &m->animators;
    m->ctx.animators3D = &m->animators3D;
    m->timelines.setLoader(m->loader);
    m->ctx.timelines = &m->timelines;
    m->animators3D.setPhysics(m->ctx.physics3D);
    m->ctx.navigation = &m->navigation;
    m->ctx.senses = &m->senses;
    m->senses.setPhysics(m->ctx.physics, m->ctx.physics3D);
    m->behaviors.setLoader(m->loader);
    m->behaviors.setSenses(&m->senses);
    m->ctx.behaviors = &m->behaviors;
    m->navigation.setPhysics(m->ctx.physics3D);
    m->ctx.terrains = &m->terrains;
    m->ctx.grounds = &m->grounds;
#ifdef NDEBUG
    m->ctx.debugDrawing = m_debugDrawing.value_or(false);
#else
    m->ctx.debugDrawing = m_debugDrawing.value_or(true);
#endif
    m->actions.define({});
    api::applyVolumes(m->ctx); // every group at full volume
    m->ctx.startTime = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    m->heap.limit = m_luaMemoryLimit;
    DFFlag::LuauGcHeapShrinkFix.value = true;
    lua_State* L = m->L = lua_newstate(&LuaHeap::allocate, &m->heap);
    lua_callbacks(L)->userdata = m.get();
    lua_callbacks(L)->interrupt = interrupt;
    luaL_openlibs(L);

    luaL_newmetatable(L, kEntityMeta);
    for (const luaL_Reg& r : {luaL_Reg{"__index", entityIndex}, luaL_Reg{"__newindex", entityNewIndex},
                              luaL_Reg{"__eq", entityEq}, luaL_Reg{"__tostring", entityToString}}) {
        lua_pushcfunction(L, r.func, r.name);
        lua_setfield(L, -2, r.name);
    }
    lua_pushstring(L, kEntityMeta);
    lua_setfield(L, -2, "__type");
    lua_pop(L, 1);

    luaL_newmetatable(L, kComponentMeta);
    for (const luaL_Reg& r : {luaL_Reg{"__index", componentIndex}, luaL_Reg{"__newindex", componentNewIndex},
                              luaL_Reg{"__tostring", componentToString}}) {
        lua_pushcfunction(L, r.func, r.name);
        lua_setfield(L, -2, r.name);
    }
    lua_pushstring(L, kComponentMeta);
    lua_setfield(L, -2, "__type");
    lua_pop(L, 1);
    scene::registerReflection();
    reflect::generated::register_scripting(reflect::registry()); // api::RaycastHit

    lua::registerApi(L); // the API's libraries and globals (generated from the manifest, D-054)
    lua_pushcfunction(L, luaVec, "vec");
    lua_setglobal(L, "vec");
    lua_pushcfunction(L, luaRange, "range");
    lua_setglobal(L, "range");
    // game.state: a table every script shares (score, flags, ...). It stays writable: only the library tables
    // themselves are frozen.
    lua_getglobal(L, "game");
    lua_newtable(L);
    lua_setfield(L, -2, "state");
    lua_pop(L, 1);
    // timer and events (M3-G step 4, D-176): written here, on the Internal timer_* / events_* functions.
    const auto library = [L](const char* name, std::initializer_list<luaL_Reg> fns) {
        lua_createtable(L, 0, static_cast<int>(fns.size()));
        for (const luaL_Reg& r : fns) {
            lua_pushcfunction(L, r.func, r.name);
            lua_setfield(L, -2, r.name);
        }
        lua_setreadonly(L, -1, true);
        lua_setglobal(L, name);
    };
    library("timer", {{"after", timerAfter}, {"every", timerEvery}, {"frames", timerFrames}, {"cancel", timerCancel}});
    // run / wait (M3-G step 5).
    lua_newtable(L); // the coroutines run() made, weakly
    lua_newtable(L);
    lua_pushstring(L, "k");
    lua_setfield(L, -2, "__mode");
    lua_setmetatable(L, -2);
    m->runsRef = lua_ref(L, -1);
    lua_pop(L, 1);
    for (const luaL_Reg& r : {luaL_Reg{"run", luaRun}, luaL_Reg{"wait", luaWait}, luaL_Reg{"wait_frames", luaWaitFrames}}) {
        lua_pushcfunction(L, r.func, r.name);
        lua_setglobal(L, r.name);
    }
    {
        std::string error;
        if (Impl::loadChunk(L, "=wait_until", kWaitUntil, error)) {
            lua_pushcfunction(L, luaWaitFrames, "wait_frames");
            lua_call(L, 1, 1);
            lua_setglobal(L, "wait_until");
        } else {
            log::error("wait_until: {}", error);
        }
    }
    library("events", {{"on", eventsOn}, {"off", eventsOff}, {"emit", eventsEmit}});
    library("path", {{"find", pathFind}}); // M3-G step 17
    library("json", {{"encode", lua::jsonEncode}, {"decode", lua::jsonDecode}}); // M3-G step 8
    lua_getglobal(L, "tween"); // the generated library (stop, finish, ...), plus to on the Internal tween_start
    lua_pushcfunction(L, tweenTo, "to");
    lua_setfield(L, -2, "to");
    lua_pop(L, 1);
    lua_getglobal(L, "net"); // the generated library, plus those that take any value (D-401)
    for (const luaL_Reg& r : {luaL_Reg{"set", lua::netSet}, luaL_Reg{"get", lua::netGet}, luaL_Reg{"send", lua::netSend}, luaL_Reg{"send_to", lua::netSendTo},
                              luaL_Reg{"send_all", lua::netSendAll}, luaL_Reg{"set_input", lua::netSetInput}, luaL_Reg{"input", lua::netInput}}) {
        lua_pushcfunction(L, r.func, r.name);
        lua_setfield(L, -2, r.name);
    }
    lua_pop(L, 1);
    lua_getglobal(L, "ai"); // and the same (D-411)
    lua_pushcfunction(L, lua::aiSet, "set");
    lua_setfield(L, -2, "set");
    lua_pushcfunction(L, lua::aiGet, "get");
    lua_setfield(L, -2, "get");
    lua_pop(L, 1);
    lua_newtable(L); // for the scripts of graphs that are watched (D-429)
    lua_pushcfunction(L, lua::flowAt, "at");
    lua_setfield(L, -2, "at");
    lua_pushcfunction(L, lua::flowValue, "value");
    lua_setfield(L, -2, "value");
    lua_setglobal(L, "flow");
    lua_getglobal(L, "save"); // the generated library, plus set / get on the Internal save_* functions
    for (const luaL_Reg& r : {luaL_Reg{"set", lua::saveSet}, luaL_Reg{"get", lua::saveGet}}) {
        lua_pushcfunction(L, r.func, r.name);
        lua_setfield(L, -2, r.name);
    }
    lua_pop(L, 1);
    {
        std::string error;
        if (Impl::loadChunk(L, "=pool", kPool, error)) {
            lua_call(L, 0, 1);
            lua_setglobal(L, "pool");
        } else {
            log::error("pool: {}", error);
        }
    }
    for (const char* const* lib = lua::kLibraries; *lib; ++lib) {
        lua_getglobal(L, *lib);
        lua_setreadonly(L, -1, true);
        lua_pop(L, 1);
    }
    if (m_openHostLibrary) {
        m_openHostLibrary(L);
        lua_setglobal(L, m_hostLibrary.c_str());
    }
    luaL_sandbox(L); // engine globals become read-only; scripts get their own via sandboxed threads

    m->console = lua_newthread(L);
    m->consoleRef = lua_ref(L, -1);
    lua_pop(L, 1);
    luaL_sandboxthread(m->console);
}

void ScriptSystem::shutdown(bool restarting) {
    if (m_online) m_online->bind(nullptr);
    if (!restarting) m_online.reset(); // leaves
    if (!m) return;
    if (std::string error; !m->saveData.flush(error)) log::error("{}", error); // save data is written as the game stops
    scene::strings().setLanguage(m->languageAtStart);
    scene::accessibility() = {};
    if (m->audio) { // the game's volumes and music end with it (the editor's own sounds play at full volume)
        m->audio->stop({m->ctx.music.voice});
        for (const api::Context::MusicTrack& t : m->ctx.musicLeaving) m->audio->stop({t.voice});
        for (const audio::Group g : {audio::Group::Effects, audio::Group::Music, audio::Group::Voice}) m->audio->setGroupVolume(g, 1.0f);
        m->audio->setEcho(audio::Echo{});
    }
    if (m->L) lua_close(m->L);
    m->scene->farCells().clear();
    m.reset();
}

void ScriptSystem::startScripts() {
    if (!initialized()) return;
    m->startSources(m->scene->all());
    m->running = true;
    m->syncScripts(); // every script is created and enabled before the first on_start
    const auto running = [this](Backend* backend) {
        usize n = 0;
        for (const Instance* inst : m->existing()) n += inst->backend == backend && inst->created;
        return n;
    };
    if (const usize lua = running(nullptr)) log::info("Scripts started: {}", lua);
    for (Backend* b : std::vector<Backend*>(m->backends)) b->scriptsStarted(running(b));
    m->flushDestroyed();
    if (!m_online) return;
    if (m_online->session.hosting()) return m_online->loaded(m->mainScene); // game.restart: for everyone
    const OnlineStart start = std::exchange(m_onlineStart, {});
    bool ok = true;
    if (start.kind == OnlineStart::Kind::Join) {
        ok = m_online->join({.address = start.address, .password = start.password, .playerName = start.name});
    } else if (start.kind != OnlineStart::Kind::Alone) {
        ok = m_online->host({.port = start.port, .players = start.players, .password = start.password, .playerName = start.name, .server = start.kind == OnlineStart::Kind::Server, .local = start.local});
        if (ok) m_online->loaded(m->mainScene);
        if (ok) log::info("Hosting a multiplayer game on port {}", m_online->session.port());
    }
    if (!ok) log::error("{}", m_online->problem());
}

void ScriptSystem::setOnlineStart(OnlineStart start) { m_onlineStart = std::move(start); }
bool ScriptSystem::online() const { return m_online && m_online->session.state() != net::State::Offline; }

ScriptSystem::OnlineStatus ScriptSystem::onlineStatus() const {
    OnlineStatus s;
    if (!m_online) return s;
    const net::Session& session = m_online->session;
    s.online = session.online();
    s.hosting = session.hosting();
    s.joining = session.state() == net::State::Joining || (session.state() == net::State::Joined && !m_online->shared.ready());
    s.port = s.hosting ? session.port() : u16{0};
    s.self = s.online ? session.self() : 0;
    s.problem = m_online->problem();
    if (s.online)
        for (const net::Player& p : session.players()) {
            const net::Quality q = p.id == session.self() ? net::Quality{.pingMs = 0} : session.quality(p.id);
            s.players.push_back({p.id, p.name, q.pingMs, q.lost});
        }
    const net::SharedScene::Traffic t = m_online->shared.traffic();
    s.objects = t.objects;
    s.bytesIn = t.bytesIn;
    s.bytesOut = t.bytesOut;
    s.error = m_online->shared.lastError();
    return s;
}

float ScriptSystem::runFrame(float dt, scene::SimulationSystem& simulation) {
    if (!initialized()) return dt;
    // Game time (D-175): the scale and pause asked for last frame apply to all of this one.
    api::Context& ctx = m->ctx;
    ctx.frameScale = ctx.paused ? 0.0f : ctx.realTime < ctx.hitStopUntil ? ctx.hitStopScale : ctx.timeScale; // hit-stop: D-279
    ctx.unscaledDelta = dt;
    ctx.realTime += dt;
    if (!ctx.paused) scene::accessibility().update(dt);
    m->analytics.update(dt);
    m->debug.expire(ctx.realTime); // last frame's shapes go, and the ones whose seconds are over
    ctx.delta = dt * ctx.frameScale;
    ctx.gameTime += ctx.delta;
    ++ctx.frame;
    dt = ctx.delta;
    if (!ctx.squashes.empty()) api::advanceSquashes(ctx); // D-279
    // One-shot effects that finished last frame (D-138): switched off, or removed like a script's destroy().
    for (const scene::EntityId id : m->scene->takeFinishedEffects()) {
        const scene::ParticleEmitter2D* e = m->scene->exists(id) ? m->scene->get<scene::ParticleEmitter2D>(id) : nullptr;
        if (!e) continue;
        if (e->whenDone == scene::ParticleEmitter2D::ParticleDone::Disable) m->scene->info(id).active = false;
        else if (e->whenDone == scene::ParticleEmitter2D::ParticleDone::Destroy) m->destroy(id);
    }
    if (m->ctx.online) {
        m->ctx.online->receive(m->ctx.unscaledDelta);
        m->ctx.online->beginFrame();
    }
    update(dt);
    // Tilemaps whose tiles scripts changed: their colliders follow before the step (M3-G step 16, D-188).
    for (const EntityId id : std::exchange(m->ctx.changedTilemaps, {})) simulation.rebuild(*m->scene, id);
    simulation.syncActive(*m->scene); // what this frame's scripts switched on or off
    simulation.step(*m->scene, dt, [this](float step) {
        if (m->ctx.online) m->ctx.online->beginStep();
        fixedUpdate(step);
    });
    if (m->ctx.online) m->ctx.online->endSteps();
    dispatchPhysicsEvents();
    lateUpdate(dt);
    m->actions.endFrame(m->ctx.inputEnabled ? m->ctx.input : nullptr); // for the next frame's action_pressed / released
    if (m->ctx.online) m->ctx.online->send(); // what this frame changed
    // Sprite animation (D-190): the animators move on, after the scripts set their parameters; then the events.
    m->animationEvents(m->animators.update(*m->scene, dt));
    m->animationEvents(m->animators3D.update(*m->scene, dt));
    // Procedural content (D-296): a Scatter or a Road whose rules a script changed is laid out again, on the colliders below.
    if (m->ctx.physics3D)
        scene::generateStale(*m->scene, [physics = m->ctx.physics3D](math::vec3 from, math::vec3 to) -> std::optional<scene::GroundHit> {
            if (const auto hit = physics->raycast(from, to)) return scene::GroundHit{hit->point, hit->normal};
            return std::nullopt;
        });
    // Audio (D-185): the music's fades, and Audio Sources' volume, pitch and place as scripts and physics left them.
    api::updateMusic(m->ctx);
    if (m->audio) {
        std::optional<EntityId> listener; // looked up only when a sound or a zone needs it
        if (m->scene->world().count<scene::AudioZone>() > 0) m->look(*(listener = m->scene->audioListener()));
        else if (m->heardIn.echo > 0.0f || m->heardIn.muffle > 0.0f) m->look(kNoEntity); // the last one went
        m->scene->world().view<scene::AudioSource>().each([&](EntityId e, scene::AudioSource& a) {
            if (a.voice == 0) return;
            if (!listener && a.space != scene::SoundSpace::Everywhere) listener = m->scene->audioListener();
            const Impl::Heard h = m->heard(e, a, listener.value_or(kNoEntity), dt);
            m->audio->setVolume({a.voice}, h.placed.gain);
            m->audio->setPan({a.voice}, h.placed.pan);
            m->audio->setMuffle({a.voice}, h.muffle);
            m->audio->setEcho({a.voice}, h.echo);
            m->audio->setPitch({a.voice}, a.pitch);
        });
    }
    // The camera as scripts left it this frame (D-183): the zoom and the shake's offset.
    m->scene->cameraEffects().zoom = m->ctx.cameraZoom;
    m->scene->cameraEffects().offset = api::cameraShakeOffset(m->ctx);
    if (dt > 0.0f) scene::updateCameraFollow(*m->scene, dt, m->ctx.screenSize, m->ctx.screenDensity);
    api::recordRewinds(m->ctx); // D-285: where things ended up this frame
    const auto streamStart = std::chrono::steady_clock::now();
    const bool streamed = m->streamWorlds(); // D-288: cells come and go with the scene requests
    processRequests(); // may shut this system down: nothing after it
    if (streamed && m)
        m->streaming.longestMs = std::max(m->streaming.longestMs, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - streamStart).count());
    return dt;
}

void ScriptSystem::sync() {
    if (!initialized()) return;
    m->syncScripts();
    m->flushDestroyed();
}

void ScriptSystem::playUiSounds(const std::vector<std::string>& sounds) {
    if (!m || !m->audio) return;
    for (const std::string& s : sounds) m->audio->play(s, {.volume = 1.0f, .pitch = 1.0f, .loop = false});
}

void ScriptSystem::queueUiEvents(const std::vector<scene::UiEvent>& events) {
    if (m) m->uiEvents.insert(m->uiEvents.end(), events.begin(), events.end());
}

void ScriptSystem::startPending() {
    if (initialized()) m->run(m->existing(), Backend::Phase::Start, 0.0f);
}

void ScriptSystem::update(float dt) {
    if (!initialized()) return;
    m->nestedSpawns = 0;
    ++m->updates;
    sync();
    for (Backend* b : std::vector<Backend*>(m->backends)) b->beginUpdate();
    {
        AYANA_PROFILE_SCOPE_IN(Game, "Timers and tweens");
        m->deliverUiEvents();
        m->runTimers(); // M3-G step 4: due timers, before on_update
        m->runTweens(); // M3-G step 12: then the tweens, so on_update sees where they are
        m->runWalkers(dt); // M3-G step 17: and the walking objects
        api::deliverTimelineEvents(m->ctx, m->timelines.update(*m->scene, dt, [this](EntityId e) { // D-365: and the timelines
                                       if (m->simulation) m->simulation->syncTransform(*m->scene, e);
                                   }));
        m->navigation.update(*m->scene, dt);
        for (const scene::SenseSystem::Event& ev : m->senses.update(*m->scene, dt)) { // D-410: so on_update knows what's in sight
            api::CallbackValue who;
            who.kind = api::CallbackValue::Kind::Entity;
            who.entity = ev.entity;
            m->ctx.host->emit(ev.noticed ? "noticed" : "lost", who);
        }
        api::runBehaviors(m->ctx, dt);
    }
    m->run(m->existing(), Backend::Phase::Update, dt);
    m->flushDestroyed();
    AYANA_PROFILE_SCOPE_IN(Game, "Lua garbage collection");
    lua_gc(m->L, LUA_GCSTEP, 0);
}

void ScriptSystem::fixedUpdate(float step) {
    if (!initialized()) return;
    m->run(m->existing(), Backend::Phase::FixedUpdate, step);
    m->flushDestroyed();
}

void ScriptSystem::lateUpdate(float dt) {
    if (!initialized()) return;
    m->run(m->existing(), Backend::Phase::LateUpdate, dt);
    m->flushDestroyed();
}

void ScriptSystem::dispatchPhysicsEvents() {
    if (!initialized() || !m->simulation) return;
    AYANA_PROFILE_SCOPE_IN(Game, "Physics events");
    using Ev = Backend::PhysicsEvent;
    using Kind = scene::PhysicsEvent::Kind;
    m->simulation->eachEvent([this](const scene::PhysicsEvent& e) {
        const auto [fn, kind] = [&]() -> std::pair<const char*, Ev> {
            switch (e.kind) {
            case Kind::TriggerEnter: return {"on_trigger_enter", Ev::TriggerEnter};
            case Kind::TriggerExit: return {"on_trigger_exit", Ev::TriggerExit};
            case Kind::CollisionEnter: return {"on_collision_enter", Ev::CollisionEnter};
            case Kind::CollisionExit: break;
            }
            return {"on_collision_exit", Ev::CollisionExit};
        }();
        if (e.a != kNoEntity) m->notify(e.a, fn, e.b, kind);
        if (e.b != kNoEntity) m->notify(e.b, fn, e.a, kind);
    });
    m->flushDestroyed();
}

ScriptSystem::ReloadResult ScriptSystem::reload(const std::string& path) {
    ReloadResult result;
    if (!initialized()) return result;
    m->collect = &result.diagnostics;
    m->collectPath = path;
    for (Instance* inst : m->existing()) {
        if (inst->gone || !inst->isLua() || inst->source != path) continue;
        ++result.instances;
        // Re-running the file redefines the callbacks; the instance's globals stay. (One that ran out of
        // memory has no globals left: it starts afresh.)
        const bool afresh = !inst->thread;
        if (afresh) m->makeThread(*inst);
        if (!m->loadInstance(*inst)) continue;
        if (afresh && inst->on) {
            inst->wasOn = true;
            m->call(*inst, "on_enable");
        }
        if (!inst->started) m->run({inst}, Backend::Phase::Start, 0.0f);
    }
    m->flushDestroyed();
    m->collect = nullptr;
    if (result.instances) {
        if (result.ok()) log::info("Reloaded {}", path);
        else log::warn("Reloaded {} with {} error(s)", path, result.diagnostics.size());
    }
    return result;
}

std::optional<Diagnostic> ScriptSystem::checkSyntax(const std::string& path, std::string_view source) {
    lua_State* L = luaL_newstate();
    std::string error;
    const bool ok = Impl::loadChunk(L, "=" + path, source, error);
    lua_close(L);
    if (ok) return std::nullopt;
    return parseLuaError(error).value_or(Diagnostic{path, 0, 0, DiagnosticSeverity::Error, {}, error});
}

void ScriptSystem::reloadAll() {
    if (!initialized()) return;
    std::vector<std::string> paths;
    for (const Instance* inst : m->existing())
        if (inst->isLua() && std::find(paths.begin(), paths.end(), inst->source) == paths.end())
            paths.push_back(inst->source);
    for (const std::string& p : paths) reload(p);
}

void ScriptSystem::setViewSize(math::vec2 size) {
    if (m) m->ctx.viewSize = size;
}

void ScriptSystem::setRestartHandler(std::function<void()> handler) {
    if (m) m->restartHandler = std::move(handler);
}

void ScriptSystem::setQuitHandler(std::function<void()> handler) {
    if (m) m->quitHandler = std::move(handler);
}

void ScriptSystem::setSceneLoader(SceneLoader loader, std::string current) {
    if (!m) return;
    m->sceneLoader = std::move(loader);
    m->mainScene = std::move(current);
}

void ScriptSystem::setPreloader(scene::AssetPreloader* preloader) {
    if (m) m->preloader = preloader;
}

StreamingStats ScriptSystem::streamingStats() const { return m ? m->streaming : StreamingStats{}; }

void ScriptSystem::setAssets(const assets::AssetDatabase* database) {
    if (!m) return;
    m->assets = m->ctx.assets = database;
    m->terrains.init(database);
    m->grounds.init(database);
    m->animators3D.setAssets(database);
    m->navigation.setAssets(database);
}

void ScriptSystem::showPictures(render::TextureCache& textures) const {
    if (m) m->animators.setTextures(&textures); // where pictures' pivots are (D-378)
    textures.setMade(m ? m->ctx.pictures : render::MadePictures{});
}

void ScriptSystem::setSaveFolder(const std::filesystem::path& folder) {
    if (!m) return;
    if (std::string error; !m->saveData.open(folder, error)) log::error("{}", error);
}

void ScriptSystem::setAnalytics(const assets::Project& project, bool send) {
    if (m) m->analytics.open({project.analyticsUrl, project.name, project.gameVersion, m->saveData.folder(), send});
}

void ScriptSystem::setSceneChangedHandler(std::function<void()> handler) {
    if (m) m->sceneChangedHandler = std::move(handler);
}

std::string ScriptSystem::currentScene() const { return m ? m->mainScene : std::string(); }

void ScriptSystem::setScreen(math::vec2 sizePixels, float density, math::vec2 pointerPixels) {
    if (!m) return;
    m->ctx.screenSize = sizePixels;
    m->ctx.screenDensity = density > 0.0f ? density : 1.0f;
    m->ctx.pointer = pointerPixels;
}

ScriptSystem::CursorRequest ScriptSystem::cursor() const {
    return m ? CursorRequest{m->ctx.cursorVisible, m->ctx.cursorLocked} : CursorRequest{};
}

void ScriptSystem::setRumbleHandler(RumbleHandler handler) {
    if (m) m->rumbleHandler = std::move(handler);
}

void ScriptSystem::setDebugDrawing(bool on) {
    m_debugDrawing = on;
    if (m) m->ctx.debugDrawing = on;
}

void ScriptSystem::drawDebug(render::RenderWorld& world, const render::Camera2D& camera, math::vec2 viewportPixels,
                             float density, render::TextureCache* textures, render::FontCache* fonts) const {
    if (m && m->ctx.debugDrawing) m->debug.emit(world, camera, viewportPixels, density, textures, fonts);
}

void ScriptSystem::drawDebug(render::RenderWorld& world, const render::Camera& camera, math::vec2 viewportPixels, float density,
                             render::FontCache* fonts) const {
    if (m && m->ctx.debugDrawing) m->debug.emit(world, camera, viewportPixels, density, fonts);
}

const scene::DebugDraw* ScriptSystem::debugDraw() const { return m ? &m->debug : nullptr; }

void ScriptSystem::setDisplay(const api::DisplaySettings& actual) {
    if (m) m->ctx.display = actual;
}
api::DisplaySettings ScriptSystem::display() const { return m ? m->ctx.display : api::DisplaySettings{}; }
u32 ScriptSystem::displayVersion() const { return m ? m->ctx.displayVersion : 0; }

void ScriptSystem::invalidateAnimation(std::string_view path) {
    if (!m) return;
    m->animators.invalidate(path);
    m->animators3D.invalidate(path);
    m->timelines.invalidate(path);
    m->behaviors.invalidate(path);
}

math::vec4 ScriptSystem::screenFade() const {
    if (!m) return {};
    const auto linear = [](float c) { return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f); };
    const math::vec3 c = m->ctx.fadeColor;
    return {linear(c.x), linear(c.y), linear(c.z), api::screenFadeAlpha(m->ctx)};
}

void ScriptSystem::drawScreenFade(render::RenderWorld& world, math::vec2 screenPixels, render::TextureCache* textures) const {
    const math::vec4 fade = screenFade();
    const render::CachedTexture* white = textures ? textures->white() : nullptr;
    if (fade.w <= 0.0f || !white) return;
    render::UiQuad q;
    q.texture = white->texture;
    q.rect = {0.0f, 0.0f, screenPixels.x, screenPixels.y};
    q.color = fade;
    world.ui.push_back(q);
}

void ScriptSystem::setInputActions(const assets::Project* project) {
    if (!m) return;
    std::vector<platform::InputActions::Definition> definitions;
    if (project)
        for (const assets::InputActionSetting& a : project->inputActions) {
            const auto kind = platform::InputActions::kindFromName(a.kind);
            if (!kind) {
                log::warn("input action '{}': the kind '{}' isn't button, axis or vector; it's left out", a.name, a.kind);
                continue;
            }
            definitions.push_back({a.name, *kind, a.bindings});
        }
    if (m_online && project) {
        const std::string mods = m->ctx.mods ? m->ctx.mods->fingerprint() : std::string();
        m_online->setGame({project->name, versionString() + (mods.empty() ? "" : " mods " + mods)});
    }
    for (const std::string& problem : m->actions.define(definitions)) log::warn("{}", problem);
    // The player's rebinds (input.rebind), kept in save data as "@input.<action>" = "binding, binding".
    for (const std::string& name : m->actions.names()) {
        const api::CallbackValue* saved = m->saveData.get("@input." + name);
        if (!saved || saved->kind != api::CallbackValue::Kind::String) continue;
        std::vector<std::string> bindings;
        std::istringstream list(saved->text);
        for (std::string b; std::getline(list, b, ',');)
            if (b.find_first_not_of(' ') != std::string::npos) bindings.push_back(b);
        for (const std::string& problem : m->actions.setBindings(name, bindings))
            log::warn("{} (a saved rebind; the rest are kept)", problem);
    }
    m->actions.endFrame(m->ctx.input); // what's held already isn't "pressed"
}

float ScriptSystem::gameTimeScale() const { return m && initialized() ? m->ctx.frameScale : 1.0f; }

void ScriptSystem::processRequests() {
    if (m && m->quitRequested) { // game.quit() wins over a restart asked for in the same frame
        m->quitRequested = false;
        m->restartRequested = false;
        if (m->quitHandler) m->quitHandler(); // may shut this system down: nothing after this line
        else log::info("game.quit(): nothing to quit here");
        return;
    }
    if (!m) return;
    if (!m->restartRequested) { // scene.load and friends (a restart drops them: it goes back to the first scene)
        if (!m->sceneRequests.empty()) m->applySceneRequests();
        return;
    }
    m->restartRequested = false;
    m->sceneRequests.clear();
    if (m->restartRefused) return;
    if (m->joined()) return log::warn("game.restart(): in a multiplayer game only the host's does something");
    // A restart asked for before the game has played a moment, run after run, is a loop: it would restart
    // every frame for ever. m_quickRestarts outlives the runs.
    m_quickRestarts = m->updates <= 2 ? m_quickRestarts + 1 : 0;
    if (m_quickRestarts > kMaxQuickRestarts) {
        m_quickRestarts = 0;
        m->restartRefused = true;
        log::error("game.restart() was called as the game started, {} times in a row: ignored from now on. Look "
                   "for a restart in on_start or on_update that nothing stops.",
                   kMaxQuickRestarts + 1);
        return;
    }
    if (m->restartHandler) m->restartHandler(); // may shut this system down: nothing after this line
}

void ScriptSystem::setInputEnabled(bool enabled) {
    if (m) m->ctx.inputEnabled = enabled;
}

ScriptSystem::Result ScriptSystem::execute(std::string_view source) {
    if (!initialized()) return {false, "scripting is not initialized"};
    lua_State* T = m->console;
    std::string error;
    // An expression first ("1 + 2", "scene.find('Cube').position"), then a statement.
    const std::string expr = "return " + std::string(source);
    const int top = lua_gettop(T);
    if (!Impl::loadChunk(T, "=console", expr, error) && !Impl::loadChunk(T, "=console", source, error))
        return {false, error};
    if (!m->protectedCall(T, 0, LUA_MULTRET, &error)) {
        lua_settop(T, top);
        m->flushDestroyed();
        return {false, error};
    }
    std::string text;
    const int n = lua_gettop(T) - top;
    for (int i = 1; i <= n; ++i) {
        usize len = 0;
        const char* s = luaL_tolstring(T, top + i, &len);
        if (i > 1) text += '\t';
        text.append(s, len);
        lua_pop(T, 1);
    }
    lua_settop(T, top);
    m->flushDestroyed();
    return {true, text};
}

void ScriptSystem::setHostLibrary(std::string name, std::function<void(lua_State*)> open) {
    m_hostLibrary = std::move(name);
    m_openHostLibrary = std::move(open);
}

const scene::SenseSystem* ScriptSystem::senses() const { return m ? &m->senses : nullptr; }
const scene::BehaviorSystem* ScriptSystem::behaviors() const { return m ? &m->behaviors : nullptr; }

void ScriptSystem::setMods(assets::Mods* mods) {
    if (m) m->ctx.mods = mods;
}

lua_State* ScriptSystem::hostState() { return m ? m->console : nullptr; }

u64 ScriptSystem::sceneWrites() const { return m ? m->sceneWrites : 0; }

std::optional<std::string> ScriptSystem::runFile(const std::string& path, std::string_view source) {
    if (!initialized()) return "scripting is not initialized";
    std::string error;
    if (!Impl::loadChunk(m->console, "=" + path, source, error)) return error;
    return call(m->console, 0, 0);
}

std::optional<std::string> ScriptSystem::call(lua_State* L, int arguments, int results) {
    if (!initialized()) return "scripting is not initialized";
    std::string error;
    const bool ok = m->protectedCall(L, arguments, results, &error);
    m->flushDestroyed();
    if (ok) return std::nullopt;
    return error;
}

void ScriptSystem::setLuaMemoryLimit(usize bytes) {
    m_luaMemoryLimit = bytes;
    if (m) m->heap.limit = bytes;
}

usize ScriptSystem::luaMemory() const { return m ? m->heap.used : 0; }

usize ScriptSystem::instanceCount() const {
    if (!m) return 0;
    usize n = 0;
    for (const Instance* inst : m->existing()) n += inst->isLua();
    return n;
}

// --- JSON values (headless playtests, D-055) ---------------------------------------------------------------------

namespace {

void appendJsonString(std::string& out, std::string_view s) {
    out += '"';
    for (const char ch : s) {
        const auto u = static_cast<unsigned char>(ch);
        switch (ch) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (u < 0x20) out += std::format("\\u{:04x}", u);
            else out += ch;
        }
    }
    out += '"';
}

void appendJsonNumber(std::string& out, double v) {
    if (!std::isfinite(v)) out += "null";
    else if (v == std::floor(v) && std::abs(v) < 1e15) out += std::format("{}", static_cast<i64>(v));
    else out += std::format("{:.9g}", v);
}

void toJson(lua_State* L, int idx, std::string& out, int depth) {
    idx = lua_absindex(L, idx);
    switch (lua_type(L, idx)) {
    case LUA_TNIL: out += "null"; return;
    case LUA_TBOOLEAN: out += lua_toboolean(L, idx) ? "true" : "false"; return;
    case LUA_TNUMBER: appendJsonNumber(out, lua_tonumber(L, idx)); return;
    case LUA_TSTRING: {
        usize len = 0;
        const char* s = lua_tolstring(L, idx, &len);
        appendJsonString(out, std::string_view(s, len));
        return;
    }
    case LUA_TVECTOR: {
        const float* v = lua_tovector(L, idx);
        out += '[';
        for (int i = 0; i < 3; ++i) {
            if (i) out += ", ";
            appendJsonNumber(out, static_cast<double>(v[i]));
        }
        out += ']';
        return;
    }
    case LUA_TTABLE: {
        if (depth > 4) {
            out += "\"<table>\"";
            return;
        }
        const int n = lua_objlen(L, idx);
        if (n > 0) { // an array
            out += '[';
            for (int i = 1; i <= n; ++i) {
                if (i > 1) out += ", ";
                lua_rawgeti(L, idx, i);
                toJson(L, -1, out, depth + 1);
                lua_pop(L, 1);
            }
            out += ']';
            return;
        }
        out += '{';
        bool first = true;
        lua_pushnil(L);
        while (lua_next(L, idx)) {
            if (!first) out += ", ";
            first = false;
            usize len = 0;
            lua_pushvalue(L, -2);
            const char* key = luaL_tolstring(L, -1, &len);
            appendJsonString(out, std::string_view(key, len));
            lua_pop(L, 2); // the tostring'd key and its copy
            out += ": ";
            toJson(L, -1, out, depth + 1);
            lua_pop(L, 1);
        }
        out += '}';
        return;
    }
    default: break;
    }
    if (lua_isuserdata(L, idx)) {
        lua_getmetatable(L, idx);
        luaL_getmetatable(L, kEntityMeta);
        const bool entity = lua_rawequal(L, -1, -2);
        lua_pop(L, 2);
        if (entity) {
            const EntityId id = static_cast<const EntityRef*>(lua_touserdata(L, idx))->id;
            const scene::Scene& s = *Impl::from(L)->scene;
            out += "{\"entity\": ";
            appendJsonString(out, s.exists(id) ? s.name(id) : std::string("destroyed"));
            out += '}';
            return;
        }
    }
    usize len = 0;
    const char* s = luaL_tolstring(L, idx, &len);
    appendJsonString(out, std::string_view(s, len));
    lua_pop(L, 1);
}

} // namespace

ScriptSystem::Result ScriptSystem::evaluateJson(std::string_view expression) {
    if (!initialized()) return {false, "scripting is not initialized"};
    lua_State* T = m->console;
    std::string error;
    const int top = lua_gettop(T);
    if (!Impl::loadChunk(T, "=watch", "return " + std::string(expression), error)) return {false, error};
    if (!m->protectedCall(T, 0, 1, &error)) {
        lua_settop(T, top);
        return {false, error};
    }
    std::string json;
    toJson(T, -1, json, 0);
    lua_settop(T, top);
    return {true, json};
}

void ScriptSystem::setScriptProperties(EntityId entity, const Guid& script, std::span<const scene::ScriptProperty> values) {
    if (!initialized()) return;
    for (Instance* inst : m->scriptsOn(entity)) {
        if (inst->id != script || inst->gone) continue;
        if (inst->backend) inst->backend->setScriptProperties(inst->handle, values);
        else if (inst->thread) m->setProperties(*inst, values);
    }
}

std::vector<scene::ScriptProperty> ScriptSystem::scriptProperties(EntityId entity, const Guid& script) {
    if (!initialized()) return {};
    for (Instance* inst : m->scriptsOn(entity)) {
        if (inst->id != script || inst->gone) continue;
        if (inst->backend) return inst->backend->scriptProperties(inst->handle, inst->source);
        if (!inst->thread) return {};
        std::vector<scene::ScriptProperty> out;
        lua_State* T = inst->thread;
        lua_getglobal(T, "properties");
        if (lua_istable(T, -1)) {
            lua_pushnil(T);
            while (lua_next(T, -2)) {
                scene::ScriptProperty p;
                bool shown = lua_type(T, -2) == LUA_TSTRING;
                switch (lua_type(T, -1)) {
                case LUA_TNUMBER: p.number = lua_tonumber(T, -1); break;
                case LUA_TBOOLEAN:
                    p.type = scene::ScriptValueType::Bool;
                    p.flag = lua_toboolean(T, -1) != 0;
                    break;
                case LUA_TSTRING:
                    p.type = scene::ScriptValueType::String;
                    p.text = lua_tostring(T, -1);
                    break;
                case LUA_TVECTOR: {
                    const float* v = lua_tovector(T, -1);
                    p.type = scene::ScriptValueType::Vector;
                    p.vector = {v[0], v[1], v[2]};
                    break;
                }
                default: shown = false;
                }
                if (shown) {
                    p.name = lua_tostring(T, -2);
                    out.push_back(std::move(p));
                }
                lua_pop(T, 1);
            }
        }
        lua_pop(T, 1);
        return out;
    }
    return {};
}

ScriptSystem::Result ScriptSystem::scriptVariableJson(EntityId entity, std::string_view variable) {
    if (!initialized()) return {false, "scripting is not initialized"};
    // The object's first Lua script that has the variable (else its first Lua script, for a null).
    lua_State* T = nullptr;
    const std::string name(variable);
    for (const Instance* inst : m->scriptsOn(entity)) {
        if (!inst->thread) continue;
        lua_getglobal(inst->thread, name.c_str()); // the script's own environment
        const bool has = !lua_isnil(inst->thread, -1);
        lua_pop(inst->thread, 1);
        if (has || !T) T = inst->thread;
        if (has) break;
    }
    if (!T) return {false, "the object runs no script"};
    lua_getglobal(T, name.c_str());
    std::string json;
    toJson(T, -1, json, 0);
    lua_pop(T, 1);
    return {true, json};
}

void ScriptSystem::setSimulatedTime(std::optional<double> seconds) {
    if (m) m->ctx.simulatedTime = seconds;
}

void ScriptSystem::seedRandom(i32 seed) {
    if (!initialized()) return;
    m->behaviors.seed(static_cast<u32>(seed) * 2654435761u + 1u);
    m->ctx.random = scene::PlanRandom(static_cast<u64>(static_cast<i64>(seed)));
    lua_State* L = m->L;
    lua_getglobal(L, "math");
    lua_getfield(L, -1, "randomseed");
    lua_pushinteger(L, seed);
    if (lua_pcall(L, 1, 0, 0) != LUA_OK) lua_pop(L, 1);
    lua_pop(L, 1);
}

void ScriptSystem::addBackend(Backend* backend) {
    if (m && std::find(m->backends.begin(), m->backends.end(), backend) == m->backends.end())
        m->backends.push_back(backend);
}

void ScriptSystem::removeBackend(Backend* backend) {
    if (!m) return;
    std::erase(m->backends, backend);
    for (Instance* inst : m->existing())
        if (inst->backend == backend) m->drop(*inst);
}

void ScriptSystem::replaceBackend(Backend* from, Backend* to) {
    if (!m) return;
    m->dropCallbacks(from); // the old build's functions go with it (D-176)
    std::replace(m->backends.begin(), m->backends.end(), from, to);
    for (const std::unique_ptr<Instance>& inst : m->instances)
        if (inst->backend == from) inst->backend = to;
}

api::Context& ScriptSystem::context() { return m->ctx; }

} // namespace ayana::scripting
