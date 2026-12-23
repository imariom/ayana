// A landscape's ground (D-367): four layers, painted. The engine's own: a Terrain's chunks are drawn with it.
//@ mesh
//@ vector look0 = 1 1 1 0.25
//@ vector look1 = 1 1 1 0.25
//@ vector look2 = 1 1 1 0.25
//@ vector look3 = 1 1 1 0.25
//@ vector rough = 0.9 0.9 0.9 0.9
//@ vector bumps = 0 0 0 0
//@ vector more = 65 0.5 0.12 0
//@ texture color0
//@ texture color1
//@ texture color2
//@ texture color3

// look: a layer's color, and how often its pictures repeat in a unit. more: the points along a side, how softly layers meet, how uneven the color is.
// The material's own color texture says how much of each layer there is, and its other four are the layers' normal maps.

struct Way { float2 at, dx, dy; }; // a place in the pictures, and how fast it changes from pixel to pixel
Way way(float2 at) {
    Way w;
    float grow = exp2(frame.post.w); // D-363
    w.at = at, w.dx = ddx(at) * grow, w.dy = ddy(at) * grow;
    return w;
}
Way times(Way w, float by) { w.at *= by, w.dx *= by, w.dy *= by; return w; }

float3 colorOf(int layer, Way w) {
    switch (layer) {
    case 0: return color0.SampleGrad(customSampler, w.at, w.dx, w.dy).rgb;
    case 1: return color1.SampleGrad(customSampler, w.at, w.dx, w.dy).rgb;
    case 2: return color2.SampleGrad(customSampler, w.at, w.dx, w.dy).rgb;
    default: return color3.SampleGrad(customSampler, w.at, w.dx, w.dy).rgb;
    }
}
float2 bumpOf(int layer, Way w) { // right and up
    float2 n;
    switch (layer) {
    case 0: n = metallicRoughnessMap.SampleGrad(mapSampler, w.at, w.dx, w.dy).rg; break;
    case 1: n = normalMap.SampleGrad(mapSampler, w.at, w.dx, w.dy).rg; break;
    case 2: n = emissiveMap.SampleGrad(mapSampler, w.at, w.dx, w.dy).rg; break;
    default: n = occlusionMap.SampleGrad(mapSampler, w.at, w.dx, w.dy).rg; break;
    }
    return n * 2.0 - 1.0;
}

void surface(inout Surface s) {
    float points = settings.more.x;
    float4 there = baseColorMap.SampleLevel(mapSampler, (s.uv * (points - 1.0) + 0.5) / points, 0.0);
    float4 looks[4] = {settings.look0, settings.look1, settings.look2, settings.look3};
    float3 N = s.normal, p = s.worldPos;
    // From above on the flat, and from the sides where it's steep, so that nothing is stretched down a cliff.
    float3 side = pow(abs(N), float3(6.0));
    side = side / (side.x + side.y + side.z);
    float cliff = smoothstep(0.02, 0.2, 1.0 - side.y);
    Way top = way(p.xz), east = way(float2(p.z, -p.y)), south = way(float2(p.x, -p.y));

    float3 colors[4], bends[4];
    float heights[4], highest = 0.0;
    for (int i = 0; i < 4; ++i) {
        colors[i] = float3(0.0), bends[i] = float3(0.0), heights[i] = 0.0;
        if (there[i] < 0.004) continue;
        float often = looks[i].w, bump = settings.bumps[i];
        Way t = times(top, often);
        float3 c = colorOf(i, t), bend = float3(0.0);
        if (bump > 0.0) {
            float2 b = bumpOf(i, t);
            bend = float3(b.x, 0.0, -b.y);
        }
        if (cliff > 0.0) {
            Way e = times(east, often), o = times(south, often);
            float3 weights = lerp(float3(0.0, 1.0, 0.0), side, cliff);
            c = c * weights.y + colorOf(i, e) * weights.x + colorOf(i, o) * weights.z;
            if (bump > 0.0) {
                float2 b = bumpOf(i, e), q = bumpOf(i, o);
                bend = bend * weights.y + float3(0.0, b.y, b.x) * weights.x + float3(q.x, q.y, 0.0) * weights.z;
            }
        }
        colors[i] = c * looks[i].rgb;
        bends[i] = bend * bump;
        // Brighter parts of a picture stand higher, so that stones show through the grass before the soil does.
        heights[i] = there[i] + brightness(c) * 0.5 * min(there[i] * 4.0, 1.0);
        highest = max(highest, heights[i]);
    }
    float depth = lerp(0.04, 0.9, settings.more.y), sum = 0.0, rough = 0.0;
    float3 color = float3(0.0), bend = float3(0.0);
    for (int k = 0; k < 4; ++k) {
        if (there[k] < 0.004) continue;
        float part = max(heights[k] - highest + depth, 0.0) * there[k];
        color += colors[k] * part, bend += bends[k] * part, rough += settings.rough[k] * part;
        sum += part;
    }
    sum = max(sum, 1e-5);
    float uneven = (clouds(p.xz * 0.045) - 0.5) * 2.0 * settings.more.z;
    s.color = color / sum * (1.0 + uneven);
    s.normal = normalize(N + bend / sum);
    s.metallic = 0.0;
    s.roughness = rough / sum;
    s.occlusion = 1.0;
    s.emissive = float3(0.0);
    s.alpha = 1.0;
}
