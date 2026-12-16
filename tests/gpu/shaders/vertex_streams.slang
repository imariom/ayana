// Every stream a mesh can have, shown as colors: one column of the target each (tests/gpu/test_vertex_streams_gpu.cpp).

struct VSIn {
    float3 position : POSITION;
    float3 normal : NORMAL;
    float2 uv : TEXCOORD0;
    float4 tangent : TANGENT;
    uint4 joints : BLENDINDICES;
    float4 weights : BLENDWEIGHT;
};

struct VSOut {
    float4 position : SV_Position;
    nointerpolation float4 value0 : COLOR0;
    nointerpolation float4 value1 : COLOR1;
    nointerpolation float4 value2 : COLOR2;
    nointerpolation float4 value3 : COLOR3;
    nointerpolation float4 value4 : COLOR4;
    nointerpolation float4 value5 : COLOR5;
};

[shader("vertex")]
VSOut vsMain(VSIn i) {
    VSOut o;
    o.position = float4(i.position, 1.0);
    o.value0 = float4(i.position.z, 0, 0, 1);
    o.value1 = float4(i.normal, 1);
    o.value2 = float4(i.uv, 0, 1);
    o.value3 = i.tangent;
    o.value4 = float4(i.joints) / 1000.0;
    o.value5 = i.weights;
    return o;
}

[shader("fragment")]
float4 fsMain(VSOut i) : SV_Target {
    switch (uint(i.position.x)) {
    case 0: return i.value0;
    case 1: return i.value1;
    case 2: return i.value2;
    case 3: return i.value3;
    case 4: return i.value4;
    default: return i.value5;
    }
}
