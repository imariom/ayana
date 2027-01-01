#pragma once

#include "ayana/render/RenderWorld.h"
#include "ayana/render/Renderer.h"
#include "ayana/scene/Scene.h"

#include <functional>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ayana::render {
class TextureCache;
class ModelCache;
class MaterialCache;
class FontCache;
}

namespace ayana::scene {

// The cameras that draw into a picture in place of the screen (TODO 9.6, D-451): a monitor, a portal, a map. Each has a renderer of its own, as
// what it remembers from frame to frame is another view's.
class CameraPictures {
public:
    struct With {
        render::TextureCache& textures;
        render::ModelCache* models = nullptr;
        render::MaterialCache* materials = nullptr;
        render::FontCache* fonts = nullptr;
        std::span<const assets::SortingLayer> sortingLayers;
        bool antiAlias = true;
        float time = 0.0f; // seconds
        float density = 1.0f; // of the screen, for its parts
        // Scripts' draw.* for a part of the screen, through its camera.
        std::function<void(render::RenderWorld&, const render::Camera2D&, math::vec2 pixels)> debug2D;
        std::function<void(render::RenderWorld&, const render::Camera&, math::vec2 pixels)> debug3D;
    };
    CameraPictures();
    ~CameraPictures(); // shutdown() comes first, while the device is there

    // Once a frame, before the scene is made into a world to draw: the pictures have the sizes that their cameras ask for.
    void prepare(Scene& scene, render::TextureCache& textures, render::MaterialCache* materials);
    // Then, before the views that show them. `shared`: the 3D view's world, when there is one this frame; otherwise one is made if it's needed.
    void draw(rhi::Device& device, rhi::CommandList& cmd, Scene& scene, const With& with, render::RenderWorld* shared = nullptr);
    // A split screen (D-452): each of scene.screenParts() is drawn, then `whole` puts them together in `target`, with the UI of `world`. `world3D`: as `shared`.
    void drawParts(rhi::Device& device, rhi::CommandList& cmd, Scene& scene, const With& with, std::span<const Scene::ScreenPart> parts, render::Renderer& whole, rhi::Format format, const render::RenderWorld& world, render::RenderWorld* world3D,
                   rhi::TextureHandle target, u32 width, u32 height);
    void shutdown();
    std::vector<render::Renderer*> renderers(); // for shaders that change while the editor runs
    usize drawn() const { return m_drawn; } // in the last frame

private:
    struct View;
    struct Frame;
    View* viewOf(std::string key, rhi::Device& device, rhi::Format format, u32 width, u32 height);
    void drawView(View& view, Frame& frame, EntityId id, const CameraComponent& camera, bool onScreen);
    std::map<std::string, std::unique_ptr<View>, std::less<>> m_views; // by picture
    std::unique_ptr<render::RenderWorld> m_world;                      // 3D views', when no other has one
    usize m_drawn = 0;
};

} // namespace ayana::scene
