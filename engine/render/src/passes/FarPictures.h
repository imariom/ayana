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
    static constexpr u32 kMips = 4;
    static constexpr u64 kMostBytes = 256ull << 20; // for all of them; what comes after stays a model
    static constexpr float kLargestPosed = 40.0f; // pixels on the screen for an animated one: its pictures are smaller
    static constexpr u32 kFewest = 32; // triangles that are worth it

    explicit FarPictures(Context& ctx, rhi::DescriptorSetLayoutHandle maps, rhi::DescriptorSetLayoutHandle joints, rhi::SamplerHandle repeats);
    ~FarPictures();

    // How the pictures lie in their texture: from `sides` x `sides` sides, `pixels` wide and high each; for an animated one a square of them for each moment of
    // its clip (D-465), fewer and smaller. All are as wide together.
    struct Sheet {
        u32 sides = 12, pixels = 64, columns = 1, rows = 1, moments = 1;
        bool above = false; // only from level to straight down
        bool plain = false; // as rough all over, and without a glow: there are no pictures of these
        std::array<u32, 2> packed(u32 moment) const { return {sides | pixels << 8 | (above ? 0x10000u : 0u) | (plain ? 0x20000u : 0u) | columns << 24, moment | rows << 16}; } // far.slangh
        u32 wide() const { return sides * pixels * columns; }
        u32 high() const { return sides * pixels * rows; }
        u64 bytes() const { return u64{wide()} * high() * (plain ? 8 : 16) * 4 / 3; }
    };
    struct Picture {
        GpuMesh card;         // its box is the model's
        GpuMaterial material; // the pictures, and how they're lit
        Sheet sheet;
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
        std::shared_ptr<const ClipMoments> moments;
        u64 seen = 0;
        bool ready = false;
    };
    using Key = std::vector<u64>;
    void letGo(Model& m);
    rhi::PipelineHandle taking(VertexStreams streams, bool doubleSided);
    rhi::DescriptorSetHandle maps(const std::array<rhi::TextureHandle, 4>& t, rhi::SamplerHandle sampler);

    Context& m_ctx;
    rhi::DescriptorSetLayoutHandle m_maps, m_joints;
    rhi::SamplerHandle m_repeats;
    rhi::DescriptorSetHandle m_takes; // the uniform block
    GpuMesh m_card;
    std::array<rhi::TextureHandle, 4> m_samples, m_row; // where a row of them is drawn, twice as large, and what becomes of its samples
    rhi::TextureHandle m_depth;
    rhi::PipelineHandle m_smaller, m_smallerPlain;
    u64 m_bytes = 0;
    std::map<u32, rhi::PipelineHandle> m_pipelines;
    std::map<Key, std::unique_ptr<Model>> m_models;
    rhi::TextureHandle m_flat;
    Key m_lastKey;
    Model* m_last = nullptr;
    Key m_key;
};

} // namespace ayana::render
