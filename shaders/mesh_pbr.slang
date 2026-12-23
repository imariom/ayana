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
    float4 more;      // x = its strength in the fog (mist_light.slang)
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
static const uint3 kLightCells = uint3(16, 9, 24);

[[vk::binding(0, 3)]] StructuredBuffer<float4x4> joints; // of every posed object of the frame

// Virtualized geometry (D-289), in place of the joints: a mesh's vertices (two float4 each: position and normal.x, then
// normal.yz and uv), its clusters' indices, the clusters, and those a view draws with their objects (virtual_geometry.slang).
struct VirtualCluster {
    float4 group, refined, bounds, errors;
    uint firstIndex, triangles, level, pad;
};
[[vk::binding(1, 3)]] StructuredBuffer<float4> virtualVertices;
[[vk::binding(2, 3)]] StructuredBuffer<uint> virtualIndices;
[[vk::binding(3, 3)]] StructuredBuffer<VirtualCluster> virtualClusters;
[[vk::binding(4, 3)]] StructuredBuffer<uint2> virtualVisible;
[[vk::binding(5, 3)]] StructuredBuffer<ObjectData> virtualObjects; // the same as `objects`, for the fragment shader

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
    nointerpolation float4 baseColor : COLOR;
    nointerpolation float4 material : TEXCOORD1;
    nointerpolation float4 emissive : TEXCOORD2;
    nointerpolation float2 occlusion : TEXCOORD3; // the map's strength, and 1 for a material whose color is added (-1: takes no decals)
};

VSOut transform(VSIn i, float4 color, ObjectData object) {
    VSOut o;
    o.color = color;
    float4 world = mul(object.model, float4(i.position, 1.0));
    o.worldPos = world.xyz;
    o.position = mul(frame.viewProj, world);
    o.normal = mul(object.normalMatrix, float4(i.normal, 0.0)).xyz;
    o.uv = i.uv * object.uvScale.xy + asfloat(object.joints.zw); // a part of it: a lit sprite's frame (D-280)
    o.baseColor = object.baseColor;
    o.material = object.material;
    o.emissive = object.emissive;
    o.occlusion = object.uvScale.zw;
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

[shader("vertex")]
VSOut vsMain(VSIn i, uint instance : SV_VulkanInstanceID) {
    return transform(i, float4(1.0), objects[instance]);
}

// A cluster of a virtual mesh for each instance, its corners by number: 384 of them, as many as the largest has. Little
// goes on to the fragments, which are many and small: the object's material is read there, by its number.
struct VSOutVirtual {
    float4 position : SV_Position;
    float3 worldPos : POSITION1;
    float3 normal : NORMAL;
    nointerpolation uint object : TEXCOORD1;
};

[shader("vertex")]
VSOutVirtual vsVirtual(uint corner : SV_VertexID, uint instance : SV_VulkanInstanceID) {
    uint2 seen = virtualVisible[instance];
    VirtualCluster c = virtualClusters[seen.x];
    bool there = corner / 3 < c.triangles;
    uint v = virtualIndices[c.firstIndex + (there ? corner : 0)];
    float4 a = virtualVertices[v * 2], b = virtualVertices[v * 2 + 1];
    ObjectData object = objects[seen.y];
    VSOutVirtual o;
    float4 world = mul(object.model, float4(a.xyz, 1.0));
    o.worldPos = world.xyz;
    o.position = there ? mul(frame.viewProj, world) : float4(0.0, 0.0, 0.0, 1.0); // one it doesn't have: all in one place
    o.normal = mul(object.normalMatrix, float4(a.w, b.xy, 0.0)).xyz;
    o.object = seen.y;
    return o;
}

struct VSInColored {
    [[vk::location(0)]] float3 position : POSITION;
    [[vk::location(1)]] float3 normal : NORMAL;
    [[vk::location(2)]] float2 uv : TEXCOORD0;
    [[vk::location(6)]] float4 color : COLOR;
};

[shader("vertex")]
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
};

VSOutMapped mapped(VSIn i, float4 color, float4 tangent, ObjectData object) {
    VSOutMapped o;
    o.base = transform(i, color, object);
    o.tangent = float4(mul(object.model, float4(tangent.xyz, 0.0)).xyz, object.material.w > 0.5 ? -tangent.w : tangent.w);
    return o;
}

[shader("vertex")]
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

[shader("vertex")]
VSOutMapped vsMappedColored(VSInMappedColored i, uint instance : SV_VulkanInstanceID) {
    return mapped({i.position, i.normal, i.uv}, i.color, i.tangent, objects[instance]);
}

// --- The same for posed meshes, whose vertices follow joints (TODO 3.6) ---

