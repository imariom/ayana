#include "ayana/scene/CameraPictures.h"

#include "ayana/assets/Import.h"
#include "ayana/core/Log.h"
#include "ayana/core/Profile.h"
#include "ayana/render/MaterialCache.h"
#include "ayana/render/TextureCache.h"
#include "ayana/scene/Parallax.h"
#include "ayana/scene/Scene.h"
#include "ayana/scene/Ui.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace ayana::scene {

namespace {
constexpr rhi::Format kDrawnFormat = rhi::Format::RGBA8Unorm;
constexpr u64 kKeptFrames = 120; // one that's switched off for a moment needn't be made again
float srgbToLinear(float c) { return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f); } // as Scene.cpp
u32 sideOf(i32 pixels) { return static_cast<u32>(std::clamp(pixels, 16, 4096)); }

// The cameras that draw into a picture, each picture once: the first camera has it.
template <typename F>
void eachPicture(Scene& scene, F f) {
    std::vector<std::pair<EntityId, const CameraComponent*>> those;
    scene.world().view<CameraComponent>().each([&](EntityId id, const CameraComponent& c) {
        if (c.enabled && !c.drawsInto.empty() && scene.isActiveInHierarchy(id) && std::ranges::none_of(those, [&](const auto& t) { return t.second->drawsInto == c.drawsInto; })) those.emplace_back(id, &c);
    });
    for (const auto& [id, c] : those) f(id, *c);
}
} // namespace

struct CameraPictures::View {
    rhi::Device& device;
    explicit View(rhi::Device& d) : device(d) {}
    View(const View&) = delete;
    View& operator=(const View&) = delete;
    ~View() {
        if (drawn) device.destroy(drawn);
    }
    render::Renderer renderer;
    bool ready = false;
    rhi::TextureHandle drawn; // what the renderer draws; the picture is made from it, so a camera can see its own
    u32 width = 0, height = 0;
    render::RenderWorld world; // a 2D camera's: what's to be seen of it depends on where it is
    float due = -1.0f;         // when it's drawn next
    u32 skipped = 0;           // frames since it was drawn
    std::map<u64, u64> emitted; // by each of the 3D emitters, when it was drawn
    u64 lastFrame = 0;

    // Particles go on by what they'd have done in the frames that weren't drawn.
    void catchUp(render::RenderWorld& w) {
        std::map<u64, u64> now;
        for (render::ParticleDraw3D& p : w.particles3D) {
            now[p.id] = p.emitted + p.spawn;
            const auto before = emitted.find(p.id);
            if (skipped == 0) continue;
            p.dt *= static_cast<float>(skipped + 1);
            if (before == emitted.end() || before->second >= p.emitted) continue;
            const u32 missed = static_cast<u32>(std::min<u64>(p.emitted - before->second, p.maxParticles - std::min(p.spawn, p.maxParticles)));
            p.spawn += missed;
            p.emitted -= missed;
            p.head = (p.head % p.maxParticles + p.maxParticles - missed) % p.maxParticles;
        }
        emitted = std::move(now);
        skipped = 0;
    }
};

CameraPictures::CameraPictures() = default;
CameraPictures::~CameraPictures() = default;

std::vector<render::Renderer*> CameraPictures::renderers() {
    std::vector<render::Renderer*> out;
    for (auto& [path, v] : m_views)
        if (v->ready) out.push_back(&v->renderer);
    return out;
}

void CameraPictures::shutdown() {
    m_views.clear();
    m_world.reset();
}

void CameraPictures::prepare(Scene& scene, render::TextureCache& textures, render::MaterialCache* materials) {
    bool changed = false;
    eachPicture(scene, [&](EntityId, const CameraComponent& c) { changed |= textures.sizePicture(c.drawsInto, sideOf(c.pictureWidth), sideOf(c.pictureHeight)); });
    if (changed && materials) materials->picturesChanged();
}

