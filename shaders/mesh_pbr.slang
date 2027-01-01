// Forward PBR-ish shading: GGX specular, Lambert diffuse, one directional
// light and a hemispheric ambient term. The entry points are the kinds of material (D-238): plain factors, textures, and
// textures with a normal map; the Cutout ones leave holes.

import common;
import probes;
import reflections;
import mist;

[[vk::binding(0, 0)]] ConstantBuffer<FrameData> frame;
// Every object of the frame. A draw's instance number is its object's place here: SV_VulkanInstanceID is SPIR-V's raw
// InstanceIndex and Metal's [[instance_id]], which both count from the draw's first instance (D-227).
[[vk::binding(1, 0)]] StructuredBuffer<ObjectData> objects;

[[vk::binding(0, 1)]] Texture2D baseColorMap;
[[vk::binding(1, 1)]] Texture2D metallicRoughnessMap; // roughness in green, metallic in blue, as in glTF
[[vk::binding(2, 1)]] Texture2D normalMap;
[[vk::binding(3, 1)]] Texture2D emissiveMap;
[[vk::binding(4, 1)]] Texture2D occlusionMap; // in red: how much of the light from around reaches the surface
[[vk::binding(5, 1)]] SamplerState mapSampler;
#ifdef CUSTOM_SET // a project's shader (D-354) goes on in this set. It's here because Metal's slots follow the order of these lines
#include "custom.slangh"
#endif

[[vk::binding(0, 2)]] Texture2DArray sunShadows; // depths seen from the sun, a cascade each
[[vk::binding(1, 2)]] SamplerComparisonState shadowSampler;

struct LocalLight {
    float4 position;  // w = range
    float4 color;     // w = the cosine where a cone ends (-2: no cone)
    float4 direction; // w = 1 / how much the cosine grows from there to where it's at full strength
    float4 shadow;    // x = its first shadow map, y = strength (0: none), z = 1 when it has six, w = a pixel's size one unit away
    float4 more;      // x = its strength in the fog (mist_light.slang), y = its shadows', whether they have a map or not, z = what's nearer casts none
};
[[vk::binding(2, 2)]] StructuredBuffer<LocalLight> lights;
[[vk::binding(3, 2)]] StructuredBuffer<uint> lightCells; // render::LightGrid: which lights reach each part of the view
[[vk::binding(4, 2)]] TextureCube skyPicture; // the sky, rougher with each mip level
[[vk::binding(5, 2)]] SamplerState skySampler;
[[vk::binding(6, 2)]] Texture2DArray localShadows; // depths seen from point and spot lights
[[vk::binding(7, 2)]] StructuredBuffer<float4x4> shadowViews; // for each of them: world to its picture (0 to 1, down) and depth
[[vk::binding(8, 2)]] Texture2D<float> openness; // ambient occlusion, for each pixel
[[vk::binding(9, 2)]] StructuredBuffer<float4> giLight;    // global illumination's probes (D-290): their light
[[vk::binding(10, 2)]] StructuredBuffer<float2> giMoments; // and how far they see
[[vk::binding(11, 2)]] Texture2D reflectionProbes; // what reflection probes see (D-358), a row of tiles each (reflections.slang)
[[vk::binding(12, 2)]] Texture2D<float> earlyDepth; // of the solid meshes in this picture
[[vk::binding(13, 2)]] Texture2D sceneBefore;       // the last picture, before the finish
[[vk::binding(14, 2)]] SamplerState screenSampler;  // smooth, up to the edge
[[vk::binding(15, 2)]] Texture2D mistPicture;       // the fog's light up to each depth (D-359)
struct Decal { // D-360
    float4x4 toBox; // world to the unit cube around zero
    float4 color;   // a = opacity
    float4 surface; // x = metallic, y = roughness, z = the normal map's strength, w = the least cosine between its way and the surface's
    float4 glow;    // w = its layer
    float4 more;    // x = 1 with a picture, y = 1 with a normal map, z = how much of the surface's metal and roughness it replaces
};
[[vk::binding(16, 2)]] StructuredBuffer<Decal> decals;
[[vk::binding(17, 2)]] StructuredBuffer<uint> decalCells; // as lightCells
[[vk::binding(18, 2)]] Texture2DArray decalPictures;
[[vk::binding(19, 2)]] Texture2DArray decalNormals;
struct RayObject { // what rays can hit (D-385): render::RayTracing
    float4 toWorld0, toWorld1, toWorld2; // for normals, a row each; w = its scale, metallic, roughness
    float4 color;    // a = opacity
    float4 emissive; // w = below which opacity there's a hole
    float4 uv;       // xy = how often its pictures repeat (0: only their average color), zw = from where on
    uint4 more;      // its first triangle; its pictures' layers: color, glow, and metal and roughness (-1: none)
};
// Declared for every variant, as Metal's slots follow the order of these lines; only those with RAYS read them.
[[vk::binding(20, 2)]] RaytracingAccelerationStructure rayScene;
[[vk::binding(21, 2)]] StructuredBuffer<RayObject> rayObjects;
[[vk::binding(22, 2)]] StructuredBuffer<uint> rayTriangles; // ray_triangles.slang
[[vk::binding(23, 2)]] Texture2DArray rayPictures;
[[vk::binding(24, 2)]] Texture2D snowTracks; // for each place, how high the lowest thing was that went over it, and when (D-445): scene::SnowTracks
static const uint3 kLightCells = uint3(16, 9, 24);

[[vk::binding(0, 3)]] StructuredBuffer<float4x4> joints; // of every posed object of the frame

// Virtualized geometry (D-289), in place of the joints: a mesh's vertices (assets::VirtualVertex, two uint4 each: position and
// the folded normal, then uv and color), its clusters' indices, the clusters, and those a view draws with their objects (virtual_geometry.slang).
struct VirtualCluster {
    float4 group, refined, bounds, errors;
    uint firstIndex, triangles, level, pad;
};
[[vk::binding(1, 3)]] StructuredBuffer<uint4> virtualVertices;
[[vk::binding(2, 3)]] StructuredBuffer<uint> virtualIndices;
[[vk::binding(3, 3)]] StructuredBuffer<VirtualCluster> virtualClusters;
[[vk::binding(4, 3)]] StructuredBuffer<uint2> virtualVisible;
[[vk::binding(5, 3)]] StructuredBuffer<ObjectData> virtualObjects; // the same as `objects`, for the fragment shader
#ifndef CUSTOM_SET
#define FAR_CARD
#define FOLIAGE_SET 3
#define FOLIAGE_FIRST 6
#include "foliage.slangh" // D-368
#endif

struct VSIn {
    float3 position : POSITION;
    float3 normal : NORMAL;
    float2 uv : TEXCOORD0;
};

struct VSOut {
    float4 position : SV_Position;
    float3 worldPos : POSITION1;
    float3 normal : NORMAL;
    float2 uv : TEXCOORD0;
    float4 color : COLOR1; // the mesh's own
    float3 rest : POSITION2; // where it was made, before the joints moved it (D-460)
    nointerpolation float4 baseColor : COLOR;
    nointerpolation float4 material : TEXCOORD1;
    nointerpolation float4 emissive : TEXCOORD2;
    nointerpolation float2 occlusion : TEXCOORD3; // the map's strength, and 1 for a material whose color is added (below 0: as ObjectData has it)
#ifdef RICH // as in ObjectData (D-361)
    nointerpolation float4 coat : TEXCOORD4;
    nointerpolation float4 sheen : TEXCOORD5;
    nointerpolation float4 through : TEXCOORD6;
#endif
};

VSOut transform(VSIn i, float4 color, ObjectData object) {
    VSOut o;
    o.color = color;
    o.rest = i.position;
    float4 world = mul(object.model, float4(i.position, 1.0));
    o.worldPos = world.xyz;
    o.position = mul(frame.viewProj, world);
    o.normal = mul(object.normalMatrix, float4(i.normal, 0.0)).xyz;
    o.uv = i.uv * object.uvScale.xy + asfloat(object.joints.zw); // a part of it: a lit sprite's frame (D-280)
    o.baseColor = object.baseColor;
    o.material = object.material;
    o.emissive = object.emissive;
    o.occlusion = object.uvScale.zw;
#ifdef RICH
    o.coat = object.coat;
    o.sheen = object.sheen;
    o.through = object.through;
#endif
#ifdef CUSTOM_VERTEX // a project's shader moves it (custom.slangh, D-354)
    Vertex v = { o.worldPos, o.normal, mul(object.model, float4(0.0, 0.0, 0.0, 1.0)).xyz, o.uv, o.color };
    vertex(v);
    o.worldPos = v.position;
    o.position = mul(frame.viewProj, float4(v.position, 1.0));
    o.normal = v.normal;
    o.uv = v.uv;
    o.color = v.color;
#endif
    return o;
}

// With RAYS, only the fragment shaders: a surface is placed by the same vertex shaders, traced or not, and a second copy would only make games larger.
#ifdef RAYS
#define VERTEX
#else
#define VERTEX [shader("vertex")]
#endif

VERTEX
VSOut vsMain(VSIn i, uint instance : SV_VulkanInstanceID) {
    return transform(i, float4(1.0), objects[instance]);
}

#ifndef CUSTOM_SET
VSOut plant(VSIn i, float4 color, uint instance) {
    PlantVertex v = plantVertex(i.position, i.normal, instance, plantPart.now.xyz);
    ObjectData object = plantPart.look;
    object.model = object.normalMatrix = float4x4(1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1);
    return transform({v.position, v.normal, i.uv}, v.color * color, object);
}
VERTEX
VSOut vsPlant(VSIn i, uint instance : SV_VulkanInstanceID) { return plant(i, float4(1.0), instance); } // a landscape's (D-368)
VERTEX
VSOut vsPlantColored(VSIn i, [[vk::location(6)]] float4 color : COLOR, uint instance : SV_VulkanInstanceID) { return plant(i, color, instance); }
#endif

// A cluster of a virtual mesh for each instance, its corners by number: 384 of them, as many as the largest has. Little
// goes on to the fragments, which are many and small: the object's material is read there, by its number.
struct VSOutVirtual {
    float4 position : SV_Position;
    float3 worldPos : POSITION1;
    float3 normal : NORMAL;
    nointerpolation uint object : TEXCOORD1;
};

float3 unfolded(uint folded) { // assets::foldNormal
    const float2 at = float2(folded & 0xffff, folded >> 16) / 65535.0 * 2.0 - 1.0;
    const float z = 1.0 - abs(at.x) - abs(at.y), back = max(-z, 0.0);
    return normalize(float3(at + select(at >= 0.0, float2(-back), float2(back)), z));
}

