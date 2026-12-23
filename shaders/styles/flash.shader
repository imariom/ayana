// All one color for a moment: hit, healed, about to explode.
//@ sprite, mesh
//@ color flash = 1 1 1
//@ float amount = 0 0 1  How much of it is that color

void surface(inout Surface s) {
    s.emissive = lerp(s.emissive, settings.flash, settings.amount);
    s.color *= 1.0 - settings.amount;
}
