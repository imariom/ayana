#include "ImGuiRenderer.h"

#include <ayana/core/Log.h>
#include <ayana/shaders/imgui.h>

#include <algorithm>
#include <cstring>

namespace ayana::editor {

namespace {

constexpr u32 kUniformSlot = 256; // dynamic uniform offsets are 256-byte aligned
constexpr u32 kKeepUnusedSets = rhi::kMaxFramesInFlight + 2;

struct alignas(16) ImGuiFrameUniforms {
    float scaleTranslate[4];
};

} // namespace

ImTextureID ImGuiRenderer::textureId(rhi::TextureHandle t) {
    return static_cast<ImTextureID>((u64{t.generation} << 32) | t.index);
}

rhi::TextureHandle ImGuiRenderer::textureHandle(ImTextureID id) {
    rhi::TextureHandle t;
    t.index = static_cast<u32>(id & 0xFFFFFFFFu);
    t.generation = static_cast<u32>(id >> 32);
    return t;
}

bool ImGuiRenderer::init(rhi::Device& device, rhi::Format colorFormat) {
    m_device = &device;
    const auto msl = shaders::imgui::metalCode();
    const auto spirv = shaders::imgui::spirvCode();
    m_vs = device.createShader(rhi::shaderDesc(device, msl, spirv, rhi::ShaderStage::Vertex, "vsMain", "imgui.vs"));
    m_fs = device.createShader(rhi::shaderDesc(device, msl, spirv, rhi::ShaderStage::Fragment, "fsMain", "imgui.fs"));
    const rhi::DescriptorBinding frameBindings[] = {
        {0, rhi::DescriptorType::UniformBufferDynamic, rhi::ShaderStage::Vertex}};
    m_frameLayout = device.createDescriptorSetLayout({frameBindings});
    const rhi::DescriptorBinding textureBindings[] = {
        {0, rhi::DescriptorType::SampledTexture, rhi::ShaderStage::Fragment},
        {1, rhi::DescriptorType::Sampler, rhi::ShaderStage::Fragment}};
    m_textureLayout = device.createDescriptorSetLayout({textureBindings});
    m_sampler = device.createSampler({.minFilter = rhi::Filter::Linear,
                                      .magFilter = rhi::Filter::Linear,
                                      .addressU = rhi::AddressMode::ClampToEdge,
                                      .addressV = rhi::AddressMode::ClampToEdge});

    const rhi::VertexAttribute attrs[] = {
        {0, 0, rhi::Format::RG32Float, offsetof(ImDrawVert, pos)},
        {1, 0, rhi::Format::RG32Float, offsetof(ImDrawVert, uv)},
        {2, 0, rhi::Format::RGBA8Unorm, offsetof(ImDrawVert, col)},
    };
    const rhi::VertexBufferLayout vbs[] = {{sizeof(ImDrawVert), false}};
    const rhi::DescriptorSetLayoutHandle layouts[] = {m_frameLayout, m_textureLayout};
    const rhi::Format formats[] = {colorFormat};
    const rhi::BlendState blend[] = {{.enable = true,
                                      .srcColor = rhi::BlendFactor::SrcAlpha,
                                      .dstColor = rhi::BlendFactor::OneMinusSrcAlpha,
                                      .srcAlpha = rhi::BlendFactor::One,
                                      .dstAlpha = rhi::BlendFactor::OneMinusSrcAlpha}};
    m_pipeline = device.createGraphicsPipeline({.vertexShader = m_vs,
                                                .fragmentShader = m_fs,
                                                .vertexAttributes = attrs,
                                                .vertexBuffers = vbs,
                                                .setLayouts = layouts,
                                                .cullMode = rhi::CullMode::None,
                                                .colorFormats = formats,
                                                .blend = blend,
                                                .debugName = "ImGui"});
    if (!m_vs || !m_fs || !m_pipeline) {
        log::error("ImGui renderer: pipeline creation failed");
        return false;
    }
    ImGuiIO& io = ImGui::GetIO();
    io.BackendRendererName = "ayana_rhi";
    io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset | ImGuiBackendFlags_RendererHasTextures;
    return true;
}

void ImGuiRenderer::shutdown() {
    if (!m_device) return;
    rhi::Device& d = *m_device;
    // Textures ImGui still owns (the font atlas).
    for (ImTextureData* tex : ImGui::GetPlatformIO().Textures)
        if (tex->RefCount == 1) destroyTexture(*tex);
    for (auto& [id, cached] : m_sets) d.destroy(cached.set);
    m_sets.clear();
    for (auto& [id, v] : m_views) destroy(v);
    m_views.clear();
    if (m_pipeline) d.destroy(m_pipeline);
    if (m_vs) d.destroy(m_vs);
    if (m_fs) d.destroy(m_fs);
    if (m_frameLayout) d.destroy(m_frameLayout);
    if (m_textureLayout) d.destroy(m_textureLayout);
    if (m_sampler) d.destroy(m_sampler);
    m_device = nullptr;
}

ImGuiRenderer::View& ImGuiRenderer::view(ImGuiID window) {
    View& v = m_views[window];
    if (v.uniforms) return v;
    v.uniforms = m_device->createBuffer({.size = u64{kUniformSlot} * rhi::kMaxFramesInFlight,
                                         .usage = rhi::BufferUsage::Uniform,
                                         .memory = rhi::MemoryType::Upload,
                                         .debugName = "ImGuiUniforms"});
    v.set = m_device->createDescriptorSet(m_frameLayout);
    const rhi::DescriptorWrite write[] = {{.binding = 0, .buffer = v.uniforms, .offset = 0, .range = sizeof(ImGuiFrameUniforms)}};
    m_device->updateDescriptorSet(v.set, write);
    return v;
}

void ImGuiRenderer::destroy(View& v) { // deferred until the GPU is done with it
    for (FrameBuffers& f : v.frames) {
        if (f.vertices) m_device->destroy(f.vertices);
        if (f.indices) m_device->destroy(f.indices);
    }
    if (v.set) m_device->destroy(v.set);
    if (v.uniforms) m_device->destroy(v.uniforms);
    v = {};
}

void ImGuiRenderer::forget(ImGuiID window) {
    if (const auto it = m_views.find(window); it != m_views.end()) {
        destroy(it->second);
        m_views.erase(it);
    }
}

// --- Textures -----------------------------------------------------------------------------

void ImGuiRenderer::destroyTexture(ImTextureData& tex) {
    const rhi::TextureHandle h = textureHandle(tex.GetTexID());
    if (h) {
        if (auto it = m_sets.find(tex.GetTexID()); it != m_sets.end()) {
            m_device->destroy(it->second.set);
            m_sets.erase(it);
        }
        m_device->destroy(h); // deferred until the GPU is done with it
    }
    tex.SetTexID(ImTextureID_Invalid);
    tex.SetStatus(ImTextureStatus_Destroyed);
}

void ImGuiRenderer::updateTexture(rhi::CommandList& cmd, ImTextureData& tex) {
    if (tex.Status == ImTextureStatus_WantDestroy) {
        // ImGui waits until the texture is unused by in-flight frames.
        if (tex.UnusedFrames >= static_cast<int>(rhi::kMaxFramesInFlight)) destroyTexture(tex);
        return;
    }
    if (tex.Status != ImTextureStatus_WantCreate && tex.Status != ImTextureStatus_WantUpdates) return;

    rhi::Device& d = *m_device;
    rhi::TextureHandle handle = textureHandle(tex.GetTexID());
    ImTextureRect region{0, 0, static_cast<unsigned short>(tex.Width), static_cast<unsigned short>(tex.Height)};
    if (tex.Status == ImTextureStatus_WantCreate) {
        handle = d.createTexture({.width = static_cast<u32>(tex.Width),
                                  .height = static_cast<u32>(tex.Height),
                                  .format = rhi::Format::RGBA8Unorm,
                                  .usage = rhi::TextureUsage::Sampled | rhi::TextureUsage::CopyDst,
                                  .debugName = "ImGuiTexture"});
        tex.SetTexID(textureId(handle));
    } else {
        region = tex.UpdateRect; // union of this frame's updates
    }
    // Stage the region as RGBA8 (Alpha8 atlases become white with alpha).
    const u32 rowBytes = u32{region.w} * 4;
    const u64 size = u64{rowBytes} * region.h;
    const rhi::BufferHandle staging = d.createBuffer(
        {.size = std::max<u64>(size, 4), .usage = rhi::BufferUsage::CopySrc, .memory = rhi::MemoryType::Upload,
         .debugName = "ImGuiTextureUpload"});
    auto* dst = static_cast<u8*>(d.mappedPointer(staging));
    for (int y = 0; y < region.h; ++y) {
        const auto* src = static_cast<const u8*>(tex.GetPixelsAt(region.x, region.y + y));
        u8* row = dst + u64{rowBytes} * static_cast<u64>(y);
        if (tex.Format == ImTextureFormat_RGBA32) {
            std::memcpy(row, src, rowBytes);
        } else {
            for (int x = 0; x < region.w; ++x) {
                row[x * 4 + 0] = row[x * 4 + 1] = row[x * 4 + 2] = 255;
                row[x * 4 + 3] = src[x];
            }
        }
    }
    cmd.copyBufferToTexture(staging, 0, rowBytes, handle,
                            {.x = region.x, .y = region.y, .width = region.w, .height = region.h});
    d.destroy(staging); // deferred: safe after this frame's commands run
    tex.SetStatus(ImTextureStatus_OK);
}

rhi::DescriptorSetHandle ImGuiRenderer::textureSet(rhi::TextureHandle texture) {
    const ImTextureID key = textureId(texture);
    CachedSet& cached = m_sets[key];
    if (!cached.set) {
        cached.set = m_device->createDescriptorSet(m_textureLayout);
        const rhi::DescriptorWrite writes[] = {{.binding = 0, .texture = texture}, {.binding = 1, .sampler = m_sampler}};
        m_device->updateDescriptorSet(cached.set, writes);
    }
    cached.lastUsed = m_device->frameNumber();
    return cached.set;
}

// --- Drawing --------------------------------------------------------------------------------

void ImGuiRenderer::prepare(rhi::CommandList& cmd, ImDrawData* drawData, ImGuiID window) {
    View& v = view(window);
    v.prepared = false;
    if (!drawData) return;
    if (drawData->Textures)
        for (ImTextureData* tex : *drawData->Textures) updateTexture(cmd, *tex);

    // Engine textures that disappeared (resized viewports, reloaded assets): drop their sets.
    const u64 now = m_device->frameNumber();
    for (auto it = m_sets.begin(); it != m_sets.end();) {
        if (now - it->second.lastUsed > kKeepUnusedSets) {
            m_device->destroy(it->second.set);
            it = m_sets.erase(it);
        } else {
            ++it;
        }
    }

    if (drawData->TotalVtxCount == 0) return;
    rhi::Device& d = *m_device;
    FrameBuffers& f = v.frames[d.frameIndex()];
    const u64 vbytes = u64(drawData->TotalVtxCount) * sizeof(ImDrawVert);
    const u64 ibytes = u64(drawData->TotalIdxCount) * sizeof(ImDrawIdx);
    if (vbytes > f.vertexCapacity) {
        if (f.vertices) d.destroy(f.vertices);
        f.vertexCapacity = std::max<u64>(vbytes * 3 / 2, 64 * 1024);
        f.vertices = d.createBuffer({.size = f.vertexCapacity, .usage = rhi::BufferUsage::Vertex,
                                     .memory = rhi::MemoryType::Upload, .debugName = "ImGuiVertices"});
    }
    if (ibytes > f.indexCapacity) {
        if (f.indices) d.destroy(f.indices);
        f.indexCapacity = std::max<u64>(ibytes * 3 / 2, 32 * 1024);
        f.indices = d.createBuffer({.size = f.indexCapacity, .usage = rhi::BufferUsage::Index,
                                    .memory = rhi::MemoryType::Upload, .debugName = "ImGuiIndices"});
    }
    auto* vdst = static_cast<ImDrawVert*>(d.mappedPointer(f.vertices));
    auto* idst = static_cast<ImDrawIdx*>(d.mappedPointer(f.indices));
    for (const ImDrawList* list : drawData->CmdLists) {
        std::memcpy(vdst, list->VtxBuffer.Data, static_cast<usize>(list->VtxBuffer.Size) * sizeof(ImDrawVert));
        std::memcpy(idst, list->IdxBuffer.Data, static_cast<usize>(list->IdxBuffer.Size) * sizeof(ImDrawIdx));
        vdst += list->VtxBuffer.Size;
        idst += list->IdxBuffer.Size;
    }
    // Points -> clip space (y down in points, up in clip space).
    const ImVec2 p = drawData->DisplayPos, s = drawData->DisplaySize;
    ImGuiFrameUniforms u{};
    u.scaleTranslate[0] = 2.0f / s.x;
    u.scaleTranslate[1] = -2.0f / s.y;
    u.scaleTranslate[2] = -1.0f - p.x * u.scaleTranslate[0];
    u.scaleTranslate[3] = 1.0f - p.y * u.scaleTranslate[1];
    std::memcpy(static_cast<u8*>(d.mappedPointer(v.uniforms)) + u64{d.frameIndex()} * kUniformSlot, &u, sizeof(u));
    v.prepared = true;
}

void ImGuiRenderer::render(rhi::CommandList& cmd, ImDrawData* drawData, ImGuiID window) {
    const View& v = view(window);
    if (!v.prepared || !drawData) return;
    const ImVec2 fbScale = drawData->FramebufferScale;
    const float fbW = drawData->DisplaySize.x * fbScale.x, fbH = drawData->DisplaySize.y * fbScale.y;
    if (fbW <= 0.0f || fbH <= 0.0f) return;
    rhi::Device& d = *m_device;
    const FrameBuffers& f = v.frames[d.frameIndex()];
    cmd.setPipeline(m_pipeline);
    cmd.setViewport({0.0f, 0.0f, fbW, fbH, 0.0f, 1.0f});
    cmd.setVertexBuffer(0, f.vertices);
    cmd.setIndexBuffer(f.indices, sizeof(ImDrawIdx) == 2 ? rhi::IndexType::U16 : rhi::IndexType::U32);
    const u32 offsets[] = {d.frameIndex() * kUniformSlot};
    cmd.bindDescriptorSet(0, v.set, offsets);

    const ImVec2 clipOff = drawData->DisplayPos;
    u32 globalVtx = 0, globalIdx = 0;
    ImTextureID bound = ImTextureID_Invalid;
    for (const ImDrawList* list : drawData->CmdLists) {
        for (const ImDrawCmd& c : list->CmdBuffer) {
            if (c.UserCallback) {
                if (c.UserCallback != ImGui::GetPlatformIO().DrawCallback_ResetRenderState) c.UserCallback(list, &c);
                continue;
            }
            const float x0 = std::max(0.0f, (c.ClipRect.x - clipOff.x) * fbScale.x);
            const float y0 = std::max(0.0f, (c.ClipRect.y - clipOff.y) * fbScale.y);
            const float x1 = std::min(fbW, (c.ClipRect.z - clipOff.x) * fbScale.x);
            const float y1 = std::min(fbH, (c.ClipRect.w - clipOff.y) * fbScale.y);
            if (x1 <= x0 || y1 <= y0) continue;
            cmd.setScissor({static_cast<i32>(x0), static_cast<i32>(y0), static_cast<u32>(x1 - x0), static_cast<u32>(y1 - y0)});
            const ImTextureID id = c.GetTexID();
            if (id != bound) {
                const rhi::TextureHandle tex = textureHandle(id);
                if (!tex) continue;
                cmd.bindDescriptorSet(1, textureSet(tex));
                bound = id;
            }
            cmd.drawIndexed(c.ElemCount, 1, c.IdxOffset + globalIdx, static_cast<i32>(c.VtxOffset + globalVtx));
        }
        globalVtx += static_cast<u32>(list->VtxBuffer.Size);
        globalIdx += static_cast<u32>(list->IdxBuffer.Size);
    }
}

} // namespace ayana::editor
