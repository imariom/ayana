// 2D editor grid: lines every cell in world units, major lines every 8 cells,
// X axis red and Y axis green, and up close faint lines between the art's pixels. Drawn over the sprites with alpha blending.

import common;

struct Grid2DFrame {
    float4x4 invViewProj;
    float4 params;   // x = cell size (world units), y = world units per screen pixel, z = art pixel size, w = art pixel lines' strength
    float4 color;    // rgb line color, a = opacity
    float4 cells;    // x = 1 with the cells and axes, 0 = the art pixels only
};

[[vk::binding(0, 0)]] ConstantBuffer<Grid2DFrame> grid;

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

float lines(float2 coord, float width) {
    float2 d = fwidth(coord);
    float2 g = abs(frac(coord - 0.5) - 0.5) / (d * width);
    return 1.0 - min(min(g.x, g.y), 1.0);
}

[shader("fragment")]
float4 fsMain(VSOut i) : SV_Target {
    float4 w = mul(grid.invViewProj, float4(i.ndc, 0.5, 1.0));
    float2 p = w.xy / w.w;
    float cell = grid.params.x;
    float minor = lines(p / cell, 1.0);
    float major = lines(p / (cell * 8.0), 1.4);
    // Hide minor lines when cells get smaller than ~6 px.
    float minorFade = saturate((cell / grid.params.y - 4.0) / 4.0);
    float alpha = max(minor * 0.30 * minorFade, major * 0.55) * grid.cells.x;
    if (grid.params.w > 0.0)
        alpha = max(alpha, lines(p / grid.params.z, 1.0) * 0.16 * grid.params.w);
    alpha *= grid.color.a;
    float3 color = grid.color.rgb;
    float2 px = fwidth(p);
    float xAxis = (1.0 - min(abs(p.y) / (px.y * 1.5), 1.0)) * grid.cells.x;
    float yAxis = (1.0 - min(abs(p.x) / (px.x * 1.5), 1.0)) * grid.cells.x;
    if (xAxis > 0.0) { color = lerp(color, float3(1.0, 0.35, 0.35), xAxis); alpha = max(alpha, xAxis * 0.9); }
    if (yAxis > 0.0) { color = lerp(color, float3(0.36, 0.89, 0.49), yAxis); alpha = max(alpha, yAxis * 0.9); }
    if (alpha <= 0.002)
        discard;
    return float4(color, alpha);
}
