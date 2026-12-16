// Forward PBR-ish shading: GGX specular, Lambert diffuse, one directional
// light and a hemispheric ambient term. The entry points are the kinds of material (D-238): plain factors, textures, and
// textures with a normal map; the Cutout ones leave holes.

import common;

[[vk::binding(0, 0)]] ConstantBuffer<FrameData> frame;
// Every object of the frame. A draw's instance number is its object's place here: SV_VulkanInstanceID is SPIR-V's raw
// InstanceIndex and Metal's [[instance_id]], which both count from the draw's first instance (D-227).
[[vk::binding(1, 0)]] StructuredBuffer<ObjectData> objects;

[[vk::binding(0, 1)]] Texture2D baseColorMap;
[[vk::binding(1, 1)]] Texture2D metallicRoughnessMap; // roughness in green, metallic in blue, as in glTF
[[vk::binding(2, 1)]] Texture2D normalMap;
[[vk::binding(3, 1)]] Texture2D emissiveMap;
[[vk::binding(4, 1)]] Texture2D occlusionMap; // in red: how much of the light from around reaches the surface
[[vk::binding(5, 1)]] SamplerState mapSampler;

struct VSIn {
    float3 position : POSITION;
    float3 normal : NORMAL;
    float2 uv : TEXCOORD0;
};

struct VSOut {
    float4 position : SV_Position;
    float3 worldPos : POSITION1;
    float3 normal : NORMAL;
    float2 uv : TEXCOORD0;
    nointerpolation float4 baseColor : COLOR;
    nointerpolation float4 material : TEXCOORD1;
    nointerpolation float4 emissive : TEXCOORD2;
    nointerpolation float occlusion : TEXCOORD3; // the map's strength
};

VSOut transform(VSIn i, ObjectData object) {
    VSOut o;
    float4 world = mul(object.model, float4(i.position, 1.0));
    o.worldPos = world.xyz;
    o.position = mul(frame.viewProj, world);
    o.normal = mul(object.normalMatrix, float4(i.normal, 0.0)).xyz;
    o.uv = i.uv * object.uvScale.xy;
    o.baseColor = object.baseColor;
    o.material = object.material;
    o.emissive = object.emissive;
    o.occlusion = object.uvScale.z;
    return o;
}

[shader("vertex")]
VSOut vsMain(VSIn i, uint instance : SV_VulkanInstanceID) {
    return transform(i, objects[instance]);
}

struct VSInMapped { // not a VSIn inside: Metal takes vertex data only from the outer struct
    float3 position : POSITION;
    float3 normal : NORMAL;
    float2 uv : TEXCOORD0;
    float4 tangent : TANGENT; // w: the bitangent's side
};

struct VSOutMapped {
    VSOut base;
    float4 tangent : TANGENT;
};

[shader("vertex")]
VSOutMapped vsMapped(VSInMapped i, uint instance : SV_VulkanInstanceID) {
    ObjectData object = objects[instance];
    VSOutMapped o;
    o.base = transform({i.position, i.normal, i.uv}, object);
    o.tangent = float4(mul(object.model, float4(i.tangent.xyz, 0.0)).xyz, object.material.w > 0.5 ? -i.tangent.w : i.tangent.w);
    return o;
}

float distributionGGX(float NdotH, float roughness) {
    float a = roughness * roughness;
    float a2 = a * a;
    float d = NdotH * NdotH * (a2 - 1.0) + 1.0;
    return a2 / (PI * d * d);
}

float geometrySmith(float NdotV, float NdotL, float roughness) {
    float r = roughness + 1.0;
    float k = (r * r) / 8.0;
    float gv = NdotV / (NdotV * (1.0 - k) + k);
    float gl = NdotL / (NdotL * (1.0 - k) + k);
    return gv * gl;
}

float3 fresnelSchlick(float cosTheta, float3 F0) {
    return F0 + (1.0 - F0) * pow(saturate(1.0 - cosTheta), 5.0);
}

