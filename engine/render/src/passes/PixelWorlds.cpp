#include "PixelWorlds.h"

#include <algorithm>
#include <cstring>

namespace ayana::render {

PixelWorlds::PixelWorlds(Context& ctx) : m_ctx(ctx) {}

PixelWorlds::~PixelWorlds() {
    for (auto& [id, s] : m_states)
        if (s.texture) m_ctx.device.destroy(s.texture);
    if (m_staging) m_ctx.device.destroy(m_staging);
}

void PixelWorlds::upload(PassList& passes, const RenderWorld& world) {
    rhi::Device& d = m_ctx.device;
    for (auto it = m_states.begin(); it != m_states.end();) {
        if (std::ranges::any_of(world.pixelWorlds, [&](const PixelWorldDraw& p) { return p.id == it->first; })) {
            ++it;
            continue;
        }
        if (it->second.texture) d.destroy(it->second.texture);
        it = m_states.erase(it);
    }
    if (world.pixelWorlds.empty()) return;
    if (const u64 frame = d.frameNumber(); frame != m_stagingFrame) {
        m_stagingFrame = frame;
        m_stagingHead = 0;
    }
    constexpr u32 kChunk = PixelWorldDraw::kChunk;
    for (const PixelWorldDraw& p : world.pixelWorlds) {
        if (!p.pixels || !p.chunkCounts || p.width == 0 || p.height == 0) continue;
        State& s = m_states[p.id];
        const u32 cx = (p.width + kChunk - 1) / kChunk, cy = (p.height + kChunk - 1) / kChunk;
        const auto kept = [&] { passes.keep(s.texture, rhi::ResourceState::ShaderRead); }; // as the last frame left it
        if (!s.texture || s.width != p.width || s.height != p.height || s.generation != p.generation) {
            if (s.texture) d.destroy(s.texture); // deferred: this frame's draws keep the old one
            s.texture = d.createTexture({.width = p.width, .height = p.height, .format = rhi::Format::RGBA8Unorm,
                                         .usage = rhi::TextureUsage::Sampled | rhi::TextureUsage::CopyDst, .initialData = p.pixels, .debugName = "PixelWorld"});
            s.width = p.width;
            s.height = p.height;
            s.generation = p.generation;
            s.taken.assign(p.chunkCounts, p.chunkCounts + usize{cx} * cy); // as made: nothing to copy yet
            kept();
            continue;
        }
        kept();
        // The chunks that changed, copied row by row into the staging ring.
        struct Copy {
            u64 offset;
            u32 x, y, w, h;
        };
        std::vector<Copy> copies;
        std::vector<u32> changed;
        u64 bytes = 0;
        for (u32 c = 0; c < cx * cy; ++c)
            if (p.chunkCounts[c] != s.taken[c]) {
                changed.push_back(c);
                const u32 w = std::min(kChunk, p.width - (c % cx) * kChunk), h = std::min(kChunk, p.height - (c / cx) * kChunk);
                bytes += u64{w} * h * 4;
            }
        if (changed.empty()) continue;
        // Room for them all first: a larger ring starts empty (the passes added before keep the one they wrote into).
        if (m_stagingHead + bytes > m_stagingBytes) {
            u64 grown = std::max<u64>(m_stagingBytes, u64{1} << 20);
            while (grown < bytes) grown *= 2;
            if (m_staging) d.destroy(m_staging); // deferred: this frame's earlier copies still read it
            m_stagingBytes = grown;
            m_stagingHead = 0;
            m_staging = d.createBuffer({.size = grown * rhi::kMaxFramesInFlight, .usage = rhi::BufferUsage::CopySrc, .memory = rhi::MemoryType::Upload,
                                        .debugName = "PixelWorldStaging"});
            m_stagingCpu = static_cast<u8*>(d.mappedPointer(m_staging));
        }
        for (const u32 c : changed) {
            s.taken[c] = p.chunkCounts[c];
            const u32 x0 = (c % cx) * kChunk, w = std::min(kChunk, p.width - x0);
            const u32 yb = (c / cx) * kChunk, h = std::min(kChunk, p.height - yb); // from the bottom
            const u32 top = p.height - yb - h;                                      // the texture's rows go down
            const u64 offset = d.frameIndex() * m_stagingBytes + m_stagingHead;
            for (u32 row = 0; row < h; ++row)
                std::memcpy(m_stagingCpu + offset + u64{row} * w * 4, p.pixels + usize{top + row} * p.width + x0, usize{w} * 4);
            m_stagingHead += u64{w} * h * 4;
            copies.push_back({offset, x0, top, w, h});
        }
        if (copies.empty()) continue;
        passes.add({.name = "PixelWorld", .copyTo = s.texture, .record = [copies, texture = s.texture, staging = m_staging](rhi::CommandList& cmd) {
            for (const Copy& c : copies) cmd.copyBufferToTexture(staging, c.offset, c.w * 4, texture, {static_cast<i32>(c.x), static_cast<i32>(c.y), c.w, c.h});
        }});
    }
}

std::vector<rhi::TextureHandle> PixelWorlds::textures() const {
    std::vector<rhi::TextureHandle> out;
    for (const auto& [id, s] : m_states)
        if (s.texture) out.push_back(s.texture);
    return out;
}

void PixelWorlds::addSprites(const RenderWorld& world, std::vector<SpriteDraw>& sprites) const {
    for (const PixelWorldDraw& p : world.pixelWorlds) {
        const auto it = m_states.find(p.id);
        if (it == m_states.end() || !it->second.texture) continue;
        sprites.push_back({.texture = it->second.texture, .center = p.center, .size = p.size, .order = p.order, .filter = SpriteFilter::Nearest});
    }
}

} // namespace ayana::render
