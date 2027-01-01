// Sprites: six vertices each, pulled from `sprites` by SV_VertexID / 6. A batch is drawn with its first sprite's
// first vertex, so one uniform block serves every batch of a pass (D-146).
// Used for the 2D view (orthographic) and as world-space quads in 3D.

import common;
#ifdef AIR
import air;
#endif

struct SpriteFrame {
    float4x4 viewProj;
    float4 params; // x = alpha cutoff, y = 1 in the normal pass for tiles with a normal map, zw = 1 / target size
    float4 clip;     // vsUi only, when params.y is 1: a clip rectangle that's turned, and (the normal pass: where the picture is in the texture it shares, D-458)
    float4 clipTurn; // how: cosine, sine and move
};

// One sprite (64 bytes, mirrors SpriteInstance in Renderer.cpp).
struct SpriteData {
    float2 center;   // world units
    float2 size;     // world units (negative x = flipped)
    float4 uvRect;   // u0, v0, u1, v1
    float4 color;    // linear tint, straight alpha
    float2 rotDepth; // x = rotation (radians), y = depth (z)
    float emissive;  // 2D lighting: 0 takes the scene's light, 1 ignores it
    float normalMap; // 1: set 2 holds its normal map (the normal pass, D-278)
};

// Vertex pulling: sprites are read by index instead of through instance-rate vertex attributes. The vertex index
// must include the draw's first vertex: SV_VulkanVertexID is SPIR-V's raw VertexIndex (plain SV_VertexID subtracts
// the base) and Metal's [[vertex_id]], which counts from vertexStart too. So it finds the batch's sprites without a
// per-batch uniform (D-146).
[[vk::binding(0, 0)]] ConstantBuffer<SpriteFrame> frame;
[[vk::binding(1, 0)]] StructuredBuffer<SpriteData> sprites;
[[vk::binding(0, 1)]] Texture2D spriteTexture;
[[vk::binding(1, 1)]] SamplerState spriteSampler;
#ifdef AIR
[[vk::binding(0, 2)]] ConstantBuffer<FrameData> view3D;
[[vk::binding(1, 2)]] Texture2D mistPicture;
[[vk::binding(2, 2)]] SamplerState mistSampler;
#else
// 2D lighting: the light buffer for this view, or 1x1 white when it's unlit. In the normal pass (fsNormal), the
// sprite's normal map.
[[vk::binding(0, 2)]] Texture2D lightTexture;
[[vk::binding(1, 2)]] SamplerState lightSampler;
#endif
#ifdef CUSTOM_SET // a project's shader (D-354)
#include "custom.slangh"
#endif

struct VSOut {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    float4 color : COLOR;
    nointerpolation float emissive : TEXCOORD1;
    nointerpolation float4 turn : TEXCOORD2; // sin and cos of the rotation, and the flips (1 or -1): for its normals
    nointerpolation float normalMap : TEXCOORD3;
};

[shader("vertex")]
VSOut vsMain(uint vid : SV_VulkanVertexID) {
    SpriteData inst = sprites[vid / 6];
    // Two triangles: (0,0) (1,0) (1,1) / (0,0) (1,1) (0,1)
    const float2 corners[6] = { float2(0, 0), float2(1, 0), float2(1, 1), float2(0, 0), float2(1, 1), float2(0, 1) };
    const float2 c = corners[vid % 6];
    float2 local = (c - 0.5) * inst.size;
    float s = sin(inst.rotDepth.x), k = cos(inst.rotDepth.x);
    float2 world = inst.center + float2(local.x * k - local.y * s, local.x * s + local.y * k);
    VSOut o;
    o.position = mul(frame.viewProj, float4(world, inst.rotDepth.y, 1.0));
    // Texture v grows downward; quad y grows upward.
    o.uv = float2(lerp(inst.uvRect.x, inst.uvRect.z, c.x), lerp(inst.uvRect.w, inst.uvRect.y, c.y));
    o.color = inst.color;
    o.emissive = inst.emissive;
    o.turn = float4(s, k, inst.size.x < 0.0 ? -1.0 : 1.0, inst.size.y < 0.0 ? -1.0 : 1.0);
    o.normalMap = max(inst.normalMap, frame.params.y);
    return o;
}

