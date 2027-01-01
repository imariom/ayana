// Hair (TODO 4.20, D-295): strands moved in compute, as TressFX does: each strand a chain of points from a root on its
// object's scalp, stepped by gravity and the wind, held to its segments' lengths from the root out, drawn back toward the
// shape it grew in by its stiffness, and kept out of the scalp. Drawn as thin ribbons facing the camera, lit along the
// strand (Kajiya and Kay): light across a hair, and two highlights, one shifted toward the root, one tinted.

import common;
import air;

struct Hair {
    float4x4 model;  // the scalp's place now
    float4x4 before; // and the frame before
    float4 shape;    // x: length, y: the scalp's radius, z: how far the roots reach from its top (cosine), w: stiffness
    float4 wind;     // xyz; w: gusts
    float4 step;     // x: seconds, y: time, z: gravity along y, w: damping
    float4 root;     // rgb: color at the root; w: a strand's width at the root
    float4 tip;      // rgb: color at the tip; w: curl
    uint4 counts;    // x: strands, y: points a strand, z: 1 to place them afresh, w: seed
};

[[vk::binding(0, 0)]] ConstantBuffer<FrameData> frame;
[[vk::binding(1, 0)]] ConstantBuffer<Hair> hair;
[[vk::binding(2, 0)]] RWStructuredBuffer<float4> points;  // strands one after another, root first; w unused
[[vk::binding(3, 0)]] RWStructuredBuffer<float4> earlier; // where each was the step before (Verlet)

uint hash(uint x) {
    x ^= x >> 16;
    x *= 0x7feb352d;
    x ^= x >> 15;
    x *= 0x846ca68b;
    x ^= x >> 16;
    return x;
}
float random(uint a, uint b) {
    return float(hash(a * 747796405u + b * 2891336453u + hash(hair.counts.w)) & 0xffffff) / 16777216.0;
}

// Where a strand grows from on the scalp, in its own space, and which way: an even spread over the cap whose top is +Y.
void rootOf(uint strand, out float3 at, out float3 out_) {
    float u = (float(strand) + random(strand, 1)) / float(hair.counts.x);
    float y = lerp(1.0, hair.shape.z, u); // from the top down to the cap's edge, evenly in area
    float a = float(strand) * 2.39996323 + random(strand, 2) * 0.3; // the golden angle
    float r = sqrt(max(1.0 - y * y, 0.0));
    out_ = float3(cos(a) * r, y, sin(a) * r);
    at = out_ * hair.shape.y;
}