VERTEX
VSOutVirtual vsVirtual(uint corner : SV_VertexID, uint instance : SV_VulkanInstanceID) {
    uint2 seen = virtualVisible[instance];
    VirtualCluster c = virtualClusters[seen.x];
    bool there = corner / 3 < c.triangles;
    uint v = virtualIndices[c.firstIndex + (there ? corner : 0)];
    uint4 a = virtualVertices[v * 2];
    ObjectData object = objects[seen.y];
    VSOutVirtual o;
    float4 world = mul(object.model, float4(asfloat(a.xyz), 1.0));
    o.worldPos = world.xyz;
    o.position = there ? mul(frame.viewProj, world) : float4(0.0, 0.0, 0.0, 1.0); // one it doesn't have: all in one place
    o.normal = mul(object.normalMatrix, float4(unfolded(a.w), 0.0)).xyz;
    o.object = seen.y;
    return o;
}

// The same for a model with textures or colors of its own (D-362).
struct VSOutVirtualFull {
    float4 position : SV_Position;
    float3 worldPos : POSITION1;
    float3 normal : NORMAL;
    float2 uv : TEXCOORD0;
    float4 color : COLOR1;
    nointerpolation uint object : TEXCOORD1;
};

VERTEX
VSOutVirtualFull vsVirtualFull(uint corner : SV_VertexID, uint instance : SV_VulkanInstanceID) {
    uint2 seen = virtualVisible[instance];
    VirtualCluster c = virtualClusters[seen.x];
    bool there = corner / 3 < c.triangles;
    uint v = virtualIndices[c.firstIndex + (there ? corner : 0)];
    uint4 a = virtualVertices[v * 2], b = virtualVertices[v * 2 + 1];
    ObjectData object = objects[seen.y];
    VSOutVirtualFull o;
    float4 world = mul(object.model, float4(asfloat(a.xyz), 1.0));
    o.worldPos = world.xyz;
    o.position = there ? mul(frame.viewProj, world) : float4(0.0, 0.0, 0.0, 1.0);
    o.normal = mul(object.normalMatrix, float4(unfolded(a.w), 0.0)).xyz;
    o.uv = asfloat(b.xy) * object.uvScale.xy + asfloat(object.joints.zw);
    o.color = float4(b.z & 0xffff, b.z >> 16, b.w & 0xffff, b.w >> 16) / 65535.0;
    o.object = seen.y;
    return o;
}

struct VSInColored {
    [[vk::location(0)]] float3 position : POSITION;
    [[vk::location(1)]] float3 normal : NORMAL;
    [[vk::location(2)]] float2 uv : TEXCOORD0;
    [[vk::location(6)]] float4 color : COLOR;
};

VERTEX
VSOut vsColored(VSInColored i, uint instance : SV_VulkanInstanceID) {
    return transform({i.position, i.normal, i.uv}, i.color, objects[instance]);
}

struct VSInMapped { // not a VSIn inside: Metal takes vertex data only from the outer struct
    float3 position : POSITION;
    float3 normal : NORMAL;
    float2 uv : TEXCOORD0;
    float4 tangent : TANGENT; // w: the bitangent's side
};

struct VSOutMapped {
    VSOut base;
    float4 tangent : TANGENT;
    float2 mapUv : TEXCOORD7; // where in the normal map: a lit sprite's own one, when its picture shares a texture (D-458)
};

VSOutMapped mapped(VSIn i, float4 color, float4 tangent, ObjectData object) {
    VSOutMapped o;
    o.base = transform(i, color, object);
    o.tangent = float4(mul(object.model, float4(tangent.xyz, 0.0)).xyz, object.material.w > 0.5 ? -tangent.w : tangent.w);
    o.mapUv = o.base.uv;
#if !defined(RICH) && !defined(CUSTOM_SET) // which have something else there
    if (object.coat.z > 0.0) o.mapUv = (o.mapUv - object.coat.xy) / object.coat.zw;
#endif
    return o;
}

VERTEX
VSOutMapped vsMapped(VSInMapped i, uint instance : SV_VulkanInstanceID) {
    ObjectData object = objects[instance];
    return mapped({i.position, i.normal, i.uv}, float4(1.0), i.tangent, object);
}

struct VSInMappedColored {
    [[vk::location(0)]] float3 position : POSITION;
    [[vk::location(1)]] float3 normal : NORMAL;
    [[vk::location(2)]] float2 uv : TEXCOORD0;
    [[vk::location(3)]] float4 tangent : TANGENT;
    [[vk::location(6)]] float4 color : COLOR;
};

VERTEX
VSOutMapped vsMappedColored(VSInMappedColored i, uint instance : SV_VulkanInstanceID) {
    return mapped({i.position, i.normal, i.uv}, i.color, i.tangent, objects[instance]);
}

// --- The same for posed meshes, whose vertices follow joints (TODO 3.6) ---

VSIn pose(VSIn i, uint4 which, float4 weights, uint first) {
    float4x4 m = posed(joints, first, which, weights);
    return {mul(m, float4(i.position, 1.0)).xyz, mul(m, float4(i.normal, 0.0)).xyz, i.uv};
}
VSOut at(VSOut o, float3 rest) {
    o.rest = rest;
    return o;
}
VSOutMapped at(VSOutMapped o, float3 rest) {
    o.base.rest = rest;
    return o;
}

struct VSInPosed {
    [[vk::location(0)]] float3 position : POSITION;
    [[vk::location(1)]] float3 normal : NORMAL;
    [[vk::location(2)]] float2 uv : TEXCOORD0;
    [[vk::location(4)]] uint4 joints : BLENDINDICES;
    [[vk::location(5)]] float4 weights : BLENDWEIGHT;
};
VERTEX
VSOut vsPosed(VSInPosed i, uint instance : SV_VulkanInstanceID) {
    ObjectData object = objects[instance];
    return at(transform(pose({i.position, i.normal, i.uv}, i.joints, i.weights, object.joints.x), float4(1.0), object), i.position);
}

struct VSInPosedColored {
    [[vk::location(0)]] float3 position : POSITION;
    [[vk::location(1)]] float3 normal : NORMAL;
    [[vk::location(2)]] float2 uv : TEXCOORD0;
    [[vk::location(4)]] uint4 joints : BLENDINDICES;
    [[vk::location(5)]] float4 weights : BLENDWEIGHT;
    [[vk::location(6)]] float4 color : COLOR;
};
VERTEX
VSOut vsPosedColored(VSInPosedColored i, uint instance : SV_VulkanInstanceID) {
    ObjectData object = objects[instance];
    return at(transform(pose({i.position, i.normal, i.uv}, i.joints, i.weights, object.joints.x), i.color, object), i.position);
}

struct VSInPosedMapped {
    [[vk::location(0)]] float3 position : POSITION;
    [[vk::location(1)]] float3 normal : NORMAL;
    [[vk::location(2)]] float2 uv : TEXCOORD0;
    [[vk::location(3)]] float4 tangent : TANGENT;
    [[vk::location(4)]] uint4 joints : BLENDINDICES;
    [[vk::location(5)]] float4 weights : BLENDWEIGHT;
};
VERTEX
VSOutMapped vsPosedMapped(VSInPosedMapped i, uint instance : SV_VulkanInstanceID) {
    ObjectData object = objects[instance];
    float4 tangent = float4(mul(posed(joints, object.joints.x, i.joints, i.weights), float4(i.tangent.xyz, 0.0)).xyz, i.tangent.w);
    return at(mapped(pose({i.position, i.normal, i.uv}, i.joints, i.weights, object.joints.x), float4(1.0), tangent, object), i.position);
}

struct VSInPosedMappedColored {
    [[vk::location(0)]] float3 position : POSITION;
    [[vk::location(1)]] float3 normal : NORMAL;
    [[vk::location(2)]] float2 uv : TEXCOORD0;
    [[vk::location(3)]] float4 tangent : TANGENT;
    [[vk::location(4)]] uint4 joints : BLENDINDICES;
    [[vk::location(5)]] float4 weights : BLENDWEIGHT;
    [[vk::location(6)]] float4 color : COLOR;
};
VERTEX
VSOutMapped vsPosedMappedColored(VSInPosedMappedColored i, uint instance : SV_VulkanInstanceID) {
    ObjectData object = objects[instance];
    float4 tangent = float4(mul(posed(joints, object.joints.x, i.joints, i.weights), float4(i.tangent.xyz, 0.0)).xyz, i.tangent.w);
    return at(mapped(pose({i.position, i.normal, i.uv}, i.joints, i.weights, object.joints.x), i.color, tangent, object), i.position);
}

float distributionGGX(float NdotH, float roughness) {
    float a = roughness * roughness;
    float a2 = a * a;
    float d = NdotH * NdotH * (a2 - 1.0) + 1.0;
    return a2 / (PI * d * d);
}

float geometrySmith(float NdotV, float NdotL, float roughness) {
    float r = roughness + 1.0;
    float k = (r * r) / 8.0;
    float gv = NdotV / (NdotV * (1.0 - k) + k);
    float gl = NdotL / (NdotL * (1.0 - k) + k);
    return gv * gl;
}

float3 fresnelSchlick(float cosTheta, float3 F0) {
    return F0 + (1.0 - F0) * pow(saturate(1.0 - cosTheta), 5.0);
}

