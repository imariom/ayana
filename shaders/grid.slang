// Infinite ground grid on the y = 0 plane (in a flat view from the side, on the upright plane across it), drawn as a fullscreen pass that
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
    bool flat = frame.cameraPos.w > 0.5;
    float3 facing = abs(dir);
    // The axis that the plane lies across: y, or in a flat view the one it looks along.
    int across = !flat || (facing.y >= facing.x && facing.y >= facing.z) ? 1 : facing.x > facing.z ? 0 : 2;
    float t = -nearP[across] / dir[across];
    if (t <= 0.0 || abs(dir[across]) < 1e-6)
        discard;
    float3 pos = nearP + t * dir;

    float4 clip = mul(frame.viewProj, float4(pos, 1.0));
    FSOut o;
    o.depth = clip.z / clip.w;

    float2 coord = across == 1 ? pos.xz : across == 0 ? pos.zy : pos.xy;
    float minor = gridLines(coord, 1.0);
    float major = gridLines(coord / 10.0, 1.5);
    float2 dAxis = fwidth(coord); // world units in a pixel
    if (flat) { // lines that come too close together fade
        float size = max(dAxis.x, dAxis.y);
        minor *= saturate(2.0 - size * 12.0);
        major *= saturate(2.0 - size * 1.2);
    }

    float3 color = float3(0.55, 0.57, 0.62);
    float alpha = max(minor * 0.45, major * 0.75);

    // Axis lines: X red, Y green, Z blue.
    static const float3 kRed = float3(1.0, 0.35, 0.35), kGreen = float3(0.35, 0.85, 0.40), kBlue = float3(0.30, 0.55, 1.0);
    float3 first = across == 0 ? kBlue : kRed, second = across == 1 ? kBlue : kGreen; // along coord.x and coord.y
    float firstAxis = 1.0 - min(abs(coord.y) / (dAxis.y * 1.5), 1.0);
    float secondAxis = 1.0 - min(abs(coord.x) / (dAxis.x * 1.5), 1.0);
    if (firstAxis > 0.0) { color = lerp(color, first, firstAxis); alpha = max(alpha, firstAxis * 0.9); }
    if (secondAxis > 0.0) { color = lerp(color, second, secondAxis); alpha = max(alpha, secondAxis * 0.9); }

    // Fade with distance from the camera and at grazing angles.
    float dist = length(pos - frame.cameraPos.xyz);
    float fade = flat ? 1.0 : saturate(1.0 - dist / 80.0);
    float viewAngle = abs(normalize(dir)[across]);
    alpha *= fade * saturate(viewAngle * 4.0);
    if (alpha <= 0.002)
        discard;
    o.color = float4(color, alpha);
    return o;
}
