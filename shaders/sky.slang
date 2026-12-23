// Procedural sky gradient drawn behind everything.

import common;
import mist;

[[vk::binding(0, 0)]] ConstantBuffer<FrameData> frame;
[[vk::binding(0, 1)]] TextureCube skyPicture;
[[vk::binding(1, 1)]] SamplerState skySampler;
[[vk::binding(0, 2)]] Texture2D mistPicture; // the fog's light up to each depth (D-359)
[[vk::binding(1, 2)]] SamplerState mistSampler;

struct VSOut {
    float4 position : SV_Position;
    float2 ndc : TEXCOORD0;
};

[shader("vertex")]
VSOut vsMain(uint vid : SV_VertexID) {
    VSOut o;
    float2 uv;
    o.position = fullscreenPosition(vid, uv);
    o.ndc = o.position.xy;
    return o;
}

float hash(float2 p) {
    float3 q = frac(float3(p.xyx) * 0.1031);
    q += dot(q, q.yzx + 33.33);
    return frac((q.x + q.y) * q.z);
}
float noise(float2 p) {
    float2 cell = floor(p), f = frac(p);
    f = f * f * (3.0 - 2.0 * f);
    return lerp(lerp(hash(cell), hash(cell + float2(1, 0)), f.x), lerp(hash(cell + float2(0, 1)), hash(cell + float2(1, 1)), f.x), f.y);
}

// How thick the clouds are in a direction: on a layer overhead, drifting.
float clouds(float3 dir) {
    if (frame.skyTop.w <= 0.0 || dir.y <= 0.01) return 0.0;
    float2 p = dir.xz / (dir.y + 0.12) * 1.3 + float2(0.010, 0.004) * frame.params.x * frame.skyHorizon.w;
    float sum = 0.0, weight = 0.5;
    for (int i = 0; i < 5; ++i) {
        sum += noise(p) * weight;
        p = p * 2.03 + float2(17.3, 9.1);
        weight *= 0.5;
    }
    float edge = 1.0 - frame.skyTop.w;
    return smoothstep(edge * 0.75 + 0.12, edge * 0.75 + 0.36, sum) * smoothstep(0.01, 0.16, dir.y);
}

// Fog lies before the sky near the horizon, as before things far away.
float3 throughFog(float3 color, float3 dir, float2 ndc) {
    const float side = pow(1.0 - saturate(dir.y), 5.0);
    if (frame.mist.x > 0.0) {
        const float4 near = mistBefore(mistPicture, mistSampler, ndc * float2(0.5, -0.5) + 0.5, frame.mist.y, frame.mist.y);
        const float4 far = fogBetween(frame, dir, 2000.0, frame.mist.y / max(dot(dir, -frame.view[2].xyz), 1e-3));
        return lerp(color, far.rgb, far.w * side) * near.a + near.rgb;
    }
    const float4 fog = fogBetween(frame, dir, 2000.0);
    return lerp(color, fog.rgb, fog.w * side);
}

[shader("fragment")]
float4 fsMain(VSOut i) : SV_Target {
    float4 farPoint = mul(frame.invViewProj, float4(i.ndc, 0.0, 1.0)); // reverse-Z: far = 0
    float3 dir = -toEye(frame, farPoint.xyz / farPoint.w);
    float up = dir.y;
    if (frame.picture.x > 0.0) { // with its own sun and clouds
        float3 seen = skyPicture.SampleLevel(skySampler, inPicture(frame, dir), 0.0).rgb * frame.picture.z;
        return float4(throughFog(seen, dir, i.ndc), 0.0);
    }
    float3 zenith = frame.skyTop.rgb;
    float3 horizon = frame.skyHorizon.rgb;
    float3 ground = frame.skyBelow.rgb;
    float3 color = up >= 0.0 ? lerp(horizon, zenith, pow(saturate(up), 0.55))
                             : lerp(horizon * 0.8, ground, pow(saturate(-up), 0.4));
    // Sun disc and glow.
    float3 sunDir = normalize(-frame.lightDir.xyz);
    float s = saturate(dot(dir, sunDir));
    float3 light = frame.lightDir.w > 0.0 ? frame.lightColor.rgb : float3(0.0); // without a sun in the scene there's none in the sky
    float3 sun = light * (pow(s, 900.0) * 20.0 + pow(s, 12.0) * 0.25);
    float cover = clouds(dir);
    if (cover > 0.0) {
        // Brighter where the sun is behind their edges, darker where they're thick.
        float3 lit = frame.cloudColor.rgb * lerp(1.0, 0.72, cover) + light * (pow(s, 5.0) * 0.5 * (1.0 - cover * 0.6));
        color = lerp(color, lit, cover * 0.9);
        sun *= 1.0 - cover * 0.95;
    }
    color += sun;
    return float4(throughFog(color, dir, i.ndc), 0.0); // nothing in the way: the sun's rays come from here (shafts.slang)
}
