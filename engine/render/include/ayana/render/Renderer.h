#pragma once

#include "ayana/render/Camera.h"
#include "ayana/render/Camera2D.h"
#include "ayana/render/Mesh.h"
#include "ayana/render/RenderWorld.h"
#include "ayana/rhi/Device.h"

#include <functional>
#include <memory>
#include <span>
#include <utility>

namespace ayana::render {

struct RenderStats {
    u32 drawCalls = 0;
    u32 triangles = 0;
    float size3D = 1.0f;    // how large the 3D view was drawn before it was brought to full size (D-363, D-459)
    u32 meshes = 0;         // 3D meshes drawn; those that look alike share a draw call
    u32 lights = 0;         // point and spot lights that reach the view
    u32 shadowMeshes = 0;   // drawn into shadow maps, once for each one they reach
    u32 plants = 0;         // of landscapes (D-368), as the GPU last told, some frames ago (`triangles` counts theirs)
    u32 lampMaps = 0;       // shadow maps of point and spot lights drawn again, as something in them changed
    u32 farPictures = 0;    // models drawn as pictures (D-464), among `meshes`
    u32 meshesOutside = 0;  // and those left out, as the view doesn't reach them
    // Left out on the GPU, as others hide them (D-269), some frames ago: that's when it's known. `meshes` and `triangles` count them as if they were drawn.
    u32 meshesHidden = 0, trianglesHidden = 0;
    u32 chunksUploaded = 0; // sprite chunks written to the GPU: new or changed ones only
    // Virtualized geometry (D-289): the clusters and triangles the GPU chose, some frames ago (`triangles` counts them too),
    // and whether a virtual mesh is still being made (it isn't drawn until it's ready).
    u32 virtualClusters = 0, virtualTriangles = 0;
    bool virtualBuilding = false;
    bool virtualLoading = false; // a finer level is still being read (D-362)
    u64 virtualBytes = 0;        // of the GPU's memory that virtual meshes take, with the levels they've needed
    u32 tracedObjects = 0, tracedTriangles = 0; // what rays go through (D-385); 0: nothing is traced
    // Fluid particles (D-294), as the GPU last told (some frames ago), of the first fluid: how many there are, how many are
    // in its basin, the highest and the lowest of them, and how far above the floor they are on average: half as deep as still water is.
    u32 fluidParticles = 0, fluidInside = 0;
    float fluidTop = 0.0f, fluidBottom = 0.0f, fluidMiddle = 0.0f;
};

// Simple forward renderer. Each view is a list of passes (PassList.h), which are in src/passes, a file each:
//   3D: the scene in HDR (RGBA16F + D32F, reverse-Z): sky -> opaque meshes -> sprites -> bloom -> grid; then the
//       ACES curve and sRGB encoding into the caller's target.
//   2D: lights -> water reflections -> the scene in HDR: sprites, water -> bloom -> grid; then sRGB encoding only
//       (pixel-exact colors).
//   Both: the game's UI on top.
class Renderer {
public:
    Renderer();
    ~Renderer(); // shutdown() comes first, while the device is there
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    // Pipelines built from the embedded shaders: (ready, total). For the editor's status bar.
    std::pair<u32, u32> pipelineStatus() const;
    // outputFormat: format of the textures passed to render() (UNORM, non-sRGB).
    // `made` is called after each of the pipelines, which take most of a first start; what it does may use the device.
    bool init(rhi::Device& device, rhi::Format outputFormat, std::function<void()> made = {});
    static constexpr u32 kStartPipelines = 107; // about how many that is, to say how far it is
    void shutdown();
    // Makes every pipeline again from shaders::code(), for shaders compiled live (TODO 4.4, D-277). The new passes are
    // kept only if all their pipelines are made; otherwise the old ones stay and it returns false. Waits for the GPU.
    bool reloadShaders();

    // Records the frame into `cmd`. `target` must be `width` x `height` pixels.
    void render(rhi::CommandList& cmd, const RenderWorld& world, const Camera& camera, rhi::TextureHandle target,
                u32 width, u32 height);

    // 2D view of the same world (orthographic camera, sprites only).
    void render2D(rhi::CommandList& cmd, const RenderWorld& world, const Camera2D& camera, rhi::TextureHandle target,
                  u32 width, u32 height, float framebufferScale);

    // What render() drew, `drawn`, as a picture that materials and sprites show (D-451): into an RGBA8UnormSrgb texture of the same size, which is
    // ready to be read before and after.
    void makePicture(rhi::CommandList& cmd, rhi::TextureHandle drawn, rhi::TextureHandle picture, u32 width, u32 height);

    // A split screen (D-452): each part is what a renderer with this one's output format drew, as large as its rectangle (x, y, width, height), or smaller:
    // then each of its pixels is enlarged, with sharp edges (D-458). Then the world's UI
    // and its filter, over all of them. Where there's no part it's black.
    struct Part {
        rhi::TextureHandle drawn; // in the RenderTarget state, before and after
        math::vec4 pixels{};
        math::vec2 size{}; // `drawn`'s; 0: as its rectangle
    };
    void putTogether(rhi::CommandList& cmd, const RenderWorld& world, std::span<const Part> parts, rhi::TextureHandle target, u32 width, u32 height);

    const RenderStats& stats() const;

    // Bloom (D-088): a chain of half-size HDR levels. How many follows the view's height (D-140), so the halo covers the
    // same share of the picture at every size: the smallest level is about 22 pixels high.
    static constexpr u32 kBloomLevels = 8; // at most
    static u32 bloomLevelsFor(u32 height);

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl; // between init() and shutdown()
};

} // namespace ayana::render
