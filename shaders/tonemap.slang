// HDR -> display: exposure, ACES filmic curve, sRGB encode. Writes to a
// UNORM (non-sRGB) target so the result can be shown directly or sampled
// by the editor UI without a second conversion.

import common;

[[vk::binding(0, 0)]] Texture2D hdrColor;
[[vk::binding(1, 0)]] SamplerState linearSampler;

struct Grade { // mirrors GradeUniforms in Output.cpp
    float4 gain;   // rgb: the exposure, the white balance and the filter together; w = 1: times the one that the eye got used to
    float4 amount; // x = contrast, y = saturation
};
[[vk::binding(0, 1)]] ConstantBuffer<Grade> grade;
[[vk::binding(1, 1)]] StructuredBuffer<float> adapted; // meter.slang's, in stops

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

[shader("fragment")]
float4 fsGraded(VSOut i) : SV_Target {
    float3 c = hdrColor.Sample(linearSampler, i.uv).rgb * grade.gain.rgb;
    if (grade.gain.w > 0.5) c *= exp2(adapted[0]);
    c = 0.18 * pow(max(c, 0.0) / 0.18, grade.amount.x); // around middle gray
    float gray = dot(c, float3(0.2126, 0.7152, 0.0722));
    c = max(lerp(float3(gray, gray, gray), c, grade.amount.y), 0.0);
    return float4(linearToSrgb(acesFilm(c)), 1.0);
}

// 2D / UI-exact output: no tone curve, just sRGB encoding, so sprite colors
// come out exactly as authored.
[shader("fragment")]
float4 fsPassthrough(VSOut i) : SV_Target {
    float3 c = hdrColor.Sample(linearSampler, i.uv).rgb;
    return float4(linearToSrgb(saturate(c)), 1.0);
}
