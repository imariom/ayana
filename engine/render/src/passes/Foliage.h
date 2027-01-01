#pragma once

#include "Context.h"
#include "FarPictures.h"
#include "ayana/render/Cascades.h"
#include "ayana/render/Frustum.h"
#include "ayana/render/MaterialCache.h"
#include "ayana/render/Mesh.h"
#include "ayana/render/PlantShapes.h"
#include "ayana/render/RenderWorld.h"

#include <array>
#include <functional>
#include <map>
#include <unordered_map>
#include <vector>

namespace ayana::render {

// A landscape's plants (TODO 5.17, D-368). Where they stand is on the GPU, written again only when it changes. For each view a compute pass picks those it sees and
// how simple each may be; an indirect draw for each part of each kind's mesh, at each level, then draws them. The wind and what walks through move them in the vertex shader.
class Foliage {
public:
    static constexpr u32 kSlots = 1 + kMaxCascades; // of a view: itself, and the sun's shadow maps

    explicit Foliage(Context& ctx);
    ~Foliage();

    void setLayouts(rhi::DescriptorSetLayoutHandle maps, rhi::DescriptorSetLayoutHandle view) {
        m_mapsLayout = maps;
        m_viewLayout = view;
    }
    struct View {
        Frustum frustum{math::mat4::identity()};
        math::vec3 eye{};
        bool flat = false;
        float pixel = 0.0f;      // how far off a plant may be, in units, one unit away; in a flat view, anywhere
        float furthest = 1e9f;
        bool shadows = false;    // only what casts them
        FarPictures* pictures = nullptr; // for those that are small enough (D-466)
        float far = 0.0f;        // that is, at most as large as this, one unit away
        bool fresh = false;      // there's no last picture to compare with
    };
    void begin(const RenderWorld& world); // of a view: new plants go to the GPU, and what's gone lets go of its memory
    void cull(PassList& passes, const RenderWorld& world, u32 slot, const View& view);
    enum class Into : u8 { Scene, Samples, Early, Shadow };
    // `textures`: the set of a material. `wire`: only edges.
    void draw(rhi::CommandList& cmd, u32 slot, Into into, u32 frame, rhi::DescriptorSetHandle objects, rhi::DescriptorSetHandle view, bool wire,
              const std::function<rhi::DescriptorSetHandle(const GpuMaterial&)>& textures);
    bool any() const { return m_any; }

private:
    struct Drawing { // one of a slot's indirect draws
        const GpuMesh* mesh;
        const GpuMaterial* look;
        u32 part;     // its uniform block
        u32 argument; // in State::draws
        bool rich, textured, cutout, doubleSided, far = false, colored = false;
    };
    struct State {
        u64 revision = 0;
        u32 count = 0;
        rhi::BufferHandle plants, seen, counts, draws, drawn;
        rhi::BufferHandle templates; // which the set was made with
        rhi::DescriptorSetHandle cullSet, drawSet, depthSet;
        u64 used = 0;
        math::vec3 come{}, comeBefore{}; // how far the wind has: see PlantPart
        float clock = 0.0f;              // RenderWorld::time then
        bool blew = false;
        std::array<std::vector<Drawing>, kSlots> drawings;
    };
    void drop(State& s);
    rhi::PipelineHandle pipeline(Into into, const Drawing& d, bool wire);
    const std::vector<GpuMesh>& shape(PlantShape shape);

    Context& m_ctx;
    rhi::DescriptorSetLayoutHandle m_cullLayout, m_drawLayout, m_depthLayout, m_mapsLayout, m_viewLayout;
    rhi::PipelineHandle m_clear, m_count, m_layout, m_write;
    std::map<u32, rhi::PipelineHandle> m_pipelines;
    std::array<std::vector<GpuMesh>, 2> m_shapes; // by PlantShape, made when first drawn
    std::unordered_map<u64, State> m_states;
    StorageRing m_templates;
    bool m_any = false;
};

} // namespace ayana::render
