// For test_shadow_map_gpu.cpp: one triangle drawn as depth, then compared against chosen depths, one result per pixel.

struct Probe {
    float4 coord;  // uv, layer (a negative one: the plain texture)
    float4 depths; // x: the depth to compare; the corners' depths in the depth pass
};

[[vk::binding(0, 0)]] StructuredBuffer<Probe> probes;
[[vk::binding(1, 0)]] Texture2D flat;
[[vk::binding(2, 0)]] Texture2DArray cascades;
[[vk::binding(3, 0)]] SamplerComparisonState compareSampler;

// The left half of the target, at the depths of probe 0: x on the left side, y on the right one.
[shader("vertex")]
float4 vsHalf(uint vid : SV_VertexID) : SV_Position {
    const float2 corners[6] = {float2(-1, -1), float2(0, -1), float2(-1, 1), float2(0, -1), float2(0, 1), float2(-1, 1)};
    float2 p = corners[vid];
    return float4(p, p.x < -0.5 ? probes[0].depths.x : probes[0].depths.y, 1.0);
}

[shader("vertex")]
float4 vsMain(uint vid : SV_VertexID) : SV_Position {
    return float4(float2(float((vid << 1) & 2), float(vid & 2)) * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
}

[shader("fragment")]
float4 fsCompare(float4 position : SV_Position) : SV_Target {
    Probe p = probes[uint(position.x)];
    float lit = p.coord.z < 0.0 ? flat.SampleCmpLevelZero(compareSampler, p.coord.xy, p.depths.x)
                                : cascades.SampleCmpLevelZero(compareSampler, p.coord.xyz, p.depths.x);
    return float4(lit, 0.0, 0.0, 1.0);
}
