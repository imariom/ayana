#pragma once

#include "Context.h"
#include "Post.h"

#include <array>
#include <optional>
#include <span>

namespace ayana::render {

// Reflection probes (TODO 5.7, D-358): pictures of the scene from their middles, which nearby surfaces mirror. They're taken on the graphics
// card while the game or the editor runs, never kept in files, so they can't be out of date. Meshes read them in mesh_pbr.slang.
class Reflections {
public:
    explicit Reflections(Context& ctx);
    ~Reflections();

    static constexpr u32 kProbes = 8;     // a view's: the nearest ones
    static constexpr u32 kLevels = 5;     // sharp to rough. These three as in reflections.slang
    static constexpr u32 kTile = 384;
    static constexpr u32 kAtlasWidth = 768, kAtlasHeight = kTile * kProbes;
    static constexpr u32 kFace = 256;     // a side of the six pictures

    // The pictures to take before a view from `eye` is drawn: all six of a probe that has none yet, else one of them when it's time. Once a frame.
    struct Shot {
        u32 probe = 0, face = 0;
        Camera camera;
    };
    std::span<const Shot> plan(const RenderWorld& world, const Camera& view);
    const SceneTarget& target() const { return m_target; }  // what each is drawn into
    void store(PassList& passes, const Shot& shot);         // and kept from; after the sixth, the probe's tiles are made

    void fill(FrameUniforms& fu, const RenderWorld& world) const;
    bool ready() const { return m_filled; } // whether there's anything in atlas()
    rhi::TextureHandle atlas() const { return m_atlas; }

private:
    struct Slot {
        u64 id = 0; // 0: free
        math::vec3 center;
        u32 faces = 0;     // taken in this round
        u32 rounds = 0;    // finished
        u64 finished = 0;  // the device frame of the last one
        bool used = false; // by this frame's world
    };
    void make();

    Context& m_ctx;
    std::array<Slot, kProbes> m_slots;
    std::vector<Shot> m_shots;
    u64 m_frame = ~0ull;
    u32 m_turn = 0; // whose turn it is, among those that are taken again and again
    i32 m_busy = -1; // the one between its first and last picture
    bool m_filled = false, m_stripReady = false;
    SceneTarget m_target;
    rhi::TextureHandle m_strip, m_atlas;
    rhi::DescriptorSetHandle m_params, m_stripSet;
    rhi::PipelineHandle m_face, m_tile;
};

} // namespace ayana::render
