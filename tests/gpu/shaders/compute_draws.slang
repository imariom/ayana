// For test_compute_gpu.cpp: draws that a compute shader writes.

struct Draw {
    uint indexCount;
    uint instanceCount;
    uint firstIndex;
    int vertexOffset;
    uint firstInstance;
};
[[vk::binding(0, 0)]] RWStructuredBuffer<Draw> draws;

// Four draws of two cells each; the second has none, as if it was hidden.
[shader("compute")]
[numthreads(4, 1, 1)]
void csDraws(uint3 id : SV_DispatchThreadID) {
    Draw d;
    d.indexCount = 6;
    d.instanceCount = id.x == 1 ? 0 : 2;
    d.firstIndex = id.x == 3 ? 6 : 0; // the same cell, half as high
    d.vertexOffset = 0;
    d.firstInstance = id.x * 2;
    draws[id.x] = d;
}

struct VSOut {
    float4 position : SV_Position;
    float3 color : COLOR;
};

// Cell number `instance` of 8 next to each other.
[shader("vertex")]
VSOut vsCell(uint corner : SV_VertexID, uint instance : SV_VulkanInstanceID) {
    VSOut o;
    float2 at = float2(float(corner & 1), float(corner >> 1) * 0.5);
    o.position = float4((float(instance) + at.x) / 4.0 - 1.0, at.y * 2.0 - 1.0, 0.0, 1.0);
    o.color = float3(float(instance) * 30.0 / 255.0, 1.0, 0.0);
    return o;
}

[shader("fragment")]
float4 fsCell(VSOut i) : SV_Target { return float4(i.color, 1.0); }
