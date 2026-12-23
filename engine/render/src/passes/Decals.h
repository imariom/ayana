#pragma once

#include "Context.h"
#include "ayana/render/Frustum.h"
#include "ayana/render/LightGrid.h"

#include <vector>

namespace ayana::render {

// Pictures put onto surfaces (TODO 5.9, D-360). The boxes in view are sorted into the same cells as lights are, and the mesh shader looks through its
// cell's, before it lights the surface. Their pictures are copied into one texture array, a layer each.
class Decals {
public:
    explicit Decals(Context& ctx);
    ~Decals();

    static constexpr u32 kSize = 512, kMaxPictures = 64, kMaxDecals = 4096; // a picture's side; how many different ones; and decals in a view

    // Before the view's set and uniforms are made.
    void prepare(PassList& passes, FrameUniforms& fu, const RenderWorld& world, const Camera& camera, float aspect);

    const StorageRing& decals() const { return m_decals; }
    const StorageRing& cells() const { return m_cells; }
    rhi::TextureHandle pictures() const { return m_pictures ? m_pictures : m_none; }
    rhi::TextureHandle normals() const { return m_normals ? m_normals : m_none; }
    u32 count() const { return m_count; }

private:
    struct Layer {
        rhi::TextureHandle picture, normal;
        u64 used = 0; // the frame
        bool filled = false;
    };
    i32 layerFor(rhi::TextureHandle picture, rhi::TextureHandle normal); // -1: there's no room
    void fill(PassList& passes);

    Context& m_ctx;
    rhi::PipelineHandle m_color, m_plain;
    rhi::SamplerHandle m_sampler;
    rhi::DescriptorSetHandle m_params;
    rhi::TextureHandle m_none, m_pictures, m_normals;
    u32 m_room = 0;       // their layers
    bool m_fresh = false; // they've nothing in them yet
    std::vector<Layer> m_layers;
    StorageRing m_decals, m_cells;
    LightGrid m_grid;
    std::vector<const DecalDraw*> m_seen;
    std::vector<math::vec4> m_spheres;
    u32 m_count = 0;
    bool m_warned = false;
};

} // namespace ayana::render
