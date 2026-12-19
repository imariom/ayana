// Real-time global illumination (TODO 4.15, D-290): brings some of the probes up to date each frame. Rays go out from
// each into a simple copy of the scene, its meshes as boxes and balls, which they hit exactly (no hardware ray tracing).
// What a ray finds is lit by the sun and the lamps, with shadows by more rays, and by the probes themselves, which is
// how light bounces more than once over the frames. Then each probe blends what its rays found into what it had.

import probes;

struct Gi {
    ProbeGrid grid;
    uint4 work;        // the first probe this frame, how many, how many shapes, how many lamps
    float4 turn[3];    // this frame's rotation of the rays' directions, by rows
    float4 sunDir;     // the way it shines, w = how bright; 0: no sun
    float4 sunColor;
    float4 skyColor;   // what a ray that hits nothing sees, looking up
    float4 groundColor; // and down
    float4 keep;       // x: how much of what a probe had it keeps (the rest is this frame's)
    uint4 firsts;      // where this frame's shapes, lamps, cells and their lists start
    float4 cellLow;    // the grid of cells that says which shapes are where: its corner, w the cells' size
    uint4 cellCounts;  // how many along each side, w: how many shapes reach outside it (first in the list, met by every ray)
};

struct Shape {         // a mesh, simply
    float4 toLocal[3]; // world to its own space, by rows: there a box is from -1 to 1, a ball has radius 1
    float4 color;      // rgb, w: 0 a box, 1 a ball
    float4 glow;       // rgb
};

struct Lamp {
    float4 position; // w = range
    float4 color;
};

[[vk::binding(0, 0)]] ConstantBuffer<Gi> gi;
[[vk::binding(1, 0)]] StructuredBuffer<Shape> shapes;
[[vk::binding(2, 0)]] StructuredBuffer<Lamp> lamps;
[[vk::binding(3, 0)]] RWStructuredBuffer<float4> rays;    // for each probe of the frame's: rgb, w the distance (< 0: inside something)
[[vk::binding(4, 0)]] RWStructuredBuffer<float4> light;   // nine for each probe; w of the first: 1 when it's in the open
[[vk::binding(5, 0)]] RWStructuredBuffer<float2> moments; // kMomentSide squared for each probe: the distance and its square
[[vk::binding(6, 0)]] StructuredBuffer<float4> lightSeen;  // the same two, read while tracing (the bounce)
[[vk::binding(7, 0)]] StructuredBuffer<float2> momentsSeen;
[[vk::binding(8, 0)]] StructuredBuffer<uint2> cells;  // for each: where its shapes start in `inCells` (after those outside), and how many
[[vk::binding(9, 0)]] StructuredBuffer<uint> inCells; // shapes' numbers: first those reaching outside the grid, then each cell's

static const float kFar = 1e5;

struct Hit {
    float t;
    float3 normal;
    uint shape;
};

float3 local(Shape s, float3 p, float w) {
    return float3(dot(s.toLocal[0], float4(p, w)), dot(s.toLocal[1], float4(p, w)), dot(s.toLocal[2], float4(p, w)));
}

// In it or on its surface (a probe there would see through it).
bool inside(Shape s, float3 p) {
    float3 q = local(s, p, 1.0);
    return s.color.w < 0.5 ? all(abs(q) < 1.002) : dot(q, q) < 1.004;
}

// Where a ray first meets a shape from outside, if before `t`.
bool meet(Shape s, float3 o, float3 d, inout float t, out float3 n) {
    float3 lo = local(s, o, 1.0), ld = local(s, d, 0.0);
    n = float3(0.0);
    if (s.color.w < 0.5) {
        float3 inv = 1.0 / (abs(ld) > 1e-8 ? ld : float3(1e-8));
        float3 a = (-1.0 - lo) * inv, b = (1.0 - lo) * inv;
        float3 near3 = min(a, b), far3 = max(a, b);
        float enter = max(max(near3.x, near3.y), near3.z), leave = min(min(far3.x, far3.y), far3.z);
        if (enter > leave || leave <= 1e-4 || enter >= t) return false;
        if (enter <= 1e-4) { // it starts inside: it's stopped at once
            t = 1e-4;
            n = -d;
            return true;
        }
        float3 face = enter == near3.x ? float3(1, 0, 0) : enter == near3.y ? float3(0, 1, 0) : float3(0, 0, 1);
        float3 ln = face * -sign(ld);
        // A normal goes back to the world by the transpose of the map to local space.
        n = normalize(s.toLocal[0].xyz * ln.x + s.toLocal[1].xyz * ln.y + s.toLocal[2].xyz * ln.z);
        t = enter;
        return true;
    }
    float a = dot(ld, ld), b = dot(lo, ld), c = dot(lo, lo) - 1.0;
    float h = b * b - a * c;
    if (h < 0.0) return false;
    if (c < 0.0) { // it starts inside: it's stopped at once
        t = 1e-4;
        n = -d;
        return true;
    }
    float enter = (-b - sqrt(h)) / a;
    if (enter <= 1e-4 || enter >= t) return false;
    float3 ln = lo + ld * enter;
    n = normalize(s.toLocal[0].xyz * ln.x + s.toLocal[1].xyz * ln.y + s.toLocal[2].xyz * ln.z);
    t = enter;
    return true;
}

