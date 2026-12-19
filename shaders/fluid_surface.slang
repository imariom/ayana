// Fluid particles drawn as a surface (TODO 4.19, D-294), in screen space (van der Laan, Green and Sainz, 2009): each
// particle as a sphere facing the camera, the nearest one's distance kept for each pixel; that distance smoothed by a blur
// that doesn't cross edges; then the surface it makes shaded, from the normals of the smoothed distances, over the scene.

import common;

struct Surface {
    float4 look;  // rgb: the water's color; w: a particle's radius
    float4 blur;  // xy: the blur's step (a pixel across, or down); z: how far apart distances may be and still blend
    float4 size;  // xy: the picture's size, zw: one over it
};

[[vk::binding(0, 0)]] ConstantBuffer<FrameData> frame;
[[vk::binding(1, 0)]] ConstantBuffer<Surface> surface;
[[vk::binding(2, 0)]] StructuredBuffer<float4> position;
[[vk::binding(3, 0)]] Texture2D<float> distances; // from the camera, along its view; 0: no fluid there
[[vk::binding(4, 0)]] Texture2D<float> sceneDepth;

// --- Spheres ---

struct SphereOut {
    float4 position : SV_Position;
    float2 corner : TEXCOORD0;
    float3 middle : TEXCOORD1; // in the view's space
};

[shader("vertex")]
SphereOut vsSphere(uint vertex : SV_VertexID, uint instance : SV_VulkanInstanceID) {
    const float2 corners[6] = { float2(-1, -1), float2(1, -1), float2(1, 1), float2(-1, -1), float2(1, 1), float2(-1, 1) };
    float2 c = corners[vertex % 6];
    float3 middle = mul(frame.view, float4(position[instance].xyz, 1.0)).xyz;
    float r = surface.look.w * 1.3; // a little larger than the particle, so neighbours' spheres meet
    SphereOut o;
    o.position = mul(frame.proj, float4(middle + float3(c * r, 0.0), 1.0));
    o.corner = c;
    o.middle = middle;
    return o;
}

struct SphereDepth {
    float distance : SV_Target;
    float depth : SV_Depth;
};

[shader("fragment")]
SphereDepth fsSphere(SphereOut i) {
    float d = dot(i.corner, i.corner);
    if (d > 1.0) discard;
    float r = surface.look.w * 1.3;
    float3 at = i.middle + float3(i.corner * r, sqrt(1.0 - d) * r); // the view looks down -Z: its front is +Z
    float4 clip = mul(frame.proj, float4(at, 1.0));
    SphereDepth o;
    o.distance = -at.z;
    o.depth = clip.z / clip.w;
    return o;
}

// --- Full screen: the blur and the surface ---

struct FullOut {
    float4 position : SV_Position;
};

[shader("vertex")]
FullOut vsFull(uint vertex : SV_VertexID) {
    float2 uv = float2((vertex << 1) & 2, vertex & 2);
    FullOut o;
    o.position = float4(uv * 2.0 - 1.0, 0.0, 1.0);
    return o;
}

[shader("fragment")]
float fsBlur(FullOut i) : SV_Target {
    int2 at = int2(i.position.xy);
    float here = distances.Load(int3(at, 0));
    if (here <= 0.0) return 0.0;
    float sum = 0.0, weights = 0.0;
    for (int k = -12; k <= 12; ++k) {
        int2 p = at + int2(surface.blur.xy * float(k));
        float d = distances.Load(int3(clamp(p, int2(0), int2(surface.size.xy) - 1), 0));
        if (d <= 0.0) continue;
        float w = exp(-float(k * k) / 72.0) * exp(-(d - here) * (d - here) / (surface.blur.z * surface.blur.z));
        sum += d * w;
        weights += w;
    }
    return sum / max(weights, 1e-5);
}

// Where in the world a pixel's ray is `distance` away along the view.
float3 worldAt(float2 pixel, float distance) {
    float2 ndc = float2(pixel.x * surface.size.z * 2.0 - 1.0, 1.0 - pixel.y * surface.size.w * 2.0);
    float4 far = mul(frame.invViewProj, float4(ndc, 0.5, 1.0));
    float3 ray = normalize(far.xyz / far.w - frame.cameraPos.xyz);
    float3 forward = -frame.view[2].xyz;
    return frame.cameraPos.xyz + ray * (distance / max(dot(ray, forward), 1e-4));
}

[shader("fragment")]
float4 fsSurface(FullOut i) : SV_Target {
    int2 at = int2(i.position.xy);
    float d = distances.Load(int3(at, 0));
    if (d <= 0.0) discard;
    // Hidden by what the scene drew in front of it.
    float2 ndc = float2(i.position.x * surface.size.z * 2.0 - 1.0, 1.0 - i.position.y * surface.size.w * 2.0);
    float4 seen = mul(frame.invViewProj, float4(ndc, sceneDepth.Load(int3(at, 0)), 1.0));
    float sceneAway = dot(seen.xyz / seen.w - frame.cameraPos.xyz, -frame.view[2].xyz);
    if (sceneAway < d - surface.look.w) discard;
    // Its normal from its neighbours' distances, the nearer side of each where they jump.
    float3 p = worldAt(i.position.xy, d);
    float dl = distances.Load(int3(max(at - int2(1, 0), int2(0)), 0)), dr = distances.Load(int3(min(at + int2(1, 0), int2(surface.size.xy) - 1), 0));
    float du = distances.Load(int3(max(at - int2(0, 1), int2(0)), 0)), dd = distances.Load(int3(min(at + int2(0, 1), int2(surface.size.xy) - 1), 0));
    float3 dx = (dr > 0.0 && (dl <= 0.0 || abs(dr - d) < abs(dl - d))) ? worldAt(i.position.xy + float2(1, 0), dr) - p : p - worldAt(i.position.xy - float2(1, 0), dl > 0.0 ? dl : d);
    float3 dy = (dd > 0.0 && (du <= 0.0 || abs(dd - d) < abs(du - d))) ? worldAt(i.position.xy + float2(0, 1), dd) - p : p - worldAt(i.position.xy - float2(0, 1), du > 0.0 ? du : d);
    float3 n = normalize(cross(dy, dx));
    float3 v = normalize(frame.cameraPos.xyz - p);
    if (dot(n, v) < 0.0) n = -n;
    float3 l = normalize(-frame.lightDir.xyz);
    float3 sun = frame.lightColor.rgb * frame.lightDir.w;
    float diffuse = saturate(dot(n, l)) * 0.6 + 0.4;
    float3 h = normalize(l + v);
    float shine = pow(saturate(dot(n, h)), 120.0) * 2.0;
    float fresnel = 0.02 + 0.98 * pow(1.0 - saturate(dot(n, v)), 5.0);
    float3 r = reflect(-v, n);
    float3 sky = lerp(frame.skyBelow.rgb, lerp(frame.skyHorizon.rgb, frame.skyTop.rgb, saturate(r.y)), saturate(r.y * 4.0 + 0.5));
    float3 body = surface.look.rgb * (frame.skyColor.rgb + sun * diffuse / PI);
    float3 color = lerp(body, sky, fresnel) + sun * shine;
    return float4(color, lerp(0.85, 1.0, fresnel));
}
