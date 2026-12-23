// A line around what's drawn: around a sprite's picture, and around a mesh as it's seen.
//@ sprite, mesh
//@ margin 6
//@ shell
//@ color line = 0 0 0
//@ float width = 2 0 6  In pixels: a sprite's own picture's, or the screen's for a mesh
//@ float strength = 1 0 8  Above 1 a bright line glows, with the camera's bloom
//@ toggle corners = on  Sprites: fills the corners too. Meshes: turn it on for boxes and other hard edges, whose line has gaps without it

#ifdef SPRITE
void vertex(inout Vertex v) {}
void surface(inout Surface s) {
    float2 p = onePixel();
    int reach = int(ceil(settings.width));
    float around = 0.0;
    for (int y = -reach; y <= reach; ++y)
        for (int x = -reach; x <= reach; ++x) {
            float away = settings.corners ? max(abs(x), abs(y)) : abs(x) + abs(y);
            if (away <= settings.width) around = max(around, image(s.uv + float2(x, y) * p).a);
        }
    behind(s, settings.line * settings.strength, around);
}
#else
// Its shell is the mesh once more, a little larger and inside out, so only a rim of it shows.
void vertex(inout Vertex v) {
    if (!shell()) return;
    float3 out_ = settings.corners ? v.position - v.center : v.normal;
    v.position += normalize(out_ + 1e-6) * settings.width * pixelSize(v.position);
}
void surface(inout Surface s) {
    if (shell()) {
        s.color = 0.0;
        s.emissive = settings.line * settings.strength;
    }
}
#endif
