// Written by the graph under it: change that, in the Material Graph panel.
//@ sprite, mesh
//@ color tint = 0.3 1 0.7  Its color
//@ float lines = 14 2 60  How many lines there are in a unit

// How far from one number to another: 0 to 1 between them, whichever is larger.
vector<float, N> along<let N : int>(vector<float, N> x, float from, float to) { return (x - from) / (abs(to - from) < 0.000001 ? 0.000001 : to - from); }
float along(float x, float from, float to) { return (x - from) / (abs(to - from) < 0.000001 ? 0.000001 : to - from); }

void surface(inout Surface s) {
    float3 own9Color = s.color;
    float brightness10 = brightness(own9Color);
    float rim11 = pow(saturate(1.0 - dot(s.normal, s.toEye)), 1.5);
    float add12 = brightness10 + rim11;
    float split4Y = float4(s.worldPos, 1.0).y;
    float multiply5 = split4Y * settings.lines;
    float time6 = time() * 2.0;
    float subtract7 = multiply5 - time6;
    float pulse8 = 0.5 + 0.5 * sin(subtract7 * 6.2831853);
    float remap13 = 0.25 + along(pulse8, 0.0, 1.0) * (1.0 - 0.25);
    float multiply14 = add12 * remap13;
    float clamp15 = clamp(multiply14, 0.0, 0.85);
    float own9Alpha = s.alpha;
    float multiply16 = clamp15 * own9Alpha;
    float3 multiply17 = settings.tint * float3(multiply14);
    s.color = float3(0.0, 0.0, 0.0);
    s.alpha = multiply16;
    s.emissive = multiply17;
}

//# graph 1 5f6652ca7ecd7c97
//# draws both
//# node 1 color 0 0
//#   name tint
//#   hint Its color
//#   value 0.3 1 0.7 0
//# node 2 number 0 120
//#   name lines
//#   hint How many lines there are in a unit
//#   value 14 0 0 0
//#   limits 2 60
//# node 3 position 0 260
//# node 4 split 220 260
//# node 5 multiply 440 200
//# node 6 time 440 340
//#   in 0 2 2 2 2
//# node 7 subtract 640 200
//# node 8 pulse 840 200
//# node 9 own 0 440
//# node 10 brightness 220 440
//# node 11 rim 440 460
//#   in 0 1.5 1.5 1.5 1.5
//# node 12 add 640 440
//# node 13 remap 1040 200
//#   in 3 0.25 0.25 0.25 0.25
//# node 14 multiply 1240 300
//# node 15 clamp 1440 320
//#   in 2 0.85 0.85 0.85 0.85
//# node 16 multiply 1640 320
//# node 17 multiply 1440 80
//# node 18 fixedcolor 1640 0
//# node 19 surface 1860 80
//# link 3 0 4 0
//# link 4 1 5 0
//# link 2 0 5 1
//# link 5 0 7 0
//# link 6 0 7 1
//# link 7 0 8 0
//# link 9 0 10 0
//# link 10 0 12 0
//# link 11 0 12 1
//# link 8 0 13 0
//# link 12 0 14 0
//# link 13 0 14 1
//# link 14 0 15 0
//# link 15 0 16 0
//# link 9 1 16 1
//# link 1 0 17 0
//# link 14 0 17 1
//# link 18 0 19 0
//# link 16 0 19 1
//# link 17 0 19 2
