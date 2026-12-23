// Light in steps, as a drawing has it, and a bright rim.
//@ mesh
//@ shell
//@ float steps = 3 1 8  How many shades there are
//@ float shine = 0.5 0 1  A round highlight on smooth surfaces
//@ color rim = 1 1 1  The rim's color
//@ float rim_strength = 0.3 0 4
//@ float rim_width = 0.3 0 1
//@ color line = 0 0 0  The color of the line around it
//@ float line_width = 2 0 6  In the screen's pixels; 0: no line
//@ toggle corners = off  For boxes and other hard edges, whose line has gaps without it

void vertex(inout Vertex v) {
    if (!shell()) return;
    float3 out_ = settings.corners ? v.position - v.center : v.normal;
    v.position += normalize(out_ + 1e-6) * settings.line_width * pixelSize(v.position);
}

float3 light(Light l) {
    float shade = saturate(dot(l.normal, l.toLight));
    shade = ceil(shade * settings.steps) / max(settings.steps, 1.0);
    float mirror = saturate(dot(l.normal, normalize(l.toLight + l.toEye)));
    float spot = step(0.97, mirror) * settings.shine * (1.0 - l.roughness);
    return (l.color * shade + spot) / 3.14159265;
}

void surface(inout Surface s) {
    if (shell()) {
        if (settings.line_width <= 0.0) discard;
        s.color = 0.0;
        s.emissive = settings.line;
        return;
    }
    float edge = 1.0 - saturate(dot(s.normal, s.toEye));
    s.emissive += settings.rim * settings.rim_strength * step(1.0 - settings.rim_width, edge);
}
