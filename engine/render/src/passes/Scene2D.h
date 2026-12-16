#pragma once

#include "Post.h"
#include "Water2D.h"

namespace ayana::render {

// The 2D view: lights, water reflections, the sprites with the water between them, and the editor's grid.
class Scene2D {
public:
    Scene2D(Context& ctx, Sprites& sprites);
    ~Scene2D();
    void add(PassList& passes, const RenderWorld& world, const Camera2D& camera, const SceneTarget& scene, float framebufferScale,
             Bloom& bloom);

private:
    void drawScene(rhi::CommandList& cmd, const RenderWorld& world, const Sprites::View& view);
    void drawGrid(rhi::CommandList& cmd, u32 uniforms);

    Context& m_ctx;
    Sprites& m_sprites;
    Lights2D m_lights;
    Water2D m_water;
    Lights2D::Target m_light; // the main view's
    std::vector<const Water2DDraw*> m_waters; // this view's visible surfaces, in draw order
    rhi::PipelineHandle m_grid;
    rhi::DescriptorSetHandle m_gridSet;
};

} // namespace ayana::render
