// The fastest motion near each part of the picture, for motion_blur.slang (TODO 9.5, D-450): first of each tile, then of each tile and the ones
// around it, so that a pixel beside something fast knows that it passes.

import common;
#include "temporal.slangh"

[[vk::binding(0, 0)]] ConstantBuffer<FrameData> frame;
[[vk::binding(1, 0)]] Texture2D<float2> motions; // csAround: csTiles' result
[[vk::binding(2, 0)]] Texture2D<float> depths;
[[vk::binding(3, 0)]] [format("rg32f")] RWTexture2D<float2> result; // half of the trail that each leaves, in pixels of the full picture

[shader("compute")]
[numthreads(8, 8, 1)]
void csTiles(uint3 id : SV_DispatchThreadID) {
    uint2 tiles, size;
    result.GetDimensions(tiles.x, tiles.y);
    if (any(id.xy >= tiles)) return;
    motions.GetDimensions(size.x, size.y); // may be smaller than the picture (D-363)
    const float2 full = frame.blur.zw;
    const int2 from = int2(float2(id.xy) * frame.blur.y / full * float2(size)), to = min(int2(ceil(float2(id.xy + 1) * frame.blur.y / full * float2(size))), int2(size));
    const int stride = to.x - from.x > 12 ? to.x - from.x > 60 ? 4 : 2 : 1; // some of them are enough: every other row's begin one to the side
    float2 fastest = 0.0;
    float most = 0.0;
    for (int y = from.y; y < to.y; y += stride)
        for (int x = from.x + (y / stride & 1) * (stride / 2); x < to.x; x += stride) {
            const float2 trail = trailAt(frame.invViewProj, frame.steady, frame.before, motions, (float2(x, y) + 0.5) / float2(size), depths.Load(int3(x, y, 0)), int2(x, y), frame.blur);
            const float length2 = dot(trail, trail);
            if (length2 > most) {
                most = length2;
                fastest = trail;
            }
        }
    result[id.xy] = fastest;
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csAround(uint3 id : SV_DispatchThreadID) {
    uint2 tiles;
    result.GetDimensions(tiles.x, tiles.y);
    if (any(id.xy >= tiles)) return;
    float2 fastest = 0.0;
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x) {
            const float2 trail = motions.Load(int3(clamp(int2(id.xy) + int2(x, y), 0, int2(tiles) - 1), 0));
            if (dot(trail, trail) > dot(fastest, fastest)) fastest = trail;
        }
    result[id.xy] = fastest;
}
