// 2D global illumination (TODO 4.22, D-297): light that spreads from emissive sprites and bounces once off the walls the
// direct light falls on, by radiance cascades (Alexander Sannikov's) over the light buffer. All in its pixels:
//   the scene: what each pixel gives off (an emissive sprite's light; a wall's color times the direct light on it) and
//              whether it stops light (walls: the shadow casters; emissive sprites);
//   a jump flood from what stops light, so rays can leap through the empty space;
//   cascades, from the top down: in each, probes 2^c pixels apart send 4^(c+1) rays over [start, end) of a distance
//              four times the last's; what a ray doesn't meet comes from the cascade above, between its four probes;
//   and cascade 0's rays, averaged, the light reaching each pixel, added to the light buffer.

struct Gi {
    float4x4 viewProj; // for the occluders' triangles
    uint4 size;        // the light buffer's width and height, the cascades' texture's width and height
    uint4 pass;        // x: the cascade, y: how many there are, z: the jump flood's step, w: the first occluder corner
    float4 amounts;    // x: how bright the bounced light is, y: how much the walls give back of the light on them, zw: the flood's size
};

[[vk::binding(0, 0)]] ConstantBuffer<Gi> gi;
[[vk::binding(1, 0)]] StructuredBuffer<float2> corners; // the occluders, as fans of triangles (world units)
[[vk::binding(2, 0)]] Texture2D<float4> emission;       // emissive sprites, as drawn
[[vk::binding(3, 0)]] Texture2D<float4> albedo;         // the other sprites, unlit
[[vk::binding(4, 0)]] Texture2D<float> covered;         // how many fan triangles cover each pixel: odd, inside
[[vk::binding(5, 0)]] Texture2D<float4> direct;         // the light buffer, as the lights left it
[[vk::binding(6, 0)]] [format("rgba16f")] RWTexture2D<float4> scene; // rgb: given off, a: 1 where light stops
[[vk::binding(7, 0)]] Texture2D<float2> seedFrom; // the jump flood's: the nearest solid pixel seen (read through the cache)
[[vk::binding(8, 0)]] [format("rg32f")] RWTexture2D<float2> seedTo;
[[vk::binding(9, 0)]] Texture2D<float4> above; // the cascade above, merged
[[vk::binding(10, 0)]] [format("rgba16f")] RWTexture2D<float4> here;  // this one
[[vk::binding(11, 0)]] [format("rgba16f")] RWTexture2D<float4> light; // the light buffer, which the result is added to
[[vk::binding(12, 0)]] [format("r32f")] RWTexture2D<float> gaps;       // how far each pixel is from what stops light
[[vk::binding(13, 0)]] Texture2D<float> gapsSeen;                      // the same two, read through the cache by the rays
[[vk::binding(14, 0)]] Texture2D<float4> sceneSeen;

static const float kNone = -100000.0;
static const uint kBase = 4; // cascade 0's probes, pixels apart: its light is smooth enough to be read between them
static const float kPi = 3.14159265;

// --- The occluders: each triangle of each fan adds 1 where it covers -------------------------------------------------

[shader("vertex")]
float4 vsOccluder(uint corner : SV_VertexID) : SV_Position {
    return mul(gi.viewProj, float4(corners[gi.pass.w + corner], 0.0, 1.0)); // drawn from 0: SPIR-V's vertex numbers don't count the first
}

[shader("fragment")]
float4 fsOccluder() : SV_Target {
    return float4(1.0, 0.0, 0.0, 1.0);
}

// --- The scene, and the jump flood's seeds ----------------------------------------------------------------------------

[shader("compute")]
[numthreads(8, 8, 1)]
void csScene(uint3 id : SV_DispatchThreadID) {
    if (any(id.xy >= gi.size.xy)) return;
    int3 at = int3(id.xy, 0);
    float4 glow = emission.Load(at);
    bool wall = (uint(covered.Load(at) + 0.5) & 1) != 0;
    float3 given = glow.rgb * glow.a;
    // A wall gives back its color times the direct light on it: the one bounce. (Its color: what's drawn there.)
    if (wall) given += albedo.Load(at).rgb * direct.Load(at).rgb * gi.amounts.y;
    bool solid = wall || glow.a > 0.5;
    scene[id.xy] = float4(given, solid ? 1.0 : 0.0);
}

// The jump flood runs at half the size, in whole-size pixels: a cell is solid where any of its four pixels is.
uint2 floodSize() { return uint2(gi.amounts.zw); }