VSIn pose(VSIn i, uint4 which, float4 weights, uint first) {
    float4x4 m = posed(joints, first, which, weights);
    return {mul(m, float4(i.position, 1.0)).xyz, mul(m, float4(i.normal, 0.0)).xyz, i.uv};
}

struct VSInPosed {
    [[vk::location(0)]] float3 position : POSITION;
    [[vk::location(1)]] float3 normal : NORMAL;
    [[vk::location(2)]] float2 uv : TEXCOORD0;
    [[vk::location(4)]] uint4 joints : BLENDINDICES;
    [[vk::location(5)]] float4 weights : BLENDWEIGHT;
};
[shader("vertex")]
VSOut vsPosed(VSInPosed i, uint instance : SV_VulkanInstanceID) {
    ObjectData object = objects[instance];
    return transform(pose({i.position, i.normal, i.uv}, i.joints, i.weights, object.joints.x), float4(1.0), object);
}

struct VSInPosedColored {
    [[vk::location(0)]] float3 position : POSITION;
    [[vk::location(1)]] float3 normal : NORMAL;
    [[vk::location(2)]] float2 uv : TEXCOORD0;
    [[vk::location(4)]] uint4 joints : BLENDINDICES;
    [[vk::location(5)]] float4 weights : BLENDWEIGHT;
    [[vk::location(6)]] float4 color : COLOR;
};
[shader("vertex")]
VSOut vsPosedColored(VSInPosedColored i, uint instance : SV_VulkanInstanceID) {
    ObjectData object = objects[instance];
    return transform(pose({i.position, i.normal, i.uv}, i.joints, i.weights, object.joints.x), i.color, object);
}

