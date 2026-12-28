// What a ray needs to know of the triangles it hits (D-385), from a mesh's own buffers: normals, uvs and colors. For a mesh that's posed
// also where its corners are now, which its acceleration structure is then built from.

import common;

struct Params {
    uint triangles, firstIndex, shortIndices, firstTriangle; // the last: where its triangles go in `records`
    uint posed, firstJoint, colored, pad;
};
[[vk::binding(0, 0)]] ConstantBuffer<Params> params;
[[vk::binding(1, 0)]] StructuredBuffer<uint> vertices; // render::Vertex: 8 each
[[vk::binding(2, 0)]] StructuredBuffer<uint> indices;
[[vk::binding(3, 0)]] StructuredBuffer<uint> skin;     // assets::SkinVertex: 4 each
[[vk::binding(4, 0)]] StructuredBuffer<uint> colors;   // four 16-bit ones: 2 each
[[vk::binding(5, 0)]] StructuredBuffer<float4x4> joints;
[[vk::binding(6, 0)]] RWStructuredBuffer<uint> records; // 10 each: rays.slangh reads them
[[vk::binding(7, 0)]] RWStructuredBuffer<float> corners;

uint indexAt(uint i) {
    if (params.shortIndices == 0) return indices[i];
    return (indices[i >> 1] >> ((i & 1) * 16)) & 0xffff;
}
float3 threeAt(uint i) { return asfloat(uint3(vertices[i], vertices[i + 1], vertices[i + 2])); }

uint foldedNormal(float3 n) { // onto an octahedron, 16 bits a side
    n /= max(abs(n.x) + abs(n.y) + abs(n.z), 1e-9);
    float2 p = n.z >= 0.0 ? n.xy : (1.0 - abs(n.yx)) * select(n.xy >= 0.0, float2(1.0), float2(-1.0));
    const uint2 q = uint2(round(saturate(p * 0.5 + 0.5) * 65535.0));
    return q.x | (q.y << 16);
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csTriangles(uint3 id : SV_DispatchThreadID) {
    if (id.x >= params.triangles) return;
    const uint out = (params.firstTriangle + id.x) * 10;
    float3 at[3];
    float2 uvs[3];
    for (uint k = 0; k < 3; ++k) {
        const uint v = indexAt(params.firstIndex + id.x * 3 + k), from = v * 8;
        float3 position = threeAt(from), normal = threeAt(from + 3);
        uvs[k] = asfloat(uint2(vertices[from + 6], vertices[from + 7]));
        if (params.posed != 0) {
            const uint4 s = uint4(skin[v * 4], skin[v * 4 + 1], skin[v * 4 + 2], skin[v * 4 + 3]);
            const uint4 which = uint4(s.x & 0xffff, s.x >> 16, s.y & 0xffff, s.y >> 16);
            const float4 weights = float4(uint4(s.z & 0xffff, s.z >> 16, s.w & 0xffff, s.w >> 16)) / 65535.0;
            const float4x4 m = posed(joints, params.firstJoint, which, weights);
            position = mul(m, float4(position, 1.0)).xyz;
            normal = mul(m, float4(normal, 0.0)).xyz;
            const uint c = (id.x * 3 + k) * 3;
            corners[c] = position.x;
            corners[c + 1] = position.y;
            corners[c + 2] = position.z;
        }
        at[k] = position;
        records[out + k] = foldedNormal(normal);
        records[out + 3 + k] = f32tof16(uvs[k].x) | (f32tof16(uvs[k].y) << 16);
        uint color = 0xffffffff;
        if (params.colored != 0) {
            const uint2 c = uint2(colors[v * 2], colors[v * 2 + 1]);
            color = ((c.x & 0xffff) >> 8) | ((c.x >> 24) << 8) | (((c.y & 0xffff) >> 8) << 16) | ((c.y >> 24) << 24);
        }
        records[out + 6 + k] = color;
    }
    // How fast the picture goes by, for a level that's as sharp as the ray is wide: uv per unit.
    const float2 u = uvs[1] - uvs[0], w = uvs[2] - uvs[0];
    records[out + 9] = asuint(sqrt(abs(u.x * w.y - u.y * w.x) / max(length(cross(at[1] - at[0], at[2] - at[0])), 1e-12)));
}