// A sprite bent by its bones (D-299): a triangle's corner each, pulled from `sprites` by SV_VertexID itself. `center` is
// where it is in the world, uvRect.xy where in the texture, rotDepth.x how its part of the picture is turned and
// size.x whether it's flipped.
[shader("vertex")]
VSOut vsMesh(uint vid : SV_VulkanVertexID) {
    SpriteData inst = sprites[vid];
    VSOut o;
    o.position = mul(frame.viewProj, float4(inst.center, inst.rotDepth.y, 1.0));
    o.uv = inst.uvRect.xy;
    o.color = inst.color;
    o.emissive = inst.emissive;
    o.turn = float4(sin(inst.rotDepth.x), cos(inst.rotDepth.x), inst.size.x < 0.0 ? -1.0 : 1.0, 1.0);
    o.normalMap = inst.normalMap;
    return o;
}

// A color as it's seen: in the 2D light, or through the fog. `added`: it's added to the picture.
float3 seen(float3 color, float4 position, float emissive, float added) {
#ifdef AIR
    return throughAir(view3D, mistPicture, mistSampler, placeOfPixel(view3D, position), color, added);
#else
    return color * lerp(lightTexture.SampleLevel(lightSampler, position.xy * frame.params.zw, 0.0).rgb, float3(1.0), emissive);
#endif
}

#ifndef AIR
// The normal pass (D-278): each pixel's direction in the world, for the 2D light, written where the sprite would be
// drawn. A sprite without a normal map writes "none" (alpha 0), so a light treats it as before.
[shader("fragment")]
float4 fsNormal(VSOut i) : SV_Target {
    if (spriteTexture.Sample(spriteSampler, i.uv).a * i.color.a < 0.5)
        discard;
    if (i.normalMap < 0.5)
        return float4(0.0, 0.0, 0.0, 0.0);
    float3 n = lightTexture.Sample(lightSampler, (i.uv - frame.clip.xy) / (frame.clip.zw - frame.clip.xy)).xyz * 2.0 - 1.0; // it has a texture of its own
    n.xy *= i.turn.zw;                                                                      // flipped with the sprite
    n.xy = float2(n.x * i.turn.y - n.y * i.turn.x, n.x * i.turn.x + n.y * i.turn.y); // and turned with it
    return float4(normalize(n) * 0.5 + 0.5, 1.0);
}
#endif

float4 spriteColor(VSOut i, float added) {
    float4 texel = spriteTexture.Sample(spriteSampler, i.uv) * i.color;
    if (texel.a <= frame.params.x)
        discard;
    texel.rgb = seen(texel.rgb, i.position, i.emissive, added);
    return texel;
}
[shader("fragment")]
float4 fsMain(VSOut i) : SV_Target { return spriteColor(i, 0.0); }
#ifdef AIR
[shader("fragment")]
float4 fsAdded(VSOut i) : SV_Target { return spriteColor(i, 1.0); }
#endif

// Shapes (D-379): a shape is three records, the sprite's, this one and its gradient. vsShape draws a quad around it and fsShape works out how far each
// pixel is from its edge; a path's corners follow its records, and say it themselves.
struct ShapeData {
    float4 outlineColor;
    float kind, rounding, tips, inner; // Rectangle, Ellipse, Star, Inside, Line
    float outline, glow;               // half the line's width; how far it fades out past it
    float2 tiles;
    float2 extent;
    float noInnerGlow, pad;
};

ShapeData shapeAt(uint i) {
    const SpriteData r = sprites[i];
    ShapeData s;
    s.outlineColor = float4(r.center, r.size);
    s.kind = r.uvRect.x;
    s.rounding = r.uvRect.y;
    s.tips = r.uvRect.z;
    s.inner = r.uvRect.w;
    s.outline = r.color.x;
    s.glow = r.color.y;
    s.tiles = r.color.zw;
    s.extent = r.rotDepth;
    s.noInnerGlow = r.emissive;
    s.pad = 0.0;
    return s;
}