// The weather on a surface (D-369): how much of the sky is open above it, from the map seen from straight above.
float openAbove(float3 worldPos, float3 face) {
    const float texel = 96.0 / 2048.0; // Scene3D::addAbove
    const float3 place = mul(frame.above, float4(worldPos + face * (texel * 1.5) + float3(0.0, texel, 0.0), 1.0)).xyz;
    const float2 edge = abs(place.xy * 2.0 - 1.0);
    if (max(edge.x, edge.y) > 0.99) return 1.0;
    float open = 0.0;
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x) open += sunShadows.SampleCmpLevelZero(shadowSampler, float3(place.xy + float2(x, y) * (1.5 / 2048.0), frame.weather.w - 1.0), place.z);
    return open / 9.0;
}
float weatherChance(float2 p) {
    float3 q = frac(float3(p.xyx) * 0.1031);
    q += dot(q, q.yzx + 33.33);
    return frac((q.x + q.y) * q.z);
}
float weatherNoise(float2 p) {
    const float2 cell = floor(p), f = frac(p), s = f * f * (3.0 - 2.0 * f);
    return lerp(lerp(weatherChance(cell), weatherChance(cell + float2(1, 0)), s.x), lerp(weatherChance(cell + float2(0, 1)), weatherChance(cell + float2(1, 1)), s.x), s.y);
}
// Rings on water where drops land: how far they tilt it.
float2 rings(float2 at) {
    float2 tilt = float2(0.0);
    for (uint layer = 0; layer < 2; ++layer) {
        const float2 p = at * 2.6 + float(layer) * float2(0.37, 0.71), cell = floor(p);
        const float t = frame.params.x * 1.3 + weatherChance(cell + float(layer) * 31.0) * 7.0, age = frac(t);
        const float2 middle = 0.5 + 0.22 * (float2(weatherChance(cell + floor(t)), weatherChance(cell - floor(t) - 9.0)) * 2.0 - 1.0), from = p - cell - middle;
        const float away = length(from), wave = (away - age * 0.45) * 42.0;
        tilt += from / max(away, 1e-3) * (cos(clamp(wave, -4.7, 4.7)) * (1.0 - age) * smoothstep(0.5, 0.35, away));
    }
    return tilt;
}
// One point of the tracks in the snow (D-445): how far a surface at this height is pressed down there, 0 to 1.
float pressedPoint(int2 at, float height) {
    const uint4 p = uint4(snowTracks.Load(int3(at & 2047, 0)) * 255.0 + 0.5);
    const uint then = p.z | (p.w << 8);
    if (then == 0) return 0.0;
    const float above = (frac((float(p.x | (p.y << 8)) / 1024.0 - height) / 64.0 + 0.5) - 0.5) * 64.0; // of what went over it, above the surface
    if (above < -0.5) return 0.0; // that was on another floor, below
    const float age = float((uint(frame.tracks.w) + 65535 - then) % 65535) / 256.0;
    return saturate(1.0 - above / frame.tracks.z) * saturate(1.0 - age);
}
float pressed(float2 at, float height) {
    const float2 p = at * 32.0 - 0.5, f = frac(p);
    const int2 i = int2(floor(p));
    return lerp(lerp(pressedPoint(i, height), pressedPoint(i + int2(1, 0), height), f.x), lerp(pressedPoint(i + int2(0, 1), height), pressedPoint(i + int2(1, 1), height), f.x), f.y);
}
void weathered(float3 worldPos, float3 face, inout float3 N, inout float3 albedo, inout float metallic, inout float roughness) {
    if (frame.weather.w <= 0.0 || frame.weather.x + frame.weather.y <= 0.0) return;
    const float open = openAbove(worldPos, face);
    if (open <= 0.0) return;
    const float far = 1.0 - smoothstep(20.0, 60.0, length(worldPos - frame.cameraPos.xyz)); // small things are gone there, or they'd flicker
    const float wet = frame.weather.x * open * smoothstep(-0.4, 0.5, face.y);
    if (wet > 0.0) {
        // Water fills the pores of what's rough, which makes it darker, and lies smoothly over it.
        const float porous = saturate((roughness - 0.25) * 1.6) * (1.0 - metallic);
        albedo *= lerp(1.0, 0.5, wet * porous);
        roughness = lerp(roughness, min(roughness, 0.32), wet * 0.85);
        const float level = smoothstep(0.985, 0.999, face.y), low = weatherNoise(worldPos.xz * 0.42) * 0.7 + weatherNoise(worldPos.xz * 1.7 + 5.0) * 0.3;
        const float puddle = smoothstep(0.60, 0.68, low + (wet - 1.0) * 0.35) * level * saturate(wet * 2.0);
        if (puddle > 0.0) {
            const float2 tilt = rings(worldPos.xz) * (frame.rain.w * 0.16 * far);
            N = normalize(lerp(N, normalize(float3(tilt.x, 1.0, tilt.y)), puddle));
            albedo *= lerp(1.0, 0.7, puddle);
            roughness = lerp(roughness, 0.05, puddle);
            metallic *= 1.0 - puddle;
        }
    }
    if (frame.weather.y > 0.0) { // it lies on what faces up, first in some places, last on what's steep
        const float rough = weatherNoise(worldPos.xz * 1.3) * 0.6 + weatherNoise(worldPos.xz * 5.1) * 0.4 - 0.5;
        const float need = lerp(1.2, 0.36, frame.weather.y), lies = max(face.y, N.y * 0.5 + face.y * 0.5);
        float snow = smoothstep(need - 0.08, need + 0.1, lies + rough * 0.3) * saturate(frame.weather.y * 6.0) * open;
        float3 white = float3(0.82, 0.86, 0.92);
        const float2 off = abs(worldPos.xz - frame.tracks.xy);
        const float here = 1.0 - smoothstep(24.0, 30.0, max(off.x, off.y)); // the map's edge
        if (frame.tracks.z > 0.0 && snow > 0.0 && here > 0.0) {
            const float down = pressed(worldPos.xz, worldPos.y), step = 1.0 / 32.0;
            const float2 beside = float2(pressed(worldPos.xz + float2(step, 0.0), worldPos.y), pressed(worldPos.xz + float2(0.0, step), worldPos.y));
            // Its sides lean, its bottom is packed and in its own shade, and where little snow lies the ground shows.
            const float2 lean = clamp((beside - down) * (frame.tracks.z * 32.0), -1.4, 1.4) * here;
            face = normalize(face + float3(lean.x, 0.0, lean.y));
            white *= lerp(float3(1.0), float3(0.66, 0.72, 0.82), down * here * saturate(0.35 + frame.tracks.z * 4.0));
            snow *= 1.0 - down * here * lerp(0.8, 0.1, saturate(frame.weather.y * 1.3 - 0.2));
        }
        albedo = lerp(albedo, white, snow);
        roughness = lerp(roughness, 0.75, snow);
        metallic *= 1.0 - snow;
        N = normalize(lerp(N, face, snow * 0.75));
    }
}

// What a surface is made of, and how it runs across the screen: where in the world, and where in the space its decals are in.
struct Painted {
    float3 N, albedo, glow;
    float metallic, roughness;
    float3 right, down, atRight, atDown;
    bool posed;
};

// One decal on it. `at` and `face`: the place and the way it faces, in the space the decal is in.
void lay(Decal d, float3 at, float3 face, inout Painted s) {
    const float3 p = mul(d.toBox, float4(at, 1.0)).xyz, from = 0.5 - abs(p);
    if (min(from.x, min(from.y, from.z)) <= 0.0) return;
    const float3 back = normalize(d.toBox[2].xyz); // towards where it's seen from
    float share = d.color.a * smoothstep(d.surface.w, d.surface.w + 0.15, dot(face, back)) * saturate(from.z * 10.0);
    if (share <= 0.0) return;
    const float2 uv = float2(p.x + 0.5, 0.5 - p.y);
    const float2 du = mul((float3x3)d.toBox, s.atRight).xy * float2(1.0, -1.0), dv = mul((float3x3)d.toBox, s.atDown).xy * float2(1.0, -1.0);
    float3 color = d.color.rgb;
    if (d.more.x > 0.0) {
        const float4 picture = decalPictures.SampleGrad(skySampler, float3(uv, d.glow.w), du, dv);
        color *= picture.rgb;
        share *= picture.a;
    }
    if (d.more.y > 0.0) {
        const float2 bump = decalNormals.SampleGrad(skySampler, float3(uv, d.glow.w), du, dv).xy * 2.0 - 1.0;
        float3 across = d.toBox[0].xyz, up = d.toBox[1].xyz;
        if (s.posed) { // the picture's own ways, as the skin has them now
            const float turn = du.x * dv.y - du.y * dv.x < 0.0 ? -1.0 : 1.0;
            across = (s.right * dv.y - s.down * du.y) * turn;
            up = (s.right * dv.x - s.down * du.x) * turn;
        }
        across *= rsqrt(max(dot(across, across), 1e-30));
        up *= rsqrt(max(dot(up, up), 1e-30));
        s.N = normalize(s.N + (across * bump.x + up * bump.y) * (d.surface.z * share));
    }
    s.albedo = lerp(s.albedo, color, share);
    s.metallic = lerp(s.metallic, d.surface.x, share * d.more.z);
    s.roughness = lerp(s.roughness, d.surface.y, share * d.more.z);
    s.glow = lerp(s.glow, d.glow.rgb, share);
}

// The decals on a surface (D-360), one over the other: they change what it's made of, before it's lit. Returns the light they give off. `added`: as ObjectData
// has it, below 0 for one that takes none, and from -16 down a character's own ones (D-460): those are where it stood before its joints moved it, at `rest`,
// so they bend with its skin.
float3 paint(float2 pixel, float3 worldPos, float3 rest, float3 face, float added, inout float3 N, inout float3 albedo, inout float metallic, inout float roughness) {
    if (added < 0.5 && (added >= 0.0 || added == -2.0)) weathered(worldPos, face, N, albedo, metallic, roughness); // -2: a plant, which has the weather but no decals; -3: water with foam
    if (frame.decals.z == 0 || (added < 0.0 && added > -16.0)) return float3(0.0);
    Painted s;
    s.N = N;
    s.albedo = albedo;
    s.glow = float3(0.0);
    s.metallic = metallic;
    s.roughness = roughness;
    s.right = ddx(worldPos) * exp2(frame.post.w);
    s.down = ddy(worldPos) * exp2(frame.post.w);
    s.atRight = s.right;
    s.atDown = s.down;
    s.posed = added < 0.0;
    if (s.posed) {
        const uint own = uint(-16.0 - added), count = (own >> 1) & 63, first = frame.decals.x + frame.decals.w + (own >> 7);
        s.atRight = ddx(rest) * exp2(frame.post.w);
        s.atDown = ddy(rest) * exp2(frame.post.w);
        // Which way it faced: across the triangle, on the side that's seen now.
        float3 was = cross(s.atRight, s.atDown);
        was *= rsqrt(max(dot(was, was), 1e-30)) * ((dot(cross(s.right, s.down), face) < 0.0) != ((own & 1) != 0) ? -1.0 : 1.0);
        for (uint i = 0; i < count; ++i) lay(decals[first + i], rest, was, s);
    } else if (frame.decals.w > 0) {
        const float away = dot(worldPos - frame.cameraPos.xyz, -frame.view[2].xyz);
        const uint slice = away > frame.decalSlices.x ? min(1 + uint(log(away / frame.decalSlices.x) * frame.decalSlices.y), kLightCells.z - 1) : 0;
        const uint2 tile = min(uint2(pixel / frame.params.yz * float2(kLightCells.xy)), kLightCells.xy - 1);
        const uint cell = decalCells[frame.decals.y + (slice * kLightCells.y + tile.y) * kLightCells.x + tile.x];
        for (uint i = 0; i < (cell & 255); ++i) lay(decals[frame.decals.x + decalCells[frame.decals.y + (cell >> 8) + i]], worldPos, face, s);
    }
    N = s.N;
    albedo = s.albedo;
    metallic = s.metallic;
    roughness = s.roughness;
    return s.glow;
}

