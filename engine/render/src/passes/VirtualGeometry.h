#pragma once

#include "Context.h"
#include "ayana/assets/VirtualMesh.h"
#include "ayana/render/Frustum.h"
#include "ayana/render/Mesh.h"

#include <future>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <tuple>
#include <vector>

namespace ayana::render {

// Virtualized geometry (TODO 4.14 and 5.11, D-289 and D-362). Of a virtual mesh (assets/VirtualMesh.h) the clusters are on
// the GPU, and their geometry from the simplest level to the finest that some view has needed. For each view a compute pass
// picks the clusters that its instances need, at the detail their pixels allow, and leaves out those outside the view; an
// indirect draw for each mesh and look then draws them. Finer levels are read from the disk on a worker thread as an
// instance first comes near enough to need them, a few megabytes at a time. Until then the finest that is there stands in.
//
// The mesh's GpuMesh is an ordinary, simpler one, for what draws it the usual way: shadows, the early depth, see-through
// materials. The built-in rock (MeshId::Rock) is made on a worker thread when first drawn.
class VirtualGeometry {
public:
    explicit VirtualGeometry(Context& ctx);
    ~VirtualGeometry();

    const GpuMesh* rock(); // null until it's made; asking starts it

    // One instance: its object, as Scene3D writes them for its draws.
    struct Instance {
        math::mat4 model;
        ObjectInstance object;
    };
    struct Look {
        bool textured = false, normalMapped = false, colored = false, doubleSided = false, mirrored = false, rich = false, samples = false, wire = false, rays = false;
        u32 value() const {
            return (textured ? 1u : 0u) | (normalMapped ? 2u : 0u) | (colored ? 4u : 0u) | (doubleSided ? 8u : 0u) | (mirrored ? 16u : 0u) | (rich ? 32u : 0u) | (samples ? 64u : 0u) | (wire ? 128u : 0u) | (rays ? 256u : 0u);
        }
    };
    struct View {
        Frustum frustum{math::mat4::identity()};
        math::vec3 eye{};
        bool flat = false;
        float pixelsPerError = 0.0f; // at a distance of 1, or anywhere in a flat view
        float allowed = 0.5f;        // pixels
    };
    void begin(PassList& passes); // of a view: forgets what select() prepared, and writes in what has been read
    // Picks the levels of one mesh's instances with the same look, and adds the pass that picks their clusters. Then draw()
    // draws them, in this view's scene pass. `textures`: the material's, for a textured one.
    void select(PassList& passes, const GpuMesh& mesh, Look look, rhi::DescriptorSetHandle textures, std::span<const Instance> instances, const View& view);
    void draw(rhi::CommandList& cmd, u32 frame, rhi::DescriptorSetHandle viewSet);

    // Clusters and triangles drawn, as the GPU last told (some frames ago), of what this view selected.
    struct Drawn {
        u32 clusters = 0, triangles = 0;
    };
    Drawn drawn() const { return m_drawn; }
    bool building() const { return m_rockFuture.valid() && !m_rockSource; }
    bool loading() const; // some finer level is still to come
    u64 bytes() const;    // of the GPU's memory, for the meshes

    // The pipelines need the scene's layouts; made when first drawn.
    void setLayouts(rhi::DescriptorSetLayoutHandle maps, rhi::DescriptorSetLayoutHandle view) {
        m_mapsLayout = maps;
        m_viewLayout = view;
    }

private:
    struct Rock {
        std::shared_ptr<const assets::VirtualSource> source;
        assets::ModelMesh ordinary;
    };
    using Pieces = std::vector<std::vector<u8>>; // empty: they couldn't be read
    struct Mesh {
        std::shared_ptr<const assets::VirtualSource> source;
        rhi::BufferHandle vertices, indices, clusters;
        u32 vertexRoom = 0, indexRoom = 0;
        usize there = 0;    // how many of the pieces
        u32 leaf = 0;       // the finest level that's there
        u32 want = 0;       // the finest any instance wanted since the last frame
        u32 finest = 0;     // and since `calm` frames
        u32 calm = 0;
        bool broken = false; // its file: no more of it is read
        std::future<Pieces> reading;
        usize readingTo = 0;
        std::vector<float> reach; // each level's: how far from the mesh's middle its error spheres reach
        u64 used = 0;             // the frame it was last selected in
    };
    // The clusters picked for the instances of one mesh with one look.
    struct Batch {
        rhi::BufferHandle visible, draw, drawn;
        u32 room = 0; // in `visible`
        rhi::DescriptorSetHandle selectSet, drawSet;
        rhi::BufferHandle work, objects, vertices, clusters; // which the sets were made with
        u64 used = 0;
    };
    static std::shared_future<std::shared_ptr<const Rock>> rockFuture(); // made once for every renderer
    Mesh& meshOf(const std::shared_ptr<const assets::VirtualSource>& source);
    void write(PassList& passes, Mesh& m, usize to, const Pieces& pieces); // the pieces from m.there up to `to`
    void resize(PassList& passes, Mesh& m, u32 level);                     // room for the levels down to this one, keeping what's there
    void readOn(Mesh& m);
    void release(Mesh& m);
    void release(Batch& b);
    rhi::PipelineHandle pipeline(Look look);

    Context& m_ctx;
    rhi::DescriptorSetLayoutHandle m_selectLayout, m_drawLayout, m_mapsLayout, m_viewLayout;
    rhi::PipelineHandle m_reset, m_select, m_finish;
    std::map<u32, rhi::PipelineHandle> m_draw; // by Look::value()
    rhi::BufferHandle m_corners;    // indices 0 to 383
    StorageRing m_objects, m_work;
    std::shared_future<std::shared_ptr<const Rock>> m_rockFuture;
    std::shared_ptr<const Rock> m_rockSource;
    GpuMesh m_rock;
    std::map<const assets::VirtualSource*, std::unique_ptr<Mesh>> m_meshes;
    std::map<std::tuple<const assets::VirtualSource*, u32, u64>, Batch> m_batches; // the mesh, its look, its textures
    struct Prepared { // as select() left them: a later view may make others
        Look look;
        rhi::BufferHandle draw;
        rhi::DescriptorSetHandle set, objects, textures;
        u32 room = 0; // for clusters: an instance each
    };
    std::vector<Prepared> m_prepared;
    std::vector<rhi::BufferHandle> m_copied; // from, in the passes of the last view
    Drawn m_drawn;
};

} // namespace ayana::render
