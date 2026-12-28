// Written by the graph under it: change that, in the Material Graph panel.
//@ mesh
//@ color hot = 1 0.42 0.08  What the cracks glow with
//@ float heat = 5 0 12  How bright they are

// How far from one number to another: 0 to 1 between them, whichever is larger.
vector<float, N> along<let N : int>(vector<float, N> x, float from, float to) { return (x - from) / (abs(to - from) < 0.000001 ? 0.000001 : to - from); }
float along(float x, float from, float to) { return (x - from) / (abs(to - from) < 0.000001 ? 0.000001 : to - from); }

void surface(inout Surface s) {
    float2 scroll1 = s.uv + float2(0.03, 0.015) * time();
    float clouds2 = clouds(scroll1 * 7.0);
    float3 gradient12 = lerp(float3(0.021980947, 0.0173891, 0.01960665), float3(0.08353512, 0.0637238, 0.059253525), saturate(clouds2));
    float3 multiply9 = settings.hot * float3(settings.heat);
    float time6 = time() * 0.25;
    float pulse7 = 0.5 + 0.5 * sin(time6 * 6.2831853);
    float remap8 = 0.6 + along(pulse7, 0.0, 1.0) * (1.0 - 0.6);
    float3 multiply10 = multiply9 * float3(remap8);
    float smooth3 = smoothstep(0.0, 1.0, along(clouds2, 0.47, 0.3));
    float3 multiply11 = multiply10 * float3(smooth3);
    s.color = gradient12;
    s.emissive = multiply11;
    s.roughness = 0.9;
}

//# graph 1 74b84436b2239d0f
//# draws mesh
//# node 1 scroll 0 200
//#   in 1 0.03 0.015 0 0
//# node 2 clouds 220 200
//#   in 1 7 7 7 7
//# node 3 smooth 440 200
//#   in 1 0.47 0.47 0.47 0.47
//#   in 2 0.3 0.3 0.3 0.3
//# node 4 color 440 0
//#   name hot
//#   hint What the cracks glow with
//#   value 1 0.42 0.08 0
//# node 5 number 440 100
//#   name heat
//#   hint How bright they are
//#   value 5 0 0 0
//#   limits 0 12
//# node 6 time 440 360
//#   in 0 0.25 0.25 0.25 0.25
//# node 7 pulse 660 360
//# node 8 remap 860 360
//#   in 3 0.6 0.6 0.6 0.6
//# node 9 multiply 860 60
//# node 10 multiply 1060 120
//# node 11 multiply 1260 160
//# node 12 gradient 1060 300
//#   in 0 0.16 0.14 0.15 0
//#   in 1 0.32 0.28 0.27 0
//# node 13 value 1260 400
//#   value 0.9 0 0 0
//# node 14 surface 1500 160
//# link 1 0 2 0
//# link 2 0 3 0
//# link 6 0 7 0
//# link 7 0 8 0
//# link 4 0 9 0
//# link 5 0 9 1
//# link 9 0 10 0
//# link 8 0 10 1
//# link 10 0 11 0
//# link 3 0 11 1
//# link 2 0 12 2
//# link 12 0 14 0
//# link 11 0 14 2
//# link 13 0 14 4
