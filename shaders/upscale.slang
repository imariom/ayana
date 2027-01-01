// A full picture from smaller ones (TODO 5.12, D-363): each is drawn a part of a pixel to the side of the last, so over some frames there's a sample near the
// middle of every pixel of the full one. After the idea of AMD's FSR 2: how much each pixel has gathered is kept beside it. Then it's sharpened, as its RCAS does.

import common;
#include "temporal.slangh"

[[vk::binding(0, 0)]] ConstantBuffer<FrameData> frame; // turn.zw: how far to the side this picture is, in its pixels; focus.w: how much to sharpen
[[vk::binding(1, 0)]] Texture2D<float4> now;           // the small picture
[[vk::binding(2, 0)]] Texture2D<float4> history;       // the last full one
[[vk::binding(3, 0)]] Texture2D<float2> motions;       // small
[[vk::binding(4, 0)]] Texture2D<float> depths;         // small
[[vk::binding(5, 0)]] SamplerState linearSampler;
[[vk::binding(6, 0)]] Texture2D<float2> agesBefore;    // how many samples' worth each pixel of `history` has gathered, and for how many frames on end it hasn't fitted (100: what it showed was moving)
[[vk::binding(7, 0)]] [format("rgba16f")] RWTexture2D<float4> result;
[[vk::binding(8, 0)]] [format("rg32f")] RWTexture2D<float2> ages;

[shader("compute")]
[numthreads(8, 8, 1)]
void csMain(uint2 id : SV_DispatchThreadID) {
    uint2 full, small;
    result.GetDimensions(full.x, full.y);
    now.GetDimensions(small.x, small.y);
    if (any(id >= full)) return;
    const float2 uv = (float2(id) + 0.5) / float2(full), up = float2(full) / float2(small);
    const float2 at = uv * float2(small) + frame.turn.zw; // where this pixel's middle is in the small picture, which was drawn to the side
    const int2 middle = int2(floor(at)), last = int2(small) - 1;
    int2 nearest = clamp(middle, 0, last);
    float closest = -1.0;
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x) {
            const int2 p = clamp(middle + int2(x, y), 0, last);
            const float depth = depths.Load(int3(p, 0));
            if (depth > closest) { // an edge moves with what's in front
                closest = depth;
                nearest = p;
            }
        }
    const float2 moved = movedAt(frame.invViewProj, frame.steady, frame.before, motions, uv, closest, nearest), then = uv - moved;
    const bool known = frame.post.z > 0.5 && all(then >= 0.0) && all(then <= 1.0);
    const float speed = length(moved * float2(full));
    const float2 gathered = known ? agesBefore.Load(int3(min(int2(then * float2(full)), int2(full) - 1), 0)) : float2(0.0);
    float age = gathered.x, doubt = 0.0;
    // A pixel that has gathered little takes from all around it; one that has much, from what's right at its middle.
    const float narrow = lerp(2.3, 2.3 * up.x * up.y, saturate((age - 1.0) / 3.0));
    const float2 off0 = float2(middle) + 0.5 - at;
    const float best = exp(-2.3 * up.x * up.y * dot(off0, off0)); // how near the nearest one is
    float4 current = 0.0;
    float3 mean = 0.0, square = 0.0;
    float total = 0.0;
    for (int j = -1; j <= 1; ++j)
        for (int i = -1; i <= 1; ++i) {
            const float4 c = now.Load(int3(clamp(middle + int2(i, j), 0, last), 0));
            const float4 color = float4(pack(c.rgb), c.a);
            const float2 d = off0 + float2(i, j);
            const float w = exp(-narrow * dot(d, d)) + 1e-6;
            current += color * w;
            total += w;
            mean += color.rgb;
            square += color.rgb * color.rgb;
        }
    current /= total;
    if (age <= 0.0) {
        result[id] = float4(unpack(current.rgb), current.a);
        ages[id] = float2(max(best, 0.05), 0.0);
        return;
    }
    mean /= 9.0;
    // Only what could be here now. But what's thinner than a small pixel is missing from some of the pictures, so where nothing moves, a pixel is
    // believed until it hasn't fitted for some frames on end.
    const float patience = 5.0 * saturate(1.0 - speed * 2.0);
    const float3 spread = sqrt(max(square / 9.0 - mean * mean, 0.0)) * 1.25 + 0.002;
    float3 past = pack(historyAt(history, linearSampler, then, float2(full)));
    const float3 off = past - mean, parts = abs(off / spread);
    const float most = max(parts.x, max(parts.y, parts.z));
    if (most > 1.0) {
        doubt = gathered.y + 1.0;
        if (doubt > patience) {
            past = mean + off / most;
            age = min(age, 1.0); // it showed something else: begin again, nearly
        }
    }
    age = min(age, lerp(4.0, 12.0, saturate(1.0 - speed * 0.1)));
    const float share = best / (age + best);
    result[id] = float4(unpack(lerp(past, current.rgb, share)), lerp(history.SampleLevel(linearSampler, then, 0).a, current.a, share));
    ages[id] = float2(age + best, speed > 0.5 ? 100.0 : doubt); // once what moves here has gone, it isn't believed any longer
}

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

