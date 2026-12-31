// Fluid particles (TODO 4.19, D-294): position-based fluids (Macklin and Müller, 2013) on the GPU. Each sub-step: the
// particles move by their velocity and gravity; a grid of cells, made again by counting and a prefix sum, says which
// are near each; a few rounds push them apart or together toward the density of water at rest; their velocity is what
// they moved. The basin's walls and floor keep them in.

struct Sim {
    float4 low;   // the basin's inside, xyz; w: a particle's radius
    float4 high;  // its top (the grid's), xyz; w: the density at rest
    float4 spout; // xyz; w: its radius
    float4 pour;  // the stream's velocity; w: a sub-step's seconds
    float4 cell;  // the grid's corner; w: a cell's size, the smoothing radius h
    uint4 counts; // x: particles now, y: the first new one, z: how many new, w: cells
    uint4 grid;   // cells along each side; w: a number for this frame's new ones
    float4 tune;  // x: relaxation (epsilon), y: tensile correction (k), z: viscosity, w: gravity along y
    float4 frame; // x: the whole frame's seconds, all its sub-steps together
    uint4 flags;  // x: 1 on the frame's last sub-step, when it counts for the statistics; y: their slot; z: the basin's rim (float bits); w: how many solids it meets
};
// What it meets besides its basin (D-444): a box, or a capsule along its own Y (a ball is one without a length).
struct Solid {
    float4 now[3];    // the world to its own space, by rows
    float4 before[3]; // the same, a frame ago
    float4 shape;     // half its size; w: a capsule's radius, 0 for a box
};
struct Solids {
    Solid solids[64];
};

[[vk::binding(0, 0)]] ConstantBuffer<Sim> sim;
[[vk::binding(1, 0)]] RWStructuredBuffer<float4> position;
[[vk::binding(2, 0)]] RWStructuredBuffer<float4> predicted;
[[vk::binding(3, 0)]] RWStructuredBuffer<float4> velocity;
[[vk::binding(4, 0)]] RWStructuredBuffer<uint> cellCount;
[[vk::binding(5, 0)]] RWStructuredBuffer<uint> cellStart;
[[vk::binding(6, 0)]] RWStructuredBuffer<uint> sorted;  // particles by cell
[[vk::binding(7, 0)]] RWStructuredBuffer<uint2> placed; // each particle's cell, and its place among that cell's
[[vk::binding(8, 0)]] RWStructuredBuffer<float> lambdas;
[[vk::binding(9, 0)]] RWStructuredBuffer<float4> deltas;
[[vk::binding(10, 0)]] RWStructuredBuffer<uint> stats;
[[vk::binding(11, 0)]] RWStructuredBuffer<float4> ordered; // the predicted places, in the order of `sorted`: neighbours next to each other // for each slot: inside the basin, the highest and the lowest (heights + 1000, as bits), how many, their heights above the floor added up, in thousandths
[[vk::binding(12, 0)]] ConstantBuffer<Solids> met; // last here too: Metal numbers them in the order they're written

static const float PI = 3.14159265;

float poly6(float r2, float h) {
    float h2 = h * h;
    if (r2 >= h2) return 0.0;
    float d = h2 - r2;
    return 315.0 / (64.0 * PI * pow(h, 9.0)) * d * d * d;
}
float3 spiky(float3 r, float h) { // the gradient of the spiky kernel
    float l = length(r);
    if (l >= h || l < 1e-6) return float3(0.0);
    float d = h - l;
    return r / l * (-45.0 / (PI * pow(h, 6.0)) * d * d);
}

int3 cellOf(float3 p) {
    return clamp(int3(floor((p - sim.cell.xyz) / sim.cell.w)), int3(0), int3(sim.grid.xyz) - 1);
}
uint indexOf(int3 c) {
    return (uint(c.z) * sim.grid.y + uint(c.y)) * sim.grid.x + uint(c.x);
}
float3 keepIn(float3 p) {
    float r = sim.low.w;
    float3 lo = sim.low.xyz + r, hi = float3(sim.high.x, sim.high.y, sim.high.z) - r;
    return clamp(p, lo, hi);
}

