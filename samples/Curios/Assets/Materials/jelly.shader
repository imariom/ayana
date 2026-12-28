// Written by the graph under it: change that, in the Material Graph panel.
//@ mesh
//@ float wobble = 0.06 0 0.3  How far it moves
//@ color tint = 0.95 0.35 0.6  Its color

void vertex(inout Vertex v) {
    float3 normal9 = v.normal;
    float split3Y = float4(v.position, 1.0).y;
    float multiply4 = split3Y * 7.0;
    float time5 = time() * 4.0;
    float add6 = multiply4 + time5;
    float sine7 = sin(add6);
    float multiply8 = sine7 * settings.wobble;
    float3 multiply10 = normal9 * float3(multiply8);
    v.position += multiply10;
}

void surface(inout Surface s) {
    float3 multiply14 = settings.tint * float3(0.7);
    float rim13 = pow(saturate(1.0 - dot(s.normal, s.toEye)), 2.0);
    float3 multiply15 = multiply14 * float3(rim13);
    s.color = settings.tint;
    s.emissive = multiply15;
    s.roughness = 0.12;
}

//# graph 1 12ae1cfdd2e6d153
//# draws mesh
//# node 1 number 0 0
//#   name wobble
//#   hint How far it moves
//#   value 0.06 0 0 0
//#   limits 0 0.3
//# node 2 position 0 120
//# node 3 split 220 120
//# node 4 multiply 440 120
//#   in 1 7 7 7 7
//# node 5 time 440 260
//#   in 0 4 4 4 4
//# node 6 add 640 120
//# node 7 sine 840 120
//# node 8 multiply 1040 60
//# node 9 normal 1040 220
//# node 10 multiply 1240 100
//# node 11 corners 1460 100
//# node 12 color 840 360
//#   name tint
//#   hint Its color
//#   value 0.95 0.35 0.6 0
//# node 13 rim 840 480
//#   in 0 2 2 2 2
//# node 14 multiply 1060 420
//#   in 1 0.7 0.7 0.7 0.7
//# node 15 multiply 1260 420
//# node 16 value 1260 560
//#   value 0.12 0 0 0
//# node 17 surface 1460 300
//# link 2 0 3 0
//# link 3 1 4 0
//# link 4 0 6 0
//# link 5 0 6 1
//# link 6 0 7 0
//# link 7 0 8 0
//# link 1 0 8 1
//# link 9 0 10 0
//# link 8 0 10 1
//# link 10 0 11 0
//# link 12 0 14 0
//# link 14 0 15 0
//# link 13 0 15 1
//# link 12 0 17 0
//# link 15 0 17 2
//# link 16 0 17 4
