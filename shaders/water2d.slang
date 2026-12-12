// 2D water (D-143): a water rectangle shows its reflection target (the band above its top edge, rendered again
// mirrored, so row 0 is the waterline), moved sideways by ripples, tinted and faded with depth. Alpha-blended over
// the sprites under it.

import common;

struct WaterFrame {
    float4x4 viewProj;
    float4 rect;   // min x, min y, max x, max y (world); the waterline is rect.w
    float4 tint;   // linear rgb, a = opacity
    float4 ripple; // amplitude, wavelength, speed (waves per second), time
    float4 params; // x = strength, y = fade per unit of depth, z = band (world units the target covers), w = 1: ellipse
};

[[vk::binding(0, 0)]] ConstantBuffer<WaterFrame> frame;
[[vk::binding(0, 1)]] Texture2D reflection;
[[vk::binding(1, 1)]] SamplerState reflectionSampler;

struct VSOut {
    float4 position : SV_Position;
    float2 world : TEXCOORD0;
};

[shader("vertex")]
VSOut vsMain(uint vid : SV_VertexID) {
    const float2 corners[6] = { float2(0, 0), float2(1, 0), float2(1, 1), float2(0, 0), float2(1, 1), float2(0, 1) };
    const float2 world = lerp(frame.rect.xy, frame.rect.zw, corners[vid]);
    VSOut o;
    o.position = mul(frame.viewProj, float4(world, 0.0, 1.0));
    o.world = world;
    return o;
}

[shader("fragment")]
float4 fsMain(VSOut i) : SV_Target {
    const float depth = frame.rect.w - i.world.y; // below the waterline
    const float band = max(frame.params.z, 1e-4);
    const float v = depth / band;
    // As waterRipple() in RenderWorld.h.
    float shift = 0.0;
    if (frame.ripple.x != 0.0 && frame.ripple.y > 0.0)
        shift = frame.ripple.x * sin(6.28318531 * (depth / frame.ripple.y - frame.ripple.z * frame.ripple.w));
    const float2 size = max(frame.rect.zw - frame.rect.xy, float2(1e-4));
    const float u = (i.world.x + shift - frame.rect.x) / size.x;
    // The reflection, premultiplied: its alpha is how much of the water something reflected covers (D-145).
    const float4 seen = reflection.SampleLevel(reflectionSampler, float2(saturate(u), saturate(v)), 0.0);
    float k = frame.params.x * saturate(1.0 - depth * frame.params.y) * frame.tint.a;
    if (v > 1.0) k = 0.0;
    if (frame.params.w > 0.5) { // the oval inside the rectangle, its edge smoothed over a pixel
        const float2 p = (i.world - (frame.rect.xy + frame.rect.zw) * 0.5) / (size * 0.5);
        const float r = length(p);
        k *= saturate((1.0 - r) / max(fwidth(r), 1e-5));
    }
    return float4(seen.rgb * frame.tint.rgb, seen.a) * k;
}
