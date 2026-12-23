// A soft light along the edges, on top of the engine's own look.
//@ mesh
//@ color rim = 0.5 0.8 1
//@ float strength = 1 0 8
//@ float power = 3 0.5 8  Higher is thinner

void surface(inout Surface s) {
    float edge = 1.0 - saturate(dot(s.normal, s.toEye));
    s.emissive += settings.rim * settings.strength * pow(edge, settings.power);
}
