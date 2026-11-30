// Instanced sprites: one instance per sprite, the quad comes from SV_VertexID.
// Used for the 2D view (orthographic) and as world-space quads in 3D.

import common;

struct SpriteFrame {
    float4x4 viewProj;
    float4 params; // x = alpha cutoff, y = index of this batch's first sprite in `sprites`, zw = 1 / target size
};

// One sprite (64 bytes, mirrors SpriteInstance in Renderer.cpp).
struct SpriteData {
    float2 center;   // world units
    float2 size;     // world units (negative x = flipped)
    float4 uvRect;   // u0, v0, u1, v1
    float4 color;    // linear tint, straight alpha
    float2 rotDepth; // x = rotation (radians), y = depth (z)
    float emissive;  // 2D lighting: 0 takes the scene's light, 1 ignores it
    float pad;
};

// Vertex pulling: sprites are read by index instead of through instance-rate
// vertex attributes, so batching never depends on base-instance semantics
// (which differ between APIs).
[[vk::binding(0, 0)]] ConstantBuffer<SpriteFrame> frame;
[[vk::binding(1, 0)]] StructuredBuffer<SpriteData> sprites;
[[vk::binding(0, 1)]] Texture2D spriteTexture;
[[vk::binding(1, 1)]] SamplerState spriteSampler;
// 2D lighting: the light buffer for this view, or 1x1 white when it's unlit.
[[vk::binding(0, 2)]] Texture2D lightTexture;
[[vk::binding(1, 2)]] SamplerState lightSampler;

struct VSOut {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    float4 color : COLOR;
    nointerpolation float emissive : TEXCOORD1;
};

[shader("vertex")]
VSOut vsMain(uint vid : SV_VertexID, uint iid : SV_InstanceID) {
    SpriteData inst = sprites[uint(frame.params.y) + iid];
    // Two triangles: (0,0) (1,0) (1,1) / (0,0) (1,1) (0,1)
    const float2 corners[6] = { float2(0, 0), float2(1, 0), float2(1, 1), float2(0, 0), float2(1, 1), float2(0, 1) };
    const float2 c = corners[vid];
    float2 local = (c - 0.5) * inst.size;
    float s = sin(inst.rotDepth.x), k = cos(inst.rotDepth.x);
    float2 world = inst.center + float2(local.x * k - local.y * s, local.x * s + local.y * k);
    VSOut o;
    o.position = mul(frame.viewProj, float4(world, inst.rotDepth.y, 1.0));
    // Texture v grows downward; quad y grows upward.
    o.uv = float2(lerp(inst.uvRect.x, inst.uvRect.z, c.x), lerp(inst.uvRect.w, inst.uvRect.y, c.y));
    o.color = inst.color;
    o.emissive = inst.emissive;
    return o;
}

[shader("fragment")]
float4 fsMain(VSOut i) : SV_Target {
    float4 texel = spriteTexture.Sample(spriteSampler, i.uv) * i.color;
    if (texel.a <= frame.params.x)
        discard;
    const float3 light = lightTexture.SampleLevel(lightSampler, i.position.xy * frame.params.zw, 0.0).rgb;
    texel.rgb *= lerp(light, float3(1.0), i.emissive);
    return texel;
}

// Game UI (D-102): drawn last, straight onto the final image (8-bit, not sRGB), so the color is encoded here.
// No lighting, no alpha cutoff.
float3 encodeSrgb(float3 c) {
    float3 lo = c * 12.92;
    float3 hi = 1.055 * pow(c, 1.0 / 2.4) - 0.055;
    return select(c <= 0.0031308, lo, hi);
}

[shader("fragment")]
float4 fsUi(VSOut i) : SV_Target {
    float4 texel = spriteTexture.Sample(spriteSampler, i.uv) * i.color;
    return float4(encodeSrgb(saturate(texel.rgb)), texel.a);
}
