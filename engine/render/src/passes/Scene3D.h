#pragma once
#include <span>

#include "Occlusion.h"
#include "Fluid.h"
#include "FarPictures.h"
#include "Foliage.h"
#include "Weather.h"
#include "Hair.h"
#include "Lamplight.h"
#include "GlobalIllumination.h"
#include "Decals.h"
#include "Mist.h"
#include "RayTracing.h"
#include "Reflections.h"
#include "Particles3D.h"
#include "PixelWorlds.h"
#include "VirtualGeometry.h"
#include "Post.h"
#include "ayana/render/Cascades.h"
#include "ayana/render/Frustum.h"
#include "ayana/render/LightGrid.h"
#include "ayana/render/LocalShadows.h"
#include "ayana/render/MaterialCache.h"
#include "Screen.h"
#include "SelectionOutline.h"
#include "Sprites.h"

#include <algorithm>
#include <array>
#include <map>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ayana::render {

// The 3D view: sky, opaque meshes, sprites, bloom, then the editor's grid.
// Where an object was in the last frame.
struct ObjectBefore {
    math::mat4 model;
    u32 joints = 0;
};

class Scene3D {
public:
    Scene3D(Context& ctx, Sprites& sprites);
    ~Scene3D();
    // Whether this world's reflections are traced (D-385), and whether its edges are smoothed over several frames: with rays also in place of
    // four samples a pixel, as Apple's graphics chips run a shader that can trace for each sample, which takes many times as long.
    bool traces(const RenderWorld& world) const;
    bool temporal(const RenderWorld& world) const;
    void finish(const RenderWorld& world); // once the passes have run
    // Before add(), in a list of its own: the pictures that reflection probes need now (D-358).
    void updateReflections(rhi::CommandList& cmd, const RenderWorld& world, const Camera& camera, Bloom& bloom, Shafts& shafts);
    // The scene is drawn into `scene` and ends up in `full`, which is the same one, or a larger one it's upscaled to (D-363).
    void add(PassList& passes, const RenderWorld& world, const Camera& camera, const SceneTarget& scene, const SceneTarget& full, Bloom& bloom, Shafts& shafts);

    // After add(): the world's outlined meshes as a bare shape, into a depth buffer (D-471). False: there's none.
    bool addOutlined(PassList& passes, const RenderWorld& world, const Camera& camera, SelectionOutline& outline, u32 width, u32 height);

private:
    // What a mesh's pipeline depends on: the kind of material, and the vertex streams it needs. Made when first drawn.
    struct PipelineKey {
        MaterialBlend blend = MaterialBlend::Opaque;
        bool doubleSided = false;
        bool textured = false;     // else factors only
        bool normalMapped = false; // reads tangents
        bool mirrored = false;     // a negative scale turns its triangles around
        bool shadow = false;       // into a shadow map: only depth
        bool samples = false;      // into textures with 4 samples
        bool colored = false;      // reads colors from the mesh
        bool posed = false;        // its vertices follow joints
        bool early = false;        // depth and motion, for Screen
        bool wire = false;         // only its edges
        bool shell = false;        // once more, inside out (D-355)
        bool rich = false;         // a clear coat, sheen or light that passes through (D-361)
        bool rays = false;         // its reflections are traced (D-385)
        bool far = false;          // a picture of it, on a card (D-464)
        bool cover = false;        // only its depth, over what's see-through (D-457)
        u32 shader = 0;            // the project's that draws it (GpuShader::id, D-354); 0: the engine's
        u64 value() const { return u64{shader} << 32 | static_cast<u32>(blend) | (doubleSided ? 4u : 0u) | (textured ? 8u : 0u) | (normalMapped ? 16u : 0u) | (mirrored ? 32u : 0u) | (shadow ? 64u : 0u) | (samples ? 128u : 0u) | (colored ? 256u : 0u) | (posed ? 512u : 0u) | (early ? 1024u : 0u) | (wire ? 2048u : 0u) | (shell ? 4096u : 0u) | (rich ? 8192u : 0u) | (rays ? 16384u : 0u) | (cover ? 32768u : 0u) | (far ? 65536u : 0u); }
        VertexStreams streams() const { return (normalMapped ? VertexStreams::Tangents : VertexStreams::None) | (colored ? VertexStreams::Colors : VertexStreams::None) | (posed ? VertexStreams::Skin : VertexStreams::None); }
        bool blended() const { return blend == MaterialBlend::Transparent || blend == MaterialBlend::Additive; }
    };
    struct Drawn {
        const DrawItem* item;
        const GpuMesh* mesh;
        PipelineKey key;
        u32 textures = 0;      // which of m_textureSets, for a textured one
        float distance = 0.0f; // from the camera, for blended ones
        u32 level = 0;         // of detail
        u32 block = 0;         // where its shader's numbers are, for one of the project's
        // Drawn in one call with `o`: only what's in the object's own data may differ.
        auto order() const { return std::tuple(key.value(), textures, mesh->vertexBuffer.index, level, block); } // like ones next to each other
        bool alike(const Drawn& o) const { return mesh == o.mesh && level == o.level && textures == o.textures && block == o.block && key.value() == o.key.value(); }
    };
    // The engine's five; the sampling, in its index (D-280); the project's shader's own; and 1 in the last one's index when there's such a shader.
    using TextureSetKey = std::array<rhi::TextureHandle, 6 + ShaderAsset::kMaxTextures + 1>;
    struct TextureSetLess {
        bool operator()(const TextureSetKey& a, const TextureSetKey& b) const {
            return std::ranges::lexicographical_compare(a, b, {}, &id, &id);
        }
        static u64 id(rhi::TextureHandle t) { return u64{t.index} << 32 | t.generation; }
    };

