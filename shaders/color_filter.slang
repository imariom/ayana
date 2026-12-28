// The finished picture with other colors (D-382): for color-blind players, or to see it as they do.
import common;

[[vk::binding(0, 0)]] Texture2D picture; // as it's shown: sRGB in a UNORM texture
[[vk::binding(1, 0)]] SamplerState pictureSampler;

struct Filter { // mirrors FilterUniforms in Output.cpp
    float4 red, green, blue; // what each channel is made of
};
[[vk::binding(0, 1)]] ConstantBuffer<Filter> filter;

struct VSOut {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

[shader("vertex")]
VSOut vsMain(uint vid : SV_VertexID) {
    VSOut o;
    float2 uv;
    o.position = fullscreenPosition(vid, uv);
    o.uv = uv;
    return o;
}

[shader("fragment")]
float4 fsMain(VSOut i) : SV_Target {
    const float4 shown = picture.Load(int3(int2(i.position.xy), 0));
    const float3 linear = select(shown.rgb <= 0.04045, shown.rgb / 12.92, pow((shown.rgb + 0.055) / 1.055, 2.4));
    const float3 c = saturate(float3(dot(filter.red.rgb, linear), dot(filter.green.rgb, linear), dot(filter.blue.rgb, linear)));
    return float4(select(c <= 0.0031308, c * 12.92, 1.055 * pow(c, 1.0 / 2.4) - 0.055), shown.a);
}
