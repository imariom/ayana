// Sprites: six vertices each, pulled from `sprites` by SV_VertexID / 6. A batch is drawn with its first sprite's
// first vertex, so one uniform block serves every batch of a pass (D-146).
// Used for the 2D view (orthographic) and as world-space quads in 3D.

import common;

struct SpriteFrame {
    float4x4 viewProj;
    float4 params; // x = alpha cutoff, y unused, zw = 1 / target size
};

// One sprite (64 bytes, mirrors SpriteInstance in Renderer.cpp).
struct SpriteData {
    float2 center;   // world units
    float2 size;     // world units (negative x = flipped)
    float4 uvRect;   // u0, v0, u1, v1
    float4 color;    // linear tint, straight alpha
    float2 rotDepth; // x = rotation (radians), y = depth (z)
    float emissive;  // 2D lighting: 0 takes the scene's light, 1 ignores it
    float normalMap; // 1: set 2 holds its normal map (the normal pass, D-278)
};

// Vertex pulling: sprites are read by index instead of through instance-rate vertex attributes. The vertex index
// must include the draw's first vertex: SV_VulkanVertexID is SPIR-V's raw VertexIndex (plain SV_VertexID subtracts
// the base) and Metal's [[vertex_id]], which counts from vertexStart too. So it finds the batch's sprites without a
// per-batch uniform (D-146).
[[vk::binding(0, 0)]] ConstantBuffer<SpriteFrame> frame;
[[vk::binding(1, 0)]] StructuredBuffer<SpriteData> sprites;
[[vk::binding(0, 1)]] Texture2D spriteTexture;
[[vk::binding(1, 1)]] SamplerState spriteSampler;
// 2D lighting: the light buffer for this view, or 1x1 white when it's unlit. In the normal pass (fsNormal), the
// sprite's normal map.
[[vk::binding(0, 2)]] Texture2D lightTexture;
[[vk::binding(1, 2)]] SamplerState lightSampler;
#ifdef CUSTOM_SET // a project's shader (D-354)
#include "custom.slangh"
#endif

struct VSOut {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    float4 color : COLOR;
    nointerpolation float emissive : TEXCOORD1;
    nointerpolation float4 turn : TEXCOORD2; // sin and cos of the rotation, and the flips (1 or -1): for its normals
    nointerpolation float normalMap : TEXCOORD3;
};

[shader("vertex")]
VSOut vsMain(uint vid : SV_VulkanVertexID) {
    SpriteData inst = sprites[vid / 6];
    // Two triangles: (0,0) (1,0) (1,1) / (0,0) (1,1) (0,1)
    const float2 corners[6] = { float2(0, 0), float2(1, 0), float2(1, 1), float2(0, 0), float2(1, 1), float2(0, 1) };
    const float2 c = corners[vid % 6];
    float2 local = (c - 0.5) * inst.size;
    float s = sin(inst.rotDepth.x), k = cos(inst.rotDepth.x);
    float2 world = inst.center + float2(local.x * k - local.y * s, local.x * s + local.y * k);
    VSOut o;
    o.position = mul(frame.viewProj, float4(world, inst.rotDepth.y, 1.0));
    // Texture v grows downward; quad y grows upward.
    o.uv = float2(lerp(inst.uvRect.x, inst.uvRect.z, c.x), lerp(inst.uvRect.w, inst.uvRect.y, c.y));
    o.color = inst.color;
    o.emissive = inst.emissive;
    o.turn = float4(s, k, inst.size.x < 0.0 ? -1.0 : 1.0, inst.size.y < 0.0 ? -1.0 : 1.0);
    o.normalMap = inst.normalMap;
    return o;
}

// A sprite bent by its bones (D-299): a triangle's corner each, pulled from `sprites` by SV_VertexID itself. `center` is
// where it is in the world, uvRect.xy where in the texture, rotDepth.x how its part of the picture is turned and
// size.x whether it's flipped.
[shader("vertex")]
VSOut vsMesh(uint vid : SV_VulkanVertexID) {
    SpriteData inst = sprites[vid];
    VSOut o;
    o.position = mul(frame.viewProj, float4(inst.center, inst.rotDepth.y, 1.0));
    o.uv = inst.uvRect.xy;
    o.color = inst.color;
    o.emissive = inst.emissive;
    o.turn = float4(sin(inst.rotDepth.x), cos(inst.rotDepth.x), inst.size.x < 0.0 ? -1.0 : 1.0, 1.0);
    o.normalMap = inst.normalMap;
    return o;
}

// The normal pass (D-278): each pixel's direction in the world, for the 2D light, written where the sprite would be
// drawn. A sprite without a normal map writes "none" (alpha 0), so a light treats it as before.
[shader("fragment")]
float4 fsNormal(VSOut i) : SV_Target {
    if (spriteTexture.Sample(spriteSampler, i.uv).a * i.color.a < 0.5)
        discard;
    if (i.normalMap < 0.5)
        return float4(0.0, 0.0, 0.0, 0.0);
    float3 n = lightTexture.Sample(lightSampler, i.uv).xyz * 2.0 - 1.0;
    n.xy *= i.turn.zw;                                                                      // flipped with the sprite
    n.xy = float2(n.x * i.turn.y - n.y * i.turn.x, n.x * i.turn.x + n.y * i.turn.y); // and turned with it
    return float4(normalize(n) * 0.5 + 0.5, 1.0);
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
