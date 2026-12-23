#include "ayana/render/PassList.h"

#include "ayana/core/Assert.h"

#include <algorithm>
#include <format>

namespace ayana::render {

using State = rhi::ResourceState;

std::string PassList::problem() const {
    std::vector<rhi::TextureHandle> written;
    for (const Kept& k : m_kept) written.push_back(k.texture);
    const auto known = [&](rhi::TextureHandle t) { return std::ranges::find(written, t) != written.end(); };
    for (const Pass& p : m_passes) {
        for (const rhi::TextureHandle t : p.reads) {
            if (!known(t)) return std::format("{} reads a texture that no pass before it wrote", p.name);
            if (t == p.color.texture || t == p.depth.texture) return std::format("{} reads what it draws into", p.name);
        }
        if (p.color.texture && p.color.load == rhi::LoadOp::Load && !known(p.color.texture))
            return std::format("{} draws onto a texture that no pass before it wrote", p.name);
        if (p.depth.texture && p.depth.load == rhi::LoadOp::Load && !known(p.depth.texture))
            return std::format("{} uses depth that no pass before it kept", p.name);
        if (p.color.texture) written.push_back(p.color.texture);
        for (const rhi::TextureHandle t : {p.color.resolve, p.depth.resolve})
            if (t) written.push_back(t);
        if (p.copyTo) written.push_back(p.copyTo);
        if (p.depth.texture) {
            std::erase(written, p.depth.texture); // without Store its content is gone
            if (p.depth.store == rhi::StoreOp::Store) written.push_back(p.depth.texture);
        }
    }
    return {};
}

std::vector<std::vector<rhi::TextureBarrier>> PassList::barriers() const {
    std::vector<Kept> states = m_kept;
    std::vector<std::vector<rhi::TextureBarrier>> out;
    const auto move = [&](rhi::TextureHandle texture, State after, bool discard) {
        auto it = std::ranges::find(states, texture, &Kept::texture);
        if (it == states.end()) it = states.insert(states.end(), {texture, State::Undefined});
        // Drawing onto what was just drawn waits for it too, so that's a change from a state to itself.
        if (it->state == after && after == State::ShaderRead) return;
        out.back().push_back({texture, discard ? State::Undefined : it->state, after});
        it->state = after;
    };
    for (const Pass& p : m_passes) {
        out.emplace_back();
        for (const rhi::TextureHandle t : p.reads) move(t, State::ShaderRead, false);
        if (p.copyTo) move(p.copyTo, State::CopyDst, false);
        // Clearing a layer or mip level leaves the others alone: the first one starts the texture afresh, the rest keep it.
        // One that's kept from before has other layers worth keeping.
        const auto fresh = [&](const auto& a) { return a.load != rhi::LoadOp::Load && a.layer == 0 && a.mip == 0 && std::ranges::find(m_kept, a.texture, &Kept::texture) == m_kept.end(); };
        if (p.color.texture) move(p.color.texture, State::RenderTarget, fresh(p.color));
        if (p.depth.texture) move(p.depth.texture, State::DepthWrite, fresh(p.depth));
        if (p.color.resolve) move(p.color.resolve, State::RenderTarget, true);
        if (p.depth.resolve) move(p.depth.resolve, State::DepthWrite, true);
    }
    out.emplace_back();
    for (const Kept& k : m_kept)
        if (std::ranges::find(states, k.texture, &Kept::texture)->state != k.state) move(k.texture, k.state, false);
    return out;
}

void PassList::run(rhi::CommandList& cmd) const {
    AYANA_VERIFY(problem().empty(), problem().c_str());
    const std::vector<std::vector<rhi::TextureBarrier>> changes = barriers();
    for (usize i = 0; i < m_passes.size(); ++i) {
        const Pass& p = m_passes[i];
        if (!changes[i].empty()) cmd.barrier(changes[i]);
        if (p.copyTo || p.own) {
            p.record(cmd);
            continue;
        }
        if (p.compute) {
            cmd.beginComputePass(p.name);
            p.record(cmd);
            cmd.endComputePass();
            continue;
        }
        cmd.beginRenderPass({.colors = {&p.color, p.color.texture ? 1u : 0u}, .depth = p.depth, .debugName = p.name});
        cmd.setViewport({0, 0, static_cast<float>(p.width), static_cast<float>(p.height), 0, 1});
        cmd.setScissor({0, 0, p.width, p.height});
        p.record(cmd);
        cmd.endRenderPass();
    }
    if (!changes.back().empty()) cmd.barrier(changes.back());
}

} // namespace ayana::render
