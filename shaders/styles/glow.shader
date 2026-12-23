// A soft light around what the picture shows.
//@ sprite
//@ margin 12
//@ color glow = 0.4 0.8 1  Its color
//@ float size = 6 1 12  How far it reaches, in the picture's pixels
//@ float strength = 1.5 0 8  Above 1 it spreads, with the camera's bloom
//@ float pulse = 0 0 1  How much it comes and goes

void surface(inout Surface s) {
    float2 p = onePixel();
    float sum = 0.0;
    for (int ring = 1; ring <= 3; ++ring)
        for (int i = 0; i < 12; ++i) {
            float turn = (float(i) + float(ring) * 0.33) * 0.5235988;
            sum += smoothImage(s.uv + float2(cos(turn), sin(turn)) * p * settings.size * float(ring) / 3.0).a * float(4 - ring);
        }
    float around = sum / 72.0 * (1.0 - settings.pulse * (0.5 + 0.5 * sin(time() * 4.0)));
    behind(s, settings.glow * settings.strength, around);
}