[shader("compute")]
[numthreads(8, 8, 1)]
void csSeed(uint3 id : SV_DispatchThreadID) {
    if (any(id.xy >= floodSize())) return;
    float2 found = float2(kNone, kNone);
    for (uint k = 0; k < 4; ++k) {
        uint2 p = min(id.xy * 2 + uint2(k & 1, k >> 1), gi.size.xy - 1);
        if (sceneSeen.Load(int3(p, 0)).a > 0.5) found = float2(p) + 0.5;
    }
    seedTo[id.xy] = found;
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csJump(uint3 id : SV_DispatchThreadID) {
    if (any(id.xy >= floodSize())) return;
    float2 p = float2(id.xy) * 2.0 + 1.0; // its middle, in whole-size pixels
    float2 best = seedFrom.Load(int3(id.xy, 0));
    float nearest = best.x > kNone * 0.5 ? length(best - p) : 1e9;
    int step = int(gi.pass.z);
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x) {
            int2 q = int2(id.xy) + int2(x, y) * step;
            if (any(q < 0) || any(q >= int2(floodSize()))) continue;
            float2 s = seedFrom.Load(int3(q, 0));
            if (s.x < kNone * 0.5) continue;
            float d = length(s - p);
            if (d < nearest) {
                nearest = d;
                best = s;
            }
        }
    seedTo[id.xy] = best;
}

// --- The cascades ----------------------------------------------------------------------------------------------------

// The flood's end, as one distance a pixel: what the rays read, four bytes a step instead of eight and a length.
[shader("compute")]
[numthreads(8, 8, 1)]
void csGaps(uint3 id : SV_DispatchThreadID) {
    if (any(id.xy >= gi.size.xy)) return;
    float2 s = seedFrom.Load(int3(min(id.xy / 2, floodSize() - 1), 0)); // the nearest that its half-size cell found
    gaps[id.xy] = s.x < kNone * 0.5 ? 1e6 : length(s - (float2(id.xy) + 0.5));
}

float distanceAt(float2 p) {
    return gapsSeen.Load(int3(clamp(int2(p), int2(0), int2(gi.size.xy) - 1), 0));
}