struct ShapeOut {
    float4 position : SV_Position;
    float2 local : TEXCOORD0; // vsShape: from its middle; vsPath: `across`
    float2 uv : TEXCOORD1;
    nointerpolation uint first : TEXCOORD2;
    float2 change : TEXCOORD3; // where in its gradient (D-461)
};

// The third record: where the gradient's middle is, how fast it changes, and which kind.
float2 changeAt(uint record, float2 at) {
    const SpriteData g = sprites[record];
    const float2 off = (at - g.center) * g.size;
    return g.uvRect.x < 1.5 ? float2(off.x + off.y + 0.5, 0.0) : off;
}

float2 placed(SpriteData inst, float2 local) {
    const float2 p = local * inst.size;
    const float s = sin(inst.rotDepth.x), k = cos(inst.rotDepth.x);
    return inst.center + float2(p.x * k - p.y * s, p.x * s + p.y * k);
}

[shader("vertex")]
ShapeOut vsShape(uint vid : SV_VulkanVertexID, uint first : SV_VulkanInstanceID) {
    const uint at = first + (vid / 6) * 3;
    const SpriteData inst = sprites[at];
    const ShapeData shape = shapeAt(at + 1);
    const float2 corners[6] = { float2(-1, -1), float2(1, -1), float2(1, 1), float2(-1, -1), float2(1, 1), float2(-1, 1) };
    // Room for the line, the glow and the pixel over which its edge ends.
    const float4 middle = mul(frame.viewProj, float4(inst.center, inst.rotDepth.y, 1.0));
    const float pixel = 2.0 * max(frame.params.z / max(length(frame.viewProj[0].xyz), 1e-9), frame.params.w / max(length(frame.viewProj[1].xyz), 1e-9)) * max(abs(middle.w), 1e-6);
    const float2 room = shape.outline + shape.glow + 2.0 * pixel / max(abs(inst.size), 1e-6);
    ShapeOut o;
    o.local = corners[vid % 6] * (shape.extent + room);
    o.position = mul(frame.viewProj, float4(placed(inst, o.local), inst.rotDepth.y, 1.0));
    o.uv = o.local * float2(shape.tiles.x, -shape.tiles.y);
    o.change = changeAt(at + 2, o.local);
    o.first = at;
    return o;
}

[shader("vertex")]
ShapeOut vsPath(uint vid : SV_VulkanVertexID, uint first : SV_VulkanInstanceID) {
    const SpriteData inst = sprites[first];
    const SpriteData two = sprites[vid / 2]; // corners of 32 bytes
    ShapeOut o;
    float2 at;
    if (vid % 2 == 0) {
        at = two.center;
        o.local = two.size;
        o.uv = two.uvRect.xy;
    } else {
        at = two.color.xy;
        o.local = two.color.zw;
        o.uv = two.rotDepth;
    }
    o.position = mul(frame.viewProj, float4(placed(inst, at), inst.rotDepth.y, 1.0));
    o.change = changeAt(first + 2, at);
    o.first = first;
    return o;
}

