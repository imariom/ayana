// Written by the graph under it: change that, in the Material Graph panel.
//@ mesh
//@ color tint = 0.35 0.8 1  Its color
//@ float strength = 2.5 0 6  How bright it is

// How far from one number to another: 0 to 1 between them, whichever is larger.
vector<float, N> along<let N : int>(vector<float, N> x, float from, float to) { return (x - from) / (abs(to - from) < 0.000001 ? 0.000001 : to - from); }
float along(float x, float from, float to) { return (x - from) / (abs(to - from) < 0.000001 ? 0.000001 : to - from); }

void surface(inout Surface s) {
    float rim3 = pow(saturate(1.0 - dot(s.normal, s.toEye)), 2.5);
    float split5Y = float4(s.worldPos, 1.0).y;
    float time6 = time() * 0.35;
    float subtract7 = split5Y - time6;
    float fraction8 = frac(subtract7);
    float smooth9 = smoothstep(0.0, 1.0, along(fraction8, 0.9, 1.0));
    float multiply10 = smooth9 * 0.35;
    float add11 = rim3 + multiply10;
    float clamp14 = clamp(add11, 0.0, 1.0);
    float3 multiply12 = settings.tint * float3(settings.strength);
    float3 multiply13 = multiply12 * float3(add11);
    s.color = settings.tint;
    s.alpha = clamp14;
    s.emissive = multiply13;
}

//# graph 1 8e266bfccbba7649
//# draws mesh
//# node 1 color 0 0
//#   name tint
//#   hint Its color
//#   value 0.35 0.8 1 0
//# node 2 number 0 120
//#   name strength
//#   hint How bright it is
//#   value 2.5 0 0 0
//#   limits 0 6
//# node 3 rim 0 260
//#   in 0 2.5 2.5 2.5 2.5
//# node 4 position 0 380
//# node 5 split 220 380
//# node 6 time 220 540
//#   in 0 0.35 0.35 0.35 0.35
//# node 7 subtract 440 420
//# node 8 fraction 640 420
//# node 9 smooth 840 420
//#   in 1 0.9 0.9 0.9 0.9
//# node 10 multiply 1040 420
//#   in 1 0.35 0.35 0.35 0.35
//# node 11 add 1040 260
//# node 12 multiply 640 80
//# node 13 multiply 1260 80
//# node 14 clamp 1260 260
//# node 15 surface 1500 80
//# link 4 0 5 0
//# link 5 1 7 0
//# link 6 0 7 1
//# link 7 0 8 0
//# link 8 0 9 0
//# link 9 0 10 0
//# link 3 0 11 0
//# link 10 0 11 1
//# link 1 0 12 0
//# link 2 0 12 1
//# link 12 0 13 0
//# link 11 0 13 1
//# link 11 0 14 0
//# link 1 0 15 0
//# link 14 0 15 1
//# link 13 0 15 2
