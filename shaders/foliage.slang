// Which of a landscape's plants a view sees (D-368), at which level of detail, and the draws for them: counted first, so that the lists lie one after the other
// and there's never room for more than there are.

struct Plant { // as in foliage.slangh
    float3 at;
    float size;
    float turn;
    float slopeX, slopeZ;
    uint kind;
};
static const uint kKinds = 4, kLevels = 4, kSteps = 5, kLists = 20; // the last step: a picture of it (D-466)
struct Cull {
    float4x4 ground;
    float4 planes[6];
    float4 eye;           // w = 1: a flat view
    float4 detail;        // x = how much a plant may be off, in units, one unit away; y = the ground's scale; z = the furthest any is drawn; w = 1: only what casts shadows
    float4 errors[4];     // of each kind: how far its simpler levels are off
    float4 kinds[4];      // x = how far away it's drawn, y = how high it is, z = how wide, w = how much it bends
    float4 pushers[16];   // what walks through: xyz, w = its radius
    uint count, first, base, draws; // plants; and where this view's lists, and its draws' templates, start; how many of those
    uint pushing, lists, args, slot;
    uint4 casts;          // of each kind
    float4 cards;         // from how far away on a picture will do, one unit large. 0: never
};
struct Template { uint list, indexCount, firstIndex, pad; };
struct Draw {
    uint indexCount;
    uint instanceCount;
    uint firstIndex;
    int vertexOffset;
    uint firstInstance;
};

[[vk::binding(0, 0)]] ConstantBuffer<Cull> cull;
[[vk::binding(1, 0)]] StructuredBuffer<Plant> plants;
[[vk::binding(2, 0)]] StructuredBuffer<Template> templates;
[[vk::binding(3, 0)]] RWStructuredBuffer<uint2> seen;   // a plant's number and how grown it is; how it's pushed
[[vk::binding(4, 0)]] RWStructuredBuffer<uint> counts;  // for each list: how many, where it starts, how many are written
[[vk::binding(5, 0)]] RWStructuredBuffer<Draw> draws;
[[vk::binding(6, 0)]] RWStructuredBuffer<uint> drawn;   // for the statistics: plants and triangles

// The list it goes in, or none (kLists); and how much of its size it has, as it fades with distance.
uint listOf(Plant p, out float grown, out float3 base) {
    uint kind = min(p.kind & 0xff, kKinds - 1);
    float4 k = cull.kinds[kind];
    base = mul(cull.ground, float4(p.at, 1.0)).xyz;
    grown = 1.0;
    float reach = min(k.x, cull.detail.z), away = 1.0, scale = p.size * cull.detail.y;
    if (cull.detail.w > 0.5 && cull.casts[kind] == 0) return kLists;
    if (cull.eye.w < 0.5) {
        away = length(base - cull.eye.xyz);
        // They thin out from two thirds of the way, each at a distance of its own, and shrink before they're gone.
        float last = reach * lerp(0.66, 1.0, frac(float(p.kind >> 16) / 65535.0 * 7.31));
        grown = saturate((last - away) / max(reach * 0.12, 1e-3));
        if (grown <= 0.0) return kLists;
    }
    float3 middle = base + float3(0.0, k.y * scale * 0.5, 0.0);
    float around = scale * (k.y * 0.5 + k.z) * 1.2;
    for (int i = 0; i < 6; ++i)
        if (dot(cull.planes[i].xyz, middle) + cull.planes[i].w < -around) return kLists;
    if (cull.cards[kind] > 0.0 && cull.cards[kind] * scale <= away) return kind * kSteps + kLevels;
    float allowed = cull.detail.x * away / max(scale, 1e-5);
    uint level = 0;
    while (level < kLevels - 1 && cull.errors[kind][level] > 0.0 && cull.errors[kind][level] <= allowed) ++level;
    return kind * kSteps + level;
}

float2 pushed(float3 base, float tall, float bends) {
    float2 all = float2(0.0);
    for (uint i = 0; i < cull.pushing; ++i) {
        float4 w = cull.pushers[i];
        float2 d = base.xz - w.xz;
        float reach = w.w * 1.25 + min(tall * 0.3, 0.5), away = length(d);
        if (away >= reach || w.y - w.w > base.y + tall || w.y + w.w * 4.0 < base.y) continue; // above it, or far below
        float part = 1.0 - away / reach;
        all += (away > 1e-4 ? d / away : float2(1.0, 0.0)) * smoothstep(0.0, 0.6, part);
    }
    return all * (bends * min(1.0, 1.0 / max(length(all), 1e-4)) * 0.9);
}

[shader("compute")]
[numthreads(1, 1, 1)]
void csClear() {
    for (uint i = 0; i < kLists * 3; ++i) counts[cull.lists + i] = 0;
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csCount(uint3 id : SV_DispatchThreadID) {
    if (id.x >= cull.count) return;
    float grown;
    float3 base;
    uint list = listOf(plants[id.x], grown, base);
    if (list < kLists) InterlockedAdd(counts[cull.lists + list], 1);
}

[shader("compute")]
[numthreads(1, 1, 1)]
void csLayout() {
    uint sum = 0;
    for (uint i = 0; i < kLists; ++i) {
        counts[cull.lists + kLists + i] = sum;
        sum += counts[cull.lists + i];
    }
    uint triangles = 0;
    for (uint d = 0; d < cull.draws; ++d) {
        Template t = templates[cull.base + d];
        Draw o;
        o.indexCount = t.indexCount;
        o.instanceCount = counts[cull.lists + t.list];
        o.firstIndex = t.firstIndex;
        o.vertexOffset = 0;
        o.firstInstance = cull.first + counts[cull.lists + kLists + t.list];
        draws[cull.args + d] = o;
        triangles += o.instanceCount * (t.indexCount / 3);
    }
    if (cull.detail.w < 0.5) {
        drawn[cull.slot * 2] = sum;
        drawn[cull.slot * 2 + 1] = triangles;
    }
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csWrite(uint3 id : SV_DispatchThreadID) {
    if (id.x >= cull.count) return;
    float grown;
    float3 base;
    Plant p = plants[id.x];
    uint list = listOf(p, grown, base);
    if (list >= kLists) return;
    uint n;
    InterlockedAdd(counts[cull.lists + kLists * 2 + list], 1, n);
    float4 k = cull.kinds[min(p.kind & 0xff, kKinds - 1)];
    float2 push = pushed(base, k.y * p.size * cull.detail.y, k.w);
    seen[cull.first + counts[cull.lists + kLists + list] + n] = uint2(id.x | uint(grown * 4095.0 + 0.5) << 20, f32tof16(push.x) | f32tof16(push.y) << 16);
}
