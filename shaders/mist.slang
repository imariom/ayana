// Light in the fog (TODO 5.8, D-359): the view cut into boxes, finer near the camera, with the fog's light and thickness in each. The
// layers lie side by side in one picture, 8 across. Mirrored in passes/Mist.h.

module mist;

public static const int3 kMistBoxes = int3(160, 90, 64);
public static const int kMistAcross = 8;
static const float kGrowth = 20.0; // how much deeper the last box is than the first, about

// How far ahead of the camera a layer begins (0 to 1 through them), and back.
public float mistDepth(float layer, float range) { return range * (exp(layer * log(1.0 + kGrowth)) - 1.0) / kGrowth; }
public float mistLayer(float depth, float range) { return log(1.0 + saturate(depth / range) * kGrowth) / log(1.0 + kGrowth); }

public float4 inMistLayer(Texture2D picture, SamplerState smooth, float2 uv, int layer) {
    const float2 size = float2(kMistBoxes.xy);
    const float2 at = clamp(uv * size, 0.5, size - 0.5) + float2(int2(layer % kMistAcross, layer / kMistAcross) * kMistBoxes.xy);
    return picture.SampleLevel(smooth, at / float2(kMistBoxes.xy * int2(kMistAcross, kMistBoxes.z / kMistAcross)), 0.0);
}

// The same as a smooth curve through the boxes around (a cubic B-spline, in four samples): a narrow beam shows no steps.
float4 smoothInLayer(Texture2D picture, SamplerState smooth, float2 uv, int layer) {
    const float2 size = float2(kMistBoxes.xy), p = uv * size - 0.5, box = floor(p), f = p - box, b = 1.0 - f;
    const float2 w0 = b * b * b / 6.0, w1 = (4.0 - 6.0 * f * f + 3.0 * f * f * f) / 6.0, w3 = f * f * f / 6.0, right = 1.0 - w0 - w1;
    const float2 low = (box - 0.5 + w1 / (w0 + w1)) / size, high = (box + 1.5 + w3 / right) / size, share = right;
    return lerp(lerp(inMistLayer(picture, smooth, low, layer), inMistLayer(picture, smooth, float2(high.x, low.y), layer), share.x),
                lerp(inMistLayer(picture, smooth, float2(low.x, high.y), layer), inMistLayer(picture, smooth, high, layer), share.x), share.y);
}

// The fog between the camera and a place that's `depth` ahead: its light, and in a how much of what's behind it comes through.
public float4 mistBefore(Texture2D gathered, SamplerState smooth, float2 uv, float depth, float range) {
    const float at = mistLayer(depth, range) * float(kMistBoxes.z) - 1.0; // each holds what there is up to its end
    if (at <= 0.0) return lerp(float4(0.0, 0.0, 0.0, 1.0), smoothInLayer(gathered, smooth, uv, 0), saturate(at + 1.0));
    const int first = min(int(at), kMistBoxes.z - 2);
    return lerp(smoothInLayer(gathered, smooth, uv, first), smoothInLayer(gathered, smooth, uv, first + 1), saturate(at - float(first)));
}