// `now`: the full picture. Each pixel is moved away from those beside it, as far as it can be without going past the brightest and the darkest of them.
float3 squeezed(int2 p, int2 last) {
    const float3 c = max(now.Load(int3(clamp(p, 0, last), 0)).rgb, 0.0);
    return c / (1.0 + max(c.r, max(c.g, c.b)));
}
[shader("fragment")]
float4 fsSharpen(VSOut i) : SV_Target {
    uint2 full;
    now.GetDimensions(full.x, full.y);
    const int2 last = int2(full) - 1, at = int2(i.position.xy);
    const float4 here = now.Load(int3(at, 0));
    const float3 e = squeezed(at, last), b = squeezed(at + int2(0, -1), last), d = squeezed(at + int2(-1, 0), last), f = squeezed(at + int2(1, 0), last), h = squeezed(at + int2(0, 1), last);
    const float3 low = min(min(b, d), min(f, h)), high = max(max(b, d), max(f, h));
    const float3 room = max(-low / max(4.0 * high, 1e-4), (1.0 - high) / min(4.0 * low - 4.0, -1e-4));
    const float lobe = clamp(max(room.r, max(room.g, room.b)), -0.1875, 0.0) * frame.focus.w;
    const float3 c = saturate((lobe * (b + d + f + h) + e) / (4.0 * lobe + 1.0));
    return float4(c / max(1.0 - max(c.r, max(c.g, c.b)), 1e-4), here.a);
}

// The small picture's depth at full size, for what's drawn onto the finished one: the editor's lines and grid. Between four that belong to one surface it's
// in between, which is right for a flat one, or a grid that lies on a floor would come and go in steps; across an edge it's the nearest one's.
[shader("fragment")]
float fsDepth(VSOut i) : SV_Depth {
    uint2 small;
    depths.GetDimensions(small.x, small.y);
    const float2 at = i.uv * float2(small) + frame.turn.zw - 0.5, f = frac(at);
    const int2 p = int2(floor(at)), last = int2(small) - 1;
    const float4 d = float4(depths.Load(int3(clamp(p, 0, last), 0)), depths.Load(int3(clamp(p + int2(1, 0), 0, last), 0)), depths.Load(int3(clamp(p + int2(0, 1), 0, last), 0)),
                            depths.Load(int3(clamp(p + int2(1, 1), 0, last), 0)));
    const float low = min(min(d.x, d.y), min(d.z, d.w)), high = max(max(d.x, d.y), max(d.z, d.w));
    if (high - low < high * 0.1) return lerp(lerp(d.x, d.y, f.x), lerp(d.z, d.w, f.x), f.y) * 0.9998; // a little further away, so rounding doesn't hide what lies right on it
    const float2 upper = f.x < 0.5 ? d.xz : d.yw;
    return f.y < 0.5 ? upper.x : upper.y;
}
