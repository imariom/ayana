// Smooth, steady edges from several pictures (TODO 3.4): each is taken a part of a pixel to the side of the last, and they're added up where they show the same.

import common;
#include "temporal.slangh"

[[vk::binding(0, 0)]] ConstantBuffer<FrameData> frame;
[[vk::binding(1, 0)]] Texture2D<float4> now;
[[vk::binding(2, 0)]] Texture2D<float4> history;
[[vk::binding(3, 0)]] Texture2D<float2> motions;
[[vk::binding(4, 0)]] Texture2D<float> depths;
[[vk::binding(5, 0)]] SamplerState linearSampler;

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
    uint2 full;
    now.GetDimensions(full.x, full.y);
    int2 size = int2(full), at = int2(i.position.xy), nearest = at;
    float solid = now.Load(int3(at, 0)).a; // 0 in the sky, which the sun's shafts go by
    float closest = -1.0;
    float3 mean = 0.0, square = 0.0, current = 0.0;
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x) {
            int2 p = clamp(at + int2(x, y), 0, size - 1);
            float3 c = pack(now.Load(int3(p, 0)).rgb);
            mean += c;
            square += c * c;
            if (x == 0 && y == 0) current = c;
            float depth = depths.Load(int3(p, 0));
            if (depth > closest) { // an edge moves with what's in front
                closest = depth;
                nearest = p;
            }
        }
    if (frame.post.z < 0.5) return float4(unpack(current), solid); // there's no last picture
    float2 moved = movedAt(frame.invViewProj, frame.steady, frame.before, motions, i.uv, closest, nearest);
    float2 then = i.uv - moved;
    if (any(then < 0.0) || any(then > 1.0)) return float4(unpack(current), solid); // it wasn't in the picture
    mean /= 9.0;
    float3 spread = sqrt(max(square / 9.0 - mean * mean, 0.0)) * 1.25 + 0.002;
    // Only what could be here now, going by the pixels around: that's what keeps moving things from leaving a trail.
    float3 past = pack(historyAt(history, linearSampler, then, float2(size))), off = past - mean;
    float3 parts = abs(off / spread);
    float most = max(parts.x, max(parts.y, parts.z));
    if (most > 1.0) past = mean + off / most;
    float speed = length(moved * float2(size));
    return float4(unpack(lerp(past, current, clamp(0.08 + speed * 0.01, 0.08, 0.2))), solid);
}

[shader("fragment")]
float4 fsCopy(VSOut i) : SV_Target { return now.Load(int3(int2(i.position.xy), 0)); }
