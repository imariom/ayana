// Shared declarations for Ayana's built-in shaders.
//
// Binding convention (see docs/ARCHITECTURE.md): resources are declared in
// (set, binding) order, so every backend can derive its native slots from
// the descriptor set layouts alone.

module common;

public struct FrameData {
    public float4x4 view;
    public float4x4 proj;
    public float4x4 viewProj;
    public float4x4 invViewProj;
    public float4 cameraPos;     // xyz, w = 1 for an orthographic one
    public float4 lightDir;      // xyz = direction the light travels (normalized), w = intensity
    public float4 lightColor;    // rgb
    public float4 skyColor;      // rgb, hemispheric ambient (up), w = render::Shading: 1 without light, 2 only edges, in this color
    public float4 groundColor;   // rgb, hemispheric ambient (down)
    public float4 params;        // x = time, y = viewport width, z = viewport height, w = exposure
    public float4x4 cascades[4];  // the sun's shadow maps: world to their picture (0 to 1, down) and depth
    public float4 cascadeTexels;  // how large a pixel of each is in the world
    public float4 shadow;         // x = how many, y = strength, z = distance, w = 1 / their width
    public uint4 lights;          // the first point or spot light's number, the first cell's, how many lights, and the first shadow map's matrix
    public float4 lightSlices;    // x = where slice 1 starts, y = slices for each power of e further
    public float4 skyTop;         // rgb, w = the share of it that clouds cover
    public float4 skyHorizon;     // rgb, w = how fast they drift
    public float4 skyBelow;       // rgb
    public float4 cloudColor;     // rgb
    public float4 fogColor;       // rgb, w = density
    public float4 fog;            // x = where it starts, y = its floor, z = how fast it thins above that, w = the sun's glow in it
    public float4 picture;        // x = 1: the sky is a picture, y = its last mip level, z = how bright it looks, w = how much it lights
    public float4 turn;           // xy = the cosine and sine of how far it's turned; zw = temporal smoothing's jitter in pixels, y down
    public float4 around[9];      // the light it gives from all sides (assets::ImportedSky::around)
    public float4x4 steady;       // viewProj without temporal smoothing's jitter
    public float4x4 before;       // and the last picture's
    public float4 post;           // x = ambient occlusion's strength, y = its radius, z = 1 when there's a last picture, w = added to textures' mip levels when the picture is brought to a larger size (D-363)
    public float4 focus;          // depth of field (D-281): x = the focus distance, y = its range, z = the largest blur in pixels; w = how much to sharpen (D-363)
    public float4 giLow;          // global illumination's probes (D-290): the first's place, w = their brightness (0: none)
    public float4 giSpacing;      // how far apart they are
    public uint4 giCounts;        // how many along each side, w = all
    public float4 reflect;        // reflections (D-358): x = 1 with probes, y = the screen's strength, z = 1 when there's a last picture for them; w = 1: particles, hair and unlit sprites take the fog too (D-448)
    public float4x4 reflectBefore; // viewProj of that picture
    public float4 probePlace[8];  // reflection probes: xyz = where they are, w = strength (0: none here)
    public float4 probeHalf[8];   // xyz = half their boxes, w = how far from its sides they fade
    public float4 probeTurn[8];   // world to box, a quaternion
    public float4 mist;           // light in the fog (D-359): x = its strength (0: none), y = how far ahead, z = this frame's share, w = patches
    public float4 mistNow;        // where in its boxes this frame looks, w = the sun's strength in it
    public float4 mistMore;       // x = 1 / the patches' size, yzw = how far they've drifted
    public float4x4 mistView;     // the last one's viewProj
    public float4 mistAhead;      // and what tells how far ahead a place was in it
    public uint4 decals;          // decals (D-360): the first one's number, the first cell's, how many, and how many of them are the world's: characters' own follow (D-460)
    public float4 decalSlices;    // as lightSlices, of their cells
    public float4x4 above;        // the weather (D-369): world to the picture and depth of what's under the open sky, seen from above
    public float4 weather;        // x = how wet that is, y = how much snow lies there, z = the stars' strength, w = 1 + its layer in the sun's shadow maps (0: none)
    public float4 rain;           // xyz = its velocity, w = how much of it
    public float4 snow;
    public float4 rainCome;       // how far it has fallen
    public float4 snowCome;
    public float4 tracks;         // in the snow (D-445): xy = their map's middle (x and z), z = their depth in units (0: none), w = the time
    public float4 blur;           // motion blur (D-450): x = half the shutter's time in pictures (0: none), y = the longest half of a trail, in pixels, which the tiles are wide; zw = the full picture's size
    public float4 rays;           // traced reflections (D-385): x = their strength (0: none), y = how many lights they see, z = how much wider a pixel is one unit further
};

