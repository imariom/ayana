// GPU particles in 3D (TODO 4.12, D-287). Each emitter has a ring of particles on the GPU: csEmit writes this frame's
// new ones into their slots, csSimulate ages and moves them all (and bounces them off what the camera saw last frame),
// and the draw makes each a quad that faces the camera. A dead particle has a lifetime of 0.

import common;
import air;

struct Particle {
    float4 posAge;   // xyz where it is, w how old (seconds)
    float4 velLife;  // xyz its velocity, w how long it lives (0: dead)
    float4 extra;    // x its own random number, yzw unused
};

struct Emitter {
    float4x4 model;
    uint4 counts;       // max, spawn, head, shape (0 point, 1 sphere, 2 box)
    uint4 seeds;        // emitted (low, high), seed, flags (1 collide, 2 lit, 4 a texture)
    float4 spawnSize;   // xyz; w the frame's seconds
    float4 lifeSpeed;   // lifetime min, max, speed min, max
    float4 direction;   // xyz (the object's space), w the cosine of the spread
    float4 gravity;     // xyz, w drag
    float4 startColor, endColor;
    float4 sizes;       // start, end, brightness, bounce
    float4x4 viewProjBefore, invViewProjBefore; // last frame's: what its depth was seen with
    float4 view;        // the depth's width and height, 1 when there's one
};

[[vk::binding(0, 0)]] ConstantBuffer<FrameData> frame;
[[vk::binding(1, 0)]] ConstantBuffer<Emitter> emitter;
[[vk::binding(2, 0)]] RWStructuredBuffer<Particle> particles;
[[vk::binding(3, 0)]] Texture2D<float> depths;
[[vk::binding(4, 0)]] Texture2D picture;
[[vk::binding(5, 0)]] SamplerState pictureSampler;
[[vk::binding(0, 1)]] Texture2D mistPicture; // when it's drawn
[[vk::binding(1, 1)]] SamplerState mistSampler;