// How far a point is from the edge: below 0 inside.
float shapeDistance(ShapeData s, float2 p) {
    if (s.kind < 0.5) { // a rectangle, by the corner the point is nearest to
        const float2 q = abs(p) - s.extent + s.rounding;
        return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - s.rounding;
    }
    if (s.kind < 1.5) { // an ellipse: how far its formula is from 1, by how fast that changes here
        const float2 q = p / s.extent;
        const float l = length(q);
        return l < 1e-4 ? -min(s.extent.x, s.extent.y) : (l - 1.0) * l / length(q / s.extent);
    }
    // A star, turned and mirrored until the point is between a tip and the dent next to it; then the line between those.
    const float small = min(s.extent.x, s.extent.y), each = 3.14159265 / s.tips;
    const float2 q = p / s.extent;
    float a = atan2(q.x, q.y);
    a = abs(a - 2.0 * each * round(a / (2.0 * each)));
    const float2 at = length(q) * float2(cos(a), sin(a));
    const float dip = s.inner * cos(each);
    const float2 dent = dip * float2(cos(each), sin(each));
    const float side = dent.y / length(dent - float2(1.0, 0.0)); // from the middle to the line
    const float corner = min(s.rounding / small, side * 0.95), smaller = 1.0 - corner / side; // moved in, to grow again
    const float2 tip = float2(smaller, 0.0), way = dent * smaller - tip, from = at - tip;
    const float2 off = from - way * saturate(dot(from, way) / dot(way, way));
    const float inside = way.x * from.y - way.y * from.x; // which side of the line
    return (length(off) * (inside > 0.0 ? -1.0 : 1.0) - corner) * small;
}

float4 shapeColor(ShapeOut i) {
    const SpriteData inst = sprites[i.first];
    const ShapeData s = shapeAt(i.first + 1);
    const float2 dx = ddx(i.local), dy = ddy(i.local);
    // The texture, over and over inside its part of the page.
    const float2 sheet = inst.uvRect.zw - inst.uvRect.xy;
    const SpriteData g = sprites[i.first + 2];
    const float4 color1 = g.uvRect.x < 0.5 ? inst.color : lerp(inst.color, g.color, saturate(g.uvRect.x < 1.5 ? i.change.x : length(i.change)));
    float4 fill = spriteTexture.SampleGrad(spriteSampler, inst.uvRect.xy + frac(i.uv) * sheet, ddx(i.uv) * sheet, ddy(i.uv) * sheet) * color1;
    if (s.kind > 2.5 && s.kind < 3.5) { // a path's inside, or a strip: it ends over the pixel past its edge
        const float d = i.local.x, w = max(abs(dx.x) + abs(dy.x), 1e-9);
        const float glow = s.glow > 0.0 ? saturate(1.0 - d / s.glow) : 0.0;
        fill.a *= max(saturate(1.0 - d / w), glow * glow);
        return fill;
    }
    float w = max(max(length(dx), length(dy)), 1e-9);
    if (s.kind > 3.5) { // a line, with round ends
        const float d = length(float2(i.local.x, max(i.local.y, 0.0))) - i.uv.x; // half its width, here
        const float glow = s.glow > 0.0 && !(s.noInnerGlow > 0.5 && i.local.x < 0.0) ? saturate(1.0 - d / s.glow) : 0.0;
        const float thin = i.uv.y > 0.5 ? saturate(2.0 * i.uv.x / w) : 1.0; // one that ends in a tip
        return float4(s.outlineColor.rgb, s.outlineColor.a * max(saturate(0.5 - d / w) * thin, glow * glow));
    }
    const float d = shapeDistance(s, i.local), past = d - s.outline;
    if (s.kind > 1.5) // a star is measured before it's stretched
        w = max(abs(ddx(d)) + abs(ddy(d)), 1e-9);
    const float line = s.outline > 0.0 ? saturate(0.5 + (d + s.outline) / w) : 0.0;
    const float glow = s.glow > 0.0 ? saturate(1.0 - max(past, 0.0) / s.glow) : 0.0;
    const float a = lerp(fill.a, s.outlineColor.a, line);
    const float3 color = lerp(fill.rgb * fill.a, s.outlineColor.rgb * s.outlineColor.a, line) / max(a, 1e-6);
    return float4(color, a * max(saturate(0.5 - past / w), glow * glow));
}

float4 shapeSeen(ShapeOut i, float added) {
    float4 color = shapeColor(i);
    if (color.a <= 0.002)
        discard;
    color.rgb = seen(color.rgb, i.position, sprites[i.first].emissive, added);
    return color;
}
[shader("fragment")]
float4 fsShape(ShapeOut i) : SV_Target { return shapeSeen(i, 0.0); }
#ifdef AIR
[shader("fragment")]
float4 fsShapeAdded(ShapeOut i) : SV_Target { return shapeSeen(i, 1.0); }
#endif

