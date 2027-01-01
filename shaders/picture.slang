// A camera's picture as a texture (TODO 9.6, D-451): what was drawn for a screen, whose colors are encoded, into a texture that encodes them itself.

import common;

[[vk::binding(0, 0)]] Texture2D drawn;
[[vk::binding(1, 0)]] SamplerState unused;
struct Part { float4 at; float4 size; };
[[vk::binding(0, 1)]] ConstantBuffer<Part> part;

[shader("vertex")]
float4 vsMain(uint vid : SV_VertexID) : SV_Position {
    float2 uv;
    return fullscreenPosition(vid, uv);
}

[shader("fragment")]
float4 fsMain(float4 position : SV_Position) : SV_Target {
    const float3 c = drawn.Load(int3(int2(position.xy), 0)).rgb;
    return float4(select(c <= 0.04045, c / 12.92, pow((c + 0.055) / 1.055, 2.4)), 1.0);
}

// A camera's part of a split screen (D-452), as it was drawn. `vsMain` fills the part. One drawn smaller is enlarged pixel by pixel (D-458).
[shader("fragment")]
float4 fsPart(float4 position : SV_Position) : SV_Target {
    return float4(drawn.Load(int3(int2((position.xy - part.at.xy) * part.size.xy), 0)).rgb, 1.0);
}
