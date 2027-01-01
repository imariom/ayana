// HDR -> display: exposure, ACES filmic curve, sRGB encode. Writes to a
// UNORM (non-sRGB) target so the result can be shown directly or sampled
// by the editor UI without a second conversion.

import common;

[[vk::binding(0, 0)]] Texture2D hdrColor;
[[vk::binding(1, 0)]] SamplerState linearSampler;

struct Grade { // mirrors GradeUniforms in Output.cpp
    float4 gain;   // rgb: the exposure, the white balance and the filter together; w = 1: times the one that the eye got used to
    float4 amount; // x = contrast, y = saturation, z = the curve (0: filmic, 1: soft, 2: none), w = the grain
    float4 vignette; // rgb = its color, w = how much of it
    float4 lens;   // x = how softly the vignette begins, y = color fringes, in parts of the picture's height, z = the grain's moment
    float4 looks[4]; // of each: xy = where the lookup table's strip begins in its texture, in pixels, z = its size (0: none), w = how much of it
};
[[vk::binding(0, 1)]] ConstantBuffer<Grade> grade;
[[vk::binding(1, 1)]] StructuredBuffer<float> adapted; // meter.slang's, in stops
[[vk::binding(2, 1)]] Texture2D lookStrip0; // a lookup table: `size` squares side by side, red across, green down, blue from square to square
[[vk::binding(3, 1)]] Texture2D lookStrip1; // and the ones that fade into it or out of it (D-449)
[[vk::binding(4, 1)]] Texture2D lookStrip2;
[[vk::binding(5, 1)]] Texture2D lookStrip3;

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

float3 acesFilm(float3 x) {
    // Krzysztof Narkowicz's ACES fit.
    const float a = 2.51, b = 0.03, c = 2.43, d = 0.59, e = 0.14;
    return saturate((x * (a * x + b)) / (x * (c * x + d) + e));
}

// Colors as they are up to four fifths of the way to white; brighter ones bend towards it, and pale as they get there. After
// Khronos's PBR Neutral tone mapper, without its toe.
float3 softCurve(float3 c) {
    const float start = 0.8, room = 1.0 - start;
    const float peak = max(c.r, max(c.g, c.b));
    if (peak < start) return c;
    const float bent = 1.0 - room * room / (peak + room - start);
    c *= bent / peak;
    const float pale = 1.0 - 1.0 / (0.15 * (peak - bent) + 1.0);
    return lerp(c, float3(bent, bent, bent), pale);
}

float3 linearToSrgb(float3 c) {
    float3 lo = c * 12.92;
    float3 hi = 1.055 * pow(c, 1.0 / 2.4) - 0.055;
    return select(c <= 0.0031308, lo, hi);
}

[shader("fragment")]
float4 fsMain(VSOut i) : SV_Target {
    float3 hdr = hdrColor.Sample(linearSampler, i.uv).rgb;
    return float4(linearToSrgb(acesFilm(hdr)), 1.0);
}

// A texel of the lookup table, as the file has it (the texture is read as sRGB colors).
float3 lookAt(Texture2D strip, float4 look, int3 c, int size) { return linearToSrgb(strip.Load(int3(int2(look.xy) + int2(c.b * size + c.r, c.g), 0)).rgb); }

// Between the four texels around a color that lie nearest to it along the grays (tetrahedral, as grading tools do it): half the reads of all eight,
// and grays stay gray. A table that changes nothing gives back just what went in.
float3 looked(Texture2D strip, float4 look, float3 srgb) {
    const int size = int(look.z);
    const float3 at = saturate(srgb) * float(size - 1);
    const int3 a = int3(floor(at)), b = min(a + 1, int3(size - 1));
    const float3 t = at - float3(a);
    const bool3 first = t.r >= t.g && t.r >= t.b ? bool3(true, false, false) : t.g >= t.b ? bool3(false, true, false) : bool3(false, false, true); // the one it's furthest along
    const bool3 both = t.b <= t.r && t.b <= t.g ? bool3(true, true, false) : t.g <= t.r ? bool3(true, false, true) : bool3(false, true, true); // and the second
    const float high = max(t.r, max(t.g, t.b)), low = min(t.r, min(t.g, t.b)), middle = t.r + t.g + t.b - high - low;
    return lookAt(strip, look, a, size) * (1.0 - high) + lookAt(strip, look, select(first, b, a), size) * (high - middle) +
           lookAt(strip, look, select(both, b, a), size) * (middle - low) + lookAt(strip, look, b, size) * low;
}

