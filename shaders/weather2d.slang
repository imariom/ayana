// Weather in a 2D view (TODO 9.3 c, D-447): rain, where it lands, snow, and what lies on the ground. Nothing is stored: each drop has its place in a box that
// repeats over the world, and how far everything has fallen moves them all. `heights` says how high the highest thing is in each column of the view:
// x along the way the rain comes down, so that a roof keeps dry what's behind it in the wind, y along the snow's; z straight up, of what stands still.

import common;

struct Weather2D {
    float4x4 viewProj;
    float4 view;   // what's seen of the world: left, bottom, right, top
    float4 roof;   // x = the first column's place, y = columns a unit, z = how many, w = the first one's index
    float4 ground; // the same straight up; z = which of a column's heights stop what falls: 0 the rain's, 1 the snow's
    float4 fall;   // xy = how far it has fallen, z = how much it leans: a drop keeps x + z * y, w = how much falls
    float4 look;   // x = size, y = time, z = pixels a unit, w = 1: seen from above
    float4 tiles;  // xy = the first box, z = boxes across, w = drops in each
    float4 cover;  // x = wet, y = white, zw = 1 / the view's size in pixels
};
[[vk::binding(0, 0)]] ConstantBuffer<Weather2D> weather;
[[vk::binding(1, 0)]] StructuredBuffer<float4> heights;
[[vk::binding(0, 1)]] Texture2D lightTexture;
[[vk::binding(1, 1)]] SamplerState lightSampler;

static const float2 kBox = float2(28.0, 18.0); // render::kWeatherBox
static const float kNothing = -1e8;
static const float2 kCorners[6] = { float2(-1, 0), float2(1, 0), float2(1, 1), float2(-1, 0), float2(1, 1), float2(-1, 1) };

struct VSOut {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    nointerpolation float4 color : COLOR;
};

float3 chances(uint i) { // 0 to 1
    uint3 h = uint3(i * 1664525u + 1013904223u, i * 22695477u + 12345u, i * 1103515245u + 7919u);
    h ^= h >> 15;
    h *= 2246822519u;
    h ^= h >> 13;
    h *= 3266489917u;
    h ^= h >> 16;
    return float3(h >> 8) / 16777216.0;
}

float roofAt(float2 p) {
    const float c = floor((p.x + weather.fall.z * p.y - weather.roof.x) * weather.roof.y);
    if (c < 0.0 || c >= weather.roof.z) return kNothing;
    const float4 h = heights[uint(weather.roof.w + c)];
    return weather.ground.z > 0.0 ? h.y : h.x;
}
float groundAt(float x) {
    const float c = clamp((x - weather.ground.x) * weather.ground.y - 0.5, 0.0, weather.roof.z - 1.001), whole = floor(c);
    const uint i = uint(weather.ground.w + whole);
    const float a = heights[i].z, b = heights[i + 1].z;
    if (abs(a - b) * weather.ground.y > 4.0) return c - whole < 0.5 ? a : b; // a step, not a slope
    return lerp(a, b, c - whole);
}

VSOut nothing() {
    VSOut o;
    o.position = float4(2.0, 2.0, 2.0, 1.0);
    o.uv = float2(0.0);
    o.color = float4(0.0);
    return o;
}
VSOut corner(float2 p, float2 uv, float4 color) {
    VSOut o;
    o.position = mul(weather.viewProj, float4(p, 0.0, 1.0));
    o.uv = uv;
    o.color = color;
    return o;
}
float3 lit(float4 position) { return lightTexture.SampleLevel(lightSampler, position.xy * weather.cover.zw, 0.0).rgb; } // the lamps light what falls

// The drop's own number, and its place in the world.
float2 placeOf(uint i, out float3 own) {
    const uint each = uint(weather.tiles.w), tile = i / each, across = uint(weather.tiles.z);
    own = chances(i % each);
    return (weather.tiles.xy + float2(tile % across, tile / across) + frac(own.xy + weather.fall.xy / kBox)) * kBox * weather.look.x;
}

