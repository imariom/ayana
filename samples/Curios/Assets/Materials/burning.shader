// Written by the graph under it: change that, in the Material Graph panel.
//@ mesh
//@ cutout
//@ color fire = 1 0.5 0.12  What its edge burns with

// How far from one number to another: 0 to 1 between them, whichever is larger.
vector<float, N> along<let N : int>(vector<float, N> x, float from, float to) { return (x - from) / (abs(to - from) < 0.000001 ? 0.000001 : to - from); }
float along(float x, float from, float to) { return (x - from) / (abs(to - from) < 0.000001 ? 0.000001 : to - from); }

void surface(inout Surface s) {
    float checker12 = frac(dot(floor(s.uv * float2(4.0, 4.0)), float2(0.5))) * 2.0;
    float3 gradient13 = lerp(float3(0.14731899, 0.068384856, 0.027211785), float3(0.26327342, 0.13286833, 0.05497173), saturate(checker12));
    float clouds5 = clouds(s.uv * 6.0);
    float time1 = time() * 0.12;
    float pulse2 = 0.5 + 0.5 * sin(time1 * 6.2831853);
    float remap3 = 0.2 + along(pulse2, 0.0, 1.0) * (0.58 - 0.2);
    float subtract6 = clouds5 - remap3;
    float step7 = step(0.0, subtract6);
    float3 multiply10 = settings.fire * float3(9.0);
    float smooth8 = smoothstep(0.0, 1.0, along(subtract6, 0.09, 0.0));
    float3 multiply11 = multiply10 * float3(smooth8);
    s.color = gradient13;
    s.alpha = step7;
    s.emissive = multiply11;
}

//# graph 1 5de403fef1c596c0
//# draws mesh cutout
//# node 1 time 0 0
//#   in 0 0.12 0.12 0.12 0.12
//# node 2 pulse 220 0
//# node 3 remap 440 -60
//#   in 3 0.2 0.2 0.2 0.2
//#   in 4 0.58 0.58 0.58 0.58
//# node 4 uv 0 160
//# node 5 clouds 220 160
//#   in 1 6 6 6 6
//# node 6 subtract 440 140
//# node 7 step 660 200
//#   in 1 0 0 0 0
//# node 8 smooth 660 40
//#   in 1 0.09 0.09 0.09 0.09
//#   in 2 0 0 0 0
//# node 9 color 660 -100
//#   name fire
//#   hint What its edge burns with
//#   value 1 0.5 0.12 0
//# node 10 multiply 880 -60
//#   in 1 9 9 9 9
//# node 11 multiply 1080 0
//# node 12 checker 660 340
//#   in 1 4 4 0 0
//# node 13 gradient 880 340
//#   in 0 0.42 0.29 0.18 0
//#   in 1 0.55 0.4 0.26 0
//# node 14 surface 1300 60
//# link 1 0 2 0
//# link 2 0 3 0
//# link 4 0 5 0
//# link 5 0 6 0
//# link 3 0 6 1
//# link 6 0 7 0
//# link 6 0 8 0
//# link 9 0 10 0
//# link 10 0 11 0
//# link 8 0 11 1
//# link 12 0 13 2
//# link 13 0 14 0
//# link 7 0 14 1
//# link 11 0 14 2
