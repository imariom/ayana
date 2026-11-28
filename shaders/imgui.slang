// Dear ImGui draw lists through the RHI (editor/app/ImGuiRenderer.cpp).
// Vertices are ImDrawVert: position (points), uv, color (RGBA8, sRGB-encoded
// values written straight to the UNORM swapchain, like Dear ImGui expects).

struct ImGuiFrame {
    float4 scaleTranslate; // xy = scale, zw = translate: clip = pos * scale + translate
};

[[vk::binding(0, 0)]] ConstantBuffer<ImGuiFrame> frame;
[[vk::binding(0, 1)]] Texture2D uiTexture;
[[vk::binding(1, 1)]] SamplerState uiSampler;

struct VSIn {
    float2 position : POSITION;
    float2 uv : TEXCOORD0;
    float4 color : COLOR;
};

struct VSOut {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    float4 color : COLOR;
};

[shader("vertex")]
VSOut vsMain(VSIn i) {
    VSOut o;
    o.position = float4(i.position * frame.scaleTranslate.xy + frame.scaleTranslate.zw, 0.0, 1.0);
    o.uv = i.uv;
    o.color = i.color;
    return o;
}

[shader("fragment")]
float4 fsMain(VSOut i) : SV_Target {
    return i.color * uiTexture.Sample(uiSampler, i.uv);
}