void CameraPictures::draw(rhi::Device& device, rhi::CommandList& cmd, Scene& scene, const With& with, render::RenderWorld* shared) {
    m_drawn = 0;
    const u64 frame = device.frameNumber();
    bool made = false; // m_world, in this frame
    eachPicture(scene, [&](EntityId id, const CameraComponent& c) {
        const render::CachedTexture* picture = with.textures.get(c.drawsInto);
        if (!picture || picture->failed || !assets::isCameraPicture(c.drawsInto)) return;
        AYANA_PROFILE_SCOPE_IN(Render, "A camera's picture");
        std::unique_ptr<View>& slot = m_views[c.drawsInto];
        if (!slot) {
            slot = std::make_unique<View>(device);
            slot->ready = slot->renderer.init(device, kDrawnFormat);
        }
        View& v = *slot;
        v.lastFrame = frame;
        if (!v.ready) return;
        const bool resized = v.width != picture->width || v.height != picture->height;
        if (resized) {
            if (v.drawn) device.destroy(v.drawn);
            v.width = picture->width;
            v.height = picture->height;
            v.drawn = device.createTexture({.width = v.width, .height = v.height, .format = kDrawnFormat, .usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::Sampled, .debugName = "CameraPicture"});
        }
        if (c.picturesPerSecond > 0.0f && !resized) {
            const float every = 1.0f / c.picturesPerSecond;
            if (with.time < v.due && v.due - with.time <= every) { // further away, the clock has begun again
                ++v.skipped;
                return;
            }
            const bool onTime = with.time >= v.due && with.time < v.due + every; // keeps the beat
            v.due = (onTime ? v.due : with.time) + every;
        }
        const auto build = [&](render::RenderWorld& w, const math::vec4* seen, const ParallaxView* parallax) {
            w.sortingLayers = with.sortingLayers;
            w.antiAlias = with.antiAlias;
            scene.buildRenderWorld(w, &with.textures, with.models, seen, parallax, with.materials);
            w.drawGrid = false;
            w.time = with.time;
            drawWorldUi(scene, w, &with.textures, with.fonts);
        };
        if (render::Camera2D flat; scene.camera2D(id, flat, static_cast<float>(v.height))) {
            const math::vec4 seen = flat.visibleRect(v.width, v.height, 1.0f);
            const ParallaxView parallax = ParallaxView::of(flat, 1.0f);
            build(v.world, &seen, &parallax);
            v.world.ambient2D = {srgbToLinear(c.ambientColor.x), srgbToLinear(c.ambientColor.y), srgbToLinear(c.ambientColor.z)};
            v.world.bloomStrength = std::max(0.0f, c.bloomStrength);
            v.world.bloomSpread = c.bloomSpread;
            v.world.clearColor = {0.030f, 0.040f, 0.075f};
            v.renderer.render2D(cmd, v.world, flat, v.drawn, v.width, v.height, 1.0f);
        } else {
            if (!shared && !std::exchange(made, true)) {
                if (!m_world) m_world = std::make_unique<render::RenderWorld>();
                build(*m_world, nullptr, nullptr);
            }
            render::RenderWorld& w = shared ? *shared : *m_world;
            // What lies over the screen isn't in the picture, and the camera has a halo of its own.
            auto ui = std::exchange(w.ui, {});
            auto lines = std::exchange(w.lines, {});
            const auto filter = std::exchange(w.colorFilter, {});
            const float bloom = std::exchange(w.bloomStrength3D, std::max(0.0f, c.bloomStrength)), spread = std::exchange(w.bloomSpread3D, c.bloomSpread);
            const auto particles = w.particles3D;
            v.catchUp(w);
            render::Camera camera;
            scene.camera3D(id, camera);
            v.renderer.render(cmd, w, camera, v.drawn, v.width, v.height);
            w.particles3D = particles;
            w.ui = std::move(ui);
            w.lines = std::move(lines);
            w.colorFilter = filter;
            w.bloomStrength3D = bloom;
            w.bloomSpread3D = spread;
        }
        v.renderer.makePicture(cmd, v.drawn, picture->texture, v.width, v.height);
        ++m_drawn;
    });
    std::erase_if(m_views, [&](const auto& v) { return v.second->lastFrame + kKeptFrames < frame; });
}

} // namespace ayana::scene
