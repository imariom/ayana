// 2D point lights (D-088), drawn additively into the half-resolution light buffer, which is cleared to the
// ambient color. Instances share the sprite buffer's layout: center, size (the light's diameter), color (rgb,
// linear, times intensity) and rotDepth.x (the falloff exponent). uvRect carries the shadows (D-141): x = the
// light's row in the shadow map (-1: none), y = softness, z = strength.

import common;

struct LightFrame {
    float4x4 viewProj;
    float4 params; // x = 1 with a normal buffer, y = index of the first light in `lights`
};

struct LightData {
    float2 center;
    float2 size;
    float4 uvRect;
    float4 color;
    float2 rotDepth; // x = falloff
    float emissive;
    float height; // in front of the sprites, in world units: for normal maps (D-278)
};

[[vk::binding(0, 0)]] ConstantBuffer<LightFrame> frame;
[[vk::binding(1, 0)]] StructuredBuffer<LightData> lights;
// 1D shadow maps, a row per light: kDirections distances (fractions of the radius) going counterclockwise from +x.
[[vk::binding(0, 1)]] Texture2D<float> shadowMap;
[[vk::binding(1, 1)]] SamplerState shadowSampler;
// Which way each pixel faces (the normal pass, D-278), the size of the light buffer; alpha 0 where nothing says.
[[vk::binding(0, 2)]] Texture2D normalBuffer;
[[vk::binding(1, 2)]] SamplerState normalSampler;

static const int kDirections = 720;

struct VSOut {
    float4 position : SV_Position;
    float2 offset : TEXCOORD0; // -1..1 across the light
    float3 color : COLOR;
    nointerpolation float falloff : TEXCOORD1;
    nointerpolation float3 shadow : TEXCOORD2; // row, softness, strength
    nointerpolation float2 reach : TEXCOORD3;  // radius, height
};

[shader("vertex")]
VSOut vsMain(uint vid : SV_VertexID, uint iid : SV_InstanceID) {
    LightData light = lights[uint(frame.params.y) + iid];
    const float2 corners[6] = { float2(0, 0), float2(1, 0), float2(1, 1), float2(0, 0), float2(1, 1), float2(0, 1) };
    const float2 c = corners[vid] - 0.5;
    VSOut o;
    o.position = mul(frame.viewProj, float4(light.center + c * light.size, 0.0, 1.0));
    o.offset = c * 2.0;
    o.color = light.color.rgb;
    o.falloff = light.rotDepth.x;
    o.shadow = light.uvRect.xyz;
    o.reach = float2(light.size.x * 0.5, light.height);
    return o;
}

[shader("fragment")]
float4 fsMain(VSOut i) : SV_Target {
    // Smooth, flat at the center, exactly zero at the radius.
    const float d2 = dot(i.offset, i.offset);
    const float a = pow(saturate(1.0 - d2), max(i.falloff, 0.01));
    float lit = 1.0;
    if (i.shadow.x >= 0.0 && a > 0.0) {
        // Shadows (D-141): five taps across nearby directions. The width grows with the distance past the caster,
        // so the edge is sharp where it leaves the caster and softer farther away.
        const int row = int(i.shadow.x + 0.5);
        const float dist = sqrt(d2);
        float u = atan2(i.offset.y, i.offset.x) / 6.28318531;
        u -= floor(u);
        const int center = min(int(u * kDirections), kDirections - 1);
        const float blocker = shadowMap.Load(int3(center, row, 0));
        const float width = saturate(i.shadow.y) * 24.0 * max(dist - blocker, 0.0) * kDirections / 360.0;
        float sum = 0.0;
        for (int k = -2; k <= 2; ++k) {
            // Between two directions, some of both: whole ones alone make steps far from the light (D-351).
            const float at = u * kDirections - 0.5 + float(k) * width * 0.5;
            const int first = int(floor(at)) + kDirections * 4;
            const float a0 = dist <= shadowMap.Load(int3(first % kDirections, row, 0)) + 0.002 ? 1.0 : 0.0;
            const float a1 = dist <= shadowMap.Load(int3((first + 1) % kDirections, row, 0)) + 0.002 ? 1.0 : 0.0;
            sum += lerp(a0, a1, at - floor(at));
        }
        lit = 1.0 - saturate(i.shadow.z) * (1.0 - sum / 5.0);
    }
    // Normal maps (D-278): as much as the surface faces the light, which stands `height` in front of the sprites.
    float facing = 1.0;
    if (frame.params.x > 0.5) {
        const float4 n = normalBuffer.Load(int3(int2(i.position.xy), 0));
        if (n.a > 0.5)
            facing = saturate(dot(normalize(n.xyz * 2.0 - 1.0), normalize(float3(-i.offset * i.reach.x, i.reach.y))));
    }
    return float4(i.color * a * lit * facing, 1.0);
}
