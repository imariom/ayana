// Works out the light in the fog (D-359; mist.slang): csLight how much each box of the view sends towards the camera, from the sun and the
// lamps with their shadows, mixed with the frames before; csGather adds that up from the camera on.

import common;
import mist;

[[vk::binding(0, 0)]] ConstantBuffer<FrameData> frame;
[[vk::binding(1, 0)]] Texture2DArray sunShadows;
[[vk::binding(2, 0)]] SamplerComparisonState shadowSampler;
struct LocalLight { // as in mesh_pbr.slang
    float4 position, color, direction, shadow, more;
};
[[vk::binding(3, 0)]] StructuredBuffer<LocalLight> lights;
[[vk::binding(4, 0)]] StructuredBuffer<uint> lightCells;
[[vk::binding(5, 0)]] Texture2DArray localShadows;
[[vk::binding(6, 0)]] StructuredBuffer<float4x4> shadowViews;
[[vk::binding(7, 0)]] Texture2D before; // csLight: the last frame's; csGather: this one's
[[vk::binding(8, 0)]] SamplerState smooth;
[[vk::binding(9, 0)]] [format("rgba16f")] RWTexture2D<float4> result;
static const uint3 kLightCells = uint3(16, 9, 24);

// Where the view's ray through a place in the picture begins, and its way: as long as it takes to get one unit further ahead.
void rayAt(float2 uv, out float3 from, out float3 way) {
    const float3 ahead = -frame.view[2].xyz;
    const float4 h = mul(frame.invViewProj, float4(uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.5, 1.0));
    const float3 there = h.xyz / h.w - frame.cameraPos.xyz;
    if (frame.cameraPos.w > 0.5) { // flat: side by side
        from = frame.cameraPos.xyz + there - ahead * dot(there, ahead);
        way = ahead;
    } else {
        from = frame.cameraPos.xyz;
        way = there / max(dot(there, ahead), 1e-6);
    }
}

float hash(float3 p) {
    p = frac(p * 0.1031);
    p += dot(p, p.zyx + 31.32);
    return frac((p.x + p.y) * p.z);
}
float noise(float3 p) {
    const float3 c = floor(p);
    float3 f = frac(p);
    f = f * f * (3.0 - 2.0 * f);
    const float2 e = float2(0.0, 1.0);
    return lerp(lerp(lerp(hash(c), hash(c + e.yxx), f.x), lerp(hash(c + e.xyx), hash(c + e.yyx), f.x), f.y),
                lerp(lerp(hash(c + e.xxy), hash(c + e.yxy), f.x), lerp(hash(c + e.xyy), hash(c + e.yyy), f.x), f.y), f.z);
}

float thickness(float3 p) {
    if (distance(p, frame.cameraPos.xyz) < frame.fog.x) return 0.0;
    float d = frame.fogColor.w * exp(-clamp((p.y - frame.fog.y) * frame.fog.z, -10.0, 30.0));
    if (frame.mist.w > 0.0) {
        const float3 at = p * frame.mistMore.x - frame.mistMore.yzw;
        const float n = noise(at) * 0.65 + noise(at * 2.7 + 9.1) * 0.35;
        d *= lerp(1.0, smoothstep(0.3, 0.7, n) * 2.0, frame.mist.w); // as much of it in all
    }
    return d;
}

// How much of a light goes on towards the eye: more when it comes from ahead (Henyey and Greenstein's, 0.3).
float onwards(float cosine) {
    const float g = 0.3;
    return (1.0 - g * g) / (4.0 * PI * pow(1.0 + g * g - 2.0 * g * cosine, 1.5));
}

float sunAt(float3 p) {
    const uint count = uint(frame.shadow.x);
    const float away = dot(p - frame.cameraPos.xyz, -frame.view[2].xyz), fade = saturate((frame.shadow.z - away) / (frame.shadow.z * 0.1));
    if (count == 0 || fade <= 0.0) return 1.0;
    for (uint i = 0; i < count; ++i) {
        const float3 place = mul(frame.cascades[i], float4(p, 1.0)).xyz;
        if (any(abs(place.xy * 2.0 - 1.0) > 0.98) || place.z <= 0.0) continue;
        return lerp(1.0, sunShadows.SampleCmpLevelZero(shadowSampler, float3(place.xy, float(i)), place.z), frame.shadow.y * fade);
    }
    return 1.0;
}

