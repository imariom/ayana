// How open each pixel's place is to the light from around (TODO 3.4): less in corners and where things touch. At half the size, then smoothed out to all of it.
// Everything is seen from the camera: x to the right, y up, z ahead.

import common;

[[vk::binding(0, 0)]] ConstantBuffer<FrameData> frame;
[[vk::binding(1, 0)]] Texture2D<float> depths;
[[vk::binding(2, 0)]] Texture2D<float> rough; // what csRough made, for csSmooth: read-only, which GPUs can cache
[[vk::binding(3, 0)]] [format("r32f")] RWTexture2D<float> result; // csRough's: half the size

// How open and how far away in one number: 16 bits of distance, as steps of a logarithm, and 8 of the other, which a float holds exactly.
float pack(float open, float z) { return floor(saturate((log2(max(z, 1e-4)) + 14.0) / 32.0) * 65535.0) * 256.0 + round(saturate(open) * 255.0); }
float2 unpack(float v) {
    float far = floor(v / 256.0);
    return float2((v - far * 256.0) / 255.0, exp2((far + 0.5) / 65535.0 * 32.0 - 14.0));
}

float ahead(float depth) { // how far
    float a = frame.proj[2][2], b = frame.proj[2][3];
    return frame.cameraPos.w > 0.5 ? (b - depth) / a : b / (depth + a);
}
// What turns a pixel into a place: how far from the middle of the view it is, one unit ahead (in a flat view, anywhere).
struct Lens {
    float2 scale, middle;
};
Lens lensFor(float2 size) {
    Lens l;
    l.scale = float2(2.0, -2.0) / size / float2(frame.proj[0][0], frame.proj[1][1]);
    l.middle = (size - 1.0) * 0.5;
    return l;
}
float3 placeAt(int2 pixel, float depth, Lens lens) {
    float z = ahead(depth);
    float2 xy = (float2(pixel) - lens.middle) * lens.scale;
    return float3(frame.cameraPos.w > 0.5 ? xy : xy * z, z);
}
float3 placeAt(int2 pixel, Lens lens) { return placeAt(pixel, depths.Load(int3(pixel, 0)), lens); }

// The surface's normal, from the two neighbors that are nearer in depth: the others may be something else.
float3 normalAt(int2 at, float3 p, int2 last, Lens lens) {
    float3 r = placeAt(min(at + int2(1, 0), last), lens) - p, l = p - placeAt(max(at - int2(1, 0), 0), lens);
    float3 d = placeAt(min(at + int2(0, 1), last), lens) - p, u = p - placeAt(max(at - int2(0, 1), 0), lens);
    if (at.x == last.x) r = l;
    if (at.x == 0) l = r;
    if (at.y == last.y) d = u;
    if (at.y == 0) u = d;
    float3 n = normalize(cross(abs(r.z) < abs(l.z) ? r : l, abs(d.z) < abs(u.z) ? d : u));
    return dot(n, frame.cameraPos.w > 0.5 ? float3(0.0, 0.0, 1.0) : p) > 0.0 ? -n : n;
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csRough(uint3 id : SV_DispatchThreadID) {
    uint2 small, full;
    result.GetDimensions(small.x, small.y);
    if (any(id.xy >= small)) return;
    depths.GetDimensions(full.x, full.y);
    int2 last = int2(full) - 1, at = min(int2(id.xy) * 2, last);
    float depth = depths.Load(int3(at, 0));
    if (depth <= 0.0) { // the sky
        result[id.xy] = pack(1.0, 1e9);
        return;
    }
    result[id.xy] = pack(1.0, ahead(depth));
    Lens lens = lensFor(float2(full));
    float3 p = placeAt(at, depth, lens), n = normalAt(at, p, last, lens);
    float radius = frame.post.y;
    // How many pixels the radius is there.
    float pixels = radius * frame.proj[1][1] * 0.5 * float(full.y) / (frame.cameraPos.w > 0.5 ? 1.0 : max(p.z, 1e-3));
    if (pixels < 1.0) return;
    pixels = min(pixels, float(full.y) * 0.25);
    static const int kSamples = 12;
    float turn = float((id.x & 3) * 4 + (id.y & 3)) * (2.0 * PI / 16.0) * 5.0, sum = 0.0; // another way round for each of 4 x 4 neighbors
    float first = (float((id.x * 7 + id.y * 5) & 15) + 0.5) / 16.0, level = 0.01 * radius + 0.001 * p.z;
    float2 way, step;
    sincos(turn + first / float(kSamples) * 6.0 * PI, way.y, way.x);
    sincos(6.0 * PI / float(kSamples), step.y, step.x); // three times round
    for (int i = 0; i < kSamples; ++i) {
        float part = (float(i) + first) / float(kSamples);
        int2 there = at + int2(round(way * (part * pixels + 1.0)));
        way = float2(way.x * step.x - way.y * step.y, way.x * step.y + way.y * step.x);
        if (any(there < 0) || any(there > last)) continue;
        float3 v = placeAt(there, lens) - p;
        float length2 = dot(v, v);
        // What's on the same plane isn't in the way.
        sum += max(dot(v, n) - level, 0.0) * rsqrt(length2 + 1e-6) * saturate(1.0 - length2 / (radius * radius));
    }
    result[id.xy] = pack(1.0 - sum * 4.0 / float(kSamples), p.z);
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csSmooth(uint3 id : SV_DispatchThreadID) {
    uint2 full, small;
    result.GetDimensions(full.x, full.y);
    if (any(id.xy >= full)) return;
    rough.GetDimensions(small.x, small.y);
    int2 last = int2(full) - 1, at = int2(id.xy);
    result[id.xy] = 1.0;
    float depth = depths.Load(int3(at, 0));
    if (depth <= 0.0) return;
    Lens lens = lensFor(float2(full));
    float3 p = placeAt(at, depth, lens), n = normalAt(at, p, last, lens);
    float sharp = 4.0 / (0.02 * max(p.z, 1e-3) + 0.05 * frame.post.y), sum = 1e-4, weights = 1e-4;
    int2 corner = (at - 3) >> 1; // the 4 x 4 around it, which turn all the ways there are
    for (int y = 0; y < 4; ++y)
        for (int x = 0; x < 4; ++x) {
            int2 c = corner + int2(x, y);
            if (any(c < 0) || any(c >= int2(small))) continue;
            float2 there = unpack(rough.Load(int3(c, 0)));
            float2 xy = (float2(c * 2) - lens.middle) * lens.scale;
            float3 q = float3(frame.cameraPos.w > 0.5 ? xy : xy * there.y, there.y);
            float w = max(1.0 - abs(dot(q - p, n)) * sharp, 0.0); // of the same surface
            sum += there.x * w;
            weights += w;
        }
    result[id.xy] = pow(saturate(sum / weights), frame.post.x);
}
