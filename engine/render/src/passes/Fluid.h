#pragma once

#include "Context.h"
#include "Post.h"

#include <unordered_map>

namespace ayana::render {

// Fluid particles (TODO 4.19, D-294): each Fluid's particles live on the GPU by its id and are moved there by
// position-based fluids, once a frame however many views draw them (fluid.slang). Each view draws them as one surface:
// spheres' distances, smoothed, shaded over the scene (fluid_surface.slang).
class FluidPass {
public:
    explicit FluidPass(Context& ctx);
    ~FluidPass();

    void simulate(PassList& passes, const RenderWorld& world);
    // After the scene's pass: the fluids' surface over `scene.hdr`, hidden by `scene.depth` (which must be kept).
    void draw(PassList& passes, const RenderWorld& world, const SceneTarget& scene, u32 frame);
    void forgetOthers(const RenderWorld& world);

    // The constants a particle size gives: the smoothing radius, the density at rest and the relaxation.
    struct Tuning {
        float h = 0.0f, rest = 0.0f, epsilon = 0.0f;
    };
    static Tuning tuning(float radius);

private:
    struct State {
        u32 max = 0, generation = 0, active = 0;
        u32 cells = 0;
        rhi::BufferHandle position, predicted, velocity, cellCount, cellStart, sorted, placed, lambdas, deltas, stats, ordered;
        rhi::DescriptorSetHandle simSet, sphereSet;
        u64 simulated = ~0ull;
        std::unordered_map<u64, FluidSolid> before; // where what it meets was the last time it moved
        u32 sphereOffset = 0; // this view's Surface uniforms
    };
    State& stateOf(const FluidDraw& f);
    void drop(State& s);
    void prepareTargets(u32 width, u32 height);

    Context& m_ctx;
    rhi::DescriptorSetLayoutHandle m_simLayout, m_surfaceLayout;
    rhi::PipelineHandle m_emit, m_predict, m_clear, m_count, m_scan, m_scatter, m_lambda, m_delta, m_apply, m_finish, m_viscosity, m_stats, m_reorder;
    rhi::PipelineHandle m_sphere, m_blur, m_surface;
    std::unordered_map<u64, State> m_states;
    rhi::TextureHandle m_distances, m_sphereDepth, m_blurA, m_blurB; // this size's
    u32 m_width = 0, m_height = 0;
    rhi::DescriptorSetHandle m_blurASet, m_blurBSet, m_surfaceSet;
    rhi::TextureHandle m_surfaceSetDepth; // the scene depth the surface set has
    rhi::BufferHandle m_empty;            // a buffer for sets that read none
    u32 m_frameNumber = 0;
};

} // namespace ayana::render