[shader("vertex")]
VSOut vsRain(uint vid : SV_VertexID) {
    float3 own;
    float2 p = placeOf(vid / 6, own);
    const float size = weather.look.x, near = lerp(0.45, 1.0, own.z * own.z), thick = 0.017 * size * near, drawn = max(thick, 0.55 / weather.look.z);
    float2 up = normalize(float2(-weather.fall.z, 1.0)); // where it came from
    float tall = 0.62 * size * near, shown = 0.62 * near;
    if (weather.look.w > 0.0) { // seen from above, each falls to a place of its own
        const float t = weather.look.y * 2.6 + own.z * 7.0, age = t - floor(t);
        p = (floor(p / (kBox * size)) + frac(own.xy + chances(uint(int(floor(t))) * 7919u).xy)) * kBox * size + up * ((1.0 - age) * 3.5 * size);
        tall *= 0.6;
        shown *= smoothstep(0.0, 0.3, age);
    } else if (p.y < roofAt(p)) {
        return nothing();
    }
    const float2 q = kCorners[vid % 6];
    return corner(p + up * (q.y * tall) + float2(up.y, -up.x) * (q.x * drawn), q, float4(0.72, 0.8, 0.92, shown * thick / drawn));
}
[shader("fragment")]
float4 fsRain(VSOut i) : SV_Target {
    return float4(i.color.rgb * (lit(i.position) + 0.03), i.color.a * (1.0 - i.uv.x * i.uv.x) * saturate(1.0 - i.uv.y) * smoothstep(0.0, 0.08, i.uv.y));
}

static const uint kSplashes = 7; // in a unit's width; from above, in a box of 4 x 4 units

[shader("vertex")]
VSOut vsSplash(uint vid : SV_VertexID) {
    const uint i = vid / 6;
    const float size = weather.look.x;
    const float2 q = kCorners[vid % 6];
    if (weather.look.w > 0.0) {
        const uint across = uint(ceil((weather.view.z - weather.view.x) / (4.0 * size))) + 1, cell = i / kSplashes;
        const int2 c = int2(floor(weather.view.xy / (4.0 * size))) + int2(int(cell % across), int(cell / across));
        const uint own = uint(c.x * 73856093) ^ uint(c.y * 19349663) ^ (i % kSplashes) * 83492791u;
        const float t = weather.look.y * 1.7 + chances(own).z, turn = floor(t), age = t - turn;
        const float3 now = chances(own + uint(int(turn)) * 104729u);
        const float reach = (0.05 + 0.22 * age) * size;
        return corner((float2(c) + now.xy) * 4.0 * size + float2(q.x, (q.y * 2.0 - 1.0) * 0.7) * reach, float2(q.x, q.y * 2.0 - 1.0), float4(0.8, 0.87, 0.97, 0.3 * (1.0 - age)));
    }
    const int cell = int(floor(weather.roof.x / size)) + int(i / kSplashes);
    const uint own = uint(cell * 73856093) ^ (i % kSplashes) * 83492791u;
    const float t = weather.look.y * 3.4 + chances(own).z, turn = floor(t), age = t - turn;
    const float along = (float(cell) + chances(own + uint(int(turn)) * 104729u).x) * size;
    const float height = roofAt(float2(along, 0.0));
    if (height < weather.view.y - 0.5 || height > weather.view.w) return nothing();
    const float wide = (0.03 + 0.085 * age) * size;
    return corner(float2(along - weather.fall.z * height, height) + float2(q.x * wide, q.y * wide * (1.15 - age) * 1.5), q, float4(0.8, 0.87, 0.97, 0.5 * (1.0 - age)));
}
[shader("fragment")]
float4 fsSplash(VSOut i) : SV_Target {
    float shape;
    if (weather.look.w > 0.0) {
        const float away = length(i.uv);
        shape = smoothstep(0.6, 0.85, away) * (1.0 - smoothstep(0.88, 1.0, away));
    } else {
        const float rim = abs(i.uv.x);
        shape = (smoothstep(0.35, 0.9, rim) * (1.0 - smoothstep(0.5, 1.0, i.uv.y)) + (1.0 - smoothstep(0.0, 0.3, i.uv.y)) * 0.6) * (1.0 - smoothstep(0.9, 1.0, rim));
    }
    return float4(i.color.rgb * (lit(i.position) + 0.03), i.color.a * shape);
}

