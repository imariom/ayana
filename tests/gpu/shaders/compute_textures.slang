// For test_compute_gpu.cpp: a level of a texture from the one above.

[[vk::binding(0, 0)]] [format("r32f")] RWTexture2D<float> above;
[[vk::binding(1, 0)]] [format("r32f")] RWTexture2D<float> level;

[shader("compute")]
[numthreads(4, 4, 1)]
void csPlace(uint3 id : SV_DispatchThreadID) {
    uint2 size;
    level.GetDimensions(size.x, size.y);
    if (all(id.xy < size)) level[id.xy] = float(id.y * 100 + id.x);
}

[shader("compute")]
[numthreads(4, 4, 1)]
void csLargest(uint3 id : SV_DispatchThreadID) {
    uint2 size, from;
    level.GetDimensions(size.x, size.y);
    above.GetDimensions(from.x, from.y);
    if (any(id.xy >= size)) return;
    float most = 0.0;
    for (uint y = 0; y < 2; ++y)
        for (uint x = 0; x < 2; ++x) most = max(most, above[min(id.xy * 2 + uint2(x, y), from - 1)]);
    level[id.xy] = most;
}
