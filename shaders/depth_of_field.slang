// Depth of field (TODO 4.1, D-281): what's nearer or further than the focus is blurred by how far it is from it, as a
// camera's lens does. Each pixel gathers the pixels around it on a disc (along the golden angle, which covers it
// evenly), and a pixel counts only where its own blur reaches this one, so what's sharp doesn't spread and a blurred
// thing in front can spread over what's sharp behind it.

import common;

// The temporal layout (Screen): the picture, unused, the motion, the early pass's depth, a sampler.
[[vk::binding(0, 0)]] ConstantBuffer<FrameData> frame;
[[vk::binding(1, 0)]] Texture2D<float4> scene;
[[vk::binding(2, 0)]] Texture2D<float4> unused;
[[vk::binding(3, 0)]] Texture2D<float2> motions;
[[vk::binding(4, 0)]] Texture2D<float> depths;
[[vk::binding(5, 0)]] SamplerState linearSampler;

static const int kTaps = 48;
static const float kGoldenAngle = 2.39996323;

float ahead(float depth) { // how far along the view (as ambient_occlusion.slang)
    if (depth <= 0.0 && frame.cameraPos.w < 0.5) return 1e6; // the sky
    float a = frame.proj[2][2], b = frame.proj[2][3];
    return frame.cameraPos.w > 0.5 ? (b - depth) / a : b / (depth + a);
}

// How many pixels a place this far away is blurred across: none within half the range of the focus, then growing.
float blurAt(float z) {
    float off = abs(z - frame.focus.x) - frame.focus.y * 0.5;
    return saturate(off / max(frame.focus.y, 0.5)) * frame.focus.z;
}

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
float4 fsMain(VSOut i) : SV_Target {
    uint2 full;
    scene.GetDimensions(full.x, full.y);
    int2 size = int2(full), at = int2(i.position.xy);
    uint2 of; // the depth, which may be smaller (D-363)
    depths.GetDimensions(of.x, of.y);
    const float2 smaller = float2(of) / float2(full);
    float4 here = scene.Load(int3(at, 0));
    float zHere = ahead(depths.Load(int3(int2((float2(at) + 0.5) * smaller), 0)));
    float blurHere = blurAt(zHere);
    if (frame.focus.z < 0.5)
        return here;
    float3 sum = here.rgb;
    float weight = 1.0;
    for (int k = 1; k < kTaps; ++k) {
        float r = sqrt(float(k) / float(kTaps)) * frame.focus.z;
        float angle = float(k) * kGoldenAngle;
        int2 p = clamp(at + int2(round(float2(cos(angle), sin(angle)) * r)), 0, size - 1);
        float z = ahead(depths.Load(int3(int2((float2(p) + 0.5) * smaller), 0)));
        float blur = blurAt(z);
        // Behind what's here, a thing can't be blurred over it by more than what's here is.
        if (z > zHere) blur = min(blur, blurHere * 2.0);
        float w = saturate(blur - r + 1.0);
        sum += scene.Load(int3(p, 0)).rgb * w;
        weight += w;
    }
    return float4(sum / weight, here.a);
}
