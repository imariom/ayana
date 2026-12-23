// Haze in a 2D view (TODO 5.5, D-356): one layer of air between the sprites, over the whole view. It's a color that covers what's
// behind it, thinner higher up when asked, in drifting patches when asked, and lit by the 2D light.

import common;

struct Haze {
    float4x4 invViewProj;
    float4 color;  // rgb (linear), a = how much it covers
    float4 shape;  // x = where it starts to thin (world y), y = over how much height it's gone (0: it isn't), z = how patchy, w = 1 / a patch's size
    float4 drift;  // xy = how far the patches have moved, zw = 1 / the view's size in pixels
    float4 light;  // x = how much of the 2D light it takes
};
[[vk::binding(0, 0)]] ConstantBuffer<Haze> haze;
[[vk::binding(0, 1)]] Texture2D lightTexture;
[[vk::binding(1, 1)]] SamplerState lightSampler;

struct VSOut {
    float4 position : SV_Position;
    float2 world : TEXCOORD0;
};

[shader("vertex")]
VSOut vsMain(uint vid : SV_VertexID) {
    float2 uv;
    VSOut o;
    o.position = fullscreenPosition(vid, uv);
    float4 w = mul(haze.invViewProj, float4(o.position.xy, 0.0, 1.0));
    o.world = w.xy / w.w;
    return o;
}

float random(float2 p) {
    p = frac(p * float2(0.1031, 0.1030) + 0.137);
    p += dot(p, p.yx + 33.33);
    return frac((p.x + p.y) * p.x * 17.31);
}
float bumps(float2 p) {
    float2 cell = floor(p), f = p - cell;
    f = f * f * (3.0 - 2.0 * f);
    return lerp(lerp(random(cell), random(cell + float2(1, 0)), f.x), lerp(random(cell + float2(0, 1)), random(cell + float2(1, 1)), f.x), f.y);
}

[shader("fragment")]
float4 fsMain(VSOut i) : SV_Target {
    float cover = haze.color.a;
    if (haze.shape.y > 0.0) {
        float up = saturate((i.world.y - haze.shape.x) / haze.shape.y);
        cover *= 1.0 - up * up * (3.0 - 2.0 * up);
    }
    if (haze.shape.z > 0.0) {
        float2 p = (i.world + haze.drift.xy) * haze.shape.w * float2(1.0, 2.0); // wider than high, as mist lies
        float2 other = float2(haze.drift.x * -0.4, haze.drift.y) * haze.shape.w; // a second one moves against it, so it changes shape
        float n = bumps(p) * 0.55 + bumps(p * 2.1 + other + 7.7) * 0.3 + bumps(p * 4.3 - other + 3.1) * 0.15;
        cover *= lerp(1.0, smoothstep(0.25, 0.75, n), haze.shape.z);
    }
    float3 light = lightTexture.SampleLevel(lightSampler, i.position.xy * haze.drift.zw, 0.0).rgb;
    return float4(haze.color.rgb * lerp(float3(1.0), light, haze.light.x), cover);
}