// The shape a strand grew in, in the scalp's space: out from the root, bending down, a little curl.
float3 restOf(uint strand, uint k, float3 at, float3 out_) {
    float t = float(k) / float(hair.counts.y - 1);
    float len = hair.shape.x * (0.85 + 0.3 * random(strand, 3));
    float3 down = float3(0, -1, 0);
    float3 way = normalize(lerp(out_, down, saturate(t * 1.6))); // out from the scalp, then hanging
    float curl = hair.tip.w * sin(t * 12.0 + float(strand)) * t;
    float3 side = normalize(cross(out_, abs(out_.y) < 0.99 ? float3(0, 1, 0) : float3(1, 0, 0)));
    return at + way * (t * len) + side * (curl * len * 0.15);
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csSimulate(uint3 id : SV_DispatchThreadID) {
    uint strand = id.x;
    if (strand >= hair.counts.x) return;
    uint n = hair.counts.y, first = strand * n;
    float3 at, out_;
    rootOf(strand, at, out_);
    float segment = hair.shape.x * (0.85 + 0.3 * random(strand, 3)) / float(n - 1);
    if (hair.counts.z == 1) { // afresh: as it grew
        for (uint k = 0; k < n; ++k) {
            float3 p = mul(hair.model, float4(restOf(strand, k, at, out_), 1.0)).xyz;
            points[first + k] = float4(p, 0.0);
            earlier[first + k] = float4(p, 0.0);
        }
        return;
    }
    float dt = hair.step.x;
    float3 center = mul(hair.model, float4(0, 0, 0, 1)).xyz;
    float scalp = hair.shape.y * length(hair.model[0].xyz) * 1.02;
    // The wind comes and goes, a little differently along the head.
    float gust = 1.0 + hair.wind.w * (sin(hair.step.y * 2.3 + float(strand % 97) * 0.07) * 0.6 + sin(hair.step.y * 5.1 + 1.0) * 0.4);
    float3 air = hair.wind.xyz * gust; // the air's velocity: it drags each point toward moving with it
    float3 previous = mul(hair.model, float4(at, 1.0)).xyz; // the root goes where the scalp is
    points[first] = float4(previous, 0.0);
    earlier[first] = float4(previous, 0.0);
    for (uint k = 1; k < n; ++k) {
        float3 p = points[first + k].xyz, was = earlier[first + k].xyz;
        float3 velocity = (p - was) / max(dt, 1e-4);
        float3 push = float3(0, hair.step.z, 0) + (air - velocity) * 4.0;
        float3 next = p + (p - was) * (1.0 - hair.step.w) + push * (dt * dt);
        // Back toward the shape it grew in, as the scalp holds it now: more near the root.
        float3 rest = mul(hair.model, float4(restOf(strand, k, at, out_), 1.0)).xyz;
        float t = float(k) / float(n - 1);
        next = lerp(next, rest, hair.shape.w * (1.0 - t) * (1.0 - t) * 0.5 + hair.shape.w * 0.02);
        // Out of the scalp.
        float3 off = next - center;
        if (length(off) < scalp) next = center + normalize(off) * scalp;
        // Each segment its length, from the root out (follow the leader).
        float3 d = next - previous;
        next = previous + d * (segment * length(hair.model[0].xyz) / max(length(d), 1e-6));
        earlier[first + k] = float4(p, 0.0);
        points[first + k] = float4(next, 0.0);
        previous = next;
    }
}

// --- Drawing: a ribbon for each segment, two triangles, its width across what the camera sees ---

[[vk::binding(0, 1)]] Texture2D mistPicture;
[[vk::binding(1, 1)]] SamplerState mistSampler;
#define LAMPLIGHT_SET 2
#include "lamplight.slangh"

struct StrandOut {
    float4 position : SV_Position;
    float3 world : POSITION1;
    float3 along : TANGENT; // the strand's way there
    float t : TEXCOORD0;     // 0 at the root, 1 at the tip
    float4 lamps : COLOR;    // their light there; w: how much of the sun's gets there
};

StrandOut strandAt(uint corner) {
    uint n = hair.counts.y, segments = n - 1;
    uint segment = corner / 6, nth = corner % 6; // one draw of all of them: tiny instances cost more
    uint strand = segment / segments, k = segment % segments;
    uint first = strand * n;
    float3 a = points[first + k].xyz, b = points[first + k + 1].xyz;
    const uint ends[6] = { 0, 0, 1, 0, 1, 1 };
    const float sides[6] = { -1.0, 1.0, 1.0, -1.0, 1.0, -1.0 };
    uint end = ends[nth];
    float3 p = end == 0 ? a : b;
    float t = float(k + end) / float(segments);
    float3 along = normalize(b - a + float3(1e-6, 0, 0));
    float3 toEye = normalize(frame.cameraPos.xyz - p);
    float3 across = normalize(cross(along, toEye));
    float width = hair.root.w * (1.0 - 0.7 * t);
    float3 at = p + across * (sides[nth] * width * 0.5);
    StrandOut o;
    o.position = mul(frame.viewProj, float4(at, 1.0));
    o.world = at;
    o.along = along;
    o.t = t;
    o.lamps = float4(0.0, 0.0, 0.0, 1.0);
    return o;
}

[shader("vertex")]
StrandOut vsStrand(uint corner : SV_VertexID) { return strandAt(corner); }
[shader("vertex")]
StrandOut vsLamps(uint corner : SV_VertexID) { // D-456
    StrandOut o = strandAt(corner);
    const float off = hair.shape.y * 0.2; // looked up a little off the strand: the ones right beside it let some light through
    o.lamps = float4(lampsAt(o.world, o.along, true, off) / 3.14159265, sunAt(o.world, off));
    return o;
}

[shader("fragment")]
float4 fsStrand(StrandOut i) : SV_Target {
    float3 T = normalize(i.along), V = normalize(frame.cameraPos.xyz - i.world), L = normalize(-frame.lightDir.xyz);
    float3 color = lerp(hair.root.rgb, hair.tip.rgb, i.t);
    float3 sun = frame.lightColor.rgb * (frame.lightDir.w * i.lamps.w);
    // Light across a hair: as much as its sine to the light.
    float TL = dot(T, L);
    float diffuse = sqrt(max(1.0 - TL * TL, 0.0)) * 0.75 + 0.25;
    // Two highlights, the first shifted toward the root, the second toward the tip and tinted by the hair.
    float3 H = normalize(L + V);
    float th1 = dot(normalize(T + float3(0, 0.08, 0)), H), th2 = dot(normalize(T - float3(0, 0.12, 0)), H);
    float s1 = pow(sqrt(max(1.0 - th1 * th1, 0.0)), 80.0), s2 = pow(sqrt(max(1.0 - th2 * th2, 0.0)), 20.0);
    float3 ambient = lerp(frame.groundColor.rgb, frame.skyColor.rgb, 0.6);
    float3 lit = color * (ambient + i.lamps.rgb + sun * diffuse / 3.14159265) + sun * (s1 * 0.12 + s2 * 0.08 * color);
    // Darker toward the root, where the strands shade each other.
    lit *= lerp(0.55, 1.0, i.t);
    return float4(throughAir(frame, mistPicture, mistSampler, i.world, lit, 0.0), 1.0);
}

// --- Their shadow (D-456): the ribbons as a light sees them, into its shadow map. frame.viewProj is the light's ---

struct ShadowOut {
    float4 position : SV_Position;
    nointerpolation float2 dark : TEXCOORD0; // how much of a pixel the strand covers, and its own number
};

[shader("vertex")]
ShadowOut vsShadow(uint corner : SV_VertexID) {
    const uint n = hair.counts.y, segments = n - 1, segment = corner / 6, nth = corner % 6, k = segment % segments;
    const uint every = max(hair.counts.x / 5000, 1), strand = segment / segments * every, first = strand * n; // HairPass::kShadowStrands: some stand for all, each as wide as those it stands for
    const uint ends[6] = { 0, 0, 1, 0, 1, 1 };
    const float sides[6] = { -1.0, 1.0, 1.0, -1.0, 1.0, -1.0 };
    const float4 a = mul(frame.viewProj, float4(points[first + k].xyz, 1.0)), b = mul(frame.viewProj, float4(points[first + k + 1].xyz, 1.0));
    ShadowOut o;
    o.dark = float2(0.0, random(strand, 5));
    if (a.w <= 1e-4 || b.w <= 1e-4) { // behind a lamp
        o.position = float4(2.0, 2.0, 2.0, 1.0);
        return o;
    }
    const float4 p = ends[nth] == 0 ? a : b;
    // A strand is thinner than a pixel of the map: it's drawn one wide, and lets light through as if it weren't.
    const float middle = frame.params.y * 0.5, width = hair.root.w * float(every) * (1.0 - 0.7 * float(k + ends[nth]) / float(segments)) * length(frame.viewProj[0].xyz) / p.w * middle;
    const float2 way = b.xy / b.w - a.xy / a.w, across = length(way) > 1e-7 ? normalize(float2(-way.y, way.x)) : float2(1.0, 0.0);
    o.position = p;
    o.position.xy += across * (sides[nth] * 0.5 * max(width, 1.0) / middle * p.w);
    o.position.z = min(o.position.z, o.position.w);
    o.dark.x = saturate(width);
    return o;
}

[shader("fragment")]
void fsShadow(ShadowOut i) {
    if (letsThrough(i.position.xy, i.dark.y, i.dark.x)) discard;
}