    const GpuMesh* mesh(MeshId id); // the rock: once it's made
    PipelineKey keyOf(const DrawItem& item, const GpuMesh& mesh) const;
    rhi::PipelineHandle pipelineFor(PipelineKey key, const GpuMaterial* material = nullptr);
    u32 texturesOf(const GpuMaterial& material, bool custom = false); // its place in m_textureSets; custom: for its own shader
    void releaseStaleTextureSets();
    void sortMeshes(const RenderWorld& world, const Camera& camera, const Frustum& view, bool samples);
    // The sun's shadow maps: fits them to the view, adds their passes, and tells `fu` where they are.
    void addAbove(PassList& passes, const Camera& camera, FrameUniforms& fu); // D-369
    void addShadows(PassList& passes, const RenderWorld& world, const Camera& camera, float aspect, FrameUniforms& fu);
    // Writes the objects' data, in drawing order, for this frame's draws. Returns the first one's number; `count`: how many fit.
    u32 writeObjects(std::span<const Drawn> meshes, u32& count);
    // The largest of m_solid, which may hide others, into m_occluders. False when it isn't worth it.
    bool findOccluders(const Camera& camera, bool samples);
    void addOcclusion(PassList& passes, const math::mat4& viewProj, const SceneTarget& scene, u32 frame);
    // See-through meshes and sprites, from the furthest to the nearest.
    void drawBlended(rhi::CommandList& cmd, const RenderWorld& world, const Camera& camera, const Sprites::View& sprites, u32 frame, rhi::DescriptorSetHandle view,
                     bool samples);
    void drawLines(rhi::CommandList& cmd, std::span<const LineDraw> lines, u32 frame);
    void fullscreen(rhi::CommandList& cmd, rhi::PipelineHandle pipeline, u32 frame, rhi::DescriptorSetHandle texture = {}, rhi::DescriptorSetHandle second = {});
    void drawMeshes(rhi::CommandList& cmd, std::span<const Drawn> meshes, u32 firstObject, u32 frame, rhi::DescriptorSetHandle view, bool culled = false, bool early = false);

    // How simple a mesh may be drawn in this view, the same in its shadow: else one would fall on the other.
    struct Detail {
        math::vec3 eye{};
        float pixel = 0.0f; // how many world units the allowed error is, one unit away; in a flat view, everywhere
        bool flat = false;
        float far = 0.0f; // and how many units what's drawn as a picture is wide and high at most (D-464), as `pixel`
        float farPosed = 1.0f; // times `far`, for an animated one
    } m_detail;
    u32 levelOf(const DrawItem& item, const GpuMesh& mesh) const;