// How much of one cascade's map the sun reaches, around a place in it: the 3 x 3 pixels there, each blended with its neighbors.
float litInCascade(uint index, float3 place) {
    float lit = 0.0;
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x)
            lit += sunShadows.SampleCmpLevelZero(shadowSampler, float3(place.xy + float2(x, y) * frame.shadow.w, float(index)), place.z);
    return lit / 9.0;
}

// How much of the sun's light gets to a surface: 1 in the open, less in shadow. `N` is the surface's own normal, without its map.
float sunlight(float3 worldPos, float3 N) {
    uint count = uint(frame.shadow.x);
    float away = dot(worldPos - frame.cameraPos.xyz, -frame.view[2].xyz);
    float fade = saturate((frame.shadow.z - away) / (frame.shadow.z * 0.1)); // gone at the distance, over its last tenth
    if (count == 0 || fade <= 0.0) return 1.0;
    float slope = saturate(dot(N, -frame.lightDir.xyz));
    float lit = 1.0, left = 1.0; // left: how much the cascades so far haven't decided
    for (uint i = 0; i < count && left > 0.0; ++i) {
        // Looked up a little off the surface, so that it doesn't shadow itself; more where the sun grazes it.
        float3 from = worldPos + N * frame.cascadeTexels[i] * (0.5 + 2.0 * sqrt(1.0 - slope * slope));
        float3 place = mul(frame.cascades[i], float4(from, 1.0)).xyz;
        float2 edge = abs(place.xy * 2.0 - 1.0);
        float inside = saturate((0.98 - max(edge.x, edge.y)) / 0.1); // blends into the next cascade near this one's edge
        if (i + 1 == count) inside = max(edge.x, edge.y) < 0.98 ? 1.0 : 0.0;
        if (place.z <= 0.0) inside = 0.0; // further from the sun than this cascade reaches
        if (inside <= 0.0) continue;
        lit += left * inside * (litInCascade(i, place) - 1.0);
        left *= 1.0 - inside;
    }
    return lerp(1.0, lit, frame.shadow.y * fade);
}

#ifdef RICH // a clear coat, sheen, and light that passes through (D-361), of the surface being drawn
static float4 richCoat, richSheen;
static float richDrops; // D-446
static float3 richThrough, richFace, richAlbedo; // the last: before what passes through is taken off

// How much a sheen of this roughness gives back of light from all around: a curve through the sums of the lobe below, within 0.015 on average.
float sheenShare(float NdotV, float roughness) {
    const float g = 1.0 / roughness;
    const float3 r = float3(1.0, g, g * g);
    return min(exp(dot(r, float3(-0.9228, 0.4851, -0.0391)) + NdotV * (dot(r, float3(-1.7139, -0.9421, -0.0220)) +
               NdotV * (dot(r, float3(4.3715, -0.3921, 0.0382)) + NdotV * dot(r, float3(-3.3050, 0.2664, -0.1875))))), 1.0);
}
// What the sheen leaves of the light for what's under it.
float underSheen(float NdotV) { return 1.0 - max(richSheen.r, max(richSheen.g, richSheen.b)) * sheenShare(NdotV, richSheen.a); }

// Of the light arriving along -L from behind and past the edge: what comes out here, had nothing swallowed it.
float3 passed(float3 N, float3 L, float3 albedo, float metallic) {
    const float wrapped = saturate((0.5 - dot(N, L)) / 1.5) / 1.5; // adds up to the same as a plain matte surface
    return albedo * richThrough * (richCoat.z * (1.0 - metallic) / PI * wrapped);
}
// What's left of it after so long a way through.
float afterWay(float way) { return exp(-max(way, 0.0) / max(richCoat.w, 1e-3)); }

// Weights of the three pixels around a place, `at` being where it is in the middle one: they blend without steps.
float3 smoothly(float at) { return float3(0.5 * (1.0 - at) * (1.0 - at), 0.75 - (at - 0.5) * (at - 0.5), 0.5 * at * at); }

// How much of the sun's light gets through to a place: its shadow map says where the light went in.
float sunThrough(float3 worldPos) {
    const uint count = uint(frame.shadow.x);
    const float3 L = normalize(-frame.lightDir.xyz);
    for (uint i = 0; i < count; ++i) {
        const float3 place = mul(frame.cascades[i], float4(worldPos, 1.0)).xyz;
        const float2 edge = abs(place.xy * 2.0 - 1.0);
        if (max(edge.x, edge.y) > 0.96 || place.z <= 0.0) continue;
        const float perUnit = mul(frame.cascades[i], float4(worldPos + L, 1.0)).z - place.z; // of depth, towards the sun
        const float2 pixel = place.xy / frame.shadow.w, middle = floor(pixel);
        const float3 across = smoothly(pixel.x - middle.x), down = smoothly(pixel.y - middle.y);
        float left = 0.0;
        for (int y = -1; y <= 1; ++y)
            for (int x = -1; x <= 1; ++x) {
                const float entry = sunShadows.Load(int4(int2(middle) + int2(x, y), int(i), 0)).x;
                left += across[x + 1] * down[y + 1] * afterWay((entry - place.z) / perUnit - 1.5 * frame.cascadeTexels[i]);
            }
        return lerp(1.0, left, frame.shadow.y);
    }
    return 1.0;
}
#endif

// How much of the light arriving along -L a surface sends to the eye, along V.
float3 reflected(float3 N, float3 V, float3 L, float3 albedo, float metallic, float roughness, float3 F0) {
#ifdef CUSTOM_LIGHT // a project's shader says (custom.slangh, D-354)
    Light l = { albedo, N, L, V, metallic, roughness };
    return light(l);
#else
    float3 H = normalize(V + L);
    float NdotL = saturate(dot(N, L));
    float NdotV = max(dot(N, V), 1e-4);
    float3 F = fresnelSchlick(saturate(dot(H, V)), F0);
    float D = distributionGGX(saturate(dot(N, H)), roughness);
    float G = geometrySmith(NdotV, NdotL, roughness);
    float3 specular = (D * G * F) / max(4.0 * NdotV * NdotL, 1e-4);
    float3 kd = (1.0 - F) * (1.0 - metallic);
    float3 sent = (kd * albedo / PI + specular) * NdotL;
#ifdef RICH
    sent *= underSheen(NdotV);
    if (NdotL > 0.0) { // sheen: fibers that stand up, seen best along the surface (Charlie's distribution, Neubelt's visibility)
        const float inverse = 1.0 / (richSheen.a * richSheen.a), NdotH = saturate(dot(N, H));
        const float fibers = (2.0 + inverse) * pow(max(1.0 - NdotH * NdotH, 1e-6), inverse * 0.5) / (2.0 * PI);
        sent += richSheen.rgb * (fibers / (4.0 * max(NdotL + NdotV - NdotL * NdotV, 1e-3)) * NdotL);
    }
    if (richCoat.x > 0.0) { // over it all: smooth lacquer, which the normal map's bumps are under
        const float share = fresnelSchlick(saturate(dot(H, V)), float3(0.04)).x * richCoat.x, cl = saturate(dot(richFace, L)), cv = max(dot(richFace, V), 1e-4);
        const float shine = distributionGGX(saturate(dot(richFace, H)), richCoat.y) * geometrySmith(cv, cl, richCoat.y) / max(4.0 * cv * cl, 1e-4);
        sent = sent * (1.0 - share) + shine * share * cl;
    }
#endif
    return sent;
#endif
}

// How much of a point or spot light gets to a surface that it's `away` from, `L` being the way to the light.
float lampLight(LocalLight light, float3 worldPos, float3 face, float3 L, float away) {
    if (light.shadow.y <= 0.0) return 1.0;
    uint map = uint(light.shadow.x);
    if (light.shadow.z > 0.5) { // the side of the cube around the light that it's on
        float3 a = abs(L);
        if (a.x >= a.y && a.x >= a.z) map += L.x < 0.0 ? 0 : 1;
        else if (a.y >= a.z) map += L.y < 0.0 ? 2 : 3;
        else map += L.z < 0.0 ? 4 : 5;
    }
    float slope = saturate(dot(face, L));
    float3 from = worldPos + face * (light.shadow.w * away * (0.5 + 2.0 * sqrt(1.0 - slope * slope))); // off the surface, as for the sun
    float4 p = mul(shadowViews[frame.lights.w + map], float4(from, 1.0));
    if (p.w <= 0.0) return 1.0;
    float3 place = p.xyz / p.w;
    if (place.z <= 0.0) return 1.0;
    const float texel = 1.0 / 512.0; // LocalShadows::kSize
    float lit = 0.0;
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x)
            lit += localShadows.SampleCmpLevelZero(shadowSampler, float3(place.xy + float2(x, y) * texel, float(map)), place.z);
    return lerp(1.0, lit / 9.0, light.shadow.y);
}

#ifdef RICH
// The same for the light that passes through, as sunThrough has it. A light without shadows doesn't know how thick a thing is: all of it gets through.
float lampThrough(LocalLight light, float3 worldPos, float3 L, float away) {
    if (light.shadow.y <= 0.0) return 1.0;
    uint map = uint(light.shadow.x);
    if (light.shadow.z > 0.5) {
        const float3 a = abs(L);
        if (a.x >= a.y && a.x >= a.z) map += L.x < 0.0 ? 0 : 1;
        else if (a.y >= a.z) map += L.y < 0.0 ? 2 : 3;
        else map += L.z < 0.0 ? 4 : 5;
    }
    const float4x4 view = shadowViews[frame.lights.w + map];
    const float4 p = mul(view, float4(worldPos, 1.0)), q = mul(view, float4(worldPos + L * (away * 0.5), 1.0)); // here, and halfway to the light
    if (p.w <= 0.0) return 1.0;
    const float a = (q.z - p.z) / min(q.w - p.w, -1e-5), b = p.z - a * p.w; // depth = a + b / distance
    const float2 pixel = p.xy / p.w * 512.0, middle = floor(pixel); // LocalShadows::kSize
    const float3 across = smoothly(pixel.x - middle.x), down = smoothly(pixel.y - middle.y);
    float left = 0.0;
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x) {
            const int2 at = clamp(int2(middle) + int2(x, y), 0, 511);
            const float entry = localShadows.Load(int4(at, int(map), 0)).x, there = b / max(entry - a, 1e-6);
            left += across[x + 1] * down[y + 1] * afterWay(away * (1.0 - there / p.w) - 1.5 * light.shadow.w * away);
        }
    return lerp(1.0, left, light.shadow.y);
}
#endif

