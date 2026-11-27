// Infinite ground grid on the y = 0 plane, drawn as a fullscreen pass that
// intersects each pixel's view ray with the plane and writes real depth.

import common;

[[vk::binding(0, 0)]] ConstantBuffer<FrameData> frame;

struct VSOut {
    float4 position : SV_Position;
    float2 ndc : TEXCOORD0;
};

struct FSOut {
    float4 color : SV_Target;
    float depth : SV_Depth;
};

[shader("vertex")]
VSOut vsMain(uint vid : SV_VertexID) {
    VSOut o;
    float2 uv;
    o.position = fullscreenPosition(vid, uv);
    o.ndc = o.position.xy;
    return o;
}

float3 unproject(float2 ndc, float z) {
    float4 p = mul(frame.invViewProj, float4(ndc, z, 1.0));
    return p.xyz / p.w;
}

float gridLines(float2 coord, float lineWidth) {
    float2 d = fwidth(coord);
    float2 g = abs(frac(coord - 0.5) - 0.5) / (d * lineWidth);
    return 1.0 - min(min(g.x, g.y), 1.0);
}

[shader("fragment")]
FSOut fsMain(VSOut i) {
    float3 nearP = unproject(i.ndc, 1.0); // reverse-Z: near = 1
    float3 farP = unproject(i.ndc, 0.0001);
    float3 dir = farP - nearP;
    float t = -nearP.y / dir.y;
    if (t <= 0.0 || abs(dir.y) < 1e-6)
        discard;
    float3 pos = nearP + t * dir;

    float4 clip = mul(frame.viewProj, float4(pos, 1.0));
    FSOut o;
    o.depth = clip.z / clip.w;

    float2 coord = pos.xz;
    float minor = gridLines(coord, 1.0);
    float major = gridLines(coord / 10.0, 1.5);

    float3 color = float3(0.55, 0.57, 0.62);
    float alpha = max(minor * 0.45, major * 0.75);

    // Axis lines: X axis (z = 0) red, Z axis (x = 0) blue.
    float2 dAxis = fwidth(coord);
    float xAxis = 1.0 - min(abs(pos.z) / (dAxis.y * 1.5), 1.0);
    float zAxis = 1.0 - min(abs(pos.x) / (dAxis.x * 1.5), 1.0);
    if (xAxis > 0.0) { color = lerp(color, float3(1.0, 0.35, 0.35), xAxis); alpha = max(alpha, xAxis * 0.9); }
    if (zAxis > 0.0) { color = lerp(color, float3(0.30, 0.55, 1.0), zAxis); alpha = max(alpha, zAxis * 0.9); }

    // Fade with distance from the camera and at grazing angles.
    float dist = length(pos - frame.cameraPos.xyz);
    float fade = saturate(1.0 - dist / 80.0);
    float viewAngle = abs(normalize(dir).y);
    alpha *= fade * saturate(viewAngle * 4.0);
    if (alpha <= 0.002)
        discard;
    o.color = float4(color, alpha);
    return o;
}
