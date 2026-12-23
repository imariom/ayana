// What falls from the sky (D-369): rain, the splashes where it lands, and snow. Nothing is stored: each drop has its place in a box around the camera, which repeats,
// and how far everything has fallen moves them all. sunShadows' last layer is what's under the open sky, seen from straight above: nothing falls below that.

import common;

[[vk::binding(0, 0)]] ConstantBuffer<FrameData> frame;
[[vk::binding(0, 1)]] Texture2DArray<float> sunShadows;

static const float3 kBox = float3(28.0, 18.0, 28.0); // render::kWeatherBox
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

// The height of what's under the open sky at a place, and whether the map knows it.
bool ground(float2 xz, out float height) {
    float2 uv = mul(frame.above, float4(xz.x, 0.0, xz.y, 1.0)).xy;
    height = -1e6;
    if (any(uv < 0.0) || any(uv > 1.0)) return false;
    uint w, h, layers;
    sunShadows.GetDimensions(w, h, layers);
    float depth = sunShadows.Load(int4(int2(uv * float2(w, h)), int(frame.weather.w) - 1, 0));
    if (depth <= 0.0) return false; // nothing there
    height = (depth - frame.above[2].w) / frame.above[2].y;
    return true;
}

VSOut nothing() {
    VSOut o;
    o.position = float4(2.0, 2.0, 2.0, 1.0);
    o.uv = float2(0.0);
    o.color = float4(0.0);
    return o;
}

// The middle of the box: before the camera, as what's behind it isn't seen.
float3 corner() { return frame.cameraPos.xyz - frame.view[2].xyz * float3(9.0, 0.0, 9.0) - kBox * float3(0.5, 0.4, 0.5); }

float3 lightOn(float3 way) { // drops and flakes catch light from all sides, and more with the sun behind them
    float3 sun = frame.lightColor.rgb * frame.lightDir.w;
    return 0.05 + lerp(frame.groundColor.rgb, frame.skyColor.rgb, 0.7) + sun * (0.12 + 0.5 * pow(saturate(dot(way, frame.lightDir.xyz)), 4.0));
}

float seen(float3 light) { return saturate(dot(light, float3(0.2, 0.7, 0.1)) * 7.0); } // lamps don't light what falls, so in the dark it's faint rather than black

[shader("vertex")]
VSOut vsRain(uint vid : SV_VertexID) {
    float3 c = corner(), p = c + frac(chances(vid / 6) + (frame.rainCome.xyz - c) / kBox) * kBox;
    float height;
    if (ground(p.xz, height) && p.y < height) return nothing();
    float3 eye = p - frame.cameraPos.xyz;
    float away = length(eye);
    if (away < 0.6) return nothing();
    float3 along = normalize(frame.rain.xyz), side = normalize(cross(along, eye / away));
    float pixel = 2.0 * away / (frame.proj[1][1] * frame.params.z), thick = max(0.0035, pixel * 0.5); // never thinner than a pixel, but fainter
    float2 q = kCorners[vid % 6];
    p += along * (q.y * 0.42) + side * (q.x * thick);
    VSOut o;
    o.position = mul(frame.viewProj, float4(p, 1.0));
    o.uv = q;
    float edge = saturate((kBox.x * 0.5 + 5.0 - away) / 6.0) * smoothstep(0.6, 1.6, away); // it fades out towards the box's sides
    o.color = float4(lightOn(eye / away) * 1.25, 0.34 * seen(lightOn(eye / away)) * edge * 0.0035 / thick * saturate(frame.rain.w * 2.0));
    return o;
}
[shader("fragment")]
float4 fsRain(VSOut i) : SV_Target {
    return float4(i.color.rgb, i.color.a * (1.0 - i.uv.x * i.uv.x) * sin(saturate(i.uv.y) * PI));
}

// Where drops land: a small crown of water, somewhere else each time.
[shader("vertex")]
VSOut vsSplash(uint vid : SV_VertexID) {
    uint i = vid / 6;
    float3 own = chances(i);
    float t = frame.params.x * 3.2 + own.z, turn = floor(t), age = t - turn;
    float2 at = chances(i * 7919u + uint(int(turn)) * 104729u).xy * 20.0, low = frame.cameraPos.xz - frame.view[2].xz * 7.0 - 10.0;
    float2 xz = low + frac((at - low) / 20.0) * 20.0;
    float height;
    if (!ground(xz, height)) return nothing();
    float3 p = float3(xz.x, height, xz.y), eye = p - frame.cameraPos.xyz;
    float away = length(eye);
    if (away < 0.5) return nothing();
    float2 q = kCorners[vid % 6];
    float size = 0.02 + 0.045 * age;
    p += normalize(cross(float3(0, 1, 0), eye / away)) * (q.x * size) + float3(0.0, 1.0, 0.0) * (q.y * size * (1.1 - age) * 1.5 + 0.004);
    VSOut o;
    o.position = mul(frame.viewProj, float4(p, 1.0));
    o.uv = q;
    o.color = float4(lightOn(eye / away) * 1.2, 0.32 * seen(lightOn(eye / away)) * (1.0 - age) * saturate((12.0 - away) / 4.0));
    return o;
}
[shader("fragment")]
float4 fsSplash(VSOut i) : SV_Target {
    float rim = abs(i.uv.x) * 0.9 + 0.1, crown = smoothstep(0.35, 0.95, rim) * (1.0 - smoothstep(0.5, 1.0, i.uv.y)) + (1.0 - smoothstep(0.0, 0.3, i.uv.y)) * 0.6;
    return float4(i.color.rgb, i.color.a * crown * (1.0 - smoothstep(0.9, 1.0, abs(i.uv.x))));
}

[shader("vertex")]
VSOut vsSnow(uint vid : SV_VertexID) {
    uint i = vid / 6;
    float3 own = chances(i), more = chances(i + 500009u);
    float t = frame.params.x;
    float3 sway = float3(sin(t * (0.8 + more.x) + more.y * 6.28), 0.0, cos(t * (0.7 + more.y) + more.z * 6.28)) * (0.15 + 0.25 * more.z);
    float3 c = corner(), p = c + frac(own + (frame.snowCome.xyz + sway - c) / kBox) * kBox;
    float height;
    if (ground(p.xz, height) && p.y < height) return nothing();
    float3 eye = p - frame.cameraPos.xyz;
    float away = length(eye);
    if (away < 0.5) return nothing();
    float size = lerp(0.011, 0.028, more.x * more.x), pixel = 2.0 * away / (frame.proj[1][1] * frame.params.z), drawn = max(size, pixel * 0.7);
    float2 q = kCorners[vid % 6] * float2(1.0, 2.0) - float2(0.0, 1.0);
    p += (frame.view[0].xyz * q.x + frame.view[1].xyz * q.y) * drawn;
    VSOut o;
    o.position = mul(frame.viewProj, float4(p, 1.0));
    o.uv = q;
    float edge = saturate((kBox.x * 0.5 + 6.0 - away) / 6.0) * smoothstep(0.5, 1.2, away);
    o.color = float4(lightOn(eye / away) * 1.6, 0.9 * seen(lightOn(eye / away)) * edge * (size * size) / (drawn * drawn));
    return o;
}
[shader("fragment")]
float4 fsSnow(VSOut i) : SV_Target {
    return float4(i.color.rgb, i.color.a * (1.0 - smoothstep(0.35, 1.0, length(i.uv))));
}
