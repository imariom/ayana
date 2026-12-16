// Lines as wide on the screen however far away: two triangles each, turned to the camera (debug drawing, TODO 2.11).

import common;

struct Line {
    float4 a; // w = width in pixels
    float4 b;
    float4 color;
};

[[vk::binding(0, 0)]] ConstantBuffer<FrameData> frame;
[[vk::binding(1, 0)]] StructuredBuffer<Line> lines; // a line each instance

struct VSOut {
    float4 position : SV_Position;
    nointerpolation float4 color : COLOR;
};

[shader("vertex")]
VSOut vsMain(uint vid : SV_VertexID, uint instance : SV_VulkanInstanceID) {
    Line l = lines[instance];
    VSOut o;
    o.color = l.color;
    float4 a = mul(frame.viewProj, float4(l.a.xyz, 1.0)), b = mul(frame.viewProj, float4(l.b.xyz, 1.0));
    // The part behind the camera is cut off: dividing by its w would turn it around.
    const float kNear = 1e-3;
    if (a.w < kNear && b.w < kNear) {
        o.position = float4(0.0, 0.0, -1.0, 1.0); // nowhere
        return o;
    }
    if (a.w < kNear) a = lerp(a, b, (kNear - a.w) / (b.w - a.w));
    if (b.w < kNear) b = lerp(b, a, (kNear - b.w) / (a.w - b.w));
    float2 size = frame.params.yz;
    float2 along = (b.xy / b.w - a.xy / a.w) * size;
    float len = length(along);
    along = len > 1e-4 ? along / len : float2(1.0, 0.0);
    float2 across = float2(-along.y, along.x);
    const uint corners[6] = {0, 1, 2, 2, 3, 0}; // a-, b-, b+, a+
    uint corner = corners[vid];
    bool second = corner == 1 || corner == 2;
    float side = corner >= 2 ? 1.0 : -1.0;
    float4 p = second ? b : a;
    p.xy += (across * side + along * (second ? 1.0 : -1.0)) * l.a.w / size * p.w; // half the width each way, and past the ends
    p.z *= 1.0005; // a little nearer, to win from the surface it lies on
    o.position = p;
    return o;
}

[shader("fragment")]
float4 fsMain(VSOut i) : SV_Target {
    return i.color;
}
