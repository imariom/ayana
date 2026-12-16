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
    public float4 skyColor;      // rgb, hemispheric ambient (up)
    public float4 groundColor;   // rgb, hemispheric ambient (down)
    public float4 params;        // x = time, y = viewport width, z = viewport height, w = exposure
    public float4x4 cascades[4];  // the sun's shadow maps: world to their picture (0 to 1, down) and depth
    public float4 cascadeTexels;  // how large a pixel of each is in the world
    public float4 shadow;         // x = how many, y = strength, z = distance, w = 1 / their width
    public uint4 lights;          // the first point or spot light's number, the first cell's, and how many lights
    public float4 lightSlices;    // x = where slice 1 starts, y = slices for each power of e further
};

public struct ObjectData {
    public float4x4 model;
    public float4x4 normalMatrix; // inverse-transpose of model (upper 3x3 used)
    public float4 baseColor;      // rgb, a = opacity
    public float4 material;       // x = metallic, y = roughness, z = the normal map's strength, w = 1 for a mirrored object
    public float4 emissive;       // rgb, a = the cutoff
    public float4 uvScale;        // xy = how often the textures repeat, z = the occlusion map's strength
};

public static const float PI = 3.14159265359;

// The way from a point to the eye: all the same for an orthographic camera, which looks along its -Z.
public float3 toEye(FrameData frame, float3 worldPos) {
    return frame.cameraPos.w > 0.5 ? normalize(frame.view[2].xyz) : normalize(frame.cameraPos.xyz - worldPos);
}

// Fullscreen triangle from SV_VertexID (no vertex buffer).
public float4 fullscreenPosition(uint vid, out float2 uv) {
    uv = float2(float((vid << 1) & 2), float(vid & 2));
    return float4(uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
}
