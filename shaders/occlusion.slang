// Which of a view's meshes are all behind others (TODO 3.12), and the draws of those that aren't.

// ObjectData of common.slang as it lies in memory: the model matrix's four columns, then the rest. Copied as an ObjectData, its matrices arrive transposed
// in SPIR-V (Slang 2026).
struct Object {
    float4 parts[20];
};

struct Cull {
    float4x4 viewProj;
    uint firstObject; // of this view's, in `objects`
    uint firstBox;    // and in `boxes`
    uint firstBatch;  // in `batches`
    uint batches;
    uint count;       // how many objects
    uint slot;        // in `hidden`
    uint2 size;       // of the pyramid's first level
    uint levels;
    uint sums;        // where in `seen` the groups' are
    uint2 pad;
};
struct Box { // around a mesh, in its own space
    float4 low;
    float4 high;
};
struct Batch { // like ones, drawn together
    uint first; // from this view's first object
    uint count;
    uint indexCount;
    uint firstIndex;
};
struct Draw {
    uint indexCount;
    uint instanceCount;
    uint firstIndex;
    int vertexOffset;
    uint firstInstance;
};

[[vk::binding(0, 0)]] ConstantBuffer<Cull> cull;
[[vk::binding(1, 0)]] StructuredBuffer<Object> objects;
[[vk::binding(2, 0)]] StructuredBuffer<Box> boxes;
[[vk::binding(3, 0)]] StructuredBuffer<Batch> batches;
[[vk::binding(4, 0)]] RWStructuredBuffer<Object> visible; // the objects that are drawn, in the order they came in
[[vk::binding(5, 0)]] RWStructuredBuffer<Draw> draws;
[[vk::binding(6, 0)]] RWStructuredBuffer<uint> seen;          // for each object: twice how many of its group of 64 before it are seen, and 1 if it is too. Then how many are, before each group
[[vk::binding(7, 0)]] RWStructuredBuffer<uint> hidden;        // meshes and triangles left out, for the statistics
[[vk::binding(8, 0)]] Texture2D<float> pyramid;

bool behind(Object object, Box box) {
    float2 low = float2(1.0, 1.0), high = float2(-1.0, -1.0);
    float nearest = 0.0;
    for (int i = 0; i < 8; ++i) {
        float3 corner = float3((i & 1) != 0 ? box.high.x : box.low.x, (i & 2) != 0 ? box.high.y : box.low.y, (i & 4) != 0 ? box.high.z : box.low.z);
        float4 world = object.parts[0] * corner.x + object.parts[1] * corner.y + object.parts[2] * corner.z + object.parts[3];
        float4 p = mul(cull.viewProj, world);
        if (p.w <= 1e-4 || p.z >= p.w) return false; // it reaches the camera
        float3 at = p.xyz / p.w;
        low = i == 0 ? at.xy : min(low, at.xy);
        high = i == 0 ? at.xy : max(high, at.xy);
        nearest = max(nearest, at.z);
    }
    // Where that is in the picture, y down, and half a pixel more on each side: edges are only as exact as the picture.
    float2 size = float2(cull.size);
    float2 from = clamp(float2(low.x, -high.y) * 0.5 + 0.5, 0.0, 1.0) * size - 0.5, to = clamp(float2(high.x, -low.y) * 0.5 + 0.5, 0.0, 1.0) * size + 0.5;
    from = clamp(from, 0.0, size - 1.0);
    to = clamp(to, 0.0, size - 1.0);
    // The level where it's at most two pixels wide and high.
    float widest = max(to.x - from.x, to.y - from.y);
    int level = clamp(int(ceil(log2(max(widest, 1.0)))), 0, int(cull.levels) - 1);
    int2 last = max(int2(cull.size >> uint(level)), 1) - 1;
    int2 a = min(int2(from) >> level, last), b = min(int2(to) >> level, last);
    float furthest = min(min(pyramid.Load(int3(a, level)), pyramid.Load(int3(b.x, a.y, level))), min(pyramid.Load(int3(a.x, b.y, level)), pyramid.Load(int3(b, level))));
    return nearest < furthest;
}

groupshared uint shown[64];

[shader("compute")]
[numthreads(64, 1, 1)]
void csTest(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint at : SV_GroupIndex) {
    shown[at] = id.x < cull.count && !behind(objects[cull.firstObject + id.x], boxes[cull.firstBox + id.x]) ? 1 : 0;
    GroupMemoryBarrierWithGroupSync();
    uint before = 0;
    for (uint i = 0; i < at; ++i) before += shown[i];
    seen[id.x] = before * 2 + shown[at];
    if (at == 63) seen[cull.sums + group.x] = before + shown[at];
}

// How many are seen in all the groups before each, and after the last one how many there are.
[shader("compute")]
[numthreads(1, 1, 1)]
void csSums() {
    uint groups = (cull.count + 63) / 64, sum = 0;
    for (uint i = 0; i < groups; ++i) {
        uint own = seen[cull.sums + i];
        seen[cull.sums + i] = sum;
        sum += own;
    }
    seen[cull.sums + groups] = sum;
}

uint seenBefore(uint object) { return seen[cull.sums + object / 64] + (object % 64 != 0 ? seen[object] / 2 : 0); }

// Each has its place: the same ones always come out the same way round, so surfaces in one place don't flicker.
[shader("compute")]
[numthreads(64, 1, 1)]
void csCopy(uint3 id : SV_DispatchThreadID) {
    if (id.x < cull.count && (seen[id.x] & 1) != 0) visible[seenBefore(id.x)] = objects[cull.firstObject + id.x];
}

[shader("compute")]
[numthreads(32, 1, 1)]
void csDraws(uint3 id : SV_DispatchThreadID) {
    if (id.x >= cull.batches) return;
    Batch batch = batches[cull.firstBatch + id.x];
    uint first = seenBefore(batch.first), count = seenBefore(batch.first + batch.count) - first;
    Draw d;
    d.indexCount = batch.indexCount;
    d.instanceCount = count;
    d.firstIndex = batch.firstIndex;
    d.vertexOffset = 0;
    d.firstInstance = first;
    draws[id.x] = d;
    uint before;
    InterlockedAdd(hidden[cull.slot], batch.count - count, before);
    InterlockedAdd(hidden[cull.slot + 1], (batch.count - count) * (batch.indexCount / 3), before);
}