[shader("vertex")]
VSOut vsSnow(uint vid : SV_VertexID) {
    const uint i = vid / 6;
    float3 own;
    float2 p = placeOf(i, own);
    const float3 more = chances(i % uint(weather.tiles.w) + 500009u);
    const float t = weather.look.y, size = weather.look.x;
    p.x += sin(t * (0.8 + more.x) + more.y * 6.28) * (0.12 + 0.25 * more.z) * size;
    if (weather.look.w <= 0.0 && p.y < roofAt(p)) return nothing();
    const float large = lerp(0.02, 0.055, more.x * more.x) * size, drawn = max(large, 0.7 / weather.look.z);
    const float2 q = kCorners[vid % 6] * float2(1.0, 2.0) - float2(0.0, 1.0);
    return corner(p + q * drawn, q, float4(0.93, 0.96, 1.0, lerp(0.5, 0.95, more.x) * (large * large) / (drawn * drawn)));
}
[shader("fragment")]
float4 fsSnow(VSOut i) : SV_Target {
    return float4(i.color.rgb * (lit(i.position) + 0.03), i.color.a * (1.0 - smoothstep(0.35, 1.0, length(i.uv))));
}

// --- What lies on the ground ---

float bumps(float x) {
    const float cell = floor(x), f = x - cell;
    return lerp(chances(uint(int(cell) + 100000)).x, chances(uint(int(cell) + 100001)).x, f * f * (3.0 - 2.0 * f));
}

[shader("vertex")]
VSOut vsGround(uint vid : SV_VertexID) {
    const float2 q = kCorners[vid % 6], uv = float2(q.x * 0.5 + 0.5, q.y);
    return corner(lerp(weather.view.xy, weather.view.zw, uv), lerp(weather.view.xy, weather.view.zw, uv), float4(1.0));
}
[shader("fragment")]
float4 fsGround(VSOut i) : SV_Target {
    const float2 p = i.uv;
    const float size = weather.look.x, pixel = 1.0 / weather.look.z, top = groundAt(p.x), white = weather.cover.y;
    float4 color = float4(0.0);
    if (top < weather.view.y - size || abs(p.y - top) > size) return color;
    const float below = top - p.y;
    // Wet: darker for a little way down, with the sky's shine along the edge.
    if (weather.cover.x > 0.0 && below > 0.0) {
        color = float4(0.0, 0.0, 0.0, 0.34 * weather.cover.x * (1.0 - smoothstep(0.0, 0.32 * size, below)));
        const float shine = weather.cover.x * (1.0 - smoothstep(0.02 * size, 0.02 * size + max(0.03 * size, pixel), below)) * smoothstep(0.35, 0.6, bumps(p.x * 2.3 / size));
        color = lerp(color, float4(0.75, 0.83, 0.95, 0.55), shine);
    }
    if (white > 0.0) {
        // As high as it has snowed, lower towards where the ground ends.
        float high = (0.09 + 0.07 * bumps(p.x * 1.3 / size) + 0.03 * bumps(p.x * 4.1 / size)) * size * white;
        for (int s = 1; s <= 4; ++s) {
            const float beside = float(s) * 0.045 * size;
            if (min(groundAt(p.x - beside), groundAt(p.x + beside)) < top - 0.25 * size) {
                high *= sqrt(saturate((float(s) - 0.4) / 4.6));
                break;
            }
        }
        const float hangs = (0.05 + 0.07 * bumps(p.x * 5.7 / size + 40.0)) * size * white; // over the edge
        const float in_ = saturate((high + below) / pixel + 0.5) * saturate((hangs - below) / pixel + 0.5);
        const float shade = saturate((high + below) / max(high + hangs, 1e-4)); // 0 at its top
        color = lerp(color, float4(lerp(float3(0.95, 0.98, 1.0), float3(0.62, 0.72, 0.88), shade * shade), 1.0), in_ * smoothstep(0.0, 0.15, white));
    }
    return float4(color.rgb * lit(i.position), color.a);
}
