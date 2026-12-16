// Meshes as the sun sees them, for its shadow maps: only their depth. frame.viewProj is a cascade's.

import common;

[[vk::binding(0, 0)]] ConstantBuffer<FrameData> frame;
[[vk::binding(1, 0)]] StructuredBuffer<ObjectData> objects; // as in mesh_pbr

[[vk::binding(0, 1)]] Texture2D baseColorMap;
[[vk::binding(1, 1)]] Texture2D metallicRoughnessMap;
[[vk::binding(2, 1)]] Texture2D normalMap;
[[vk::binding(3, 1)]] Texture2D emissiveMap;
[[vk::binding(4, 1)]] Texture2D occlusionMap;
[[vk::binding(5, 1)]] SamplerState mapSampler;

struct VSIn {
    float3 position : POSITION;
    float3 normal : NORMAL;
    float2 uv : TEXCOORD0;
};

struct VSOut {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    nointerpolation float2 opacity : TEXCOORD1; // and the cutoff
};

[shader("vertex")]
VSOut vsMain(VSIn i, uint instance : SV_VulkanInstanceID) {
    ObjectData object = objects[instance];
    VSOut o;
    o.position = mul(frame.viewProj, mul(object.model, float4(i.position, 1.0)));
    o.uv = i.uv * object.uvScale.xy;
    o.opacity = float2(object.baseColor.a, object.emissive.a);
    return o;
}

// Leaves the holes of a Cutout material open.
[shader("fragment")]
void fsCutout(VSOut i) {
    if (baseColorMap.Sample(mapSampler, i.uv).a * i.opacity.x < i.opacity.y) discard;
}
