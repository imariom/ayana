// 2D point lights (D-088), drawn additively into the half-resolution light buffer, which is cleared to the
// ambient color. Instances share the sprite buffer's layout: center, size (the light's diameter), color (rgb,
// linear, times intensity) and rotDepth.x (the falloff exponent).

import common;

struct LightFrame {
    float4x4 viewProj;
    float4 params; // y = index of the first light in `lights`
};

struct LightData {
    float2 center;
    float2 size;
    float4 uvRect;
    float4 color;
    float2 rotDepth; // x = falloff
    float emissive;
    float pad;
};

[[vk::binding(0, 0)]] ConstantBuffer<LightFrame> frame;
[[vk::binding(1, 0)]] StructuredBuffer<LightData> lights;

struct VSOut {
    float4 position : SV_Position;
    float2 offset : TEXCOORD0; // -1..1 across the light
    float3 color : COLOR;
    nointerpolation float falloff : TEXCOORD1;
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
    return o;
}

[shader("fragment")]
float4 fsMain(VSOut i) : SV_Target {
    // Smooth, flat at the center, exactly zero at the radius.
    const float d2 = dot(i.offset, i.offset);
    const float a = pow(saturate(1.0 - d2), max(i.falloff, 0.01));
    return float4(i.color * a, 1.0);
}
