#pragma once

#include "Gi2D.h"
#include "Haze2D.h"
#include "PixelWorlds.h"

#include "Post.h"
#include "Water2D.h"
#include "Weather2D.h"

namespace ayana::render {

// The 2D view: lights, water reflections, the sprites with the water, haze and beams between them, and the editor's grid.
class Scene2D {
public:
    Scene2D(Context& ctx, Sprites& sprites);
    ~Scene2D();
    void add(PassList& passes, const RenderWorld& world, const Camera2D& camera, const SceneTarget& scene, float framebufferScale,
             Bloom& bloom);

private:
    void drawScene(rhi::CommandList& cmd, const RenderWorld& world, const Sprites::View& view);
    void drawGrid(rhi::CommandList& cmd, u32 uniforms);
    // The normal pass (D-278): which way each sprite pixel faces, for the light.
    void addNormals(PassList& passes, const RenderWorld& world, const math::mat4& viewProj, u32 width, u32 height);

    Context& m_ctx;
    Sprites& m_sprites;
    Lights2D m_lights;
    Gi2D m_gi; // D-297
    PixelWorlds m_pixelWorlds; // D-298
    std::vector<SpriteDraw> m_withWorlds; // the sprites and the pixel worlds, when there are some
    Water2D m_water;
    Haze2D m_haze; // D-356
    Weather2D m_weather; // D-447
    Lights2D::Target m_light;   // the main view's
    Lights2D::Target m_normals; // its normal buffer, while a sprite has a normal map (D-278)
    std::vector<const Water2DDraw*> m_waters; // this view's visible surfaces, in draw order
    rhi::PipelineHandle m_grid;
    rhi::DescriptorSetHandle m_gridSet;
};

} // namespace ayana::render