// The point and spot lights that reach a surface, from the list of the part of the view that it's in.
float3 localLight(float2 pixel, float3 worldPos, float3 face, float3 N, float3 V, float3 albedo, float metallic, float roughness, float3 F0) {
    float3 total = float3(0.0);
    if (frame.lights.z == 0) return total;
    float away = dot(worldPos - frame.cameraPos.xyz, -frame.view[2].xyz);
    uint slice = away > frame.lightSlices.x ? min(1 + uint(log(away / frame.lightSlices.x) * frame.lightSlices.y), kLightCells.z - 1) : 0;
    uint2 tile = min(uint2(pixel / frame.params.yz * float2(kLightCells.xy)), kLightCells.xy - 1);
    uint cell = lightCells[frame.lights.y + (slice * kLightCells.y + tile.y) * kLightCells.x + tile.x];
    for (uint i = 0; i < (cell & 255); ++i) {
        LocalLight light = lights[frame.lights.x + lightCells[frame.lights.y + (cell >> 8) + i]];
        float3 to = light.position.xyz - worldPos;
        float square = dot(to, to), range = light.position.w;
        float part = square / (range * range); // falls with the square of the distance, and to nothing at the range
        float window = saturate(1.0 - part * part);
        float3 L = to / sqrt(max(square, 1e-8));
        float strength = window * window / max(square, 1e-4);
        if (light.color.w > -1.5) {
            float cone = saturate((dot(-L, light.direction.xyz) - light.color.w) * light.direction.w);
            strength *= cone * cone;
        }
#ifdef RICH
        if (strength > 0.0 && richCoat.z > 0.0 && dot(N, L) < 0.5)
            total += passed(N, L, richAlbedo, metallic) * light.color.rgb * (strength * lampThrough(light, worldPos, L, sqrt(square)));
#endif
        if (strength > 0.0 && dot(N, L) > 0.0) total += reflected(N, V, L, albedo, metallic, roughness, F0) * light.color.rgb * (strength * lampLight(light, worldPos, face, L, sqrt(square)));
    }
    return total;
}

// How much of the light from where it mirrors microscopic mirrors send to the eye: Brian Karis's fit of the table that others look up.
float3 mirroredShare(float NdotV, float roughness, float3 F0) {
    float4 r = roughness * float4(-1.0, -0.0275, -0.572, 0.022) + float4(1.0, 0.0425, 1.04, -0.04);
    float a004 = min(r.x * r.x, exp2(-9.28 * NdotV)) * r.x + r.y;
    float2 part = float2(-1.04, 1.04) * a004 + r.zw;
    float3 back = F0 * part.x + part.y;
    return back * (1.0 + F0 * (1.0 / max(part.x + part.y, 0.01) - 1.0)); // and what finds its way out after another bounce between them
}

// How far a place is into the picture, from its depth there (reverse-Z).
float distanceOf(float depth) {
    float a = frame.proj[2][2], b = frame.proj[2][3];
    return frame.cameraPos.w > 0.5 ? (b - depth) / a : b / max(depth + a, 1e-7);
}

// What's on the screen where a reflected ray goes (D-358): the last picture's light there, and how sure that is.
float4 onScreen(float2 pixel, float3 worldPos, float3 face, float3 R, float roughness) {
    const float strength = frame.reflect.y * frame.reflect.z * (1.0 - smoothstep(0.35, 0.6, roughness));
    if (strength <= 0.0) return float4(0.0);
    const float eye = max(length(worldPos - frame.cameraPos.xyz), 0.1);
    const float3 from = worldPos + face * (eye * 0.004 + 0.002);
    float4 h0 = mul(frame.viewProj, float4(from, 1.0)), h1 = mul(frame.viewProj, float4(from + R * max(eye * 4.0, 40.0), 1.0));
    if (h0.w <= 1e-3) return float4(0.0);
    float whole = max(eye * 4.0, 40.0); // world units
    if (h1.w < 0.05) { // towards the camera: up to it
        const float part = (h0.w - 0.05) / max(h0.w - h1.w, 1e-5) * 0.999;
        h1 = lerp(h0, h1, part);
        whole *= part;
    }
    const float3 a = h0.xyz / h0.w, along = h1.xyz / h1.w - a;
    // To the edge of the picture and no further.
    const float2 side = (sign(along.xy) - a.xy) / select(abs(along.xy) > 1e-6, along.xy, float2(1e-6));
    const float reach = min(1.0, min(abs(along.x) > 1e-6 ? side.x : 1.0, abs(along.y) > 1e-6 ? side.y : 1.0));
    if (reach <= 0.0) return float4(0.0);
    const int steps = 40;
    const float grain = frac(52.9829189 * frac(dot(pixel, float2(0.06711056, 0.00583715))) + dot(frame.turn.zw, float2(1.0, 3.0))); // another start for each pixel, so steps don't show, and for each picture that's smoothed with others
    float before = 0.0, t = 0.0;
    float behindBefore = 0.0, goneBefore = 0.0;
    for (int k = 0; k < steps; ++k) {
        const float part = (float(k) + 0.2 + 0.8 * grain) / float(steps);
        t = reach * part * lerp(part, 1.0, 0.35); // finer near the surface
        float3 at = a + along * t;
        float there = earlyDepth.Load(int3(int2((at.xy * float2(0.5, -0.5) + 0.5) * frame.params.yz), 0));
        const float ray = distanceOf(at.z);
        const float gone = whole * t * h0.w / (h1.w + t * (h0.w - h1.w)), step = gone - goneBefore; // in the world
        float behind = ray - distanceOf(there);
        if (there > 0.0 && behind > 0.0) {
            if (behindBefore <= 0.0 && behind < step * 1.5 + ray * 0.01 + 0.05) {
                // Between the last two steps: closer.
                float low = before, high = t;
                for (int n = 0; n < 7; ++n) {
                    const float middle = (low + high) * 0.5;
                    at = a + along * middle;
                    there = earlyDepth.Load(int3(int2((at.xy * float2(0.5, -0.5) + 0.5) * frame.params.yz), 0));
                    if (there > at.z) high = middle; else low = middle;
                }
                at = a + along * high;
                there = earlyDepth.Load(int3(int2((at.xy * float2(0.5, -0.5) + 0.5) * frame.params.yz), 0));
                if (abs(distanceOf(at.z) - distanceOf(there)) > ray * 0.02 + 0.06) return float4(0.0); // past an edge: nothing was hit
                const float4 hit = mul(frame.invViewProj, float4(at.xy, there, 1.0));
                const float3 place = hit.xyz / hit.w;
                const float4 was = mul(frame.reflectBefore, float4(place, 1.0));
                if (was.w <= 0.0) return float4(0.0);
                const float2 ndc = was.xy / was.w, uv = ndc * float2(0.5, -0.5) + 0.5;
                const float2 edge = smoothstep(1.0, 0.85, abs(ndc)) * smoothstep(1.0, 0.85, abs(at.xy));
                // Rougher, or further from the surface: from a wider place.
                const float wide = roughness * roughness * length(place - worldPos) / max(distanceOf(there), 0.1) * 0.6;
                const float2 round = wide * float2(frame.params.z / frame.params.y, 1.0);
                float sine, cosine;
                sincos(grain * 6.2831853, sine, cosine);
                float3 light = float3(0.0);
                for (int n = 0; n < 6; ++n) {
                    float turnSine, turnCosine;
                    sincos(float(n) * 2.3999632, turnSine, turnCosine);
                    const float2 d = float2(turnCosine * cosine - turnSine * sine, turnSine * cosine + turnCosine * sine) * sqrt((float(n) + 0.5) / 6.0);
                    light += min(sceneBefore.SampleLevel(screenSampler, uv + d * round, 0.0).rgb, 30.0);
                }
                return float4(light / 6.0, strength * edge.x * edge.y);
            }
        }
        behindBefore = there > 0.0 ? behind : 0.0;
        goneBefore = gone;
        before = t;
    }
    return float4(0.0);
}

// What reflection probes know of what a surface mirrors (D-358), and how much of the reflection that makes up.
float4 fromProbes(float3 worldPos, float3 face, float3 R, float roughness) {
    float3 mixed = float3(0.0);
    float parts = 0.0, known = 0.0;
    if (frame.reflect.x > 0.0)
        for (int i = 0; i < 8; ++i) {
            const float4 place = frame.probePlace[i];
            if (place.w <= 0.0) continue;
            const float3 inside = turned(frame.probeTurn[i], worldPos - place.xyz), half = frame.probeHalf[i].xyz;
            const float3 room = half - abs(inside); // to each side
            const float nearest = min(room.x, min(room.y, room.z)), blend = max(frame.probeHalf[i].w, 0.02);
            // All of it up to the sides, where the walls are, and from there less and less; but never on the outside of a wall.
            float here = saturate(1.0 + (nearest + 0.02) / blend);
            if (nearest < -0.02) here *= saturate(1.0 - 2.0 * dot(turned(frame.probeTurn[i], face), normalize(max(-room, 0.0) * sign(inside))));
            if (here <= 0.0) continue;
            // Among several: the one it's further in, and the smaller.
            const float part = (saturate((nearest + 0.02) / blend) + here * 1e-5) / (half.x * half.y * half.z);
            // As seen from the middle: where the ray leaves the box.
            const float3 way = turned(frame.probeTurn[i], R), ends = (sign(way) * half - inside) / select(abs(way) > 1e-5, way, float3(1e-5));
            const float far = max(min(ends.x, min(ends.y, ends.z)), 0.0);
            const float3 from = turnedBack(frame.probeTurn[i], inside + way * far);
            mixed += probeSees(reflectionProbes, screenSampler, i, normalize(from), roughness) * (place.w * part);
            parts += part;
            known = max(known, here);
        }
    return parts > 0.0 ? float4(mixed / parts, 1.0) * known : float4(0.0);
}

// What a surface mirrors of the scene itself, and how much of the reflection that makes up: from the screen where it's there to see, else by
// rays (D-385), else from probes. The rest is the sky's.
float4 fromScene(float2 pixel, float3 worldPos, float3 face, float3 R, float roughness) {
    float4 found = fromProbes(worldPos, face, R, roughness);
    const float4 screen = onScreen(pixel, worldPos, face, R, roughness);
#ifdef RAYS
    const float rays = frame.rays.x * (1.0 - smoothstep(0.35, 0.6, roughness));
    if (rays > 0.0 && screen.a < 0.99) found = lerp(found, fromRays(pixel, worldPos, face, R, roughness), rays);
#endif
    return lerp(found, float4(screen.rgb, 1.0), screen.a);
}