// Out of a box grown by a particle's radius, `e` half its size: from `a` a frame ago to `b`, both in its own space. It stops at the face it came to, however
// thin the box, and slides along it. One that was inside already leaves by the nearest face.
bool outOfBox(float3 a, inout float3 b, float3 e) {
    if (any(min(a, b) >= e) || any(max(a, b) <= -e)) return false; // on one side of it all the way
    const float close = sim.low.w * 0.5;
    int by = -1;
    float best = -1.0, when = 0.0;
    for (int k = 0; k < 3; ++k) {
        const float inside = e[k] - abs(a[k]);
        if (inside > close) continue;
        const float across = abs(b[k] - a[k]);
        const float t = inside <= 0.0 ? saturate(-inside / max(across, 1e-8)) : 0.0;
        const float score = inside <= 0.0 ? 1.0 + t : 1.0 - inside / sim.low.w; // the last face it crosses; else the one it's least behind
        if (score > best) {
            best = score;
            by = k;
            when = t;
        }
    }
    if (by >= 0) {
        const float3 there = lerp(a, b, when);
        for (int k = 0; k < 3; ++k)
            if (k != by && abs(there[k]) >= e[k]) return false; // past its edge
        const float side = a[by] < 0.0 ? -1.0 : 1.0;
        if (b[by] * side >= e[by]) return false;
        b[by] = side * e[by];
        return true;
    }
    const float3 left = e - abs(b);
    if (any(left <= 0.0)) return false;
    by = left.x < left.y ? (left.x < left.z ? 0 : 2) : (left.y < left.z ? 1 : 2);
    b[by] = (b[by] < 0.0 ? -1.0 : 1.0) * e[by];
    return true;
}

bool outOfCapsule(float3 a, inout float3 b, float half, float reach) {
    // Where it came closest on its way, for one that would pass through; else where it is.
    float3 p = b;
    bool through = false;
    if (length(b - float3(0.0, clamp(b.y, -half, half), 0.0)) >= reach) {
        const float3 way = b - a;
        const float t = saturate(-dot(a.xz, way.xz) / max(dot(way.xz, way.xz), 1e-8));
        p = a + way * t;
        through = true;
    }
    const float3 from = float3(0.0, clamp(p.y, -half, half), 0.0), away = p - from;
    const float d = length(away);
    if (d >= (through ? reach - sim.low.w * 0.5 : reach)) return false; // one that leaves its surface, or only grazes it, isn't stopped
    const float3 start = a - from;
    const float3 outward = d > 1e-5 ? away / d : (dot(start, start) > 1e-10 ? normalize(start) : float3(0.0, 1.0, 0.0));
    b = from + outward * reach;
    return true;
}

// Where a particle may be that was at `before` when the frame began and wants to be at `p`: out of all it meets, and in the basin.
float3 allowed(float3 before, float3 p) {
    p = keepIn(p);
    const float r = sim.low.w;
    for (int round = 0; round < 3; ++round) { // out of one may be into another, where two meet
        bool moved = false;
        for (uint k = 0; k < sim.flags.w; ++k) {
            const Solid s = met.solids[k];
            const float4 was = float4(before, 1.0), is = float4(p, 1.0);
            const float3 a = float3(dot(s.before[0], was), dot(s.before[1], was), dot(s.before[2], was));
            float3 b = float3(dot(s.now[0], is), dot(s.now[1], is), dot(s.now[2], is));
            const float3 wanted = b;
            if (s.shape.w > 0.0 ? outOfCapsule(a, b, s.shape.y, s.shape.w + r) : outOfBox(a, b, s.shape.xyz + r)) {
                const float3 push = b - wanted;
                p += s.now[0].xyz * push.x + s.now[1].xyz * push.y + s.now[2].xyz * push.z;
                moved = true;
            }
        }
        if (!moved) break;
        p = keepIn(p);
    }
    return p;
}

