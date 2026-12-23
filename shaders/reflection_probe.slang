// Makes a reflection probe's tiles (D-358): the six pictures taken from its middle go side by side into one strip (fsFace), and from there
// folded into its row of the atlas, sharp and then rougher (fsTile).

import common;
import reflections;

struct Params {
    float4 tile; // x = the roughness it's for, y = its side in pixels
};
[[vk::binding(0, 0)]] ConstantBuffer<Params> params;
[[vk::binding(0, 1)]] Texture2D source;
[[vk::binding(1, 1)]] SamplerState smooth;

struct VSOut {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};
[shader("vertex")]
VSOut vsMain(uint vid : SV_VertexID) {
    VSOut o;
    float2 uv;
    o.position = fullscreenPosition(vid, uv);
    o.uv = uv;
    return o;
}

[shader("fragment")]
float4 fsFace(VSOut i) : SV_Target {
    const float3 c = source.SampleLevel(smooth, i.uv, 0.0).rgb;
    return float4(all(c >= 0.0) && all(c < 60000.0) ? c : clamp(c, 0.0, 60000.0), 1.0);
}

// The strip holds, from the left: ahead (-Z), behind, left (-X), right, up, down.
float3 around(float3 d) {
    const float3 a = abs(d);
    float face;
    float2 at; // to its right and up, over how far ahead
    if (a.z >= a.x && a.z >= a.y) { face = d.z < 0.0 ? 0.0 : 1.0; at = float2(d.z < 0.0 ? d.x : -d.x, d.y) / a.z; }
    else if (a.x >= a.y) { face = d.x < 0.0 ? 2.0 : 3.0; at = float2(d.x < 0.0 ? -d.z : d.z, d.y) / a.x; }
    else { face = d.y > 0.0 ? 4.0 : 5.0; at = float2(d.x, d.y > 0.0 ? d.z : -d.z) / a.y; }
    float2 size;
    source.GetDimensions(size.x, size.y);
    const float edge = 0.5 / size.y; // no neighbor's pixels
    const float2 uv = clamp(at * float2(0.5, -0.5) + 0.5, edge, 1.0 - edge);
    return source.SampleLevel(smooth, float2((face + uv.x) / 6.0, uv.y), 0.0).rgb;
}

[shader("fragment")]
float4 fsTile(VSOut i) : SV_Target {
    const float size = params.tile.y, roughness = params.tile.x;
    const float3 N = unfolded((i.uv * size - 1.0) / (size - 2.0) * 2.0 - 1.0);
    if (roughness <= 0.0) { // from nine places in the pixel, as the pictures themselves have hard edges
        float3 sum = float3(0.0);
        for (int y = -1; y <= 1; ++y)
            for (int x = -1; x <= 1; ++x) sum += around(unfolded((i.uv * size - 1.0 + float2(x, y) * 0.5) / (size - 2.0) * 2.0 - 1.0));
        return float4(sum / 9.0, 1.0);
    }
    // The light that a surface this rough mirrors when it's looked at from straight ahead, from 96 ways.
    const float3 up = abs(N.y) < 0.99 ? float3(0, 1, 0) : float3(1, 0, 0), T = normalize(cross(up, N)), B = cross(N, T);
    const float alpha = roughness * roughness;
    float3 sum = float3(0.0);
    float weight = 0.0;
    for (uint k = 0; k < 96; ++k) {
        const float x = (float(k) + 0.5) / 96.0, turn = 6.2831853 * float(reversebits(k)) * 2.3283064365386963e-10;
        const float cosine = sqrt((1.0 - x) / (1.0 + (alpha * alpha - 1.0) * x)), sine = sqrt(max(1.0 - cosine * cosine, 0.0));
        const float3 H = T * (sine * cos(turn)) + B * (sine * sin(turn)) + N * cosine;
        const float3 L = 2.0 * dot(N, H) * H - N;
        const float part = dot(N, L);
        if (part <= 0.0) continue;
        sum += min(around(L), 40.0) * part; // a small bright lamp would leave specks
        weight += part;
    }
    return float4(sum / max(weight, 1e-4), 1.0);
}