// `open`: how much of the light from around gets here. The sun's own doesn't depend on it.
float3 shade(float3 worldPos, float3 N, float3 albedo, float metallic, float roughness, float open = 1.0) {
    float3 V = normalize(frame.cameraPos.xyz - worldPos);
    float3 L = normalize(-frame.lightDir.xyz);
    float3 H = normalize(V + L);
    roughness = clamp(roughness, 0.04, 1.0);

    float NdotL = saturate(dot(N, L));
    float NdotV = max(dot(N, V), 1e-4);
    float NdotH = saturate(dot(N, H));
    float HdotV = saturate(dot(H, V));

    float3 F0 = lerp(float3(0.04, 0.04, 0.04), albedo, metallic);
    float3 F = fresnelSchlick(HdotV, F0);
    float D = distributionGGX(NdotH, roughness);
    float G = geometrySmith(NdotV, NdotL, roughness);
    float3 specular = (D * G * F) / max(4.0 * NdotV * NdotL, 1e-4);
    float3 kd = (1.0 - F) * (1.0 - metallic);
    float3 radiance = frame.lightColor.rgb * frame.lightDir.w;
    float3 direct = (kd * albedo / PI + specular) * radiance * NdotL;

    // Hemispheric ambient (diffuse) plus a cheap specular ambient term.
    float hemi = N.y * 0.5 + 0.5;
    float3 ambient = lerp(frame.groundColor.rgb, frame.skyColor.rgb, hemi);
    float3 Fa = fresnelSchlick(NdotV, F0);
    float3 ambientDiffuse = ambient * albedo * (1.0 - Fa) * (1.0 - metallic);
    float3 R = reflect(-V, N);
    float3 envSpec = lerp(frame.groundColor.rgb, frame.skyColor.rgb, R.y * 0.5 + 0.5);
    float3 ambientSpec = envSpec * Fa * (1.0 - roughness * 0.7);

    return direct + (ambientDiffuse + ambientSpec) * open;
}

// Whether a surface shows its outside. Only a double-sided material shows its back, and a mirrored object's triangles wind
// the other way.
bool outside(VSOut i, bool front) {
    return front != (i.material.w > 0.5);
}

[shader("fragment")]
float4 fsMain(VSOut i, bool front : SV_IsFrontFace) : SV_Target {
    float3 N = normalize(i.normal);
    if (!outside(i, front)) N = -N;
    return float4(shade(i.worldPos, N, i.baseColor.rgb, i.material.x, i.material.y) + i.emissive.rgb, i.baseColor.a);
}

float4 textured(VSOut i, float3 N, float4 base) {
    float4 mr = metallicRoughnessMap.Sample(mapSampler, i.uv);
    float3 glow = emissiveMap.Sample(mapSampler, i.uv).rgb * i.emissive.rgb;
    float open = 1.0 + i.occlusion * (occlusionMap.Sample(mapSampler, i.uv).r - 1.0);
    return float4(shade(i.worldPos, N, base.rgb, i.material.x * mr.b, i.material.y * mr.g, open) + glow, base.a);
}

[shader("fragment")]
float4 fsTextured(VSOut i, bool front : SV_IsFrontFace) : SV_Target {
    float3 N = normalize(i.normal);
    return textured(i, outside(i, front) ? N : -N, i.baseColor * baseColorMap.Sample(mapSampler, i.uv));
}

[shader("fragment")]
float4 fsTexturedCutout(VSOut i, bool front : SV_IsFrontFace) : SV_Target {
    float4 base = i.baseColor * baseColorMap.Sample(mapSampler, i.uv);
    if (base.a < i.emissive.a) discard;
    float3 N = normalize(i.normal);
    return textured(i, outside(i, front) ? N : -N, float4(base.rgb, 1.0));
}

float3 mappedNormal(VSOutMapped i, bool front) {
    float3 N = normalize(i.base.normal);
    float3 T = i.tangent.xyz - N * dot(N, i.tangent.xyz);
    float3 texel = normalMap.Sample(mapSampler, i.base.uv).xyz * 2.0 - 1.0;
    texel.xy *= i.base.material.z;
    float len = length(T);
    if (len > 1e-6) {
        T /= len;
        N = normalize(texel.x * T + texel.y * (cross(N, T) * i.tangent.w) + texel.z * N);
    }
    return outside(i.base, front) ? N : -N;
}

[shader("fragment")]
float4 fsMapped(VSOutMapped i, bool front : SV_IsFrontFace) : SV_Target {
    return textured(i.base, mappedNormal(i, front), i.base.baseColor * baseColorMap.Sample(mapSampler, i.base.uv));
}

[shader("fragment")]
float4 fsMappedCutout(VSOutMapped i, bool front : SV_IsFrontFace) : SV_Target {
    float4 base = i.base.baseColor * baseColorMap.Sample(mapSampler, i.base.uv);
    if (base.a < i.base.emissive.a) discard;
    return textured(i.base, mappedNormal(i, front), float4(base.rgb, 1.0));
}
