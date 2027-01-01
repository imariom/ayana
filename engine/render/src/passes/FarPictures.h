#pragma once

#include "Context.h"
#include "ayana/render/MaterialCache.h"
#include "ayana/render/Mesh.h"
#include "ayana/render/RenderWorld.h"

#include <map>
#include <memory>
#include <span>
#include <vector>

namespace ayana::render {

// Pictures that stand in for models far away (TODO 9.15, D-464): taken of each from all sides the first time it's far enough, with what's needed to light them as the
// model is: its color, which way it faces, how deep it is, how rough and how much like metal, and its glow. What draws them is in far.slangh.
class FarPictures {
public:
    static constexpr u32 kSides = 12;  // each way: 144 pictures (far.slangh has both)
    static constexpr u32 kPixels = 64; // wide and high
    static constexpr u32 kMips = 4;
    static constexpr usize kMost = 48; // models at once
    static constexpr u32 kFewest = 32; // triangles that are worth it

    explicit FarPictures(Context& ctx, rhi::DescriptorSetLayoutHandle maps, rhi::SamplerHandle repeats);
    ~FarPictures();

    struct Picture {
        GpuMesh card;         // its box is the model's
        GpuMaterial material; // the pictures, and how they're lit
    };
    // Whether pictures can stand in for it at all.
    static bool can(const DrawItem& item);
    // Those of a model, which is these parts together; null while there are none: it's drawn as it is until make() has taken them.
    const Picture* of(std::span<const DrawItem> parts);
    void make(PassList& passes); // one model's a frame, and lets go of those that weren't seen for a while

private:
    struct Part {
        GpuMesh mesh;
        MaterialAsset look;
        std::array<rhi::TextureHandle, 4> textures; // color, roughness and metal, normal, glow
    };
    struct Model {
        Picture picture;
        std::vector<Part> parts; // until they're taken
        u64 seen = 0;
        bool ready = false;
    };
    using Key = std::vector<u64>;
    void letGo(Model& m);
    rhi::PipelineHandle taking(VertexStreams streams, bool doubleSided);
    rhi::DescriptorSetHandle maps(const std::array<rhi::TextureHandle, 4>& t, rhi::SamplerHandle sampler);

    Context& m_ctx;
    rhi::DescriptorSetLayoutHandle m_maps;
    rhi::SamplerHandle m_repeats;
    rhi::DescriptorSetHandle m_takes; // the uniform block
    GpuMesh m_card;
    std::array<rhi::TextureHandle, 4> m_samples, m_row; // where a row of them is drawn, twice as large, and what becomes of its samples
    rhi::TextureHandle m_depth;
    rhi::PipelineHandle m_smaller;
    std::map<u32, rhi::PipelineHandle> m_pipelines;
    std::map<Key, std::unique_ptr<Model>> m_models;
    rhi::TextureHandle m_flat;
    Key m_lastKey;
    Model* m_last = nullptr;
    Key m_key;
};

} // namespace ayana::render
