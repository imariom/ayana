// Forward PBR-ish shading: GGX specular, Lambert diffuse, one directional
// light and a hemispheric ambient term. The entry points are the kinds of material (D-238): plain factors, textures, and
// textures with a normal map; the Cutout ones leave holes.

import common;
import probes;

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
    nointerpolation float2 occlusion : TEXCOORD3; // the map's strength, and 1 for a material whose color is added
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

// What a surface gives back of the sky picture's light: from all sides for its own color, and from where it mirrors.
float3 fromPicture(float3 N, float3 V, float NdotV, float3 albedo, float metallic, float roughness, float3 F0, float3 bounced, float seen) {
    float3 n = inPicture(frame, N);
    float3 light = frame.around[0].rgb * 0.282095 + frame.around[1].rgb * (0.488603 * n.y) + frame.around[2].rgb * (0.488603 * n.z) +
                   frame.around[3].rgb * (0.488603 * n.x) + frame.around[4].rgb * (1.092548 * n.x * n.y) + frame.around[5].rgb * (1.092548 * n.y * n.z) +
                   frame.around[6].rgb * (0.315392 * (3.0 * n.z * n.z - 1.0)) + frame.around[7].rgb * (1.092548 * n.x * n.z) +
                   frame.around[8].rgb * (0.546274 * (n.x * n.x - n.y * n.y));
    light = lerp(light, bounced / max(frame.picture.w, 1e-4), seen); // the probes', where they know
    float3 mirrored = skyPicture.SampleLevel(skySampler, inPicture(frame, reflect(-V, N)), roughness * frame.picture.y).rgb;
    // How much of it microscopic mirrors send to the eye: Brian Karis's fit of the table that others look up.
    float4 r = roughness * float4(-1.0, -0.0275, -0.572, 0.022) + float4(1.0, 0.0425, 1.04, -0.04);
    float a004 = min(r.x * r.x, exp2(-9.28 * NdotV)) * r.x + r.y;
    float2 part = float2(-1.04, 1.04) * a004 + r.zw;
    float3 back = F0 * part.x + part.y;
    back *= 1.0 + F0 * (1.0 / max(part.x + part.y, 0.01) - 1.0); // and what finds its way out after another bounce between them
    return max(light, 0.0) * albedo * ((1.0 - back) * (1.0 - metallic)) + mirrored * back;
}

[shader("fragment")]
float4 fsVirtual(VSOutVirtual i, bool front : SV_IsFrontFace) : SV_Target {
    ObjectData o = virtualObjects[i.object];
    float3 N = normalize(i.normal);
    N = front != (o.material.w > 0.5) ? N : -N;
    float3 color = shade(i.position.xy, i.worldPos, N, N, o.baseColor.rgb, o.material.x, o.material.y, sunlight(i.worldPos, N)) + o.emissive.rgb;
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
    if (frame.picture.x > 0.0) return direct + fromPicture(N, V, NdotV, albedo, metallic, roughness, F0, bounced, seen) * (frame.picture.w * open);

    // Hemispheric ambient (diffuse) plus a cheap specular ambient term.
    float hemi = N.y * 0.5 + 0.5;
    float3 ambient = lerp(lerp(frame.groundColor.rgb, frame.skyColor.rgb, hemi), bounced, seen);
    float3 Fa = fresnelSchlick(NdotV, F0);
    float3 ambientDiffuse = ambient * albedo * (1.0 - Fa) * (1.0 - metallic);
    float3 R = reflect(-V, N);
    float3 envSpec = lerp(lerp(frame.groundColor.rgb, frame.skyColor.rgb, R.y * 0.5 + 0.5), bounced, seen);
    float3 ambientSpec = envSpec * Fa * (1.0 - roughness * 0.7);

    return direct + (ambientDiffuse + ambientSpec) * open;
}

// A surface's color as seen through the fog before it. What's added to the picture only gets fainter: the fog is there already.
float3 throughFog(float3 color, float3 worldPos, float added) {
    if (frame.skyColor.w > 1.5) return frame.skyColor.rgb; // edges
    if (frame.fogColor.w <= 0.0) return color;
    float3 from = worldPos - frame.cameraPos.xyz;
    float away = frame.cameraPos.w > 0.5 ? dot(from, -frame.view[2].xyz) : length(from);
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
    float3 color = shade(i.position.xy, i.worldPos, N, N, i.baseColor.rgb * i.color.rgb, i.material.x, i.material.y, sunlight(i.worldPos, N)) + i.emissive.rgb;
    return float4(throughFog(color, i.worldPos, i.occlusion.y), i.baseColor.a * i.color.a);
}

// `face`: the surface's own normal; `N`: with its normal map.
float4 textured(VSOut i, float3 N, float3 face, float4 base) {
    float4 mr = metallicRoughnessMap.Sample(mapSampler, i.uv);
    float3 glow = emissiveMap.Sample(mapSampler, i.uv).rgb * i.emissive.rgb;
    float open = 1.0 + i.occlusion.x * (occlusionMap.Sample(mapSampler, i.uv).r - 1.0);
    float3 color = shade(i.position.xy, i.worldPos, face, N, base.rgb, i.material.x * mr.b, i.material.y * mr.g, sunlight(i.worldPos, face), open) + glow;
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
