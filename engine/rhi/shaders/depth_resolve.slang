// Takes one depth out of each pixel's four (DepthAttachment::resolve), for Vulkan and Direct3D 12. Direct3D 12 only does it itself
// on some GPUs, and Vulkan's own went wrong on Intel's Gen11 ones under Windows (D-388).
[[vk::binding(0, 0)]] Texture2DMS<float> depths;

[shader("vertex")]
float4 vsResolve(uint vid : SV_VertexID) : SV_Position {
    return float4(vid == 1 ? 3.0 : -1.0, vid == 2 ? 3.0 : -1.0, 0.0, 1.0);
}

[shader("fragment")]
float fsFirst(float4 position : SV_Position) : SV_Depth {
    return depths.Load(int2(position.xy), 0);
}

// The smallest, which is the furthest with reverse-Z.
[shader("fragment")]
float fsFurthest(float4 position : SV_Position) : SV_Depth {
    const int2 at = int2(position.xy);
    float depth = depths.Load(at, 0);
    for (int i = 1; i < 4; ++i) depth = min(depth, depths.Load(at, i));
    return depth;
}