struct VSInPosedMapped {
    [[vk::location(0)]] float3 position : POSITION;
    [[vk::location(1)]] float3 normal : NORMAL;
    [[vk::location(2)]] float2 uv : TEXCOORD0;
    [[vk::location(3)]] float4 tangent : TANGENT;
    [[vk::location(4)]] uint4 joints : BLENDINDICES;
    [[vk::location(5)]] float4 weights : BLENDWEIGHT;
};
[shader("vertex")]
VSOutMapped vsPosedMapped(VSInPosedMapped i, uint instance : SV_VulkanInstanceID) {
    ObjectData object = objects[instance];
    float4 tangent = float4(mul(posed(joints, object.joints.x, i.joints, i.weights), float4(i.tangent.xyz, 0.0)).xyz, i.tangent.w);
    return mapped(pose({i.position, i.normal, i.uv}, i.joints, i.weights, object.joints.x), float4(1.0), tangent, object);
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
[shader("vertex")]
VSOutMapped vsPosedMappedColored(VSInPosedMappedColored i, uint instance : SV_VulkanInstanceID) {
    ObjectData object = objects[instance];
    float4 tangent = float4(mul(posed(joints, object.joints.x, i.joints, i.weights), float4(i.tangent.xyz, 0.0)).xyz, i.tangent.w);
    return mapped(pose({i.position, i.normal, i.uv}, i.joints, i.weights, object.joints.x), i.color, tangent, object);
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

// The decals on a surface (D-360), one over the other: they change what it's made of, before it's lit. Returns the light they give off. `added`: as ObjectData
// has it, below 0 for one that takes none.
float3 paint(float2 pixel, float3 worldPos, float3 face, float added, inout float3 N, inout float3 albedo, inout float metallic, inout float roughness) {
    float3 glow = float3(0.0);
    if (frame.decals.z == 0 || added < 0.0) return glow;
    const float3 right = ddx(worldPos), down = ddy(worldPos);
    const float away = dot(worldPos - frame.cameraPos.xyz, -frame.view[2].xyz);
    const uint slice = away > frame.decalSlices.x ? min(1 + uint(log(away / frame.decalSlices.x) * frame.decalSlices.y), kLightCells.z - 1) : 0;
    const uint2 tile = min(uint2(pixel / frame.params.yz * float2(kLightCells.xy)), kLightCells.xy - 1);
    const uint cell = decalCells[frame.decals.y + (slice * kLightCells.y + tile.y) * kLightCells.x + tile.x];
    for (uint i = 0; i < (cell & 255); ++i) {
        const Decal d = decals[frame.decals.x + decalCells[frame.decals.y + (cell >> 8) + i]];
        const float3 p = mul(d.toBox, float4(worldPos, 1.0)).xyz, from = 0.5 - abs(p);
        if (min(from.x, min(from.y, from.z)) <= 0.0) continue;
        const float3 back = normalize(d.toBox[2].xyz); // towards where it's seen from
        float share = d.color.a * smoothstep(d.surface.w, d.surface.w + 0.15, dot(face, back)) * saturate(from.z * 10.0);
        if (share <= 0.0) continue;
        const float2 uv = float2(p.x + 0.5, 0.5 - p.y);
        const float2 du = mul((float3x3)d.toBox, right).xy * float2(1.0, -1.0), dv = mul((float3x3)d.toBox, down).xy * float2(1.0, -1.0);
        float3 color = d.color.rgb;
        if (d.more.x > 0.0) {
            const float4 picture = decalPictures.SampleGrad(skySampler, float3(uv, d.glow.w), du, dv);
            color *= picture.rgb;
            share *= picture.a;
        }
        if (d.more.y > 0.0) {
            const float2 bump = decalNormals.SampleGrad(skySampler, float3(uv, d.glow.w), du, dv).xy * 2.0 - 1.0;
            N = normalize(N + (normalize(d.toBox[0].xyz) * bump.x + normalize(d.toBox[1].xyz) * bump.y) * (d.surface.z * share));
        }
        albedo = lerp(albedo, color, share);
        metallic = lerp(metallic, d.surface.x, share * d.more.z);
        roughness = lerp(roughness, d.surface.y, share * d.more.z);
        glow = lerp(glow, d.glow.rgb, share);
    }
    return glow;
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
    return (kd * albedo / PI + specular) * NdotL;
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
    const float grain = frac(52.9829189 * frac(dot(pixel, float2(0.06711056, 0.00583715)))); // another start for each pixel, so steps don't show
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

// What a surface mirrors of the scene itself (D-358), from the screen and from reflection probes, and how much of the reflection that
// makes up. The rest is the sky's.
float4 fromScene(float2 pixel, float3 worldPos, float3 face, float3 R, float roughness) {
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
    const float4 found = parts > 0.0 ? float4(mixed / parts, 1.0) * known : float4(0.0);
    const float4 screen = onScreen(pixel, worldPos, face, R, roughness);
    return lerp(found, float4(screen.rgb, 1.0), screen.a);
}

// What a surface gives back of the sky picture's light: from all sides for its own color, and from where it mirrors.
float3 fromPicture(float3 N, float3 V, float NdotV, float3 albedo, float metallic, float roughness, float3 F0, float3 bounced, float seen, float4 scene) {
    float3 n = inPicture(frame, N);
    float3 light = frame.around[0].rgb * 0.282095 + frame.around[1].rgb * (0.488603 * n.y) + frame.around[2].rgb * (0.488603 * n.z) +
                   frame.around[3].rgb * (0.488603 * n.x) + frame.around[4].rgb * (1.092548 * n.x * n.y) + frame.around[5].rgb * (1.092548 * n.y * n.z) +
                   frame.around[6].rgb * (0.315392 * (3.0 * n.z * n.z - 1.0)) + frame.around[7].rgb * (1.092548 * n.x * n.z) +
                   frame.around[8].rgb * (0.546274 * (n.x * n.x - n.y * n.y));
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
    const float3 glow = paint(i.position.xy, i.worldPos, face, o.uvScale.w, N, albedo, metallic, roughness);
    float3 color = shade(i.position.xy, i.worldPos, face, N, albedo, metallic, roughness, sunlight(i.worldPos, face)) + o.emissive.rgb + glow;
    return float4(throughFog(color, i.worldPos, o.uvScale.w), 1.0);
}

// `face`: the surface's own normal; `N`: with its normal map. `open`: how much of the light from around gets here; `sun`: how much of the sun's.
float3 shade(float2 pixel, float3 worldPos, float3 face, float3 N, float3 albedo, float metallic, float roughness, float sun, float open = 1.0) {
    if (frame.skyColor.w > 0.5) return albedo; // the view is unlit (D-336)
    if (frame.post.x > 0.0) open *= openness.Load(int3(int2(pixel), 0));
    float3 V = toEye(frame, worldPos);
    roughness = clamp(roughness, 0.04, 1.0);
    float NdotV = max(dot(N, V), 1e-4);
    float3 F0 = lerp(float3(0.04, 0.04, 0.04), albedo, metallic);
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
    const float4 scene = frame.reflect.x + frame.reflect.y > 0.0 ? fromScene(pixel, worldPos, face, R, roughness) : float4(0.0);
    if (frame.picture.x > 0.0) return direct + fromPicture(N, V, NdotV, albedo, metallic, roughness, F0, bounced, seen, scene) * (frame.picture.w * open);

    // Hemispheric ambient (diffuse) plus a cheap specular ambient term.
    float hemi = N.y * 0.5 + 0.5;
    float3 ambient = lerp(lerp(frame.groundColor.rgb, frame.skyColor.rgb, hemi), bounced, seen);
    float3 Fa = fresnelSchlick(NdotV, F0);
    float3 ambientDiffuse = ambient * albedo * (1.0 - Fa) * (1.0 - metallic);
    float3 envSpec = lerp(lerp(frame.groundColor.rgb, frame.skyColor.rgb, R.y * 0.5 + 0.5), bounced, seen);
    float3 ambientSpec = envSpec * Fa * (1.0 - roughness * 0.7);
    if (scene.a > 0.0) ambientSpec = ambientSpec * (1.0 - scene.a) + scene.rgb * mirroredShare(NdotV, roughness, F0);

    return direct + (ambientDiffuse + ambientSpec) * open;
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

[shader("fragment")]
float4 fsMain(VSOut i, bool front : SV_IsFrontFace) : SV_Target {
    float3 N = facing(i, front);
    const float3 face = N;
    float3 albedo = i.baseColor.rgb * i.color.rgb;
    float metallic = i.material.x, roughness = i.material.y;
    const float3 glow = paint(i.position.xy, i.worldPos, face, i.occlusion.y, N, albedo, metallic, roughness);
    float3 color = shade(i.position.xy, i.worldPos, face, N, albedo, metallic, roughness, sunlight(i.worldPos, face)) + i.emissive.rgb + glow;
    return float4(throughFog(color, i.worldPos, i.occlusion.y), i.baseColor.a * i.color.a);
}

// `face`: the surface's own normal; `N`: with its normal map.
float4 textured(VSOut i, float3 N, float3 face, float4 base) {
    float4 mr = metallicRoughnessMap.Sample(mapSampler, i.uv);
    float3 glow = emissiveMap.Sample(mapSampler, i.uv).rgb * i.emissive.rgb;
    float open = 1.0 + i.occlusion.x * (occlusionMap.Sample(mapSampler, i.uv).r - 1.0);
    float3 albedo = base.rgb;
    float metallic = i.material.x * mr.b, roughness = i.material.y * mr.g;
    glow += paint(i.position.xy, i.worldPos, face, i.occlusion.y, N, albedo, metallic, roughness);
    float3 color = shade(i.position.xy, i.worldPos, face, N, albedo, metallic, roughness, sunlight(i.worldPos, face), open) + glow;
    return float4(throughFog(color, i.worldPos, i.occlusion.y), base.a);
}

[shader("fragment")]
float4 fsTextured(VSOut i, bool front : SV_IsFrontFace) : SV_Target {
    float3 N = facing(i, front);
    return textured(i, N, N, i.baseColor * i.color * baseColorMap.Sample(mapSampler, i.uv));
}

[shader("fragment")]
float4 fsTexturedCutout(VSOut i, bool front : SV_IsFrontFace) : SV_Target {
    float4 base = i.baseColor * i.color * baseColorMap.Sample(mapSampler, i.uv);
    if (base.a < i.emissive.a) discard;
    float3 N = facing(i, front);
    return textured(i, N, N, float4(base.rgb, 1.0));
}

float3 mappedNormal(VSOutMapped i, bool front) {
    float3 N = normalize(i.base.normal);
    float3 T = i.tangent.xyz - N * dot(N, i.tangent.xyz);
    float3 texel;
    texel.xy = normalMap.Sample(mapSampler, i.base.uv).xy * 2.0 - 1.0;
    texel.z = sqrt(saturate(1.0 - dot(texel.xy, texel.xy))); // a compressed one has only two, and they say the third
    texel.xy *= i.base.material.z;
    float len = length(T);
    if (len > 1e-6) {
        T /= len;
        N = normalize(texel.x * T + texel.y * (cross(N, T) * i.tangent.w) + texel.z * N);
    }
    return outside(i.base, front) ? N : -N;
}

[shader("fragment")]
float4 fsMapped(VSOutMapped i, bool front : SV_IsFrontFace) : SV_Target {
    return textured(i.base, mappedNormal(i, front), facing(i.base, front), i.base.baseColor * i.base.color * baseColorMap.Sample(mapSampler, i.base.uv));
}

[shader("fragment")]
float4 fsMappedCutout(VSOutMapped i, bool front : SV_IsFrontFace) : SV_Target {
    float4 base = i.base.baseColor * i.base.color * baseColorMap.Sample(mapSampler, i.base.uv);
    if (base.a < i.base.emissive.a) discard;
    return textured(i.base, mappedNormal(i, front), facing(i.base, front), float4(base.rgb, 1.0));
}
