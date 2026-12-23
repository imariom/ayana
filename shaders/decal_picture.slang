// Puts a decal's picture into its layer of the pictures that the mesh shader reads (D-360), one mip level at a time.

import common;

struct Params {
    float4 size; // x = the level's side in pixels
};
[[vk::binding(0, 0)]] ConstantBuffer<Params> params;
[[vk::binding(0, 1)]] Texture2D source;
[[vk::binding(1, 1)]] SamplerState smooth;

struct VSOut {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};
[shader("vertex")]
VSOut vsMain(uint vid : SV_VertexID) {
    VSOut o;
    float2 uv;
    o.position = fullscreenPosition(vid, uv);
    o.uv = uv;
    return o;
}

[shader("fragment")]
float4 fsMain(VSOut i) : SV_Target {
    float2 size;
    source.GetDimensions(size.x, size.y);
    const float level = max(log2(max(size.x, size.y) / params.size.x) - 1.0, 0.0);
    float4 sum = float4(0.0);
    float3 plain = float3(0.0);
    for (int y = 0; y < 2; ++y)
        for (int x = 0; x < 2; ++x) {
            const float4 c = source.SampleLevel(smooth, i.uv + (float2(x, y) - 0.5) * 0.5 / params.size.x, level);
            sum += float4(c.rgb * c.a, c.a);
            plain += c.rgb;
        }
    return float4(sum.a > 1e-3 ? sum.rgb / sum.a : plain / 4.0, sum.a / 4.0); // what's see-through has no say in the color
}
