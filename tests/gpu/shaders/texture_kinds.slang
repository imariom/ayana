// For test_textures_gpu.cpp: reads chosen points of each kind of texture, one result per pixel.

struct Probe {
    float4 coord; // 2D: uv; array: uv, layer; cube: direction
    uint kind;    // 0: 2D, 1: array, 2: cube
    float level;
    uint2 pad;
};

[[vk::binding(0, 0)]] StructuredBuffer<Probe> probes;
[[vk::binding(1, 0)]] Texture2D flat;
[[vk::binding(2, 0)]] Texture2DArray layers;
[[vk::binding(3, 0)]] TextureCube cube;
[[vk::binding(4, 0)]] SamplerState pointSampler;

struct VSOut {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

[shader("vertex")]
VSOut vsMain(uint vid : SV_VertexID) {
    VSOut o;
    o.uv = float2(float((vid << 1) & 2), float(vid & 2));
    o.position = float4(o.uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    return o;
}

[shader("fragment")]
float4 fsProbe(VSOut i) : SV_Target {
    Probe p = probes[uint(i.position.x)];
    if (p.kind == 0) return flat.SampleLevel(pointSampler, p.coord.xy, p.level);
    if (p.kind == 1) return layers.SampleLevel(pointSampler, p.coord.xyz, p.level);
    return cube.SampleLevel(pointSampler, p.coord.xyz, p.level);
}

// The 2D texture over the whole target: the GPU picks the mip level.
[shader("fragment")]
float4 fsFill(VSOut i) : SV_Target { return flat.Sample(pointSampler, i.uv); }

// Each pixel's place in red and green.
[shader("fragment")]
float4 fsPlace(VSOut i) : SV_Target { return float4(floor(i.position.xy) * 20.0 / 255.0, 0.0, 0.0); }
