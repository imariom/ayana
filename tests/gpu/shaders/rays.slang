// test_rays_gpu: what each ray hits first (D-385).
struct Ray {
    float4 from, along;
};
[[vk::binding(0, 0)]] RaytracingAccelerationStructure scene;
[[vk::binding(1, 0)]] StructuredBuffer<Ray> rays;
[[vk::binding(2, 0)]] RWStructuredBuffer<float4> hits; // the instance's id (-1: nothing), the triangle, how far, and which side

[shader("compute")]
[numthreads(1, 1, 1)]
void csTrace(uint3 id : SV_DispatchThreadID) {
    const Ray r = rays[id.x];
    RayDesc d;
    d.Origin = r.from.xyz;
    d.TMin = 0.0;
    d.Direction = r.along.xyz;
    d.TMax = 1000.0;
    RayQuery<RAY_FLAG_NONE> q;
    q.TraceRayInline(scene, RAY_FLAG_NONE, 0xff, d);
    while (q.Proceed())
        if (q.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE && q.CandidateTriangleBarycentrics().x < 0.5) q.CommitNonOpaqueTriangleHit(); // its half by the first edge
    hits[id.x] = q.CommittedStatus() == COMMITTED_TRIANGLE_HIT
        ? float4(q.CommittedInstanceID(), q.CommittedPrimitiveIndex(), q.CommittedRayT(), q.CommittedTriangleBarycentrics().x) : float4(-1.0);
}
