#pragma once

#include "Lights2D.h"

#include <initializer_list>
#include <map>
#include <tuple>

namespace ayana::render {

// 2D global illumination (TODO 4.22, D-297): radiance cascades over the light buffer (gi2d.slang). After the 2D lights
// have filled it: the occluders (the shadow casters, as fans of triangles, counted), the sprites unlit (the walls' color)
// and the emissive ones, drawn at its size; then in compute the scene (what each pixel gives off, and whether it stops
// light), a jump flood from what stops light, the cascades from the top down, and their light added to the buffer.
class Gi2D {
public:
    Gi2D(Context& ctx, Sprites& sprites);
    ~Gi2D();

    void add(PassList& passes, const RenderWorld& world, const math::mat4& viewProj, Lights2D::Target& light);

private:
    void resize(u32 width, u32 height);
    void drop();
    // A set of the layout with these storage textures in the places that change from pass to pass.
    // Brings textures to a state, from the one they were last left in this frame (as the passes are recorded).
    void to(rhi::CommandList& cmd, std::initializer_list<rhi::TextureHandle> textures, rhi::ResourceState state);
    std::map<u64, rhi::ResourceState> m_states;
    rhi::DescriptorSetHandle setFor(rhi::TextureHandle seedFrom, rhi::TextureHandle seedTo, rhi::TextureHandle above, rhi::TextureHandle here,
                                    rhi::TextureHandle light, rhi::TextureHandle direct);

    Context& m_ctx;
    Sprites& m_sprites;
    rhi::DescriptorSetLayoutHandle m_layout;
    rhi::PipelineHandle m_occluders, m_scene, m_seed, m_jump, m_gaps, m_cascade, m_apply;
    StorageRing m_corners;
    u32 m_width = 0, m_height = 0, m_cascadeWidth = 0, m_cascadeHeight = 0, m_cascades = 0;
    rhi::TextureHandle m_emission, m_albedo, m_covered;       // drawn
    rhi::TextureHandle m_sceneTex, m_seeds[2], m_rays[2], m_gapsTex; // computed
    std::map<std::tuple<u64, u64, u64, u64, u64, u64, u64>, rhi::DescriptorSetHandle> m_sets; // by what's in them, and the corners' ring
};

} // namespace ayana::render
