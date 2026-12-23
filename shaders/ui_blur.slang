// What's behind an open menu, blurred (editor/app/ImGuiRenderer.cpp, D-315): one direction of a Gaussian over a small
// picture of the interface.

struct BlurParams {
    float4 step; // xy = one step along the direction, in texture coordinates
};

[[vk::binding(0, 0)]] ConstantBuffer<BlurParams> params;
[[vk::binding(0, 1)]] Texture2D source;
[[vk::binding(1, 1)]] SamplerState linearClamp;

struct VSOut {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

[shader("vertex")]
VSOut vsMain(uint id : SV_VertexID) {
    VSOut o;
    o.uv = float2((id << 1) & 2, id & 2);
    o.position = float4(o.uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    return o;
}

[shader("fragment")]
float4 fsMain(VSOut i) : SV_Target {
    float3 sum = 0.0;
    float weights = 0.0;
    for (int k = -8; k <= 8; ++k) {
        const float w = exp(-float(k * k) / 32.0); // sigma: 4 steps
        sum += source.SampleLevel(linearClamp, i.uv + params.step.xy * float(k), 0.0).rgb * w;
        weights += w;
    }
    return float4(sum / weights, 1.0);
}
