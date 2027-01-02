#pragma once

#include "Context.h"

namespace ayana::render {

// A line around what's selected in an editor's view (D-471): RenderWorld::outline. What's selected is drawn once more, as a bare shape, into
// textures of its own; then the line goes around it, over the finished picture.
class SelectionOutline {
public:
    explicit SelectionOutline(Context& ctx) : m_ctx(ctx) {}
    ~SelectionOutline();

    // The textures that the shapes are drawn into, made for this size when they're first asked for.
    rhi::TextureHandle meshes(u32 width, u32 height);  // a depth buffer
    rhi::TextureHandle sprites(u32 width, u32 height); // kHdrFormat: their alpha counts
    // After the passes that drew into those of this view.
    void add(PassList& passes, rhi::TextureHandle target, u32 width, u32 height, math::vec4 color, float pixels, bool hasMeshes, bool hasSprites);
    void drop(); // nothing is selected: the textures aren't needed

private:
    struct Shape {
        rhi::TextureHandle texture;
        u32 width = 0, height = 0;
    };
    rhi::TextureHandle sized(Shape& shape, u32 width, u32 height, rhi::Format format, rhi::TextureUsage usage);
    void destroy(Shape& shape);

    Context& m_ctx;
    Shape m_meshes, m_sprites;
    rhi::PipelineHandle m_pipeline; // made when something is first selected: a game never does
    rhi::DescriptorSetLayoutHandle m_layout;
    rhi::DescriptorSetHandle m_set, m_params;
    rhi::TextureHandle m_setMeshes, m_setSprites;
};

} // namespace ayana::render
