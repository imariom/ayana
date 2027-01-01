#pragma once

#include "Context.h"

#include <span>
#include <unordered_map>
#include <vector>

namespace ayana::render {

// Simulated pixel worlds (TODO 4.23, D-298): a texture each, by id, into which the chunks whose pixels changed are copied
// each frame (through a staging ring, a region per frame in flight); then drawn as sprites among the others.
class PixelWorlds {
public:
    explicit PixelWorlds(Context& ctx);
    ~PixelWorlds();

    // Copies what changed; adds the copy passes. Worlds gone since let go of their textures.
    void upload(PassList& passes, std::span<const PixelWorldDraw> worlds);
    // Their textures, which the pass that draws them reads.
    std::vector<rhi::TextureHandle> textures() const;
    // The worlds as sprites, to draw with the others.
    void addSprites(const RenderWorld& world, std::vector<SpriteDraw>& sprites) const;

private:
    struct State {
        rhi::TextureHandle texture;
        u32 width = 0, height = 0, generation = 0;
        std::vector<u32> taken; // each chunk's count when last copied
    };
    Context& m_ctx;
    std::unordered_map<u64, State> m_states;
    rhi::BufferHandle m_staging;
    u8* m_stagingCpu = nullptr;
    u64 m_stagingBytes = 0; // a frame's
    u64 m_stagingHead = 0, m_stagingFrame = ~0ull;
};

} // namespace ayana::render
