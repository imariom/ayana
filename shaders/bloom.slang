// Bloom (D-088), in 2D and 3D: what is brighter than white is blurred down a chain of half-size levels, added back up it,
// and then onto the scene. Colors at or below 1.0 contribute nothing, so ordinary art is unchanged.

import common;

struct BloomParams {
    float4 params; // x = weight of this pass's output
};

[[vk::binding(0, 0)]] Texture2D source;
[[vk::binding(1, 0)]] SamplerState linearSampler;
[[vk::binding(0, 1)]] ConstantBuffer<BloomParams> bloom;

struct VSOut {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

[shader("vertex")]
VSOut vsMain(uint vid : SV_VertexID) {
    VSOut o;
    float2 uv;
    o.position = fullscreenPosition(vid, uv);
    o.uv = uv;
    return o;
}

float2 sourceTexel() {
    float w, h;
    source.GetDimensions(w, h);
    return 1.0 / float2(w, h);
}

float3 fetch(float2 uv) {
    return source.SampleLevel(linearSampler, uv, 0.0).rgb;
}

// The part of the scene above white, at half size. Each tap is cut before averaging, so a bright pixel
// isn't diluted below the threshold by its neighbors.
[shader("fragment")]
float4 fsBright(VSOut i) : SV_Target {
    const float2 t = sourceTexel() * 0.5;
    float3 c = max(fetch(i.uv + float2(-t.x, -t.y)) - 1.0, 0.0) + max(fetch(i.uv + float2(t.x, -t.y)) - 1.0, 0.0) +
               max(fetch(i.uv + float2(-t.x, t.y)) - 1.0, 0.0) + max(fetch(i.uv + float2(t.x, t.y)) - 1.0, 0.0);
    return float4(c * 0.25, 1.0);
}

[shader("fragment")]
float4 fsDown(VSOut i) : SV_Target {
    const float2 t = sourceTexel();
    float3 c = fetch(i.uv) * 4.0;
    c += fetch(i.uv + float2(-t.x, -t.y)) + fetch(i.uv + float2(t.x, -t.y)) + fetch(i.uv + float2(-t.x, t.y)) +
         fetch(i.uv + float2(t.x, t.y));
    return float4(c / 8.0, 1.0);
}

// A 3x3 tent filter, scaled by the weight; blended additively onto the next level up (or the scene).
[shader("fragment")]
float4 fsUp(VSOut i) : SV_Target {
    const float2 t = sourceTexel();
    float3 c = fetch(i.uv) * 4.0;
    c += (fetch(i.uv + float2(-t.x, 0)) + fetch(i.uv + float2(t.x, 0)) + fetch(i.uv + float2(0, -t.y)) +
          fetch(i.uv + float2(0, t.y))) * 2.0;
    c += fetch(i.uv + float2(-t.x, -t.y)) + fetch(i.uv + float2(t.x, -t.y)) + fetch(i.uv + float2(-t.x, t.y)) +
         fetch(i.uv + float2(t.x, t.y));
    return float4(c / 16.0 * bloom.params.x, 1.0);
}
