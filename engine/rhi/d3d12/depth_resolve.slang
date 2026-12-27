// Takes one depth out of each pixel's four (DepthAttachment::resolve). Direct3D 12 resolves colors itself, but depths only on some GPUs.
[[vk::binding(0, 0)]] Texture2DMS<float> depths;
[[vk::binding(1, 0)]] ConstantBuffer<uint4> which; // x: 1 for the smallest, which is the furthest with reverse-Z; 0 for the first

[shader("vertex")]
float4 vsResolve(uint vid : SV_VertexID) : SV_Position {
    return float4(vid == 1 ? 3.0 : -1.0, vid == 2 ? 3.0 : -1.0, 0.0, 1.0);
}

[shader("fragment")]
float fsResolve(float4 position : SV_Position) : SV_Depth {
    const int2 at = int2(position.xy);
    float depth = depths.Load(at, 0);
    if (which.x != 0)
        for (int i = 1; i < 4; ++i) depth = min(depth, depths.Load(at, i));
    return depth;
}