// What a ray from `o` along `d` meets between `start` and `end` (pixels): rgb, and a = 1 when it met nothing.
float4 march(float2 o, float2 d, float start, float end) {
    float t = start;
    for (int i = 0; i < 40 && t < end; ++i) {
        float2 p = o + d * t;
        if (any(p < 0.0) || any(p >= float2(gi.size.xy))) return float4(0.0, 0.0, 0.0, 1.0); // off the picture: nothing there
        // The flood was half the size: its distances are off by up to a pixel and a half. Near something, the scene itself
        // says whether this pixel stops light, in small steps; further off, a leap that can't overshoot.
        float gap = distanceAt(p);
        if (gap < 2.0) {
            float4 s = sceneSeen.Load(int3(int2(p), 0));
            if (s.a > 0.5) return float4(s.rgb, 0.0);
            t += 0.75;
        } else {
            t += gap - 1.5;
        }
    }
    return float4(0.0, 0.0, 0.0, 1.0);
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csCascade(uint3 id : SV_DispatchThreadID) {
    uint c = gi.pass.x;
    uint spacing = kBase << c, side = 2u << c; // probes kBase * 2^c apart; each a square of side x side rays
    uint2 probes = (gi.size.xy + spacing - 1) / spacing;
    uint2 probe = id.xy / side;
    if (any(probe >= probes)) return;
    uint2 inBlock = id.xy % side;
    uint ray = inBlock.y * side + inBlock.x, rays = side * side;
    float angle = (float(ray) + 0.5) / float(rays) * 2.0 * kPi;
    float2 dir = float2(cos(angle), sin(angle));
    float2 origin = (float2(probe) + 0.5) * float(spacing);
    float start = float(kBase) * (float(1u << (2 * c)) - 1.0) / 3.0, end = float(kBase) * (float(1u << (2 * c + 2)) - 1.0) / 3.0;
    float4 mine = march(origin, dir, start, end);
    if (mine.a > 0.0 && c + 1 < gi.pass.y) {
        // What lies further along: the cascade above's four probes around this one, its four rays this one splits into.
        uint upSpacing = spacing * 2, upSide = side * 2;
        uint2 upProbes = (gi.size.xy + upSpacing - 1) / upSpacing;
        float2 q = origin / float(upSpacing) - 0.5;
        int2 base = int2(floor(q));
        float2 f = q - float2(base);
        float4 sum = float4(0.0);
        for (int k = 0; k < 4; ++k) {
            int2 o = int2(k & 1, k >> 1);
            uint2 p = uint2(clamp(base + o, int2(0), int2(upProbes) - 1));
            float w = (o.x != 0 ? f.x : 1.0 - f.x) * (o.y != 0 ? f.y : 1.0 - f.y);
            float4 rays4 = float4(0.0);
            for (uint r = 0; r < 4; ++r) {
                uint child = ray * 4 + r;
                rays4 += above.Load(int3(int2(p * upSide + uint2(child % upSide, child / upSide)), 0));
            }
            sum += rays4 * 0.25 * w;
        }
        mine = float4(mine.rgb + sum.rgb * mine.a, mine.a * sum.a);
    }
    here[id.xy] = mine;
}

// --- Into the light buffer --------------------------------------------------------------------------------------------

[shader("compute")]
[numthreads(8, 8, 1)]
void csApply(uint3 id : SV_DispatchThreadID) {
    if (any(id.xy >= gi.size.xy)) return;
    // Cascade 0's probes around this pixel, each its four rays' average, weighed by how near.
    uint2 probes = (gi.size.xy + kBase - 1) / kBase;
    float2 q = (float2(id.xy) + 0.5) / float(kBase) - 0.5;
    int2 base = int2(floor(q));
    float2 f = q - float2(base);
    // A probe with a wall between it and this pixel is left out: else light would come through a wall thinner than they're apart.
    // A pixel in a wall takes the light of the probes in the open beside it: what falls on the wall's face. (A probe in a
    // wall sees nothing but the wall.)
    float2 me = float2(id.xy) + 0.5;
    bool inWall = sceneSeen.Load(int3(id.xy, 0)).a > 0.5;
    float4 sum = float4(0.0), open = float4(0.0);
    float weights = 0.0;
    for (int k = 0; k < 4; ++k) {
        int2 o = int2(k & 1, k >> 1);
        uint2 p = uint2(clamp(base + o, int2(0), int2(probes) - 1));
        float w = (o.x != 0 ? f.x : 1.0 - f.x) * (o.y != 0 ? f.y : 1.0 - f.y);
        float4 rays4 = float4(0.0);
        for (uint r = 0; r < 4; ++r) rays4 += above.Load(int3(int2(p * 2 + uint2(r % 2, r / 2)), 0));
        open += rays4 * w;
        float2 there = (float2(p) + 0.5) * float(kBase);
        bool walled = sceneSeen.Load(int3(clamp(int2(there), int2(0), int2(gi.size.xy) - 1), 0)).a > 0.5;
        for (int t = 1; t <= 3 && !walled && !inWall; ++t) walled = sceneSeen.Load(int3(int2(lerp(me, there, float(t) / 4.0)), 0)).a > 0.5;
        if (walled) continue;
        sum += rays4 * w;
        weights += w;
    }
    if (weights > 1e-4) {
        sum /= weights;
    } else if (inWall) {
        // Deep in a wall: the light at the first open probe each way along the axes, fainter the further in it is (as the
        // 2D lights light a caster's near half).
        const int2 ways[4] = { int2(1, 0), int2(-1, 0), int2(0, 1), int2(0, -1) };
        float nearest = 1e9;
        float4 found = float4(0.0);
        float counted = 0.0;
        for (int d = 0; d < 4; ++d)
            for (int k = 1; k <= 32; ++k) {
                int2 c = int2(floor(me / float(kBase))) + ways[d] * k;
                if (any(c < 0) || any(c >= int2(probes))) break;
                float2 there = (float2(c) + 0.5) * float(kBase);
                if (sceneSeen.Load(int3(clamp(int2(there), int2(0), int2(gi.size.xy) - 1), 0)).a > 0.5) continue;
                float4 rays4 = float4(0.0);
                for (uint r = 0; r < 4; ++r) rays4 += above.Load(int3(int2(uint2(c) * 2 + uint2(r % 2, r / 2)), 0));
                float far = float(k * int(kBase));
                found += rays4 / far;
                counted += 1.0 / far;
                nearest = min(nearest, far);
                break;
            }
        sum = counted > 0.0 ? found / counted * saturate(1.0 - nearest / 64.0) : float4(0.0);
    } else {
        sum = open;
    }
    float4 was = light[id.xy];
    light[id.xy] = float4(was.rgb + sum.rgb * 0.25 * gi.amounts.x, was.a);
}
