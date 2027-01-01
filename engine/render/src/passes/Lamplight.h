#pragma once

#include "Context.h"

#include <array>

namespace ayana::render {

// What shaders/lamplight.slangh reads (D-456): the lights of a view and its shadow maps, for what isn't a mesh. Read where its vertices are worked out.
class Lamplight {
public:
    explicit Lamplight(Context& ctx);
    ~Lamplight();

    struct Maps {
        rhi::TextureHandle sun, lamps; // in state ShaderRead while it's drawn
        rhi::SamplerHandle sampler;
        const StorageRing *lights, *cells, *views;
    };
    rhi::DescriptorSetLayoutHandle layout() const { return m_layout; }
    rhi::DescriptorSetHandle set(const Maps& maps); // good for this frame

private:
    Context& m_ctx;
    rhi::DescriptorSetLayoutHandle m_layout;
    rhi::DescriptorSetHandle m_set;
    std::array<u64, 5> m_for{}; // what's in it
};

} // namespace ayana::render
