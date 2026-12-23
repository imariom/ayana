#pragma once

#include "ayana/rhi/CommandList.h"

#include <functional>
#include <span>
#include <string>
#include <vector>

namespace ayana::render {

// One step of drawing a view: what it reads, what it draws into, and how (TODO 0.7, D-235).
struct Pass {
    const char* name = "";                // in GPU captures and the Profiler
    std::vector<rhi::TextureHandle> reads; // sampled by its shaders, when an earlier pass wrote them
    rhi::ColorAttachment color;            // what it draws into; one that's loaded must have been written
    rhi::DepthAttachment depth;            // may be null. Passes that fill a texture's layers start with layer 0
    u32 width = 0, height = 0;             // of both
    rhi::TextureHandle copyTo;             // instead of `color`: a copy into this texture, outside render passes
    bool compute = false;                  // instead of drawing: compute shaders, which see to what they write themselves
    bool own = false;                      // instead of drawing: it opens passes itself, and sees to what they write (D-360)
    std::function<void(rhi::CommandList&)> record; // the viewport and scissor are set to the whole target
};

// The passes of one view, in order. The state changes between them come from what they declare, so a pass doesn't know
// what runs before or after it. Textures that only ever are sampled (a sprite's picture) needn't be declared.
class PassList {
public:
    void add(Pass pass) { m_passes.push_back(std::move(pass)); }
    // A texture that was written before this list, and the state it's in. It's back in it when the list is done, and keeps
    // the layers that no pass here draws.
    void keep(rhi::TextureHandle texture, rhi::ResourceState state) { m_kept.push_back({texture, state}); }

    // The first mistake: a pass that reads, or draws on top of, something no earlier pass wrote. Empty when all is well.
    std::string problem() const;
    // The state changes before each pass, then those after the last one.
    std::vector<std::vector<rhi::TextureBarrier>> barriers() const;

    void run(rhi::CommandList& cmd) const;

    std::span<const Pass> passes() const { return m_passes; }

private:
    struct Kept {
        rhi::TextureHandle texture;
        rhi::ResourceState state;
    };
    std::vector<Pass> m_passes;
    std::vector<Kept> m_kept;
};

} // namespace ayana::render
