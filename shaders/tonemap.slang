// HDR -> display: exposure, ACES filmic curve, sRGB encode. Writes to a
// UNORM (non-sRGB) target so the result can be shown directly or sampled
// by the editor UI without a second conversion.

import common;

[[vk::binding(0, 0)]] Texture2D hdrColor;
[[vk::binding(1, 0)]] SamplerState linearSampler;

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

float3 acesFilm(float3 x) {
    // Krzysztof Narkowicz's ACES fit.
    const float a = 2.51, b = 0.03, c = 2.43, d = 0.59, e = 0.14;
    return saturate((x * (a * x + b)) / (x * (c * x + d) + e));
}

float3 linearToSrgb(float3 c) {
    float3 lo = c * 12.92;
    float3 hi = 1.055 * pow(c, 1.0 / 2.4) - 0.055;
    return select(c <= 0.0031308, lo, hi);
}

[shader("fragment")]
float4 fsMain(VSOut i) : SV_Target {
    float3 hdr = hdrColor.Sample(linearSampler, i.uv).rgb;
    return float4(linearToSrgb(acesFilm(hdr)), 1.0);
}

// 2D / UI-exact output: no tone curve, just sRGB encoding, so sprite colors
// come out exactly as authored.
[shader("fragment")]
float4 fsPassthrough(VSOut i) : SV_Target {
    float3 c = hdrColor.Sample(linearSampler, i.uv).rgb;
    return float4(linearToSrgb(saturate(c)), 1.0);
}