// The sky picture's light on a matte surface that faces along n.
float3 skyLight(float3 n) {
    return frame.around[0].rgb * 0.282095 + frame.around[1].rgb * (0.488603 * n.y) + frame.around[2].rgb * (0.488603 * n.z) +
                   frame.around[3].rgb * (0.488603 * n.x) + frame.around[4].rgb * (1.092548 * n.x * n.y) + frame.around[5].rgb * (1.092548 * n.y * n.z) +
                   frame.around[6].rgb * (0.315392 * (3.0 * n.z * n.z - 1.0)) + frame.around[7].rgb * (1.092548 * n.x * n.z) +
                   frame.around[8].rgb * (0.546274 * (n.x * n.x - n.y * n.y));
}

// What a surface gives back of the sky picture's light: from all sides for its own color, and from where it mirrors.
float3 fromPicture(float3 N, float3 V, float NdotV, float3 albedo, float metallic, float roughness, float3 F0, float3 bounced, float seen, float4 scene) {
    float3 light = skyLight(inPicture(frame, N));
    light = lerp(light, bounced / max(frame.picture.w, 1e-4), seen); // the probes', where they know
    float3 mirrored = skyPicture.SampleLevel(skySampler, inPicture(frame, reflect(-V, N)), roughness * frame.picture.y).rgb;
    mirrored = mirrored * (1.0 - scene.a) + scene.rgb / max(frame.picture.w, 1e-4); // which all of this is multiplied by
    float3 back = mirroredShare(NdotV, roughness, F0);
    return max(light, 0.0) * albedo * ((1.0 - back) * (1.0 - metallic)) + mirrored * back;
}

[shader("fragment")]
float4 fsVirtual(VSOutVirtual i, bool front : SV_IsFrontFace) : SV_Target {
    ObjectData o = virtualObjects[i.object];
    float3 N = normalize(i.normal);
    N = front != (o.material.w > 0.5) ? N : -N;
    const float3 face = N;
    float3 albedo = o.baseColor.rgb;
    float metallic = o.material.x, roughness = o.material.y;
    const float3 glow = paint(i.position.xy, i.worldPos, i.worldPos, face, o.uvScale.w, N, albedo, metallic, roughness);
    float3 color = shade(i.position.xy, i.worldPos, face, N, albedo, metallic, roughness, sunlight(i.worldPos, face)) + o.emissive.rgb + glow;
    return float4(throughFog(color, i.worldPos, o.uvScale.w), 1.0);
}

#ifdef RAYS
#include "rays.slangh"
#endif

#if defined(RICH) || defined(RAYS)
// The light around a place, as a matte surface that faces along N takes it in, and what a surface mirrors along R. In the units of what's drawn.
float3 aroundRich(float3 worldPos, float3 face, float3 N) {
    const float3 light = frame.picture.x > 0.0 ? skyLight(inPicture(frame, N)) * frame.picture.w : lerp(frame.groundColor.rgb, frame.skyColor.rgb, N.y * 0.5 + 0.5);
    if (frame.giLow.w <= 0.0) return max(light, 0.0);
    float seen = 0.0;
    ProbeGrid grid = { frame.giLow, frame.giSpacing, frame.giCounts };
    const float3 bounced = probeLight(grid, giLight, giMoments, worldPos, face, seen);
    return max(lerp(light, bounced, seen), 0.0);
}
float3 mirroredRich(float3 R, float roughness, float4 scene) { // scene: from fromScene
    const float3 sky = frame.picture.x > 0.0 ? skyPicture.SampleLevel(skySampler, inPicture(frame, R), roughness * frame.picture.y).rgb * frame.picture.w
                                             : lerp(frame.groundColor.rgb, frame.skyColor.rgb, R.y * 0.5 + 0.5);
    return sky * (1.0 - scene.a) + scene.rgb;
}
#endif

#ifdef RAYS
#define MIRRORS (frame.reflect.x + frame.reflect.y + frame.rays.x > 0.0)
#else
#define MIRRORS (frame.reflect.x + frame.reflect.y > 0.0)
#endif

// `face`: the surface's own normal; `N`: with its normal map. `open`: how much of the light from around gets here; `sun`: how much of the sun's.
float3 shade(float2 pixel, float3 worldPos, float3 face, float3 N, float3 albedo, float metallic, float roughness, float sun, float open = 1.0) {
    if (frame.skyColor.w > 0.5) return albedo; // the view is unlit (D-336)
    if (frame.post.x > 0.0) open *= openness.Load(int3(int2(pixel), 0));
    float3 V = toEye(frame, worldPos);
    roughness = clamp(roughness, 0.04, 1.0);
    float NdotV = max(dot(N, V), 1e-4);
    float3 F0 = lerp(float3(0.04, 0.04, 0.04), albedo, metallic);
#ifdef RICH
    richFace = face;
    richAlbedo = albedo;
    albedo *= 1.0 - richCoat.z * (1.0 - metallic); // the rest passes through
    const float3 L = normalize(-frame.lightDir.xyz);
    float3 more = float3(0.0); // light that the plain surface doesn't have
    const float under = underSheen(NdotV);
    if (richCoat.z > 0.0) {
        if (frame.lightDir.w > 0.0 && dot(N, L) < 0.5) more += passed(N, L, richAlbedo, metallic) * frame.lightColor.rgb * (frame.lightDir.w * sunThrough(worldPos));
        more += richAlbedo * richThrough * (richCoat.z * (1.0 - metallic) * open) * aroundRich(worldPos, -face, -N);
        more *= under * (1.0 - mirroredShare(NdotV, roughness, F0)); // what isn't mirrored
    }
#endif
    float3 direct = reflected(N, V, normalize(-frame.lightDir.xyz), albedo, metallic, roughness, F0) * frame.lightColor.rgb * (frame.lightDir.w * sun) +
                    localLight(pixel, worldPos, face, N, V, albedo, metallic, roughness, F0);

    // The light from around, as global illumination's probes have it (D-290); `seen`: how much they could say.
    float seen = 0.0;
    float3 bounced = float3(0.0);
    if (frame.giLow.w > 0.0) {
        ProbeGrid grid = { frame.giLow, frame.giSpacing, frame.giCounts };
        bounced = probeLight(grid, giLight, giMoments, worldPos, face, seen);
    }
    const float3 R = reflect(-V, N);
#ifdef RICH
    float4 scene = float4(0.0), sceneOnCoat = float4(0.0);
    if (MIRRORS)
        for (int n = 0; n < (richCoat.x > 0.0 ? 2 : 1); ++n) { // in a loop, as a second copy of that code costs more than running it
            const float4 found = fromScene(pixel, worldPos, face, n == 0 ? R : reflect(-V, face), n == 0 ? roughness : richCoat.y);
            if (n == 0) scene = found;
            else sceneOnCoat = found;
        }
#else
    const float4 scene = MIRRORS ? fromScene(pixel, worldPos, face, R, roughness) : float4(0.0);
#endif
#ifdef RICH
    float coated = 0.0;
    if (max(richSheen.r, max(richSheen.g, richSheen.b)) > 0.0) more += richSheen.rgb * (sheenShare(NdotV, richSheen.a) * open) * aroundRich(worldPos, face, N);
    if (richCoat.x > 0.0) {
        const float cv = max(dot(face, V), 1e-4);
        coated = mirroredShare(cv, richCoat.y, float3(0.04)).x * richCoat.x;
        more = more * (1.0 - coated) + mirroredRich(reflect(-V, face), richCoat.y, sceneOnCoat) * (coated * open);
    }
    const float left = under * (1.0 - coated); // of the light from around, for the plain surface
#else
    const float more = 0.0, left = 1.0;
#endif
    if (frame.picture.x > 0.0) return more + direct + fromPicture(N, V, NdotV, albedo, metallic, roughness, F0, bounced, seen, scene) * (frame.picture.w * open * left);

    // Hemispheric ambient (diffuse) plus a cheap specular ambient term.
    float hemi = N.y * 0.5 + 0.5;
    float3 ambient = lerp(lerp(frame.groundColor.rgb, frame.skyColor.rgb, hemi), bounced, seen);
    float3 Fa = fresnelSchlick(NdotV, F0);
    float3 ambientDiffuse = ambient * albedo * (1.0 - Fa) * (1.0 - metallic);
    float3 envSpec = lerp(lerp(frame.groundColor.rgb, frame.skyColor.rgb, R.y * 0.5 + 0.5), bounced, seen);
    float3 ambientSpec = envSpec * Fa * (1.0 - roughness * 0.7);
    if (scene.a > 0.0) ambientSpec = ambientSpec * (1.0 - scene.a) + scene.rgb * mirroredShare(NdotV, roughness, F0);

    return more + direct + (ambientDiffuse + ambientSpec) * (open * left);
}

// A surface's color as seen through the fog before it. What's added to the picture only gets fainter: the fog is there already.
float3 throughFog(float3 color, float3 worldPos, float added) {
    if (frame.skyColor.w > 1.5) return frame.skyColor.rgb; // edges
    added = max(added, 0.0);
    if (frame.fogColor.w <= 0.0) return color;
    float3 from = worldPos - frame.cameraPos.xyz;
    float away = frame.cameraPos.w > 0.5 ? dot(from, -frame.view[2].xyz) : length(from);
    if (frame.mist.x > 0.0) { // lit, up to its range; from there on the plain one
        const float ahead = max(dot(from, -frame.view[2].xyz), 1e-4);
        const float4 h = mul(frame.viewProj, float4(worldPos, 1.0));
        const float4 near = mistBefore(mistPicture, screenSampler, h.xy / h.w * float2(0.5, -0.5) + 0.5, ahead, frame.mist.y);
        const float4 far = fogBetween(frame, -toEye(frame, worldPos), max(away, 0.0), away * frame.mist.y / ahead);
        return lerp(color, far.rgb * (1.0 - added), far.w) * near.a + near.rgb * (1.0 - added);
    }
    float4 fog = fogBetween(frame, -toEye(frame, worldPos), max(away, 0.0));
    return lerp(color, fog.rgb * (1.0 - added), fog.w);
}

