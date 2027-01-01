// The solid meshes of a view once more, before they're shaded (TODO 3.4): how far away each pixel is, and where what it shows was in the last picture.

import common;

[[vk::binding(0, 0)]] ConstantBuffer<FrameData> frame;
[[vk::binding(1, 0)]] StructuredBuffer<ObjectData> objects; // as in mesh_pbr

[[vk::binding(0, 1)]] Texture2D baseColorMap;
[[vk::binding(1, 1)]] Texture2D metallicRoughnessMap;
[[vk::binding(2, 1)]] Texture2D normalMap;
[[vk::binding(3, 1)]] Texture2D emissiveMap;
[[vk::binding(4, 1)]] Texture2D occlusionMap;
[[vk::binding(5, 1)]] SamplerState mapSampler;

[[vk::binding(0, 2)]] StructuredBuffer<float4x4> joints; // this frame's, and the last one's
#define FAR_CARD
#define FOLIAGE_SET 2
#define FOLIAGE_FIRST 1
#include "foliage.slangh"

#include "far.slangh"

struct VSIn {
    [[vk::location(0)]] float3 position : POSITION;
    [[vk::location(1)]] float3 normal : NORMAL;
    [[vk::location(2)]] float2 uv : TEXCOORD0;
};
struct VSInPosed {
    [[vk::location(0)]] float3 position : POSITION;
    [[vk::location(1)]] float3 normal : NORMAL;
    [[vk::location(2)]] float2 uv : TEXCOORD0;
    [[vk::location(4)]] uint4 joints : BLENDINDICES;
    [[vk::location(5)]] float4 weights : BLENDWEIGHT;
};
struct VSOut {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    float3 now : TEXCOORD1; // x, y and w in the picture, without the jitter
    float3 then : TEXCOORD2;
    nointerpolation float2 opacity : TEXCOORD3; // and the cutoff
};

VSOut place(float3 now, float3 then, float2 uv, ObjectData object) {
    VSOut o;
    float4 world = mul(object.model, float4(now, 1.0));
    o.position = mul(frame.viewProj, world);
    o.now = mul(frame.steady, world).xyw;
    o.then = mul(frame.before, mul(object.before, float4(then, 1.0))).xyw;
    o.uv = uv * object.uvScale.xy + asfloat(object.joints.zw); // D-280
    o.opacity = float2(object.baseColor.a, object.emissive.a);
    return o;
}

[shader("vertex")]
VSOut vsMain(VSIn i, uint instance : SV_VulkanInstanceID) { return place(i.position, i.position, i.uv, objects[instance]); }

[shader("vertex")]
VSOut vsPosed(VSInPosed i, uint instance : SV_VulkanInstanceID) {
    ObjectData object = objects[instance];
    float3 now = mul(posed(joints, object.joints.x, i.joints, i.weights), float4(i.position, 1.0)).xyz;
    float3 then = mul(posed(joints, object.joints.y, i.joints, i.weights), float4(i.position, 1.0)).xyz;
    return place(now, then, i.uv, object);
}

[shader("vertex")]
VSOut vsPlant(VSIn i, uint instance : SV_VulkanInstanceID) { // D-368
    VSOut o;
    float4 now = float4(plantVertex(i.position, i.normal, instance, plantPart.now.xyz).position, 1.0);
    float4 then = float4(plantVertex(i.position, i.normal, instance, plantPart.before.xyz).position, 1.0);
    o.position = mul(frame.viewProj, now);
    o.now = mul(frame.steady, now).xyw;
    o.then = mul(frame.before, then).xyw;
    o.uv = i.uv * plantPart.look.uvScale.xy;
    o.opacity = float2(plantPart.look.baseColor.a, plantPart.look.emissive.a);
    return o;
}

float2 motion(VSOut i) { return (i.now.xy / i.now.z - i.then.xy / i.then.z) * float2(0.5, -0.5); } // in pictures, y down

[shader("fragment")]
float2 fsMain(VSOut i) : SV_Target { return motion(i); }

[shader("fragment")]
float2 fsCutout(VSOut i) : SV_Target {
    if (baseColorMap.SampleBias(mapSampler, i.uv, frame.post.w).a * i.opacity.x < i.opacity.y) discard;
    return motion(i);
}

// A far model's picture (D-464).
struct VSOutFar {
    float4 position : SV_Position;
    float3 now : TEXCOORD1;
    float3 then : TEXCOORD2;
    float3 at : TEXCOORD3;
    nointerpolation float3 way : TEXCOORD4;
    nointerpolation float4 cell : TEXCOORD5;
    nointerpolation uint2 sheet : TEXCOORD6;
};
VSOutFar farVertex(FarCard c, ObjectData object, float4 now, float4 then) {
    VSOutFar o;
    o.position = mul(frame.viewProj, now);
    o.now = mul(frame.steady, now).xyw;
    o.then = mul(frame.before, then).xyw;
    o.at = c.at;
    o.way = c.way;
    o.cell = float4(float2(c.cell), c.in);
    o.sheet = object.joints.xy;
    return o;
}
[shader("vertex")]
VSOutFar vsFar(uint corner : SV_VertexID, uint instance : SV_VulkanInstanceID) {
    ObjectData object = objects[instance];
    FarCard c = farCard(farSheet(object.joints.xy), corner, object, frame, object.emissive);
    float4 local = float4(object.emissive.xyz + c.at * object.emissive.w, 1.0);
    return farVertex(c, object, mul(object.model, local), mul(object.before, local));
}
[shader("vertex")]
VSOutFar vsFarPlant(uint corner : SV_VertexID, uint instance : SV_VulkanInstanceID) { // D-466
    ObjectData object = plantObject(instance);
    FarCard c = farCard(farSheet(object.joints.xy), corner, object, frame, object.emissive);
    float4 world = mul(object.model, float4(object.emissive.xyz + c.at * object.emissive.w, 1.0));
    return farVertex(c, object, world + float4(plantShift(instance, object, world.xyz, plantPart.now.xyz), 0.0), world + float4(plantShift(instance, object, world.xyz, plantPart.before.xyz), 0.0));
}
[shader("fragment")]
float2 fsFar(VSOutFar i) : SV_Target {
    FarLook l = farLook(farSheet(i.sheet), i.at, i.way, int2(i.cell.xy), i.cell.zw, farWide(i.at), false);
    if (farCovers(l.there, i.position.xy, 1, frame.turn.zw) == 0) discard;
    return (i.now.xy / i.now.z - i.then.xy / i.then.z) * float2(0.5, -0.5);
}