uint hash(uint x) {
    x ^= x >> 16; x *= 0x7feb352d; x ^= x >> 15; x *= 0x846ca68b; x ^= x >> 16;
    return x;
}
float random(inout uint state) {
    state = hash(state + 0x9e3779b9u);
    return float(state >> 8) / 16777216.0;
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csEmit(uint3 id : SV_DispatchThreadID) {
    const uint i = id.x;
    if (i >= emitter.counts.y) return;
    const uint max = emitter.counts.x;
    const uint slot = (emitter.counts.z + i) % max;
    // Its own numbers: from the emitter's seed and how many came before it, so the same seed gives the same particles.
    uint state = hash(emitter.seeds.z * 747796405u + hash(emitter.seeds.x + i) + emitter.seeds.y * 2891336453u);
    float3 local = float3(0.0, 0.0, 0.0);
    if (emitter.counts.w == 1) { // in a ball
        float3 d = normalize(float3(random(state), random(state), random(state)) * 2.0 - 1.0 + 1e-5);
        local = d * pow(random(state), 1.0 / 3.0) * emitter.spawnSize.x;
    } else if (emitter.counts.w == 2) { // in a box
        local = (float3(random(state), random(state), random(state)) - 0.5) * emitter.spawnSize.xyz;
    }
    // A direction in the cone around `direction`, evenly over its cap.
    float3 axis = normalize(emitter.direction.xyz + float3(0.0, 1e-6, 0.0));
    float cosTheta = lerp(1.0, emitter.direction.w, random(state));
    float sinTheta = sqrt(saturate(1.0 - cosTheta * cosTheta));
    float phi = random(state) * 6.28318531;
    float3 side = normalize(abs(axis.y) < 0.99 ? cross(axis, float3(0.0, 1.0, 0.0)) : cross(axis, float3(1.0, 0.0, 0.0)));
    float3 other = cross(axis, side);
    float3 dir = axis * cosTheta + (side * cos(phi) + other * sin(phi)) * sinTheta;
    float3 worldDir = normalize(mul(emitter.model, float4(dir, 0.0)).xyz + 1e-6);
    Particle p;
    p.posAge = float4(mul(emitter.model, float4(local, 1.0)).xyz, 0.0);
    p.velLife = float4(worldDir * lerp(emitter.lifeSpeed.z, emitter.lifeSpeed.w, random(state)),
                       lerp(emitter.lifeSpeed.x, emitter.lifeSpeed.y, random(state)));
    p.extra = float4(random(state), 0.0, 0.0, 0.0);
    particles[slot] = p;
}

// Where a pixel of last frame's depth was in the world.
float3 placeAt(int2 pixel) {
    float2 size = emitter.view.xy;
    float depth = depths.Load(int3(clamp(pixel, int2(0, 0), int2(size) - 1), 0));
    float2 ndc = (float2(pixel) + 0.5) / size * float2(2.0, -2.0) + float2(-1.0, 1.0);
    float4 w = mul(emitter.invViewProjBefore, float4(ndc, depth, 1.0));
    return w.xyz / w.w;
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csSimulate(uint3 id : SV_DispatchThreadID) {
    const uint i = id.x;
    if (i >= emitter.counts.x) return;
    Particle p = particles[i];
    if (p.velLife.w <= 0.0) return;
    const float dt = emitter.spawnSize.w;
    p.posAge.w += dt;
    if (p.posAge.w >= p.velLife.w) {
        p.velLife.w = 0.0;
        particles[i] = p;
        return;
    }
    float3 v = (p.velLife.xyz + emitter.gravity.xyz * dt) / (1.0 + emitter.gravity.w * dt);
    float3 pos = p.posAge.xyz + v * dt;
    // Bouncing off what the camera saw (reverse depth: more is nearer), where a particle went just behind a surface.
    if ((emitter.seeds.w & 1u) != 0 && emitter.view.z > 0.5) {
        float4 clip = mul(emitter.viewProjBefore, float4(pos, 1.0));
        if (clip.w > 0.0) {
            float3 ndc = clip.xyz / clip.w;
            float2 uv = float2(ndc.x * 0.5 + 0.5, 0.5 - ndc.y * 0.5);
            if (all(uv > 0.0) && all(uv < 1.0)) {
                int2 pixel = int2(uv * emitter.view.xy);
                float surface = depths.Load(int3(pixel, 0));
                if (surface > ndc.z) { // the surface is in front of where it is now
                    float3 at = placeAt(pixel);
                    if (distance(at, pos) < 0.4) { // just behind it, not behind a wall far away
                        float3 n = normalize(cross(placeAt(pixel + int2(1, 0)) - at, placeAt(pixel + int2(0, 1)) - at) + 1e-6);
                        if (dot(n, frame.cameraPos.xyz - at) < 0.0) n = -n;
                        if (dot(v, n) < 0.0) v = reflect(v, n) * emitter.sizes.w;
                        pos = at + n * 0.01;
                    }
                }
            }
        }
    }
    p.posAge.xyz = pos;
    p.velLife.xyz = v;
    particles[i] = p;
}

struct VSOut {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    float4 color : COLOR;
};

[shader("vertex")]
VSOut vsMain(uint vid : SV_VertexID) {
    VSOut o;
    Particle p = particles[vid / 6];
    const float2 corners[6] = { float2(-1, -1), float2(1, -1), float2(1, 1), float2(-1, -1), float2(1, 1), float2(-1, 1) };
    float2 c = corners[vid % 6];
    o.uv = c * float2(0.5, -0.5) + 0.5;
    if (p.velLife.w <= 0.0) { // dead: nothing to draw
        o.position = float4(2.0, 2.0, 2.0, 1.0);
        o.color = float4(0.0);
        return o;
    }
    float t = saturate(p.posAge.w / p.velLife.w);
    float size = lerp(emitter.sizes.x, emitter.sizes.y, t) * 0.5;
    float3 right = frame.view[0].xyz, up = frame.view[1].xyz; // the camera's, in the world
    float3 at = p.posAge.xyz + (right * c.x + up * c.y) * size;
    o.position = mul(frame.viewProj, float4(at, 1.0));
    float4 color = lerp(emitter.startColor, emitter.endColor, t);
    color.rgb *= emitter.sizes.z;
    if ((emitter.seeds.w & 2u) != 0) { // the sun on a face toward the camera, and the sky and ground around
        float3 n = frame.view[2].xyz;
        float sun = saturate(dot(n, -frame.lightDir.xyz) * 0.5 + 0.5);
        color.rgb *= frame.skyColor.rgb * 0.6 + frame.groundColor.rgb * 0.4 + frame.lightColor.rgb * frame.lightDir.w * sun * 0.3;
    }
    o.color = color;
    return o;
}

[shader("fragment")]
float4 fsMain(VSOut i) : SV_Target {
    float4 texel;
    if ((emitter.seeds.w & 4u) != 0) {
        texel = picture.Sample(pictureSampler, i.uv);
    } else { // a soft round dot
        float r = length(i.uv * 2.0 - 1.0);
        texel = float4(1.0, 1.0, 1.0, 1.0 - smoothstep(0.4, 1.0, r));
    }
    float4 c = texel * i.color;
    if (c.a <= 0.002) discard;
    if (foggy(frame)) c.rgb = throughAir(frame, mistPicture, mistSampler, placeOfPixel(frame, i.position), c.rgb, (emitter.seeds.w & 8u) != 0 ? 1.0 : 0.0);
    return c;
}
