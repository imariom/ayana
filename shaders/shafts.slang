// The sun's rays between what stands before it (D-255): from each pixel towards the sun in the picture, how much open sky there is.

import common;

struct ShaftParams {
    float4 sun;   // xy = its place in the picture (0 to 1, down), z = the picture's width / height
    float4 color; // rgb, the strength in it
};

[[vk::binding(0, 0)]] Texture2D source; // the scene; its alpha is 0 where the sky shows
[[vk::binding(1, 0)]] SamplerState linearSampler;
[[vk::binding(0, 1)]] ConstantBuffer<ShaftParams> shafts;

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
    const int kSteps = 40;
    float2 step = (shafts.sun.xy - i.uv) / float(kSteps);
    float jitter = frac(52.9829189 * frac(dot(i.position.xy, float2(0.06711056, 0.00583715)))); // hides the steps
    float light = 0.0;
    for (int k = 0; k < kSteps; ++k) {
        float2 at = i.uv + step * (float(k) + jitter);
        if (any(at < 0.0) || any(at > 1.0)) continue;
        float2 off = (at - shafts.sun.xy) * float2(shafts.sun.z, 1.0);
        light += saturate(1.0 - source.SampleLevel(linearSampler, at, 0.0).a) * exp(-dot(off, off) * 6.0);
    }
    float2 away = (i.uv - shafts.sun.xy) * float2(shafts.sun.z, 1.0);
    return float4(shafts.color.rgb * (light / float(kSteps) * exp(-dot(away, away) * 0.9)), 1.0);
}

// Onto the scene, smoothed: it was worked out at half size.
[shader("fragment")]
float4 fsAdd(VSOut i) : SV_Target {
    float w, h;
    source.GetDimensions(w, h);
    float2 t = 1.0 / float2(w, h);
    float3 c = float3(0.0);
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x) c += source.SampleLevel(linearSampler, i.uv + float2(x, y) * t, 0.0).rgb;
    return float4(c / 9.0, 1.0);
}