public struct ObjectData {
    public float4x4 model;
    public float4x4 normalMatrix; // inverse-transpose of model (upper 3x3 used)
    public float4 baseColor;      // rgb, a = opacity
    public float4 material;       // x = metallic, y = roughness, z = the normal map's strength, w = 1 for a mirrored object
    public float4 emissive;       // rgb, a = the cutoff
    public float4 uvScale;        // xy = how often the textures repeat, z = the occlusion map's strength, w = 1 for one whose color is added, below 0 for one that takes no decals of the world's: -1, a plant -2, water with foam -3, and with decals of its own -16 - (their first * 128 + how many * 2 + 1 if it's mirrored)
    public uint4 joints;          // x = where its joints start, for a posed one, y = where they did in the last picture; zw = where its uv start (floats, D-280)
    public float4x4 before;       // its model matrix in the last picture
    public float4 coat;           // x = a clear coat's strength, y = its roughness; z = how much light passes through, w = how deep it gets (D-361)
    public float4 sheen;          // rgb, a = its roughness
    public float4 through;        // rgb = the color of the light that has passed through, a = how many rain drops it takes (D-446)
};

public static const float PI = 3.14159265359;

// A direction in the world, as the sky picture has it.
public float3 inPicture(FrameData frame, float3 d) {
    return float3(d.x * frame.turn.x - d.z * frame.turn.y, d.y, d.x * frame.turn.y + d.z * frame.turn.x);
}

// The way from a point to the eye: all the same for an orthographic camera, which looks along its -Z.
public float3 toEye(FrameData frame, float3 worldPos) {
    return frame.cameraPos.w > 0.5 ? normalize(frame.view[2].xyz) : normalize(frame.cameraPos.xyz - worldPos);
}

// Fullscreen triangle from SV_VertexID (no vertex buffer).
public float4 fullscreenPosition(uint vid, out float2 uv) {
    uv = float2(float((vid << 1) & 2), float(vid & 2));
    return float4(uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
}

// The fog between the eye and a place `away` units off along `dir`: its color, and in w how much of it hides the place (D-255).
public float4 fogBetween(FrameData frame, float3 dir, float away, float after = 0.0) { // `after`: without what's nearer than that
    float density = frame.fogColor.w;
    if (density <= 0.0) return float4(0.0);
    // It thins with height as e^(-k * height), which adds up exactly along a straight line.
    float k = frame.fog.z, start = min(max(frame.fog.x, after), away);
    float from = frame.cameraPos.y + dir.y * start - frame.fog.y, climb = dir.y * (away - start) * k;
    float part = abs(climb) > 1e-4 ? (1.0 - exp(-clamp(climb, -30.0, 30.0))) / climb : 1.0;
    float amount = 1.0 - exp(-density * exp(-clamp(from * k, -10.0, 30.0)) * part * (away - start));
    float toSun = saturate(dot(dir, normalize(-frame.lightDir.xyz)));
    float glow = (pow(toSun, 6.0) * 0.6 + pow(toSun, 40.0)) * frame.fog.w;
    return float4(frame.fogColor.rgb + frame.lightColor.rgb * (frame.lightDir.w * 0.3 * glow), saturate(amount));
}

// Where a vertex's joints take it: the matrix that its four make together.
public float4x4 posed(StructuredBuffer<float4x4> joints, uint first, uint4 which, float4 weights) {
    return joints[first + which.x] * weights.x + joints[first + which.y] * weights.y + joints[first + which.z] * weights.z + joints[first + which.w] * weights.w;
}
