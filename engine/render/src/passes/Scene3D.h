#pragma once

#include "Post.h"
#include "Sprites.h"

namespace ayana::render {

// The 3D view: sky, opaque meshes, sprites, bloom, then the editor's grid.
class Scene3D {
public:
    Scene3D(Context& ctx, Sprites& sprites);
    ~Scene3D();
    void add(PassList& passes, const RenderWorld& world, const Camera& camera, const SceneTarget& scene, Bloom& bloom);

private:
    const GpuMesh* mesh(MeshId id) const;
    void fullscreen(rhi::CommandList& cmd, rhi::PipelineHandle pipeline, u32 frame);
    void drawMeshes(rhi::CommandList& cmd, const RenderWorld& world, u32 frame);

    Context& m_ctx;
    Sprites& m_sprites;
    rhi::PipelineHandle m_sky, m_meshes, m_grid;
    rhi::DescriptorSetHandle m_frameSet; // FrameUniforms, for the sky and the grid
    StorageRing m_objects;
    bool m_warnedObjects = false;
    GpuMesh m_cube, m_sphere;
};

} // namespace ayana::render