uint hash(uint x) {
    x ^= x >> 16;
    x *= 0x7feb352d;
    x ^= x >> 15;
    x *= 0x846ca68b;
    x ^= x >> 16;
    return x;
}
float random(uint a, uint b) {
    return float(hash(a * 1664525u + b * 1013904223u + sim.grid.w * 22695477u) & 0xffffff) / 16777216.0;
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csEmit(uint3 id : SV_DispatchThreadID) {
    if (id.x >= sim.counts.z) return;
    uint i = sim.counts.y + id.x;
    // Across the spout's disc, and spread along the stream over the frame, so a frame's new ones don't start in one place.
    float a = random(i, 1) * 2.0 * PI, d = sqrt(random(i, 2)) * sim.spout.w;
    float3 way = length(sim.pour.xyz) > 1e-4 ? normalize(sim.pour.xyz) : float3(0, -1, 0);
    float3 side = normalize(abs(way.y) < 0.9 ? cross(way, float3(0, 1, 0)) : cross(way, float3(1, 0, 0)));
    float3 up = cross(way, side);
    float along = float(id.x) / max(float(sim.counts.z), 1.0) * max(length(sim.pour.xyz), 0.5) * sim.frame.x * 2.0;
    float3 p = sim.spout.xyz + side * (cos(a) * d) + up * (sin(a) * d) - way * along;
    position[i] = float4(p, 1.0);
    predicted[i] = float4(p, 1.0);
    velocity[i] = float4(sim.pour.xyz, 0.0);
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csPredict(uint3 id : SV_DispatchThreadID) {
    uint i = id.x;
    if (i >= sim.counts.x) return;
    float3 v = velocity[i].xyz + float3(0.0, sim.tune.w, 0.0) * sim.pour.w;
    velocity[i] = float4(v, 0.0);
    predicted[i] = float4(allowed(position[i].xyz, position[i].xyz + v * sim.pour.w), 1.0);
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csClear(uint3 id : SV_DispatchThreadID) {
    if (id.x < sim.counts.w) cellCount[id.x] = 0;
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csCount(uint3 id : SV_DispatchThreadID) {
    uint i = id.x;
    if (i >= sim.counts.x) return;
    uint c = indexOf(cellOf(predicted[i].xyz));
    uint rank;
    InterlockedAdd(cellCount[c], 1, rank);
    placed[i] = uint2(c, rank);
}

// Where each cell's particles start in `sorted`: one group of 1024, each thread a run of cells.
groupshared uint sums[1024];
[shader("compute")]
[numthreads(1024, 1, 1)]
void csScan(uint3 t : SV_GroupThreadID) {
    uint cells = sim.counts.w, run = (cells + 1023) / 1024;
    uint first = t.x * run, last = min(first + run, cells);
    uint total = 0;
    for (uint c = first; c < last; ++c) total += cellCount[c];
    sums[t.x] = total;
    GroupMemoryBarrierWithGroupSync();
    // Each thread's own run starts after all the earlier ones (Hillis and Steele, in place: read, sync, write).
    for (uint step = 1; step < 1024; step <<= 1) {
        uint add = t.x >= step ? sums[t.x - step] : 0;
        GroupMemoryBarrierWithGroupSync();
        sums[t.x] += add;
        GroupMemoryBarrierWithGroupSync();
    }
    uint at = sums[t.x] - total;
    for (uint c = first; c < last; ++c) {
        cellStart[c] = at;
        at += cellCount[c];
    }
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csScatter(uint3 id : SV_DispatchThreadID) {
    uint i = id.x;
    if (i >= sim.counts.x) return;
    uint2 p = placed[i];
    sorted[cellStart[p.x] + p.y] = i;
}

// From here on a thread is a place in `sorted`, not a particle: what it reads of its neighbours lies together.
[shader("compute")]
[numthreads(64, 1, 1)]
void csReorder(uint3 id : SV_DispatchThreadID) {
    if (id.x < sim.counts.x) ordered[id.x] = predicted[sorted[id.x]];
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csLambda(uint3 id : SV_DispatchThreadID) {
    uint i = id.x;
    if (i >= sim.counts.x) return;
    float h = sim.cell.w, rest = sim.high.w;
    float3 p = ordered[i].xyz;
    int3 home = cellOf(p);
    float density = 0.0, gradients = 0.0;
    float3 own = float3(0.0);
    for (int z = -1; z <= 1; ++z)
        for (int y = -1; y <= 1; ++y)
            for (int x = -1; x <= 1; ++x) {
                int3 c = home + int3(x, y, z);
                if (any(c < 0) || any(c >= int3(sim.grid.xyz))) continue;
                uint k = indexOf(c);
                uint start = cellStart[k], end = start + min(cellCount[k], 64u); // a crowded cell can't stall it
                for (uint s = start; s < end; ++s) {
                    float3 r = p - ordered[s].xyz;
                    density += poly6(dot(r, r), h);
                    float3 g = spiky(r, h) / rest;
                    own += g;
                    gradients += dot(g, g);
                }
            }
    float constraint = density / rest - 1.0;
    lambdas[i] = constraint > 0.0 ? -constraint / (gradients + dot(own, own) + sim.tune.x) : 0.0; // pulls apart only: a free surface
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csDelta(uint3 id : SV_DispatchThreadID) {
    uint i = id.x;
    if (i >= sim.counts.x) return;
    float h = sim.cell.w, rest = sim.high.w;
    float3 p = ordered[i].xyz;
    int3 home = cellOf(p);
    float li = lambdas[i];
    float reference = poly6(0.04 * h * h, h); // W at 0.2 h, for the tensile correction
    float3 move = float3(0.0);
    for (int z = -1; z <= 1; ++z)
        for (int y = -1; y <= 1; ++y)
            for (int x = -1; x <= 1; ++x) {
                int3 c = home + int3(x, y, z);
                if (any(c < 0) || any(c >= int3(sim.grid.xyz))) continue;
                uint k = indexOf(c);
                uint start = cellStart[k], end = start + min(cellCount[k], 64u);
                for (uint s = start; s < end; ++s) {
                    if (s == i) continue;
                    float3 r = p - ordered[s].xyz;
                    float w = poly6(dot(r, r), h) / reference;
                    float correction = -sim.tune.y * w * w * w * w;
                    move += (li + lambdas[s] + correction) * spiky(r, h);
                }
            }
    deltas[i] = float4(move / rest, 0.0);
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csApply(uint3 id : SV_DispatchThreadID) {
    uint i = id.x;
    if (i >= sim.counts.x) return;
    float3 d = deltas[i].xyz;
    float most = sim.low.w * 0.5; // half a radius a round at most: crowded starts push, they don't fling
    if (length(d) > most) d *= most / length(d);
    ordered[i] = float4(allowed(position[sorted[i]].xyz, ordered[i].xyz + d), 1.0);
}

// Their velocity is how far they went; a little of their neighbours' (viscosity) keeps the flow together.
[shader("compute")]
[numthreads(64, 1, 1)]
void csFinish(uint3 id : SV_DispatchThreadID) {
    uint i = id.x;
    if (i >= sim.counts.x) return;
    float3 v = (ordered[i].xyz - position[sorted[i]].xyz) / max(sim.pour.w, 1e-5);
    if (length(v) > 6.0) v *= 6.0 / length(v); // a frame moves it less than the smoothing radius: its neighbours stay its neighbours
    deltas[i] = float4(v, 0.0);
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csViscosity(uint3 id : SV_DispatchThreadID) {
    uint i = id.x;
    if (i >= sim.counts.x) return;
    float h = sim.cell.w, rest = sim.high.w;
    float3 p = ordered[i].xyz, v = deltas[i].xyz, mix = float3(0.0);
    int3 home = cellOf(p);
    for (int z = -1; z <= 1; ++z)
        for (int y = -1; y <= 1; ++y)
            for (int x = -1; x <= 1; ++x) {
                int3 c = home + int3(x, y, z);
                if (any(c < 0) || any(c >= int3(sim.grid.xyz))) continue;
                uint k = indexOf(c);
                uint start = cellStart[k], end = start + min(cellCount[k], 64u);
                for (uint s = start; s < end; ++s) {
                    float3 r = p - ordered[s].xyz;
                    mix += (deltas[s].xyz - v) * poly6(dot(r, r), h);
                }
            }
    uint particle = sorted[i];
    velocity[particle] = float4(v + mix * (sim.tune.z / rest), 0.0);
    position[particle] = float4(p, 1.0);
    if (sim.flags.x == 1) {
        uint at = sim.flags.y * 8;
        if (p.y < asfloat(sim.flags.z) && all(p.xz >= sim.low.xz) && all(p.xz <= sim.high.xz)) InterlockedAdd(stats[at], 1);
        InterlockedMax(stats[at + 1], asuint(p.y + 1000.0));
        InterlockedMin(stats[at + 2], asuint(p.y + 1000.0));
        InterlockedAdd(stats[at + 3], 1);
        InterlockedAdd(stats[at + 4], uint(clamp(p.y - sim.low.y, 0.0, 20.0) * 1000.0)); // 200,000 of them 20 units up still fit
    }
}

[shader("compute")]
[numthreads(1, 1, 1)]
void csStats() {
    uint at = sim.flags.y * 8;
    stats[at] = 0;
    stats[at + 1] = 0;
    stats[at + 2] = 0xffffffff;
    stats[at + 3] = 0;
    stats[at + 4] = 0;
}
