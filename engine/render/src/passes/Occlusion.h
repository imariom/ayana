#pragma once

#include "Context.h"

#include <array>
#include <span>
#include <vector>

namespace ayana::render {

// Leaves out the meshes of a 3D view that are all behind others (TODO 3.12, D-269), on the GPU: the largest are drawn into a depth picture first, and the
// box around each mesh is held against it. What's left is drawn by the numbers that a compute shader wrote.
class Occlusion {
public:
    explicit Occlusion(Context& ctx);
    ~Occlusion();

    struct Box {
        math::vec4 low, high; // in the mesh's own space
    };
    struct Batch { // like ones, drawn together: their place among the view's objects, and the part of their index buffer
        u32 first = 0, count = 0, indexCount = 0, firstIndex = 0;
    };

    // The depth picture for a view: of the same pixels, and the same samples in them, so that what shows through the thinnest slit does here too. Made, or
    // made again, when needed.
    void prepare(u32 width, u32 height, bool samples);
    rhi::TextureHandle depth() const { return m_depth; }
    rhi::TextureHandle samples() const { return m_samples; } // what it's resolved from, if the view has them
    u32 width() const { return m_width; }
    u32 height() const { return m_height; }

    // In a compute pass, once the depth picture is drawn: works out what shows of the objects, of which `firstObject` in `objects` is the first. `stride`: bytes
    // for each. `view`: which one of this frame it is.
    void cull(rhi::CommandList& cmd, const math::mat4& viewProj, const StorageRing& objects, u32 firstObject, std::span<const Box> boxes, std::span<const Batch> batches, u32 view);

    rhi::DescriptorSetHandle visible() const { return m_visibleSet; } // for the draws, in place of the objects' own: where a batch's begin is in its draw
    rhi::BufferHandle draws() const { return m_draws; }               // DrawIndexedArguments, one for each batch
    u32 objectRoom() const { return m_objectRoom; }                   // no draw has an instance above it

    // What was left out the last time that view was drawn and the GPU is done with it, some frames ago.
    struct Hidden {
        u32 meshes = 0, triangles = 0;
    };
    Hidden hidden(u32 view);
    static constexpr u32 kViews = 8; // a frame, that it counts for

private:
    void grow(u32 objects, u32 batches, u32 stride);

    Context& m_ctx;
    rhi::DescriptorSetLayoutHandle m_pyramidLayout, m_cullLayout;
    rhi::PipelineHandle m_first, m_next, m_test, m_sum, m_copy, m_write;
    rhi::TextureHandle m_depth, m_samples, m_pyramid;
    u32 m_width = 0, m_height = 0, m_levels = 0; // the depth picture's
    u32 m_wide = 0, m_high = 0;                  // the pyramid's, powers of two
    std::vector<rhi::DescriptorSetHandle> m_levelSets;
    StorageRing m_boxes, m_batches;
    rhi::BufferHandle m_visible, m_draws, m_seen, m_hidden;
    rhi::DescriptorSetHandle m_visibleSet, m_cullSet;
    std::array<rhi::BufferHandle, 3> m_cullSetFor; // the rings' buffers that it has
    rhi::TextureHandle m_cullSetPyramid;
    u32 m_objectRoom = 0, m_batchRoom = 0;
};

} // namespace ayana::render
