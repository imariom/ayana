// Forward PBR-ish shading: GGX specular, Lambert diffuse, one directional
// light and a hemispheric ambient term.

import common;

[[vk::binding(0, 0)]] ConstantBuffer<FrameData> frame;
// Every object of the frame. A draw's instance number is its object's place here: SV_VulkanInstanceID is SPIR-V's raw
// InstanceIndex and Metal's [[instance_id]], which both count from the draw's first instance (D-227).
[[vk::binding(1, 0)]] StructuredBuffer<ObjectData> objects;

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
};

[shader("vertex")]
VSOut vsMain(VSIn i, uint instance : SV_VulkanInstanceID) {
    ObjectData object = objects[instance];
    VSOut o;
    float4 world = mul(object.model, float4(i.position, 1.0));
    o.worldPos = world.xyz;
    o.position = mul(frame.viewProj, world);
    o.normal = mul(object.normalMatrix, float4(i.normal, 0.0)).xyz;
    o.uv = i.uv;
    o.baseColor = object.baseColor;
    o.material = object.material;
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

[shader("fragment")]
float4 fsMain(VSOut i) : SV_Target {
    float3 N = normalize(i.normal);
    float3 V = normalize(frame.cameraPos.xyz - i.worldPos);
    float3 L = normalize(-frame.lightDir.xyz);
    float3 H = normalize(V + L);

    float3 albedo = i.baseColor.rgb;
    float metallic = i.material.x;
    float roughness = clamp(i.material.y, 0.04, 1.0);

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

    return float4(direct + ambientDiffuse + ambientSpec, i.baseColor.a);
}
