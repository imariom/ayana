// The furthest depth in larger and larger squares of a picture (TODO 3.12), for asking whether all of a box is behind what's there. Reverse-Z:
// the furthest is the smallest.

[[vk::binding(0, 0)]] Texture2D<float> depths; // what the first level is made from: as large as the view
[[vk::binding(1, 0)]] [format("r32f")] RWTexture2D<float> above;
[[vk::binding(2, 0)]] [format("r32f")] RWTexture2D<float> level;

[shader("compute")]
[numthreads(8, 8, 1)]
void csFirst(uint3 id : SV_DispatchThreadID) {
    uint2 size, from;
    level.GetDimensions(size.x, size.y);
    depths.GetDimensions(from.x, from.y);
    if (any(id.xy >= size)) return;
    // Every pixel that this one, whose sides are powers of two, touches: up to 5 by 5.
    uint2 low = id.xy * from / size, high = ((id.xy + 1) * from + size - 1) / size;
    float furthest = 1.0;
    for (uint y = low.y; y < high.y; ++y)
        for (uint x = low.x; x < high.x; ++x) furthest = min(furthest, depths.Load(int3(int2(x, y), 0)));
    level[id.xy] = furthest;
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csNext(uint3 id : SV_DispatchThreadID) {
    uint2 size, from;
    level.GetDimensions(size.x, size.y);
    above.GetDimensions(from.x, from.y);
    if (any(id.xy >= size)) return;
    uint2 a = min(id.xy * 2, from - 1), b = min(id.xy * 2 + 1, from - 1); // sides are powers of two: once one is 1, it stays that
    level[id.xy] = min(min(above[a], above[uint2(b.x, a.y)]), min(above[uint2(a.x, b.y)], above[b]));
}
