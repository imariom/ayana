// Burns away: holes that grow, with edges that glow.
//@ sprite, mesh
//@ cutout
//@ float amount = 0 0 1  How much of it is gone
//@ color edge = 1 0.5 0.1  The glow where it burns
//@ float strength = 4 0 16  How bright the edge is
//@ float width = 0.07 0 0.5  How wide the edge is
//@ float size = 6 1 40  How fine the holes are
//@ toggle pixels = off  Holes made of the picture's own pixels, for pixel art

void surface(inout Surface s) {
    float2 p = onePixel();
    float2 at = settings.pixels ? (floor(s.uv / p) + 0.5) * p : s.uv;
    float left = clouds(at * settings.size) * 0.98 + 0.01 - settings.amount;
    if (left < 0.0 || settings.amount >= 1.0) s.alpha = 0.0;
    float burning = smoothstep(max(settings.width, 0.001), 0.0, left) * step(0.001, settings.amount);
    s.emissive += settings.edge * settings.strength * burning * s.alpha;
}
