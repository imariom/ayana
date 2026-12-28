#pragma once

#include "Context.h"
#include "ayana/render/Mesh.h"
#include "ayana/render/RenderWorld.h"

#include <functional>
#include <map>
#include <unordered_map>
#include <vector>

namespace ayana::render {

class PassList;

// The scene as the hardware's rays go through it (D-385): every mesh's triangles, once; those that are posed or bend, again each frame;
// and where they all stand. The mesh shader's reflections trace it (shaders/rays.slangh). Used only where the device can.
class RayTracing {
public:
    explicit RayTracing(Context& ctx);
    ~RayTracing();
    RayTracing(const RayTracing&) = delete;
    RayTracing& operator=(const RayTracing&) = delete;

    bool available() const { return m_ctx.device.info().rayQueries; }

    struct Item {
        const DrawItem* draw = nullptr;
        const GpuMesh* mesh = nullptr;
    };
    // Brings this view's scene up to date before its passes draw. `eye`: when there are more posed triangles than kPosed, those nearest to it count.
    void prepare(PassList& passes, std::span<const Item> items, math::vec3 eye, rhi::BufferHandle joints, u64 jointBytes, u32 firstJoint);

    // What the view's shaders read, after prepare().
    rhi::AccelerationHandle scene() const { return m_scene; }
    const StorageRing& objects() const { return m_objects; }
    rhi::BufferHandle triangles() const { return m_triangles; }
    u64 triangleBytes() const { return u64{m_room} * kRecord; }
    rhi::TextureHandle pictures() const { return m_pictures; }

private:
    static constexpr u32 kRecord = 40;            // bytes a triangle, as ray_triangles.slang writes them
    static constexpr u32 kPosed = 400'000;        // triangles that are posed again each frame, at most
    static constexpr u32 kMost = 4'000'000;       // triangles in all
    static constexpr u32 kSimpler = 200'000;      // a mesh of more is traced as a simpler version of it, where it has one
    static constexpr u32 kPictureSize = 256, kPictures = rhi::kMaxTextureLayers;

    struct Key {
        u64 mesh = 0, object = 0; // the vertex buffer; the one object that has these triangles, for a posed one
        auto operator<=>(const Key&) const = default;
    };
    struct Traced {
        rhi::AccelerationHandle structure;
        rhi::BufferHandle corners; // of a posed one
        u32 first = 0, triangles = 0; // in m_triangles
        u64 used = 0; // the device frame
    };
    struct Work { // a mesh whose triangles are to be read
        const GpuMesh* mesh;
        Traced* into;
        u32 firstIndex;
        i32 firstJoint; // -1: it isn't posed
    };
    struct Layer {
        rhi::TextureHandle picture;
        u64 used = 0;
        bool filled = false;
    };
    struct View {
        rhi::AccelerationHandle scene;
        u32 room = 0;
    };

    bool allocate(u32 triangles, u32& first);
    void letGo(const Traced& t);
    i32 layerOf(rhi::TextureHandle picture);
    void read(rhi::CommandList& cmd, std::span<const Work> work, rhi::BufferHandle joints, u64 jointBytes);
    void fillPictures(rhi::CommandList& cmd);

    Context& m_ctx;
    rhi::DescriptorSetLayoutHandle m_layout;
    rhi::PipelineHandle m_read, m_picture;
    rhi::DescriptorSetHandle m_pictureParams;
    std::map<Key, Traced> m_meshes;
    std::vector<std::pair<u32, u32>> m_free; // first and how many, by first
    u32 m_end = 0;                           // of what's been used of the buffer
    rhi::BufferHandle m_triangles, m_outgrown;
    u32 m_room = 0, m_outgrownRoom = 0;
    StorageRing m_objects;
    std::vector<View> m_views; // of one frame: the editor's Scene and Game views have their own
    usize m_view = 0;
    u64 m_viewsFrame = ~0ull;
    rhi::AccelerationHandle m_scene;
    std::vector<Layer> m_layers;
    rhi::TextureHandle m_pictures;
    u32 m_pictureRoom = 0;
    bool m_freshPictures = false, m_warned = false;
};

} // namespace ayana::render
