#pragma once

#include "Context.h"
#include "ayana/assets/Model.h"
#include "ayana/render/Frustum.h"
#include "ayana/render/Mesh.h"
#include "ayana/render/VirtualMesh.h"

#include <future>
#include <memory>
#include <span>
#include <vector>

namespace ayana::render {

// Virtualized geometry (TODO 4.14, D-289). A virtual mesh's clusters (VirtualMesh.h) stay on the GPU; for each view a
// compute pass picks those that its instances need, at the detail their pixels allow, and leaves out those outside the
// view; one indirect draw then draws them all. Finer levels' indices are written to the GPU as an instance first comes
// near enough to need them, a few megabytes a frame. Until then the finest that is there stands in.
//
// Only the built-in rock for now (MeshId::Rock), made on a worker thread when first drawn. The same mesh, cut at a few
// fixed errors, is an ordinary GpuMesh for what draws it the usual way: shadows, the early depth, see-through materials.
class VirtualGeometry {
public:
    explicit VirtualGeometry(Context& ctx);
    ~VirtualGeometry();

    // The ordinary mesh, once the virtual one is ready (asking starts making it); null until then.
    const GpuMesh* regular(MeshId id);
    bool building() const; // some mesh is still being made

    // One instance: its object, as Scene3D writes them for its draws.
    struct Instance {
        math::mat4 model;
        ObjectInstance object;
    };
    struct View {
        Frustum frustum{math::mat4::identity()};
        math::vec3 eye{};
        bool flat = false;
        float pixelsPerError = 0.0f; // at a distance of 1, or anywhere in a flat view
        float allowed = 0.5f;        // pixels
    };
    // Picks each instance's levels, writes in what they need, and adds the pass that picks their clusters. Then draw()
    // draws them, in this view's scene pass.
    void select(PassList& passes, MeshId id, std::span<const Instance> instances, const View& view);
    void draw(rhi::CommandList& cmd, u32 frame, rhi::DescriptorSetHandle viewSet, bool samples, bool wire = false);
    void forget(); // what select() prepared, at the start of a view

    // Clusters and triangles drawn, as the GPU last told (some frames ago).
    struct Drawn {
        u32 clusters = 0, triangles = 0;
    };
    Drawn drawn() const { return m_drawn; }

    // The pipeline needs the scene's layouts; made when first drawn.
    void setLayouts(rhi::DescriptorSetLayoutHandle maps, rhi::DescriptorSetLayoutHandle view) {
        m_mapsLayout = maps;
        m_viewLayout = view;
    }

private:
    struct Built {
        VirtualMeshData data;
        LargeMesh source;
        // The ordinary mesh: no finer than a sixteenth of the triangles (shadows and the early depth don't need more),
        // and its simpler versions.
        std::vector<u32> regular;
        std::vector<assets::ModelLevel> levels;
    };
    struct Mesh {
        std::shared_future<std::shared_ptr<const Built>> future;
        std::shared_ptr<const Built> built;
        GpuMesh regular;
        rhi::BufferHandle vertices, indices, clusters, visible, draw, drawn;
        u32 room = 0;          // in `visible`
        u32 leaf = 0;          // the finest level whose indices are there
        u64 loadedFrom = 0;    // the first index that's there; they're written from the last back
        u32 want = 0;          // the finest any instance wanted this frame
        std::vector<float> reach; // each level's: how far from the mesh's middle its error spheres reach
        rhi::DescriptorSetHandle selectSet, drawSet;
        rhi::BufferHandle selectSetFor; // the work ring's buffer it was made with
        rhi::BufferHandle drawSetFor;   // the objects ring's
    };
    static std::shared_future<std::shared_ptr<const Built>> rockFuture(); // made once for every renderer
    Mesh* ready(MeshId id);
    void load(Mesh& m, u64 indices); // writes up to this many more of the finer levels' indices
    rhi::PipelineHandle pipeline(bool samples, bool wire);

    Context& m_ctx;
    rhi::DescriptorSetLayoutHandle m_selectLayout, m_drawLayout, m_mapsLayout, m_viewLayout;
    rhi::PipelineHandle m_reset, m_select, m_finish;
    rhi::PipelineHandle m_draw[4]; // with 1 and 4 samples, then only the edges
    rhi::BufferHandle m_corners;    // indices 0 to 383
    StorageRing m_objects, m_work;
    std::unique_ptr<Mesh> m_rock;
    struct Prepared { // as select() left them: a later view may make others
        rhi::BufferHandle draw;
        rhi::DescriptorSetHandle set, objects;
    };
    std::vector<Prepared> m_prepared;
    Drawn m_drawn;
};

} // namespace ayana::render