float lampAt(LocalLight light, float3 p, float3 L) {
    if (light.shadow.y <= 0.0) return 1.0;
    uint map = uint(light.shadow.x);
    if (light.shadow.z > 0.5) {
        const float3 a = abs(L);
        if (a.x >= a.y && a.x >= a.z) map += L.x < 0.0 ? 0 : 1;
        else if (a.y >= a.z) map += L.y < 0.0 ? 2 : 3;
        else map += L.z < 0.0 ? 4 : 5;
    }
    const float4 h = mul(shadowViews[frame.lights.w + map], float4(p, 1.0));
    if (h.w <= 0.0) return 1.0;
    const float3 place = h.xyz / h.w;
    if (place.z <= 0.0) return 1.0;
    return lerp(1.0, localShadows.SampleCmpLevelZero(shadowSampler, float3(place.xy, float(map)), place.z), light.shadow.y);
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csLight(uint3 id : SV_DispatchThreadID) {
    const int2 tile = int2(id.xy) / kMistBoxes.xy, box = int2(id.xy) - tile * kMistBoxes.xy;
    const int layer = tile.y * kMistAcross + tile.x;
    // Somewhere else in the box each time and in each box, so the frames together fill it.
    const float3 jitter = frac(frame.mistNow.xyz + float3(hash(float3(float2(box), 1.0)), hash(float3(float2(box), 17.0)), hash(float3(float2(box), float(layer) + 33.0))));
    const float range = frame.mist.y;
    const float2 uv = (float2(box) + jitter.xy) / float2(kMistBoxes.xy);
    const float depth = mistDepth((float(layer) + jitter.z) / float(kMistBoxes.z), range);
    float3 from, way;
    rayAt(uv, from, way);
    const float3 p = from + way * depth, V = -normalize(way);

    const float thick = thickness(p);
    float3 light = float3(0.0);
    if (thick > 0.0) {
        if (frame.lightDir.w > 0.0) light += frame.lightColor.rgb * (frame.lightDir.w * frame.mistNow.w * onwards(dot(normalize(frame.lightDir.xyz), V)) * sunAt(p));
        if (frame.lights.z > 0) {
            const uint slice = depth > frame.lightSlices.x ? min(1 + uint(log(depth / frame.lightSlices.x) * frame.lightSlices.y), kLightCells.z - 1) : 0;
            const uint2 part = min(uint2(uv * float2(kLightCells.xy)), kLightCells.xy - 1);
            const uint cell = lightCells[frame.lights.y + (slice * kLightCells.y + part.y) * kLightCells.x + part.x];
            for (uint i = 0; i < (cell & 255); ++i) {
                const LocalLight lamp = lights[frame.lights.x + lightCells[frame.lights.y + (cell >> 8) + i]];
                const float3 to = lamp.position.xyz - p;
                const float square = dot(to, to), reach = lamp.position.w, share = square / (reach * reach), window = saturate(1.0 - share * share);
                const float3 L = to / sqrt(max(square, 1e-8));
                float strength = window * window / max(square, 0.04) * lamp.more.x;
                if (lamp.color.w > -1.5) {
                    const float cone = saturate((dot(-L, lamp.direction.xyz) - lamp.color.w) * lamp.direction.w);
                    strength *= cone * cone;
                }
                if (strength > 0.0) light += lamp.color.rgb * (strength * onwards(dot(-L, V)) * lampAt(lamp, p, L));
            }
        }
        light = light * frame.mist.x + frame.fogColor.rgb;
    }
    float4 now = float4(min(light * thick, 1000.0), thick);

    // Where the middle of this box was in the last frame.
    if (frame.mist.z < 1.0) {
        rayAt((float2(box) + 0.5) / float2(kMistBoxes.xy), from, way);
        const float3 middle = from + way * mistDepth((float(layer) + 0.5) / float(kMistBoxes.z), range);
        const float4 h = mul(frame.mistView, float4(middle, 1.0));
        const float2 was = h.xy / max(h.w, 1e-6) * float2(0.5, -0.5) + 0.5;
        const float at = mistLayer(dot(frame.mistAhead.xyz, middle) + frame.mistAhead.w, range) * float(kMistBoxes.z) - 0.5;
        if (h.w > 0.0 && all(was >= 0.0) && all(was <= 1.0) && at >= -0.5 && at <= float(kMistBoxes.z) - 0.4) {
            const int first = clamp(int(floor(at)), 0, kMistBoxes.z - 2);
            const float4 old = lerp(inMistLayer(before, smooth, was, first), inMistLayer(before, smooth, was, first + 1), saturate(at - float(first)));
            now = lerp(old, now, frame.mist.z);
        }
    }
    result[id.xy] = now;
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csGather(uint3 id : SV_DispatchThreadID) {
    if (any(int2(id.xy) >= kMistBoxes.xy)) return;
    float3 from, way;
    rayAt((float2(id.xy) + 0.5) / float2(kMistBoxes.xy), from, way);
    const float longer = length(way);
    float3 light = float3(0.0);
    float through = 1.0, start = 0.0;
    for (int layer = 0; layer < kMistBoxes.z; ++layer) {
        const int2 at = int2(id.xy) + int2(layer % kMistAcross, layer / kMistAcross) * kMistBoxes.xy;
        const float4 here = before.Load(int3(at, 0));
        const float end = mistDepth(float(layer + 1) / float(kMistBoxes.z), frame.mist.y);
        const float part = exp(-here.a * (end - start) * longer);
        light += here.rgb * (through * (here.a > 1e-6 ? (1.0 - part) / here.a : 0.0)); // what the box's own front hides of its back, too
        through *= part;
        start = end;
        result[at] = float4(light, through);
    }
}
