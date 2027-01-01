// Motion blur (TODO 9.5, D-450): each pixel is mixed with the ones along the way that it, or the fastest thing near it, moved while the shutter was
// open. The tiles are McGuire's and others' ("A Reconstruction Filter for Plausible Motion Blur", 2012); the two ways are after Guertin's and others'
// (2014). What's in front spreads over what's behind it, and what stands still stays sharp beside what moves.

import common;
#include "temporal.slangh"

// The temporal layout (Screen): the picture, the fastest near each tile, the motion, the early pass's depth, a sampler.
[[vk::binding(0, 0)]] ConstantBuffer<FrameData> frame;
[[vk::binding(1, 0)]] Texture2D<float4> scene;
[[vk::binding(2, 0)]] Texture2D<float2> around;
[[vk::binding(3, 0)]] Texture2D<float2> motions;
[[vk::binding(4, 0)]] Texture2D<float> depths;
[[vk::binding(5, 0)]] SamplerState linearSampler;

static const int kTaps = 8; // along each of the two ways

float ahead(float depth) { // how far along the view (as ambient_occlusion.slang)
    if (depth <= 0.0 && frame.cameraPos.w < 0.5) return 1e6; // the sky
    const float a = frame.proj[2][2], b = frame.proj[2][3];
    return frame.cameraPos.w > 0.5 ? (b - depth) / a : b / (depth + a);
}

// 1 when `a` is at least as near as `b`, 0 when it's clearly behind it.
float before(float a, float b) { return saturate(1.0 - (a - b) / (0.03 * max(min(a, b), 0.1))); }
float2 trailOf(float2 uv, float depth, int2 pixel) { return trailAt(frame.invViewProj, frame.steady, frame.before, motions, uv, depth, pixel, frame.blur); }

struct VSOut {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

[shader("fragment")]
float4 fsMain(VSOut i) : SV_Target {
    const float2 size = frame.blur.zw;
    const int2 at = int2(i.position.xy), last = int2(size) - 1;
    const float4 here = scene.Load(int3(at, 0));
    uint2 tiles, of;
    around.GetDimensions(tiles.x, tiles.y);
    depths.GetDimensions(of.x, of.y);
    const float2 smaller = float2(of) / size;
    // Which tile, unevenly near their borders, or they'd show; and where along the way.
    const float noise = frac(52.9829189 * frac(dot(float2(at), float2(0.06711056, 0.00583715)))), other = frac(noise * 7.31 + 0.5);
    const int2 tile = int2((i.position.xy + (float2(noise, other) - 0.5) * 0.5 * frame.blur.y) / frame.blur.y);
    const float2 fastest = around.Load(int3(clamp(tile, 0, int2(tiles) - 1), 0));
    if (dot(fastest, fastest) < 0.25) return here;

    const int2 from = int2((float2(at) + 0.5) * smaller);
    const float depth = depths.Load(int3(from, 0));
    const float2 own = trailOf(i.uv, depth, from);
    const float away = ahead(depth), ownLength = length(own);
    // Along its own way: what it is made of itself, and what shows behind it while it passes. Not what's before it.
    float3 base = here.rgb;
    if (ownLength > 0.5) {
        float weight = 0.01;
        base *= weight;
        for (int k = 0; k < kTaps; ++k) {
            const int2 p = clamp(int2(i.position.xy + own * lerp(-1.0, 1.0, (float(k) + noise) / float(kTaps))), 0, last);
            const float w = before(away, ahead(depths.Load(int3(int2((float2(p) + 0.5) * smaller), 0))));
            base += scene.Load(int3(p, 0)).rgb * w;
            weight += w;
        }
        base /= weight;
    }
    // Along the fastest thing's: for how much of the time something else passes before it.
    float3 passing = 0.0;
    float covered = 0.0;
    for (int k = 0; k < kTaps; ++k) {
        const int2 p = clamp(int2(i.position.xy + fastest * lerp(-1.0, 1.0, (float(k) + noise) / float(kTaps))), 0, last), q = int2((float2(p) + 0.5) * smaller);
        const float d = depths.Load(int3(q, 0)), far = length(float2(p - at));
        const float2 its = trailOf((float2(p) + 0.5) / size, d, q);
        const float itsLength = length(its);
        const float itsAway = ahead(d), other = max(1.0 - before(away, itsAway), saturate(length(its - own) / max(0.5 * itsLength, 0.5))); // clearly nearer, or it moves another way: not a part of what's here
        const float w = before(itsAway, away) * other * (1.0 - smoothstep(0.95 * itsLength, 1.05 * itsLength + 0.01, far));
        passing += scene.Load(int3(p, 0)).rgb * w;
        covered += w;
    }
    return float4((passing + base * (float(kTaps) - covered)) / float(kTaps), here.a);
}