// Whether a surface shows its outside. Only a double-sided material shows its back, and a mirrored object's triangles wind
// the other way.
bool outside(VSOut i, bool front) {
    return front != (i.material.w > 0.5);
}
float3 facing(VSOut i, bool front) {
    float3 N = normalize(i.normal);
    return outside(i, front) ? N : -N;
}

// Before a surface is lit.
void rich(VSOut i) {
#ifdef RICH
    richCoat = float4(i.coat.x, clamp(i.coat.y, 0.04, 1.0), i.coat.zw);
    richSheen = float4(i.sheen.rgb, clamp(i.sheen.a, 0.25, 1.0));
    richThrough = i.through.rgb;
    richDrops = i.through.a;
#endif
}

// --- Water's foam (D-443) ---

float2 scattered(float2 cell) { // a place in each cell, always the same
    const uint2 c = uint2(int2(cell));
    uint h = (c.x * 0x9E3779B1u) ^ (c.y * 0x85EBCA77u);
    h = (h ^ (h >> 15)) * 0x2C1B3C6Du;
    h ^= h >> 13;
    return float2(h & 0xffff, h >> 16) / 65535.0;
}

// Foam as bubbles gather: thin walls between round holes. 0 in a hole to 1 on a wall.
float bubbles(float2 at) {
    const float2 cell = floor(at);
    float first = 8.0, second = 8.0;
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x) {
            const float2 c = cell + float2(x, y), away = c + scattered(c) - at;
            const float d = dot(away, away);
            if (d < first) {
                second = first;
                first = d;
            } else {
                second = min(second, d);
            }
        }
    return saturate(1.0 - (sqrt(second) - sqrt(first)) * 2.2);
}

// How much of the water foam covers here. `left`: what was left by what moved; `beside`: how near something is that stands in the water.
float foamAt(float2 pixel, float3 worldPos, float left, float beside, float width) {
    // A shore the grid doesn't know, such as a landscape's: where what's under the water is close below it.
    const float4 seen = mul(frame.invViewProj, float4((pixel / frame.params.yz * 2.0 - 1.0) * float2(1.0, -1.0), earlyDepth.Load(int3(int2(pixel), 0)), 1.0));
    const float below = worldPos.y - seen.y / seen.w;
    const float shore = max(beside, below > 0.0 ? saturate(1.0 - below / (width * 0.7)) : 0.0);
    const float2 at = worldPos.xz;
    const float time = frame.params.x;
    // The shore's foam comes and goes as small waves run up it, not everywhere at once.
    const float swell = 0.5 + 0.5 * sin(time * 1.1 - shore * 5.0 + sin(at.x * 0.9) * 1.3 + sin(at.y * 0.7) * 1.7);
    const float share = saturate(max(shore * lerp(0.62, 1.0, swell), left));
    if (share <= 0.01) return 0.0;
    const float2 drift = float2(sin(time * 0.31), cos(time * 0.27)) * 0.12;
    const float large = bubbles(at * 2.6 + drift * 2.0), small = bubbles(at * 6.3 - drift * 4.0 + large * 0.35);
    // Far away the bubbles are finer than a pixel: their average there.
    const float clear = saturate(1.5 - max(length(ddx(at)), length(ddy(at))) * 6.3 * 1.5);
    const float pattern = lerp(0.5, large * 0.55 + small * 0.45, clear);
    return smoothstep(1.0 - share, 1.0 - share + 0.3, pattern * 0.92 + share * 0.2);
}

// --- Rain drops on windows (D-446) ---
#ifdef RICH
struct Drops {
    float2 lean;  // how its surface leans, across and up: 1 at its edge
    float cover;  // how much of this place is a drop
    float film;   // a wet trail
    float wiped;  // what hung here, a drop took along
};

// Drops that hang there, in cells of `size` units: each grows, stays a while and goes, then comes somewhere else.
void hang(float2 p, float size, float share, float salt, inout Drops d) {
    const float2 q = p / size, cell = floor(q);
    const float own = weatherChance(cell + salt), t = frame.params.x * (0.03 + 0.05 * own) + own * 17.0, turn = floor(t), age = t - turn;
    const float2 a = cell + turn * 0.731 + salt;
    if (weatherChance(a + 3.7) > share) return;
    const float reach = lerp(0.13, 0.3, weatherChance(a + 9.1)) * smoothstep(0.0, 0.2, age) * (1.0 - smoothstep(0.9, 1.0, age));
    const float2 from = q - cell - 0.5 - 0.2 * (float2(weatherChance(a), weatherChance(a + 5.3)) * 2.0 - 1.0);
    const float away = length(from) / max(reach, 1e-3);
    if (away >= 1.0) return;
    d.cover = max(d.cover, 1.0 - smoothstep(0.8, 1.0, away));
    d.lean = from / max(reach, 1e-3);
}

// Drops that run down, each in a lane of its own, on a way that winds, and what they leave behind.
void run(float2 p, float lane, float share, float salt, inout Drops d) {
    const float column = floor(p.x / lane), own = weatherChance(float2(column, salt)), tall = 0.7;
    const float t = frame.params.x * (0.22 + 0.4 * own) + own * 9.0;
    const float down = p.y / tall + t + 0.12 * sin(t * 7.0 + own * 40.0); // it slows down and goes on
    const float row = floor(down), y = (down - row) * tall; // a drop is at the same place in each
    if (weatherChance(float2(column * 1.7 + salt, row)) > share) return;
    const float way = lane * (0.5 + 0.17 * sin(p.y * 13.0 + own * 50.0) + 0.09 * sin(p.y * 37.0 + own * 90.0)), x = p.x - column * lane - way;
    const float head = 0.18, wide = lerp(0.006, 0.011, weatherChance(float2(row, column)));
    const float2 from = float2(x, (y - head) * (y > head ? 0.55 : 0.85)) / wide; // drawn out upwards
    const float away = length(from);
    if (away < 1.0) {
        d.cover = max(d.cover, 1.0 - smoothstep(0.8, 1.0, away));
        d.lean = from;
        return;
    }
    if (y < head) return;
    const float old = saturate((y - head) / (tall - head)); // of the trail
    if (abs(x) < wide * 1.5 && old < 0.85) d.wiped = 1.0;
    d.film = max(d.film, (1.0 - smoothstep(0.5, 1.0, abs(x) / (wide * 0.8))) * (1.0 - old) * 0.7);
    // Small ones stay behind on it, where they are.
    const float bead = p.y / 0.021, k = floor(bead), small = wide * lerp(0.2, 0.5, weatherChance(float2(k, column + salt))) * (1.0 - old * 0.7);
    const float2 left = float2(x, (bead - k - 0.5) * 0.021);
    if (length(left) < small && d.cover <= 0.0) {
        d.cover = 1.0 - smoothstep(0.7, 1.0, length(left) / small);
        d.lean = left / small;
    }
}

// Returns the light that comes through the drops: each is a small lens that shows what's around upside down.
float3 wetGlass(float3 worldPos, float3 face, inout float3 N, inout float3 albedo, inout float metallic, inout float roughness, inout float opacity) {
    const float steep = 1.0 - smoothstep(0.6, 0.85, abs(face.y));
    if (richDrops <= 0.0 || frame.weather.w <= 0.0 || frame.weather.x <= 0.0 || steep <= 0.0) return float3(0.0);
    const float3 across = normalize(cross(float3(0.0, 1.0, 0.0), face)), up = cross(face, across);
    float3 flat = across;
    if (abs(flat.x) > abs(flat.z) ? flat.x < 0.0 : flat.z < 0.0) flat = -flat; // the same drops from both sides of a pane
    const float2 p = float2(dot(worldPos, flat), worldPos.y);
    const float pixel = max(length(ddx(p)), length(ddy(p))), clear = saturate(2.0 - pixel / 0.0045);
    const float open = max(openAbove(worldPos + face * 0.35, face), openAbove(worldPos - face * 0.35, -face)); // rain on either side
    const float wet = frame.weather.x * open * steep * richDrops;
    if (wet <= 0.0) return float3(0.0);
    Drops d = { float2(0.0), 0.0, 0.0, 0.0 };
    if (clear > 0.0) {
        run(p, 0.075, saturate(frame.rain.w * 1.2) * wet, 5.0, d);
        run(p + 0.031, 0.11, saturate(frame.rain.w * 1.2) * wet * 0.7, 61.0, d);
        if (d.cover <= 0.0 && d.wiped <= 0.0) {
            hang(p, 0.022, wet * 0.6, 1.0, d);
            hang(p + 0.37, 0.047, wet * 0.6, 23.0, d);
        }
    }
    const float cover = d.cover * clear;
    const float3 lean = across * (d.lean.x * sign(dot(flat, across))) + up * d.lean.y;
    const float3 through = aroundRich(worldPos, face, normalize(-face - lean * 2.2));
    N = normalize(N + lean * (cover * 1.3));
    albedo *= 1.0 - cover * 0.9;
    metallic *= 1.0 - cover;
    const float film = max(d.film * clear, wet * (1.0 - clear) * 0.25); // far away: a haze of drops too small to see
    roughness = lerp(lerp(roughness, 0.25, film), 0.04, cover);
    opacity = lerp(lerp(opacity, max(opacity, 0.35), film), max(opacity, 0.8), cover);
    const float rim = smoothstep(0.55, 1.0, length(d.lean)) * cover; // its edge bends away what comes from behind
    return through * (cover * (0.85 - 0.6 * rim) + film * 0.12);
}
#else
float3 wetGlass(float3 worldPos, float3 face, inout float3 N, inout float3 albedo, inout float metallic, inout float roughness, inout float opacity) { return float3(0.0); }
#endif

float4 plain(VSOut i, bool front) {
    rich(i);
    float3 N = facing(i, front);
    const float3 face = N;
    float3 albedo = i.baseColor.rgb * i.color.rgb;
    float metallic = i.material.x, roughness = i.material.y;
    float3 glow = paint(i.position.xy, i.worldPos, i.rest, face, i.occlusion.y, N, albedo, metallic, roughness);
    float opacity = i.baseColor.a * i.color.a;
    if (i.occlusion.y == -3.0) {
        const float foam = i.emissive.x * (front ? foamAt(i.position.xy, i.worldPos, i.uv.x, i.uv.y, i.emissive.y) : 0.0);
        albedo = lerp(albedo, float3(0.88, 0.92, 0.94), foam);
        roughness = lerp(roughness, 0.95, foam);
        opacity = lerp(opacity, 1.0, foam * 0.9);
    } else {
        glow += i.emissive.rgb;
    }
    glow += wetGlass(i.worldPos, face, N, albedo, metallic, roughness, opacity);
    float3 color = shade(i.position.xy, i.worldPos, face, N, albedo, metallic, roughness, sunlight(i.worldPos, face)) + glow;
    return float4(throughFog(color, i.worldPos, i.occlusion.y), opacity);
}

