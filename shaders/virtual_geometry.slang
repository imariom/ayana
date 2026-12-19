// Virtualized geometry (TODO 4.14, D-289): which clusters of each virtual mesh a view draws. One thread for each cluster
// that a mesh's instance might need (the CPU narrows it to the levels its distance allows); a cluster is drawn if its
// group, simplified further, would be off by more than the allowed pixels from here, and the finer group it was made from
// would not. Both are seen from spheres that grow from finer to coarser, so neighbours always agree: no cracks.

struct Select {
    float4 planes[6]; // the view's, dot(plane, point) >= 0 inside
    float4 eye;       // xyz; w = 1 for a flat view
    float4 detail;    // x: pixels for an error of 1 at a distance of 1 (in a flat view, at any); y: how many pixels may be off
    uint4 counts;     // x: threads, y: work items, z: room in `visible`, w: the first work item, in `work`
    uint4 more;       // x: the slot of `drawn` for this frame
};

struct Work { // one instance of the mesh
    float4 model[4]; // columns
    uint object;       // its ObjectData, in the draws' objects
    uint firstCluster; // the range of clusters it might need
    uint clusterCount;
    uint start;        // threads before its own
    uint leaf;         // the finest level that's loaded: its clusters stand for the finer ones
    float scale;       // the model's largest
    uint2 pad;
};

struct Cluster { // VirtualMeshData::Cluster
    float4 group;   // the sphere its group's error is seen from
    float4 refined; // the same for the group it was made from; w < 0: none
    float4 bounds;  // around its triangles
    float4 errors;  // x its group's, y the one it was made from
    uint firstIndex;
    uint triangles;
    uint level;
    uint pad;
};

[[vk::binding(0, 0)]] ConstantBuffer<Select> chosen;
[[vk::binding(1, 0)]] StructuredBuffer<Work> work;
[[vk::binding(2, 0)]] StructuredBuffer<Cluster> clusters;
[[vk::binding(3, 0)]] RWStructuredBuffer<uint2> visible; // cluster, object: an instance of the draw each
[[vk::binding(4, 0)]] RWStructuredBuffer<uint> draw;     // DrawIndexedArguments, then how many were found and their triangles
[[vk::binding(5, 0)]] RWStructuredBuffer<uint> drawn;    // clusters and triangles drawn, for the statistics (read some frames later)

static const uint kWide = 32768; // groups across; the rest go down

[shader("compute")]
[numthreads(1, 1, 1)]
void csReset() {
    draw[0] = 128 * 3; // every cluster as if full; the vertex shader collapses the triangles it doesn't have
    draw[1] = 0;
    draw[2] = 0;
    draw[3] = 0;
    draw[4] = 0;
    draw[5] = 0; // found
    draw[6] = 0; // their triangles
}

float3 at(Work w, float3 p) {
    return (w.model[0] * p.x + w.model[1] * p.y + w.model[2] * p.z + w.model[3]).xyz;
}

// How many pixels an error of `error` (in the mesh's units), seen from `sphere`, covers.
float pixels(Work w, float error, float4 sphere) {
    if (chosen.eye.w > 0.5) return error * w.scale * chosen.detail.x;
    float away = max(length(at(w, sphere.xyz) - chosen.eye.xyz) - sphere.w * w.scale, 1e-4);
    return error * w.scale / away * chosen.detail.x;
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csSelect(uint3 id : SV_DispatchThreadID) {
    uint mine = id.y * kWide * 64 + id.x;
    if (mine >= chosen.counts.x) return;
    // Its work item: the last that starts at or before it.
    uint low = 0, high = chosen.counts.y - 1;
    while (low < high) {
        uint middle = (low + high + 1) / 2;
        if (work[chosen.counts.w + middle].start <= mine) low = middle;
        else high = middle - 1;
    }
    Work w = work[chosen.counts.w + low];
    uint index = w.firstCluster + (mine - w.start);
    Cluster c = clusters[index];

    float allowed = chosen.detail.y;
    bool coarse = c.errors.x > 1e29 || pixels(w, c.errors.x, c.group) > allowed;
    bool fine = c.level <= w.leaf || c.refined.w < 0.0 || pixels(w, c.errors.y, c.refined) <= allowed;
    if (!coarse || !fine) return;
    float3 center = at(w, c.bounds.xyz);
    float radius = c.bounds.w * w.scale;
    for (int p = 0; p < 6; ++p)
        if (dot(chosen.planes[p].xyz, center) + chosen.planes[p].w < -radius) return;

    uint slot;
    InterlockedAdd(draw[5], 1, slot);
    if (slot >= chosen.counts.z) return;
    visible[slot] = uint2(index, w.object);
    InterlockedAdd(draw[6], c.triangles);
}

[shader("compute")]
[numthreads(1, 1, 1)]
void csFinish() {
    uint found = min(draw[5], chosen.counts.z);
    draw[1] = found;
    drawn[chosen.more.x * 2] = found;
    drawn[chosen.more.x * 2 + 1] = draw[6];
}
