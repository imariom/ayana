// A line around what's selected in the editor's Scene view (D-471), over the finished picture.
import common;

[[vk::binding(0, 0)]] Texture2D<float> meshes; // depth: 0 where there's none of them
[[vk::binding(1, 0)]] Texture2D sprites;       // their alpha

struct Outline { // mirrors OutlineUniforms in SelectionOutline.cpp
    float4 color;  // as it's shown, in sRGB
    float4 params; // how wide it is in pixels; 1 if there are meshes, and sprites
};
[[vk::binding(0, 1)]] ConstantBuffer<Outline> outline;

[shader("vertex")]
float4 vsMain(uint vid : SV_VertexID) : SV_Position {
    float2 uv;
    return fullscreenPosition(vid, uv);
}

bool covered(int2 at, int2 size) {
    if (any(at < 0) || any(at >= size)) return false;
    if (outline.params.y > 0.0 && meshes.Load(int3(at, 0)) > 0.0) return true;
    return outline.params.z > 0.0 && sprites.Load(int3(at, 0)).a > 0.25;
}

[shader("fragment")]
float4 fsMain(float4 position : SV_Position) : SV_Target {
    uint2 size;
    if (outline.params.y > 0.0) meshes.GetDimensions(size.x, size.y);
    else sprites.GetDimensions(size.x, size.y);
    const int2 here = int2(position.xy);
    if (covered(here, int2(size))) discard; // outside of it only
    const float width = outline.params.x;
    const int reach = int(ceil(width));
    float nearest = 1e9;
    for (int y = -reach; y <= reach; ++y)
        for (int x = -reach; x <= reach; ++x) {
            const float away = length(float2(x, y));
            if (away < nearest && away < width + 1.0 && covered(here + int2(x, y), int2(size))) nearest = away;
        }
    const float alpha = saturate(width + 0.5 - nearest);
    if (alpha <= 0.0) discard;
    return float4(outline.color.rgb, outline.color.a * alpha);
}
