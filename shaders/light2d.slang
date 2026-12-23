// 2D point lights (D-088), drawn additively into the half-resolution light buffer, which is cleared to the
// ambient color. Instances share the sprite buffer's layout: center, size (the light's diameter), color (rgb,
// linear, times intensity) and rotDepth.x (the falloff exponent). uvRect carries the shadows (D-141): x = the
// light's row in the shadow map (-1: none), y = softness, z = strength. A second record follows each light (D-356): center = the
// way its cone points and half its angle (radians; pi: all around), size = how soft its edge is and 1 with a pattern, uvRect = where
// that is in its texture.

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
[[vk::binding(0, 3)]] Texture2D patternTexture; // what a light shines through (D-356)
[[vk::binding(1, 3)]] SamplerState patternSampler;

static const int kDirections = 720;

struct VSOut {
    float4 position : SV_Position;
    float2 offset : TEXCOORD0; // -1..1 across the light
    float3 color : COLOR;
    nointerpolation float falloff : TEXCOORD1;
    nointerpolation float3 shadow : TEXCOORD2; // row, softness, strength
    nointerpolation float2 reach : TEXCOORD3;  // radius, height
    nointerpolation float4 cone : TEXCOORD4;   // direction, half its angle, softness, 1 with a pattern
    nointerpolation float4 rect : TEXCOORD5;   // of the pattern
};

[shader("vertex")]
VSOut vsMain(uint vid : SV_VertexID, uint iid : SV_InstanceID) {
    LightData light = lights[uint(frame.params.y) + iid * 2], more = lights[uint(frame.params.y) + iid * 2 + 1];
    const float2 corners[6] = { float2(0, 0), float2(1, 0), float2(1, 1), float2(0, 0), float2(1, 1), float2(0, 1) };
    const float2 c = corners[vid] - 0.5;
    VSOut o;
    o.position = mul(frame.viewProj, float4(light.center + c * light.size, 0.0, 1.0));
    o.offset = c * 2.0;
    o.color = light.color.rgb;
    o.falloff = light.rotDepth.x;
    o.shadow = light.uvRect.xyz;
    o.reach = float2(light.size.x * 0.5, light.height);
    o.cone = float4(more.center, more.size);
    o.rect = more.uvRect;
    return o;
}

// What a light gives a place, whichever way that faces.
float3 lightAt(VSOut i) {
    // Smooth, flat at the center, exactly zero at the radius.
    const float d2 = dot(i.offset, i.offset);
    float3 a = float3(pow(saturate(1.0 - d2), max(i.falloff, 0.01)));
    float side = 0.0; // how far from the middle of the cone, in halves of its angle
    if (i.cone.y < 3.14159) {
        side = atan2(i.offset.y, i.offset.x) - i.cone.x;
        side = (side - 6.28318531 * round(side / 6.28318531)) / i.cone.y;
        a *= smoothstep(1.0, 1.0 - max(i.cone.z, 0.001), abs(side));
    }
    if (i.cone.w > 0.5) {
        // A cone's pattern goes across it and along it, so stripes are beams; else it lies over the light and turns with it.
        const float s = sin(i.cone.x), k = cos(i.cone.x);
        const float2 turned = float2(i.offset.x * k + i.offset.y * s, i.offset.y * k - i.offset.x * s);
        const float2 at = i.cone.y < 3.14159 ? float2(0.5 - side * 0.5, sqrt(d2)) : float2(turned.x, -turned.y) * 0.5 + 0.5;
        const float4 through = patternTexture.SampleLevel(patternSampler, lerp(i.rect.xy, i.rect.zw, saturate(at)), 0.0);
        a *= through.rgb * through.a;
    }
    float lit = 1.0;
    if (i.shadow.x >= 0.0 && any(a > 0.0)) {
        // Shadows (D-141): taps across nearby directions. The width grows with the distance past the caster, so the edge
        // is sharp where it leaves the caster and softer farther away. A tap for each direction in it, so it has no steps.
        const int row = int(i.shadow.x + 0.5);
        const float dist = sqrt(d2);
        float u = atan2(i.offset.y, i.offset.x) / 6.28318531;
        u -= floor(u);
        const int center = min(int(u * kDirections), kDirections - 1);
        const float blocker = shadowMap.Load(int3(center, row, 0));
        const float width = saturate(i.shadow.y) * 24.0 * max(dist - blocker, 0.0) * kDirections / 360.0;
        const int taps = clamp(int(ceil(width * 2.0)) + 1, 1, 17);
        float sum = 0.0;
        for (int k = 0; k < taps; ++k) {
            // Between two directions, some of both: whole ones alone make steps far from the light (D-351).
            const float at = u * kDirections - 0.5 + (taps > 1 ? float(k) / float(taps - 1) * 2.0 - 1.0 : 0.0) * width;
            const int first = int(floor(at)) + kDirections * 4;
            const float a0 = dist <= shadowMap.Load(int3(first % kDirections, row, 0)) + 0.002 ? 1.0 : 0.0;
            const float a1 = dist <= shadowMap.Load(int3((first + 1) % kDirections, row, 0)) + 0.002 ? 1.0 : 0.0;
            sum += lerp(a0, a1, at - floor(at));
        }
        lit = 1.0 - saturate(i.shadow.z) * (1.0 - sum / float(taps));
    }
    return i.color * a * lit;
}

[shader("fragment")]
float4 fsMain(VSOut i) : SV_Target {
    // Normal maps (D-278): as much as the surface faces the light, which stands `height` in front of the sprites.
    float facing = 1.0;
    if (frame.params.x > 0.5) {
        const float4 n = normalBuffer.Load(int3(int2(i.position.xy), 0));
        if (n.a > 0.5)
            facing = saturate(dot(normalize(n.xyz * 2.0 - 1.0), normalize(float3(-i.offset * i.reach.x, i.reach.y))));
    }
    return float4(lightAt(i) * facing, 1.0);
}

// The light on the air itself (D-356), added to the picture.
[shader("fragment")]
float4 fsBeam(VSOut i) : SV_Target {
    return float4(lightAt(i), 1.0);
}