void meetShape(uint i, float3 o, float3 d, inout Hit h) {
    float3 n;
    if (meet(shapes[gi.firsts.x + i], o, d, h.t, n)) {
        h.normal = n;
        h.shape = i;
    }
}

// The shapes a ray meets, first where it is nearer than `h.t`: those that reach outside the grid, then the grid's cells
// along it, nearest first, until what it met is nearer than the next cell. `first`: stop at the first.
void march(float3 o, float3 d, inout Hit h, bool first) {
    for (uint k = 0; k < gi.cellCounts.w; ++k) {
        meetShape(inCells[gi.firsts.w + k], o, d, h);
        if (first && h.shape != ~0u) return;
    }
    float size = gi.cellLow.w;
    int3 n = int3(gi.cellCounts.xyz);
    float3 low = gi.cellLow.xyz, high = low + float3(n) * size;
    float3 safe = float3(abs(d.x) > 1e-8 ? d.x : 1e-8, abs(d.y) > 1e-8 ? d.y : 1e-8, abs(d.z) > 1e-8 ? d.z : 1e-8);
    float3 inv = 1.0 / safe;
    float3 a = (low - o) * inv, b = (high - o) * inv;
    float3 lo3 = min(a, b), hi3 = max(a, b);
    float enter = max(max(max(lo3.x, lo3.y), lo3.z), 0.0), leave = min(min(hi3.x, hi3.y), hi3.z);
    if (enter > leave || enter >= h.t) return;
    float3 p = o + d * enter;
    int3 c = clamp(int3(floor((p - low) / size)), int3(0), n - 1);
    int3 step = int3(d.x >= 0.0 ? 1 : -1, d.y >= 0.0 ? 1 : -1, d.z >= 0.0 ? 1 : -1);
    float3 next = (low + (float3(c) + float3(step > 0)) * size - o) * inv;
    float3 delta = abs(size * inv);
    for (uint iter = 0; iter < 256; ++iter) {
        uint2 cell = cells[gi.firsts.z + uint((c.z * n.y + c.y) * n.x + c.x)];
        for (uint k = 0; k < cell.y; ++k) {
            meetShape(inCells[gi.firsts.w + cell.x + k], o, d, h);
            if (first && h.shape != ~0u) return;
        }
        float out = min(min(next.x, next.y), next.z);
        if (h.t <= out || out > leave) return;
        if (next.x <= next.y && next.x <= next.z) {
            c.x += step.x;
            next.x += delta.x;
        } else if (next.y <= next.z) {
            c.y += step.y;
            next.y += delta.y;
        } else {
            c.z += step.z;
            next.z += delta.z;
        }
        if (any(c < 0) || any(c >= n)) return;
    }
}

Hit trace(float3 o, float3 d, float far) {
    Hit h;
    h.t = far;
    h.normal = float3(0.0);
    h.shape = ~0u;
    march(o, d, h, false);
    return h;
}

bool blocked(float3 o, float3 d, float far) {
    Hit h;
    h.t = far;
    h.normal = float3(0.0);
    h.shape = ~0u;
    march(o, d, h, true);
    return h.shape != ~0u;
}

float3 sky(float3 d) {
    return lerp(gi.groundColor.rgb, gi.skyColor.rgb, d.y * 0.5 + 0.5);
}

// Light leaving a point that a ray found, back along the ray.
float3 shadeHit(float3 p, float3 n, Shape s) {
    float3 albedo = s.color.rgb;
    float3 from = p + n * 1e-3;
    float3 direct = float3(0.0);
    if (gi.sunDir.w > 0.0) {
        float3 L = -gi.sunDir.xyz;
        float ndotl = dot(n, L);
        if (ndotl > 0.0 && !blocked(from, L, kFar)) direct += gi.sunColor.rgb * (gi.sunDir.w * ndotl);
    }
    for (uint i = 0; i < gi.work.w; ++i) {
        Lamp lamp = lamps[gi.firsts.y + i];
        float3 to = lamp.position.xyz - p;
        float square = dot(to, to), range = lamp.position.w;
        float part = square / (range * range);
        if (part >= 1.0) continue;
        float window = saturate(1.0 - part * part);
        float away = sqrt(square);
        float3 L = to / max(away, 1e-4);
        float ndotl = dot(n, L);
        if (ndotl <= 0.0 || blocked(from, L, away - 0.05)) continue;
        direct += lamp.color.rgb * (window * window / max(square, 1e-4) * ndotl);
    }
    // And what the probes have: the light that bounced here before, so it keeps bouncing.
    float seen;
    float3 bounced = probeLight(gi.grid, lightSeen, momentsSeen, p, n, seen);
    return albedo / 3.14159265 * direct + albedo * bounced / max(gi.grid.low.w, 1e-4) + s.glow.rgb;
}

