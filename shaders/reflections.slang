// Reflection probes (TODO 5.7, D-358): what's around a place, seen from its middle. Each has a row of square tiles in one texture, every
// direction folded onto a square (an octahedron laid flat), with a pixel around it that repeats what's across the fold. The first is
// sharp, each next one as a rougher surface mirrors it. Mirrored in passes/Reflections.h.

module reflections;

public static const int kProbeLevels = 5;
public static const float kProbeTile = 384.0;                 // the first one's side; each next is half
public static const float2 kProbeAtlas = float2(768.0, 3072.0); // 8 rows

public float3 turned(float4 q, float3 v) { return v + 2.0 * cross(q.xyz, cross(q.xyz, v) + q.w * v); }
public float3 turnedBack(float4 q, float3 v) { return turned(float4(-q.xyz, q.w), v); }

public float2 folded(float3 d) { // -1 to 1
    d /= abs(d.x) + abs(d.y) + abs(d.z);
    return d.y >= 0.0 ? d.xz : (1.0 - abs(d.zx)) * float2(d.x >= 0.0 ? 1.0 : -1.0, d.z >= 0.0 ? 1.0 : -1.0);
}
public float3 unfolded(float2 e) {
    // Past an edge it goes on where it's folded to.
    if (abs(e.x) > 1.0) e = float2(sign(e.x) * 2.0 - e.x, -e.y);
    if (abs(e.y) > 1.0) e = float2(-e.x, sign(e.y) * 2.0 - e.y);
    float3 d = float3(e.x, 1.0 - abs(e.x) - abs(e.y), e.y);
    if (d.y < 0.0) d.xz = (1.0 - abs(d.zx)) * float2(d.x >= 0.0 ? 1.0 : -1.0, d.z >= 0.0 ? 1.0 : -1.0);
    return normalize(d);
}

float3 levelSees(Texture2D atlas, SamplerState smooth, int probe, float2 e, int level) {
    const float size = kProbeTile / float(1 << level), left = kProbeTile * 2.0 - size * 2.0;
    const float2 at = float2(left, float(probe) * kProbeTile) + 1.0 + (e * 0.5 + 0.5) * (size - 2.0);
    return atlas.SampleLevel(smooth, at / kProbeAtlas, 0.0).rgb;
}
public float3 probeSees(Texture2D atlas, SamplerState smooth, int probe, float3 direction, float roughness) {
    const float2 e = folded(direction);
    const float level = saturate(roughness) * float(kProbeLevels - 1);
    const int first = min(int(level), kProbeLevels - 2);
    return lerp(levelSees(atlas, smooth, probe, e, first), levelSees(atlas, smooth, probe, e, first + 1), level - float(first));
}
