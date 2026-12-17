// How bright the picture is, and the exposure that it settles at (TODO 3.4): an eye getting used to the light.

struct Meter {
    float range; // the most it changes the exposure, in stops
    float part;  // how much of the way it goes this frame: 1 at once
    float2 pad;
};

[[vk::binding(0, 0)]] ConstantBuffer<Meter> meter;
[[vk::binding(1, 0)]] RWStructuredBuffer<float> adapted; // in stops
[[vk::binding(2, 0)]] Texture2D<float4> hdrColor;

static const uint kSide = 16, kEach = 4; // 64 x 64 places
groupshared float sums[kSide * kSide];
groupshared float weights[kSide * kSide];

[shader("compute")]
[numthreads(16, 16, 1)]
void csMeter(uint3 id : SV_DispatchThreadID, uint index : SV_GroupIndex) {
    uint2 size;
    hdrColor.GetDimensions(size.x, size.y);
    float sum = 0.0, weight = 0.0;
    for (uint y = 0; y < kEach; ++y)
        for (uint x = 0; x < kEach; ++x) {
            float2 at = (float2(id.xy * kEach + uint2(x, y)) + 0.5) / float(kSide * kEach);
            float3 c = hdrColor.Load(int3(int2(at * float2(size)), 0)).rgb;
            float bright = clamp(dot(c, float3(0.2126, 0.7152, 0.0722)), 1e-4, 1e4);
            float2 off = at * 2.0 - 1.0;
            float w = 1.0 - 0.6 * saturate(dot(off, off) * 0.5); // the middle counts more
            sum += log2(bright) * w;
            weight += w;
        }
    sums[index] = sum;
    weights[index] = weight;
    GroupMemoryBarrierWithGroupSync();
    if (index != 0) return;
    sum = 0.0;
    weight = 0.0;
    for (uint i = 0; i < kSide * kSide; ++i) {
        sum += sums[i];
        weight += weights[i];
    }
    float wanted = clamp(log2(0.18) - sum / weight, -meter.range, meter.range); // to middle gray
    adapted[0] = meter.part >= 1.0 ? wanted : lerp(adapted[0], wanted, meter.part);
}
