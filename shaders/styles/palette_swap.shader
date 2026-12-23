// Other colors for the same picture: teams, seasons, a rarer enemy. Each `from` color becomes the `to` beside it.
//@ sprite
//@ float near = 0.1 0 1  How close a color has to be
//@ color from1 = 1 0 0
//@ color to1 = 0 0 1
//@ color from2 = 0 0 0
//@ color to2 = 0 0 0
//@ color from3 = 0 0 0
//@ color to3 = 0 0 0
//@ color from4 = 0 0 0
//@ color to4 = 0 0 0

// Compared as the eye does, closer to how a picture stores its colors.
bool same(float3 a, float3 b) { return distance(sqrt(max(a, 0.0)), sqrt(max(b, 0.0))) <= settings.near; }

void surface(inout Surface s) {
    float4 texel = image(s.uv);
    float3 to = texel.rgb;
    if (same(texel.rgb, settings.from1)) to = settings.to1;
    else if (same(texel.rgb, settings.from2)) to = settings.to2;
    else if (same(texel.rgb, settings.from3)) to = settings.to3;
    else if (same(texel.rgb, settings.from4)) to = settings.to4;
    s.color = to * s.tint.rgb;
}
