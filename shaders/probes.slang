// Real-time global illumination's probes (TODO 4.15, D-290): a grid of points that each know the light reaching them from
// every side, as spherical harmonics, and how far they see in each direction, as two moments of the distance in an
// octahedral map (as DDGI does), so that a surface takes light only from probes on its own side of a wall.

module probes;

public static const uint kMomentSide = 8; // texels across a probe's map of distances
public static const uint kRays = 64;      // traced from each probe when it's brought up to date

// The grid: where its first probe is (xyz, w = how bright its light is; 0: there's none), how far apart they are, and
// how many along each side (w = all of them).
public struct ProbeGrid {
    public float4 low;
    public float4 spacing;
    public uint4 counts;
};

// A direction on the unit sphere as a point in the unit square, and back.
public float2 octEncode(float3 d) {
    d /= abs(d.x) + abs(d.y) + abs(d.z);
    float2 p = d.xy;
    if (d.z < 0.0) p = (1.0 - abs(d.yx)) * float2(d.x >= 0.0 ? 1.0 : -1.0, d.y >= 0.0 ? 1.0 : -1.0);
    return p * 0.5 + 0.5;
}
public float3 octDecode(float2 uv) {
    float2 p = uv * 2.0 - 1.0;
    float3 d = float3(p, 1.0 - abs(p.x) - abs(p.y));
    if (d.z < 0.0) d.xy = (1.0 - abs(d.yx)) * float2(d.x >= 0.0 ? 1.0 : -1.0, d.y >= 0.0 ? 1.0 : -1.0);
    return normalize(d);
}

// The nine spherical harmonics up to the second band, for a direction.
public void harmonics(float3 n, out float y[9]) {
    y[0] = 0.282095;
    y[1] = 0.488603 * n.y;
    y[2] = 0.488603 * n.z;
    y[3] = 0.488603 * n.x;
    y[4] = 1.092548 * n.x * n.y;
    y[5] = 1.092548 * n.y * n.z;
    y[6] = 0.315392 * (3.0 * n.z * n.z - 1.0);
    y[7] = 1.092548 * n.x * n.z;
    y[8] = 0.546274 * (n.x * n.x - n.y * n.y);
}

public uint3 probeCell(ProbeGrid g, uint probe) {
    return uint3(probe % g.counts.x, (probe / g.counts.x) % g.counts.y, probe / (g.counts.x * g.counts.y));
}
public float3 probeAt(ProbeGrid g, uint3 cell) {
    return g.low.xyz + float3(cell) * g.spacing.xyz;
}

// The light a surface facing `n` gets from all around, as one probe saw it, over pi: what the shading takes as ambient
// (a sky of even brightness L gives L). Its coefficients are of the light coming in; the cosine lobe's are folded in here.
float3 probeIrradiance(StructuredBuffer<float4> sh, uint probe, float3 n) {
    float y[9];
    harmonics(n, y);
    const float band[3] = { 1.0, 2.0 / 3.0, 0.25 };
    float3 e = float3(0.0);
    for (uint i = 0; i < 9; ++i) e += sh[probe * 9 + i].rgb * (y[i] * band[i == 0 ? 0 : i < 4 ? 1 : 2]);
    return max(e, 0.0);
}

float2 momentsAt(StructuredBuffer<float2> moments, uint probe, float3 dir) {
    float2 t = octEncode(dir) * float(kMomentSide) - 0.5;
    float2 f = frac(t);
    int2 a = int2(floor(t));
    float2 m = float2(0.0);
    for (int k = 0; k < 4; ++k) {
        int2 c = clamp(a + int2(k & 1, k >> 1), 0, int(kMomentSide) - 1);
        float w = ((k & 1) != 0 ? f.x : 1.0 - f.x) * ((k >> 1) != 0 ? f.y : 1.0 - f.y);
        m += moments[probe * kMomentSide * kMomentSide + uint(c.y) * kMomentSide + uint(c.x)] * w;
    }
    return m;
}

// The light reaching a surface at `p` facing `n`, from the eight probes around it, each weighed by how near it is,
// whether it's in front of the surface, and whether it can see it (not behind a wall: Chebyshev's bound on its distances).
// `seen`: 1 within the grid, where the probes say; 0 outside it, where the caller keeps its own.
public float3 probeLight(ProbeGrid g, StructuredBuffer<float4> sh, StructuredBuffer<float2> moments, float3 p, float3 n, out float seen) {
    seen = 0.0;
    if (g.low.w <= 0.0) return float3(0.0);
    float3 at = (p - g.low.xyz) / g.spacing.xyz;
    float3 top = float3(g.counts.xyz) - 1.0;
    if (any(at < -0.5) || any(at > top + 0.5)) return float3(0.0);
    float3 biased = p + n * (0.2 * min(g.spacing.x, min(g.spacing.y, g.spacing.z))); // off the surface, so it doesn't hide itself
    at = clamp((biased - g.low.xyz) / g.spacing.xyz, 0.0, top);
    uint3 base = min(uint3(floor(at)), uint3(max(top - 1.0, 0.0)));
    float3 f = saturate(at - float3(base));
    float3 sum = float3(0.0);
    float weights = 0.0;
    for (uint k = 0; k < 8; ++k) {
        uint3 o = uint3(k & 1, (k >> 1) & 1, k >> 2);
        uint3 cell = min(base + o, uint3(top));
        uint probe = (cell.z * g.counts.y + cell.y) * g.counts.x + cell.x;
        if (sh[probe * 9].w < 0.5) continue; // inside something solid
        float3 trilinear = lerp(1.0 - f, f, float3(o));
        float3 to = probeAt(g, cell) - biased;
        float away = length(to);
        float3 dir = away > 1e-4 ? to / away : n;
        float facing = (dot(dir, n) + 1.0) * 0.5;
        float w = facing * facing + 0.2;
        float2 m = momentsAt(moments, probe, -dir);
        if (away > m.x) { // further than it usually sees that way: something may be between
            float variance = abs(m.y - m.x * m.x);
            float d = away - m.x;
            float chebyshev = variance / (variance + d * d);
            w *= max(chebyshev * chebyshev * chebyshev, 0.0);
        }
        w = max(w, 1e-5) * trilinear.x * trilinear.y * trilinear.z;
        sum += probeIrradiance(sh, probe, n) * w;
        weights += w;
    }
    // Within the grid the probes have the say, even when hardly any can see the point: a corner a wall hides from them all
    // is dark, not lit by the few beyond the wall that a small weight would otherwise make the whole of it.
    seen = 1.0;
    return sum / max(weights, 0.05) * g.low.w;
}