[shader("fragment")]
float4 fsMain(VSOut i, bool front : SV_IsFrontFace) : SV_Target {
    return plain(i, front);
}

// `face`: the surface's own normal; `N`: with its normal map.
float4 textured(VSOut i, float3 N, float3 face, float4 base) {
    rich(i);
    float4 mr = metallicRoughnessMap.SampleBias(mapSampler, i.uv, frame.post.w);
    float3 glow = emissiveMap.SampleBias(mapSampler, i.uv, frame.post.w).rgb * i.emissive.rgb;
    float open = 1.0 + i.occlusion.x * (occlusionMap.SampleBias(mapSampler, i.uv, frame.post.w).r - 1.0);
    float3 albedo = base.rgb;
    float metallic = i.material.x * mr.b, roughness = i.material.y * mr.g;
    glow += paint(i.position.xy, i.worldPos, i.rest, face, i.occlusion.y, N, albedo, metallic, roughness);
    float opacity = base.a;
    glow += wetGlass(i.worldPos, face, N, albedo, metallic, roughness, opacity);
    float3 color = shade(i.position.xy, i.worldPos, face, N, albedo, metallic, roughness, sunlight(i.worldPos, face), open) + glow;
    return float4(throughFog(color, i.worldPos, i.occlusion.y), opacity);
}

float4 withPictures(VSOut i, bool front) {
    float3 N = facing(i, front);
    return textured(i, N, N, i.baseColor * i.color * baseColorMap.SampleBias(mapSampler, i.uv, frame.post.w));
}

[shader("fragment")]
float4 fsTextured(VSOut i, bool front : SV_IsFrontFace) : SV_Target {
    return withPictures(i, front);
}

[shader("fragment")]
float4 fsTexturedCutout(VSOut i, bool front : SV_IsFrontFace) : SV_Target {
    float4 base = i.baseColor * i.color * baseColorMap.SampleBias(mapSampler, i.uv, frame.post.w);
    if (base.a < i.emissive.a) discard;
    float3 N = facing(i, front);
    return textured(i, N, N, float4(base.rgb, 1.0));
}

// --- A far model's picture (D-464) ---
#ifndef CUSTOM_SET
#include "far.slangh"

struct VSOutFar {
    float4 position : SV_Position;
    float3 worldPos : POSITION1;
    float3 at : TEXCOORD0;
    nointerpolation float3 way : TEXCOORD1;
    nointerpolation float4 cell : TEXCOORD2;
    nointerpolation float3 toEye : TEXCOORD3; // `way` in the world, a radius long
    nointerpolation float3 normalX : TEXCOORD4;
    nointerpolation float3 normalY : TEXCOORD5;
    nointerpolation float3 normalZ : TEXCOORD6;
    nointerpolation float3 color : COLOR;
    nointerpolation float4 more : TEXCOORD7; // how strong its glow is, ObjectData's uvScale.w, and how much like metal and how rough it is, times what its pictures say
    nointerpolation uint2 sheet : TEXCOORD11;
#ifdef RICH
    nointerpolation float4 coat : TEXCOORD8;
    nointerpolation float4 sheen : TEXCOORD9;
    nointerpolation float4 through : TEXCOORD10;
#endif
};
VSOutFar farVertex(FarCard c, ObjectData object, float4 world) {
    VSOutFar o;
    o.position = mul(frame.viewProj, world);
    o.worldPos = world.xyz;
    o.at = c.at;
    o.way = c.way;
    o.cell = float4(float2(c.cell), c.in);
    o.toEye = mul(object.model, float4(c.way * object.emissive.w, 0.0)).xyz;
    o.normalX = mul(object.normalMatrix, float4(1.0, 0.0, 0.0, 0.0)).xyz;
    o.normalY = mul(object.normalMatrix, float4(0.0, 1.0, 0.0, 0.0)).xyz;
    o.normalZ = mul(object.normalMatrix, float4(0.0, 0.0, 1.0, 0.0)).xyz;
    o.color = object.baseColor.rgb;
    o.more = float4(object.material.z, object.uvScale.w, object.material.xy);
    o.sheet = object.joints.xy;
#ifdef RICH
    o.coat = object.coat;
    o.sheen = object.sheen;
    o.through = object.through;
#endif
    return o;
}

VERTEX
VSOutFar vsFar(uint corner : SV_VertexID, uint instance : SV_VulkanInstanceID) {
    ObjectData object = objects[instance];
    FarCard c = farCard(farSheet(object.joints.xy), corner, object, frame, object.emissive);
    return farVertex(c, object, mul(object.model, float4(object.emissive.xyz + c.at * object.emissive.w, 1.0)));
}
VERTEX
VSOutFar vsFarPlant(uint corner : SV_VertexID, uint instance : SV_VulkanInstanceID) { // D-466
    ObjectData object = plantObject(instance);
    FarCard c = farCard(farSheet(object.joints.xy), corner, object, frame, object.emissive);
    float4 world = mul(object.model, float4(object.emissive.xyz + c.at * object.emissive.w, 1.0));
    return farVertex(c, object, world + float4(plantShift(instance, object, world.xyz, plantPart.now.xyz), 0.0));
}

float4 farColor(VSOutFar i, uint samples, out uint covered) {
    FarLook l = farLook(farSheet(i.sheet), i.at, i.way, int2(i.cell.xy), i.cell.zw, farWide(i.at), true);
    covered = farCovers(l.there, i.position.xy, samples, frame.turn.zw);
    if (covered == 0) discard;
    VSOut o = (VSOut)0;
#ifdef RICH
    o.coat = i.coat;
    o.sheen = i.sheen;
    o.through = i.through;
#endif
    rich(o);
    const float3 at = i.worldPos + i.toEye * l.nearer;
    float3 N = normalize(i.normalX * l.normal.x + i.normalY * l.normal.y + i.normalZ * l.normal.z + i.toEye * 1e-5), face = N;
    float3 albedo = i.color * l.color, glow = l.glow * i.more.x;
    float metallic = l.metallic * i.more.z, roughness = l.roughness * i.more.w;
    glow += paint(i.position.xy, at, float3(0.0), face, i.more.y, N, albedo, metallic, roughness);
    const float3 color = shade(i.position.xy, at, face, N, albedo, metallic, roughness, sunlight(at, face), 1.0) + glow;
    return float4(throughFog(color, at, i.more.y), 1.0);
}
[shader("fragment")]
float4 fsFar(VSOutFar i) : SV_Target {
    uint covered;
    return farColor(i, 1, covered);
}
[shader("fragment")]
float4 fsFarSamples(VSOutFar i, out uint covered : SV_Coverage) : SV_Target { return farColor(i, 4, covered); }
#endif

float3 mappedNormal(VSOutMapped i, bool front) {
    float3 N = normalize(i.base.normal);
    float3 T = i.tangent.xyz - N * dot(N, i.tangent.xyz);
    float3 texel;
    texel.xy = normalMap.SampleBias(mapSampler, i.mapUv, frame.post.w).xy * 2.0 - 1.0;
    texel.z = sqrt(saturate(1.0 - dot(texel.xy, texel.xy))); // a compressed one has only two, and they say the third
    texel.xy *= i.base.material.z;
    float len = length(T);
    if (len > 1e-6) {
        T /= len;
        N = normalize(texel.x * T + texel.y * (cross(N, T) * i.tangent.w) + texel.z * N);
    }
    return outside(i.base, front) ? N : -N;
}

float4 withNormalMap(VSOutMapped i, bool front) {
    return textured(i.base, mappedNormal(i, front), facing(i.base, front), i.base.baseColor * i.base.color * baseColorMap.SampleBias(mapSampler, i.base.uv, frame.post.w));
}

[shader("fragment")]
float4 fsMapped(VSOutMapped i, bool front : SV_IsFrontFace) : SV_Target {
    return withNormalMap(i, front);
}

[shader("fragment")]
float4 fsMappedCutout(VSOutMapped i, bool front : SV_IsFrontFace) : SV_Target {
    float4 base = i.base.baseColor * i.base.color * baseColorMap.SampleBias(mapSampler, i.base.uv, frame.post.w);
    if (base.a < i.base.emissive.a) discard;
    return textured(i.base, mappedNormal(i, front), facing(i.base, front), float4(base.rgb, 1.0));
}

// Virtualized geometry with textures or colors (D-362): what the ordinary vertex shaders pass on is read here.
VSOut whole(VSOutVirtualFull i) {
    ObjectData object = virtualObjects[i.object];
    VSOut o;
    o.position = i.position;
    o.worldPos = i.worldPos;
    o.rest = i.worldPos;
    o.normal = i.normal;
    o.uv = i.uv;
    o.color = i.color;
    o.baseColor = object.baseColor;
    o.material = object.material;
    o.emissive = object.emissive;
    o.occlusion = object.uvScale.zw;
#ifdef RICH
    o.coat = object.coat;
    o.sheen = object.sheen;
    o.through = object.through;
#endif
    return o;
}

// The way the picture goes across a surface, from how it changes over the pixels: clusters have no tangents.
VSOutMapped withTangent(VSOut base) {
    const float3 px = ddx(base.worldPos), py = ddy(base.worldPos);
    const float2 ux = ddx(base.uv), uy = ddy(base.uv);
    const float side = ux.x * uy.y - uy.x * ux.y < 0.0 ? -1.0 : 1.0;
    const float3 across = (px * uy.y - py * ux.y) * side, up = (px * uy.x - py * ux.x) * side; // up the picture: v counts down
    VSOutMapped o;
    o.base = base;
    o.mapUv = base.uv;
    const float size = length(across);
    o.tangent = float4(size > 1e-20 ? across / size : float3(0.0), dot(cross(normalize(base.normal), across), up) < 0.0 ? -1.0 : 1.0);
    return o;
}

[shader("fragment")]
float4 fsVirtualColored(VSOutVirtualFull i, bool front : SV_IsFrontFace) : SV_Target {
    return plain(whole(i), front);
}

[shader("fragment")]
float4 fsVirtualTextured(VSOutVirtualFull i, bool front : SV_IsFrontFace) : SV_Target {
    return withPictures(whole(i), front);
}

[shader("fragment")]
float4 fsVirtualMapped(VSOutVirtualFull i, bool front : SV_IsFrontFace) : SV_Target {
    return withNormalMap(withTangent(whole(i)), front);
}
