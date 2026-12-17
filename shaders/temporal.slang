// Smooth, steady edges from several pictures (TODO 3.4): each is taken a part of a pixel to the side of the last, and they're added up where they show the same.

import common;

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

// Brightness and two colors: what changes when something else shows, changes there most. Very bright ones count less, or they'd flicker.
float3 pack(float3 c) {
    c = max(c, 0.0);
    c /= 1.0 + max(c.r, max(c.g, c.b));
    return float3(dot(c, float3(0.25, 0.5, 0.25)), dot(c, float3(0.5, 0.0, -0.5)), dot(c, float3(-0.25, 0.5, -0.25)));
}
float3 unpack(float3 c) {
    float3 rgb = max(float3(c.x + c.y - c.z, c.x + c.z, c.x - c.y - c.z), 0.0);
    return rgb / max(1.0 - max(rgb.r, max(rgb.g, rgb.b)), 1e-4);
}

// Catmull-Rom in five reads: bilinear ones would blur a little more each frame.
float3 historyAt(float2 uv, float2 size) {
    float2 at = uv * size, middle = floor(at - 0.5) + 0.5, f = at - middle;
    float2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f)), w1 = 1.0 + f * f * (-2.5 + 1.5 * f), w2 = f * (0.5 + f * (2.0 - 1.5 * f)), w3 = f * f * (-0.5 + 0.5 * f);
    float2 w12 = w1 + w2, t0 = (middle - 1.0) / size, t3 = (middle + 2.0) / size, t12 = (middle + w2 / w12) / size;
    float4 sum = float4(history.SampleLevel(linearSampler, float2(t12.x, t0.y), 0).rgb, 1.0) * (w12.x * w0.y) + float4(history.SampleLevel(linearSampler, float2(t0.x, t12.y), 0).rgb, 1.0) * (w0.x * w12.y) +
                 float4(history.SampleLevel(linearSampler, t12, 0).rgb, 1.0) * (w12.x * w12.y) + float4(history.SampleLevel(linearSampler, float2(t3.x, t12.y), 0).rgb, 1.0) * (w3.x * w12.y) +
                 float4(history.SampleLevel(linearSampler, float2(t12.x, t3.y), 0).rgb, 1.0) * (w12.x * w3.y);
    return max(sum.rgb / sum.a, 0.0);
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
    float2 moved;
    if (closest > 0.0) {
        moved = motions.Load(int3(nearest, 0));
    } else { // the sky: as the camera turned
        float2 ndc = i.uv * float2(2.0, -2.0) + float2(-1.0, 1.0);
        float4 sky = mul(frame.invViewProj, float4(ndc, 0.0, 1.0));
        sky /= sky.w;
        float4 a = mul(frame.steady, sky), b = mul(frame.before, sky);
        moved = b.w > 0.0 ? (a.xy / a.w - b.xy / b.w) * float2(0.5, -0.5) : float2(9.0, 9.0);
    }
    float2 then = i.uv - moved;
    if (any(then < 0.0) || any(then > 1.0)) return float4(unpack(current), solid); // it wasn't in the picture
    mean /= 9.0;
    float3 spread = sqrt(max(square / 9.0 - mean * mean, 0.0)) * 1.25 + 0.002;
    // Only what could be here now, going by the pixels around: that's what keeps moving things from leaving a trail.
    float3 past = pack(historyAt(then, float2(size))), off = past - mean;
    float3 parts = abs(off / spread);
    float most = max(parts.x, max(parts.y, parts.z));
    if (most > 1.0) past = mean + off / most;
    float speed = length(moved * float2(size));
    return float4(unpack(lerp(past, current, clamp(0.08 + speed * 0.01, 0.08, 0.2))), solid);
}

[shader("fragment")]
float4 fsCopy(VSOut i) : SV_Target { return now.Load(int3(int2(i.position.xy), 0)); }
