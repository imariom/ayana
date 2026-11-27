// Procedural sky gradient drawn behind everything.

import common;

[[vk::binding(0, 0)]] ConstantBuffer<FrameData> frame;

struct VSOut {
    float4 position : SV_Position;
    float2 ndc : TEXCOORD0;
};

[shader("vertex")]
VSOut vsMain(uint vid : SV_VertexID) {
    VSOut o;
    float2 uv;
    o.position = fullscreenPosition(vid, uv);
    o.ndc = o.position.xy;
    return o;
}

[shader("fragment")]
float4 fsMain(VSOut i) : SV_Target {
    float4 farPoint = mul(frame.invViewProj, float4(i.ndc, 0.0, 1.0)); // reverse-Z: far = 0
    float3 dir = normalize(farPoint.xyz / farPoint.w - frame.cameraPos.xyz);
    float up = dir.y;
    float3 zenith = float3(0.07, 0.16, 0.38);
    float3 horizon = float3(0.38, 0.46, 0.56);
    float3 ground = float3(0.11, 0.115, 0.125);
    float3 color = up >= 0.0 ? lerp(horizon, zenith, pow(saturate(up), 0.55))
                             : lerp(horizon * 0.8, ground, pow(saturate(-up), 0.4));
    // Sun disc and glow.
    float3 sunDir = normalize(-frame.lightDir.xyz);
    float s = saturate(dot(dir, sunDir));
    color += frame.lightColor.rgb * (pow(s, 900.0) * 20.0 + pow(s, 12.0) * 0.25);
    return float4(color, 1.0);
}