// A Fibonacci spiral: `count` directions spread evenly over the sphere.
float3 spiral(uint i, uint count) {
    float z = 1.0 - (float(i) + 0.5) * 2.0 / float(count);
    float r = sqrt(max(1.0 - z * z, 0.0));
    float a = float(i) * 2.39996323; // the golden angle
    return float3(cos(a) * r, z, sin(a) * r);
}

bool insideAny(float3 p) {
    for (uint k = 0; k < gi.cellCounts.w; ++k)
        if (inside(shapes[gi.firsts.x + inCells[gi.firsts.w + k]], p)) return true;
    int3 n = int3(gi.cellCounts.xyz);
    int3 c = int3(floor((p - gi.cellLow.xyz) / gi.cellLow.w));
    if (any(c < 0) || any(c >= n)) return false;
    uint2 cell = cells[gi.firsts.z + uint((c.z * n.y + c.y) * n.x + c.x)];
    for (uint k = 0; k < cell.y; ++k)
        if (inside(shapes[gi.firsts.x + inCells[gi.firsts.w + cell.x + k]], p)) return true;
    return false;
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csTrace(uint3 id : SV_DispatchThreadID) {
    uint ray = id.x % kRays, nth = id.x / kRays;
    if (nth >= gi.work.y) return;
    uint probe = (gi.work.x + nth) % gi.grid.counts.w;
    float3 o = probeAt(gi.grid, probeCell(gi.grid, probe));
    float3 s = spiral(ray, kRays);
    float3 d = normalize(float3(dot(gi.turn[0].xyz, s), dot(gi.turn[1].xyz, s), dot(gi.turn[2].xyz, s)));
    if (ray == 0 && insideAny(o)) { // in something solid: it has nothing to say
        rays[id.x] = float4(0.0, 0.0, 0.0, -1.0);
        return;
    }
    Hit h = trace(o, d, kFar);
    float far = length(gi.grid.spacing.xyz) * 1.5; // how far a probe's distances count: a little past its neighbours
    if (h.shape == ~0u) {
        rays[id.x] = float4(sky(d), far);
        return;
    }
    float3 p = o + d * h.t;
    float3 n = dot(h.normal, d) > 0.0 ? -h.normal : h.normal;
    rays[id.x] = float4(shadeHit(p, n, shapes[gi.firsts.x + h.shape]), min(h.t, far));
}

groupshared float4 found[kRays];
groupshared float3 dirs[kRays];

// One group for each probe of the frame's: its 64 threads blend the rays into its light and its distances.
[shader("compute")]
[numthreads(64, 1, 1)]
void csUpdate(uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID) {
    uint nth = group.x, i = thread.x;
    if (nth >= gi.work.y) return;
    uint probe = (gi.work.x + nth) % gi.grid.counts.w;
    found[i] = rays[nth * kRays + i];
    float3 s = spiral(i, kRays);
    dirs[i] = normalize(float3(dot(gi.turn[0].xyz, s), dot(gi.turn[1].xyz, s), dot(gi.turn[2].xyz, s)));
    float keep = gi.keep.x;
    if (light[probe * 9].w < 0.5) keep = 0.0; // new, or it was in something: what it had says nothing
    GroupMemoryBarrierWithGroupSync(); // every thread has read that before the first writes it
    bool open = found[0].w >= 0.0;

    // Its distances, for the texel this thread has: from the rays near its direction.
    float3 texel = octDecode((float2(i % kMomentSide, i / kMomentSide) + 0.5) / float(kMomentSide));
    float2 m = float2(0.0);
    float weights = 0.0;
    for (uint r = 0; r < kRays; ++r) {
        float w = pow(saturate(dot(texel, dirs[r])), 20.0);
        float t = abs(found[r].w);
        m += float2(t, t * t) * w;
        weights += w;
    }
    uint at = probe * kMomentSide * kMomentSide + i;
    if (weights > 1e-5) moments[at] = lerp(m / weights, moments[at], keep);

    // Its light, as nine coefficients, by Monte Carlo over the rays: each stands for 4 pi / 64 of the sphere.
    if (i < 9) {
        float3 c = float3(0.0);
        for (uint r = 0; r < kRays; ++r) {
            float y[9];
            harmonics(dirs[r], y);
            c += found[r].rgb * y[i];
        }
        c *= 4.0 * 3.14159265 / float(kRays);
        float3 before = light[probe * 9 + i].rgb;
        light[probe * 9 + i] = float4(open ? lerp(c, before, keep) : float3(0.0), i == 0 ? (open ? 1.0 : 0.0) : 0.0);
    }
}
