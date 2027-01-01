// Takes the pictures of a model that stand in for it far away (D-464): a row of them at once, each twice as large as it's kept, four samples a pixel.
import common;
#include "far.slangh"

struct Take {
    float4 inner;   // the model's middle and radius
    float4 color;   // a = opacity
    float4 glow;    // a = the cutoff (0: none)
    float4 surface; // x = metallic, y = roughness, z = the normal map's strength
    float4 more;    // xy = how often the textures repeat, z = the row
    uint4 sheet;    // xy = farSheet's, z = how many joints each moment has, w = how many moments
};
[[vk::binding(0, 0)]] ConstantBuffer<Take> take;
[[vk::binding(0, 1)]] Texture2D baseColorMap;
[[vk::binding(1, 1)]] Texture2D metallicRoughnessMap;
[[vk::binding(2, 1)]] Texture2D normalMap;
[[vk::binding(3, 1)]] Texture2D emissiveMap;
[[vk::binding(4, 1)]] Texture2D occlusionMap;
[[vk::binding(5, 1)]] SamplerState mapSampler;

[[vk::binding(0, 2)]] StructuredBuffer<float4x4> joints; // of an animated one: a moment's after the other's

struct VSIn {
    [[vk::location(0)]] float3 position : POSITION;
    [[vk::location(1)]] float3 normal : NORMAL;
    [[vk::location(2)]] float2 uv : TEXCOORD0;
};
struct VSOut {
    float4 position : SV_Position;
    float3 normal : NORMAL;
    float2 uv : TEXCOORD0;
    float4 tangent : TANGENT;
    float4 color : COLOR1;
    float deep : TEXCOORD1;
    nointerpolation float3 way : TEXCOORD2;
};
VSOut place(VSIn i, float4 tangent, float4 color, uint column) {
    VSOut o;
    const FarSheet sheet = farSheet(take.sheet.xy);
    o.way = farWay(sheet, int2(column, uint(take.more.z)) % sheet.sides);
    float3 right, up, p = (i.position - take.inner.xyz) / take.inner.w;
    farAxes(o.way, right, up);
    o.deep = dot(p, o.way) * 0.5 + 0.5;
    o.position = float4((float(column) + 0.5 + dot(p, right) * 0.5) / (float(sheet.sides) * sheet.squares.x) * 2.0 - 1.0, dot(p, up), clamp(o.deep, 0.001, 0.999), 1.0);
    o.normal = i.normal;
    o.uv = i.uv * take.more.xy;
    o.tangent = tangent;
    o.color = color;
    return o;
}
[shader("vertex")]
VSOut vsMain(VSIn i, uint n : SV_InstanceID) { return place(i, float4(0.0), float4(1.0), n); }
[shader("vertex")]
VSOut vsMapped(VSIn i, [[vk::location(3)]] float4 tangent : TANGENT, uint n : SV_InstanceID) { return place(i, tangent, float4(1.0), n); }
[shader("vertex")]
VSOut vsColored(VSIn i, [[vk::location(6)]] float4 color : COLOR, uint n : SV_InstanceID) { return place(i, float4(0.0), color, n); }
[shader("vertex")]
VSOut vsMappedColored(VSIn i, [[vk::location(3)]] float4 tangent : TANGENT, [[vk::location(6)]] float4 color : COLOR, uint n : SV_InstanceID) { return place(i, tangent, color, n); }


// Its joints at the moment that a picture is of.
struct VSInPosed {
    [[vk::location(0)]] float3 position : POSITION;
    [[vk::location(1)]] float3 normal : NORMAL;
    [[vk::location(2)]] float2 uv : TEXCOORD0;
    [[vk::location(4)]] uint4 joints : BLENDINDICES;
    [[vk::location(5)]] float4 weights : BLENDWEIGHT;
};
float4x4 then(VSInPosed i, uint column) {
    const uint sides = take.sheet.x & 0xff, moment = uint(take.more.z) / sides * (take.sheet.x >> 24) + column / sides;
    return posed(joints, min(moment, take.sheet.w - 1) * take.sheet.z, i.joints, i.weights);
}
VSOut placePosed(VSInPosed i, float4 tangent, float4 color, uint column) {
    const float4x4 to = then(i, column);
    VSIn at;
    at.position = mul(to, float4(i.position, 1.0)).xyz;
    at.normal = mul(to, float4(i.normal, 0.0)).xyz;
    at.uv = i.uv;
    return place(at, float4(mul(to, float4(tangent.xyz, 0.0)).xyz, tangent.w), color, column);
}
[shader("vertex")]
VSOut vsPosed(VSInPosed i, uint n : SV_InstanceID) { return placePosed(i, float4(0.0), float4(1.0), n); }
[shader("vertex")]
VSOut vsPosedMapped(VSInPosed i, [[vk::location(3)]] float4 tangent : TANGENT, uint n : SV_InstanceID) { return placePosed(i, tangent, float4(1.0), n); }
[shader("vertex")]
VSOut vsPosedColored(VSInPosed i, [[vk::location(6)]] float4 color : COLOR, uint n : SV_InstanceID) { return placePosed(i, float4(0.0), color, n); }
[shader("vertex")]
VSOut vsPosedMappedColored(VSInPosed i, [[vk::location(3)]] float4 tangent : TANGENT, [[vk::location(6)]] float4 color : COLOR, uint n : SV_InstanceID) { return placePosed(i, tangent, color, n); }

