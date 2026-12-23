// Gloam: a body of shadow that ripples like smoke, thin in the light and thick in the dark, with eyes that stay bright.
//@ sprite
//@ margin 3
//@ float lit = 0 0 1  How much light falls on it: the script says
//@ color rim = 0.45 0.35 0.9  The edge of it

void surface(inout Surface s) {
    float2 p = onePixel();
    // It sways more towards its feet.
    float sway = (noise(float2(s.uv.y * 6.0 - time() * 1.5, time() * 0.7)) - 0.5) * 3.0 * s.uv.y;
    float2 at = s.uv + float2(sway * p.x, 0.0);
    float4 here = image(at);
    float around = max(max(image(at + float2(p.x, 0)).a, image(at - float2(p.x, 0)).a), max(image(at + float2(0, p.y)).a, image(at - float2(0, p.y)).a));
    bool eye = brightness(here.rgb) > 0.5;
    s.color = here.rgb;
    s.alpha = here.a * (eye ? 1.0 : lerp(0.95, 0.6, settings.lit));
    s.emissive = eye ? here.rgb * 1.6 : float3(0.0);
    behind(s, settings.rim * 0.7, saturate(around - here.a) * 0.7);
}