[shader("fragment")]
float4 fsShapeNormal(ShapeOut i) : SV_Target { // no normals of its own: it hides those behind it
    if (shapeColor(i).a < 0.5)
        discard;
    return float4(0.0);
}

// Game UI (D-102): drawn last, straight onto the final image (8-bit, not sRGB), so the color is encoded here.
// No lighting, no alpha cutoff.
float3 encodeSrgb(float3 c) {
    float3 lo = c * 12.92;
    float3 hi = 1.055 * pow(c, 1.0 / 2.4) - 0.055;
    return select(c <= 0.0031308, lo, hi);
}

struct UiOut {
    float4 position : SV_Position;
    float2 at : TEXCOORD0;    // 0 to 1 across the quad, a little more where an edge is smoothed
    float2 pixel : TEXCOORD1; // on the screen
    float4 color : COLOR;
    nointerpolation float4 uvRect : TEXCOORD2;
    nointerpolation float2 size : TEXCOORD3;
    nointerpolation uint edges : TEXCOORD4;
};

// The UI's quads (D-102). One that's turned (D-440) is a pixel larger on the edges that end a shape, and fades out over it.
[shader("vertex")]
UiOut vsUi(uint vid : SV_VulkanVertexID) {
    const SpriteData inst = sprites[vid / 6];
    const float2 corners[6] = { float2(0, 0), float2(1, 0), float2(1, 1), float2(0, 0), float2(1, 1), float2(0, 1) };
    float2 c = corners[vid % 6];
    const uint edges = uint(inst.normalMap + 0.5);
    const float2 pixel = 1.0 / max(abs(inst.size), 1e-4);
    if (c.x < 0.5 && (edges & 1) != 0) c.x -= pixel.x;
    if (c.y < 0.5 && (edges & 2) != 0) c.y -= pixel.y;
    if (c.x > 0.5 && (edges & 4) != 0) c.x += pixel.x;
    if (c.y > 0.5 && (edges & 8) != 0) c.y += pixel.y;
    const float2 local = (c - 0.5) * inst.size;
    const float s = sin(inst.rotDepth.x), k = cos(inst.rotDepth.x);
    UiOut o;
    o.pixel = inst.center + float2(local.x * k - local.y * s, local.x * s + local.y * k);
    o.position = mul(frame.viewProj, float4(o.pixel, inst.rotDepth.y, 1.0));
    o.at = c;
    o.color = inst.color;
    o.uvRect = inst.uvRect;
    o.size = abs(inst.size);
    o.edges = edges;
    return o;
}

[shader("fragment")]
float4 fsUi(UiOut i) : SV_Target {
    const float2 at = i.edges != 0 ? saturate(i.at) : i.at;
    const float2 uv = float2(lerp(i.uvRect.x, i.uvRect.z, at.x), lerp(i.uvRect.w, i.uvRect.y, at.y));
    float4 texel = spriteTexture.Sample(spriteSampler, uv) * i.color;
    if ((i.edges & 1) != 0) texel.a *= saturate(i.at.x * i.size.x + 0.5);
    if ((i.edges & 2) != 0) texel.a *= saturate(i.at.y * i.size.y + 0.5);
    if ((i.edges & 4) != 0) texel.a *= saturate((1.0 - i.at.x) * i.size.x + 0.5);
    if ((i.edges & 8) != 0) texel.a *= saturate((1.0 - i.at.y) * i.size.y + 0.5);
    if (frame.params.y > 0.5) {
        const float2 p = i.pixel - frame.clipTurn.zw;
        const float2 q = float2(p.x * frame.clipTurn.x + p.y * frame.clipTurn.y, p.y * frame.clipTurn.x - p.x * frame.clipTurn.y) - frame.clip.xy;
        const float2 inside = saturate(q + 0.5) * saturate(frame.clip.zw - q + 0.5);
        texel.a *= inside.x * inside.y;
    }
    return float4(encodeSrgb(saturate(texel.rgb)), texel.a);
}