struct Kept {
    float4 color : SV_Target0;
    float4 facing : SV_Target1; // its normal, and how deep
    float4 surface : SV_Target2;
    float4 glow : SV_Target3;
};
[shader("fragment")]
Kept fsTake(VSOut i) {
    float4 base = take.color * i.color * baseColorMap.Sample(mapSampler, i.uv);
    if (base.a < take.glow.a) discard;
    float3 N = normalize(i.normal);
    float3 T = i.tangent.xyz - N * dot(N, i.tangent.xyz);
    if (dot(T, T) > 1e-10) {
        T = normalize(T);
        float3 texel;
        texel.xy = normalMap.Sample(mapSampler, i.uv).xy * 2.0 - 1.0;
        texel.z = sqrt(saturate(1.0 - dot(texel.xy, texel.xy)));
        texel.xy *= take.surface.z;
        N = normalize(texel.x * T + texel.y * (cross(N, T) * i.tangent.w) + texel.z * N);
    }
    if (dot(normalize(i.normal), i.way) < 0.0) N = -N; // a leaf's other side
    float4 mr = metallicRoughnessMap.Sample(mapSampler, i.uv);
    Kept o;
    o.color = float4(base.rgb, 1.0);
    o.facing = float4(N * 0.5 + 0.5, i.deep);
    o.surface = float4(0.0, take.surface.y * mr.g, take.surface.x * mr.b, 1.0);
    o.glow = float4(emissiveMap.Sample(mapSampler, i.uv).rgb * take.glow.rgb, 1.0);
    return o;
}

// Half as wide and high, or less: into a row of the texture that's kept, or of one of its smaller levels. `more`: how large all of the row's texture would be
// in it, z = how much of its width is used (surface.w: of its height), and w = how many taps each way.
//
struct Whole {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};
[shader("vertex")]
Whole vsWhole(uint n : SV_VertexID) {
    Whole o;
    o.position = fullscreenPosition(n, o.uv);
    return o;
}
Kept smaller(float2 at) {
    Kept o;
    o.color = o.facing = o.surface = o.glow = float4(0.0);
    const int taps = int(take.more.w); // each way: four of the row's pixels each
    for (int y = 0; y < taps; ++y)
        for (int x = 0; x < taps; ++x) {
            const float2 uv = at * float2(take.more.z, take.surface.w) + ((float2(x, y) + 0.5) / float(taps) - 0.5) / take.more.xy;
            o.color += baseColorMap.SampleLevel(mapSampler, uv, 0);
            o.facing += normalMap.SampleLevel(mapSampler, uv, 0);
            o.surface += metallicRoughnessMap.SampleLevel(mapSampler, uv, 0);
            o.glow += emissiveMap.SampleLevel(mapSampler, uv, 0);
        }
    const float share = 1.0 / float(taps * taps);
    o.color *= share;
    o.facing *= share;
    o.surface *= share;
    o.glow *= share;
    return o;
}
[shader("fragment")]
Kept fsSmaller(Whole i) { return smaller(i.uv); }

// The same for a model that's as rough all over and doesn't glow.
struct KeptPlain {
    float4 color : SV_Target0;
    float4 facing : SV_Target1;
};
[shader("fragment")]
KeptPlain fsSmallerPlain(Whole i) {
    const Kept all = smaller(i.uv);
    KeptPlain o;
    o.color = all.color;
    o.facing = all.facing;
    return o;
}