float noise(uint3 p) { // even, from -1 to 1 (Mark Jarzynski and Marc Olano's pcg3d)
    p = p * 1664525u + 1013904223u;
    p.x += p.y * p.z; p.y += p.z * p.x; p.z += p.x * p.y;
    p ^= p >> 16u;
    p.x += p.y * p.z;
    return float(p.x >> 8u) / 8388607.5 - 1.0;
}

[shader("fragment")]
float4 fsGraded(VSOut i) : SV_Target {
    float2 size;
    hdrColor.GetDimensions(size.x, size.y);
    const float2 out_ = (i.uv - 0.5) * float2(size.x / size.y, 1.0); // from the middle, in heights
    float3 c = hdrColor.Sample(linearSampler, i.uv).rgb;
    if (grade.lens.y > 0.0) { // a lens bends red and blue apart, more towards the edges
        const float2 apart = out_ * dot(out_, out_) * 4.0 * grade.lens.y * float2(size.y / size.x, 1.0);
        c.r = hdrColor.Sample(linearSampler, i.uv + apart).r;
        c.b = hdrColor.Sample(linearSampler, i.uv - apart).b;
    }
    c *= grade.gain.rgb;
    if (grade.gain.w > 0.5) c *= exp2(adapted[0]);
    c = 0.18 * pow(max(c, 0.0) / 0.18, grade.amount.x); // around middle gray
    float gray = dot(c, float3(0.2126, 0.7152, 0.0722));
    c = max(lerp(float3(gray, gray, gray), c, grade.amount.y), 0.0);
    if (grade.vignette.w > 0.0) { // reaches the corners of any shape of picture alike
        const float2 edge = (i.uv - 0.5) * 2.0;
        const float away = sqrt(dot(edge, edge) * 0.5);
        c = lerp(c, grade.vignette.rgb, saturate(grade.vignette.w) * smoothstep(1.0 - grade.lens.x, 1.0 + 0.25 * grade.lens.x, away));
    }
    float3 shown = grade.amount.z < 0.5 ? acesFilm(c) : grade.amount.z < 1.5 ? softCurve(c) : saturate(c);
    shown = linearToSrgb(shown);
    float3 changed = 0.0; // each look changes the same picture by its share
    if (grade.looks[0].z > 1.5) changed += (looked(lookStrip0, grade.looks[0], shown) - shown) * grade.looks[0].w;
    if (grade.looks[1].z > 1.5) changed += (looked(lookStrip1, grade.looks[1], shown) - shown) * grade.looks[1].w;
    if (grade.looks[2].z > 1.5) changed += (looked(lookStrip2, grade.looks[2], shown) - shown) * grade.looks[2].w;
    if (grade.looks[3].z > 1.5) changed += (looked(lookStrip3, grade.looks[3], shown) - shown) * grade.looks[3].w;
    shown += changed;
    if (grade.amount.w > 0.0) { // as film's: most in the middle tones, none in black and white
        const float bright = dot(shown, float3(0.2126, 0.7152, 0.0722));
        shown += noise(uint3(uint2(i.position.xy), uint(grade.lens.z))) * grade.amount.w * 0.12 * (1.0 - (2.0 * bright - 1.0) * (2.0 * bright - 1.0));
    }
    return float4(saturate(shown), 1.0);
}

// 2D / UI-exact output: no tone curve, just sRGB encoding, so sprite colors
// come out exactly as authored.
[shader("fragment")]
float4 fsPassthrough(VSOut i) : SV_Target {
    float3 c = hdrColor.Sample(linearSampler, i.uv).rgb;
    return float4(linearToSrgb(saturate(c)), 1.0);
}