    Context& m_ctx;
    Sprites& m_sprites;
    rhi::PipelineHandle m_sky[2], m_grid, m_line, m_lineOnTop; // the sky: with 1 and with 4 samples
    std::unordered_map<u64, rhi::PipelineHandle> m_meshes; // by PipelineKey::value()
    CustomPipelines m_custom;                              // those of the project's shaders
    rhi::DescriptorSetLayoutHandle m_customLayout;         // m_mapsLayout and what such a shader has
    u32 blockOf(const DrawItem& item, bool shell); // its shader's numbers
    float m_passed = 0.0f;                         // seconds since the last picture, for what its shader moves
    std::map<std::tuple<const GpuMaterial*, const std::vector<MaterialSetting>*, bool>, u32> m_blocks; // this view's numbers
    rhi::DescriptorSetLayoutHandle m_mapsLayout; // a material's four textures and their sampler
    rhi::SamplerHandle m_mapSampler;
    rhi::TextureHandle m_flat; // a normal map without bumps
    std::vector<std::pair<TextureSetKey, rhi::DescriptorSetHandle>> m_textureSets;
    std::map<TextureSetKey, u32, TextureSetLess> m_textureSetAt; // where each is
    std::map<std::pair<const GpuMaterial*, bool>, u32> m_materialSets;  // this view's
    std::vector<SpriteDraw> m_sprites3D;   // the world's, from the furthest plane to the nearest
    Screen m_screen;
    Reflections m_reflections;
    Mist m_mist;              // light in the fog (D-359)
    rhi::DescriptorSetHandle m_mistSet; // for the sky
    rhi::DescriptorSetHandle m_airSet; // the same with the view's numbers, for sprites (D-448)
    Decals m_decals;                    // D-360
    PixelWorlds m_tracks;               // the one picture of the tracks in the snow (D-445)
    rhi::TextureHandle m_mistSetFor;
    RayTracing m_rays;                  // D-385
    bool m_traced = false;
    bool m_wet = false; // it rains, or has              // this view's reflections are
    std::vector<RayTracing::Item> m_tracedItems;
    bool m_capture = false;   // this view is a probe's: only the scene itself, and nothing that lasts from one view to the next
    math::mat4 m_reflectBefore; // viewProj of Screen::before()
    // How things were in the last frame, for temporal smoothing.
    struct Before {
        math::mat4 model;
        i32 firstJoint = -1; // in m_jointsBefore
    };
    ObjectBefore beforeOf(const DrawItem& item) const;
    void rememberObjects(const RenderWorld& world);
    std::unordered_map<u64, Before> m_before;
    std::vector<math::mat4> m_jointsBefore;
    math::mat4 m_viewProjBefore;
    bool m_temporal = false;  // this view
    bool m_moves = false;     // and whether what it moved since the last one is needed: for that, or for motion blur (D-450)
    u64 m_movedFrame = 0;     // the last one of those; 0: none
    math::vec3 m_movedForward{0, 0, -1}, m_movedFrom{};
    float m_movedTime = 0.0f;
    u32 m_jitter = 0;
    u32 m_firstJointBefore = 0;
    std::vector<Drawn> m_solid, m_blended; // this view's, in drawing order
    Occlusion m_occlusion;
    Lamplight m_lamplight;     // D-456: for the particles and the hair
    Particles3D m_particles3D; // D-287
    VirtualGeometry m_virtual; // D-289
    GlobalIllumination m_gi;   // D-290
    FluidPass m_fluid;         // D-294
    HairPass m_hair;           // D-295
    Foliage m_foliage;         // D-368
    std::unique_ptr<FarPictures> m_far; // D-464
    std::vector<DrawItem> m_farItems;   // this view's: each stands for all the parts of a model
    Weather m_weather;         // D-369
    const WeatherDraw* m_falls = nullptr; // this view's
    bool m_open = false;       // there's a map of what's under the open sky: the layer after the sun's
    std::vector<Drawn> m_outlined;
    std::vector<Drawn> m_roofs; // what keeps rain and snow away
    void drawPlants(rhi::CommandList& cmd, u32 slot, Foliage::Into into, u32 frame, rhi::DescriptorSetHandle view, bool wire = false);
    std::vector<Drawn> m_virtualDraws; // this view's solid ones that it draws; as ordinary meshes in the early pass
    // Last frame's early depth, for particles that bounce: whether it was drawn, its size, and the camera it was seen with.
    bool m_earlyBefore = false;
    u32 m_earlyWidth = 0, m_earlyHeight = 0;
    math::mat4 m_particleViewProj;
    std::vector<Drawn> m_occluders;
    std::vector<Occlusion::Batch> m_solidBatches;
    std::vector<Occlusion::Box> m_solidBoxes;
    bool m_culled = false;     // whether m_solid is drawn as the GPU says
    u64 m_viewsFrame = ~0ull;  // and which view of that frame this is
    u32 m_view = 0;
    rhi::DescriptorSetHandle m_frameSet; // FrameUniforms, for the sky and the grid
    StorageRing m_objects;
    StorageRing m_joints;                          // RenderWorld::joints, of every view of the frame
    rhi::DescriptorSetLayoutHandle m_jointLayout;
    rhi::DescriptorSetHandle m_jointSet;
    rhi::BufferHandle m_jointSetFor;
    u32 m_firstJoint = 0;                          // this view's
    void writeJoints(const RenderWorld& world);
    bool m_warnedJoints = false;
    struct Box {
        math::vec3 min, max;
    };
    static Box boxOf(const DrawItem& item, const GpuMesh& mesh) { return item.firstJoint >= 0 ? Box{item.boxMin, item.boxMax} : Box{mesh.boundsMin, mesh.boundsMax}; }
    static constexpr u32 kShadowSize = 2048;
    rhi::DescriptorSetLayoutHandle m_viewLayout; // the shadow maps and their sampler, the lights and their cells
    rhi::SamplerHandle m_shadowSampler;
    struct ShadowMap {
        rhi::TextureHandle texture; // a layer for each cascade
        rhi::DescriptorSetHandle set; // of m_viewLayout, with the light buffers it was made for
        rhi::BufferHandle lights, cells;
        rhi::TextureHandle sky, local, open;
        rhi::BufferHandle views;
        rhi::TextureHandle probes, early, before; // for reflections
        rhi::TextureHandle mist, decalPictures, tracks;
        rhi::BufferHandle decals, decalCells;
        rhi::AccelerationHandle traced;
        rhi::BufferHandle tracedObjects, tracedTriangles;
        rhi::TextureHandle tracedPictures;
        rhi::BufferHandle giLight; // global illumination's probes, when the set was made
        u32 layers = 0;
    };
    ShadowMap makeShadowMap(u32 size, u32 layers);
    void needShadowLayers(u32 layers); // of the sun's
    void destroyShadowMap(ShadowMap& map);
    rhi::DescriptorSetHandle viewSet(ShadowMap& map, rhi::TextureHandle sky, rhi::TextureHandle local, rhi::TextureHandle open, rhi::TextureHandle early, rhi::TextureHandle before); // made again when a buffer has grown
    void addLights(const RenderWorld& world, const Camera& camera, float aspect, FrameUniforms& fu);
    // Shadow maps for the lights of this view (m_viewLights): shares them out, and adds passes for those that aren't up to date.
    void addLocalShadows(PassList& passes, const RenderWorld& world);
    Particles3D::Ball throws(const ParticleDraw3D& p) const;
    Particles3D::Ball throws(const HairDraw& h) const;
    u64 airCasters(const RenderWorld& world, const math::mat4& viewProj) const;
    void drawAirShadows(rhi::CommandList& cmd, const RenderWorld& world, const math::mat4& viewProj, u32 frame);
    rhi::DescriptorSetHandle m_lampSet;                 // this view's m_lamplight
    Drawn shadowOf(const DrawItem& item, const GpuMesh& mesh); // as a shadow map draws it
    bool m_lamps = false; // whether a light of this view has shadow maps
    LocalShadows m_localShadows;
    ShadowMap m_localMaps; // made when a light first asks
    std::array<std::vector<Drawn>, LocalShadows::kMaps> m_localCasters;
    StorageRing m_shadowViews;
    ShadowMap m_shadowMap, m_noShadow; // the latter: one pixel that's never in shadow, for views without
    bool m_noShadowReady = false;
    rhi::TextureHandle m_noSky;       // a black cube, for views without a picture
    rhi::SamplerHandle m_skySampler;
    rhi::DescriptorSetHandle m_skySet; // of Context::textureLayout: the sky pass's
    rhi::TextureHandle m_skySetFor;
    std::array<std::vector<Drawn>, kMaxCascades> m_casters;
    bool m_warnedObjects = false, m_warnedLights = false;
    StorageRing m_lights, m_lightCells, m_lines;
    LightGrid m_lightGrid;
    std::vector<LocalLight> m_viewLights; // those that reach this view
    std::vector<LocalLight> m_farLights;  // and the others that rays may see at work
    // The built-in meshes, by MeshId; the rock is m_virtual's.
    static constexpr std::pair<MeshId, const char*> kShapes[] = {{MeshId::Cube, "Cube"}, {MeshId::Sphere, "Sphere"}, {MeshId::Quad, "Quad"}, {MeshId::Plane, "Plane"},
                                                                 {MeshId::Cylinder, "Cylinder"}, {MeshId::Capsule, "Capsule"}, {MeshId::Cone, "Cone"}};
    std::array<GpuMesh, 9> m_shapes;
    // Lit sprites (D-280): this frame's draws, with theirs resolved (turned to the camera, a material), and their materials.
    std::span<const DrawItem> m_draws;
    std::vector<DrawItem> m_resolved;
    std::map<std::tuple<u64, u64, bool>, GpuMaterial> m_spriteMaterials;
    rhi::SamplerHandle m_spritePixelated, m_spriteSmooth;
    void resolveDraws(const RenderWorld& world, const Camera& camera);
    // Cloths (D-292): a mesh each, its vertices written again each frame from where physics left its points.
    struct ClothBuffers {
        struct Look { // what has one material
            rhi::BufferHandle indices;
            std::array<GpuMesh, rhi::kMaxFramesInFlight> frames;
            GpuMaterial material;
        };
        std::array<rhi::BufferHandle, rhi::kMaxFramesInFlight> vertices; // one for each frame on the way
        std::vector<Look> looks;
        u32 columns = 0, rows = 0;
        u64 revision = 0;    // of its mesh (D-462); 0: a sheet
        u64 written = ~0ull; // the device frame
        std::vector<math::vec3> normals; // while they're worked out
    };
    std::unordered_map<u64, ClothBuffers> m_clothMeshes;
    // Meshes made while the game runs (DrawItem::shape: a broken object's pieces, D-293), by their key, and the frame
    // each was last drawn in: let go of when they haven't been for a while.
    struct ShapeMesh {
        GpuMesh mesh;
        u64 used = 0;
        u32 revision = 0;
    };
    std::unordered_map<u64, ShapeMesh> m_shapeMeshes;
    // Meshes with a shape of their own (morph targets, D-454), by the draw's id and what it's made from. Written only when the shape changes, each time
    // into the buffer that was written longest ago, which no frame on the way still reads.
    struct MorphMesh {
        std::shared_ptr<const MeshMorph> from; // kept, so that no other can have its address
        std::array<rhi::BufferHandle, rhi::kMaxFramesInFlight> buffers;
        GpuMesh shown; // the model's, but for its vertices
        std::vector<float> shapes;
        math::vec3 low{}, high{};
        u32 latest = 0;
        u64 written = ~0ull, used = 0; // device frames
    };
    std::map<std::pair<u64, const MeshMorph*>, MorphMesh> m_morphMeshes;
    struct MorphWrite {
        MorphMesh* mesh;
        Vertex* out;
        bool whole; // a new buffer
    };
    std::vector<MorphWrite> m_morphWrites;
    MorphMesh* morphMesh(const DrawItem& item, std::span<const float> shapes); // null: there's no memory for it. Asks for what's to be written
    void showMorphs(const RenderWorld& world); // in m_resolved
    void sweepMorphMeshes(bool all);
    ClothBuffers* clothMesh(const ClothDraw& cloth); // null: there's nothing of it
    void dropClothMesh(ClothBuffers& m);
};

} // namespace ayana::render
