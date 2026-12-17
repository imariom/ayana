// For test_compute_gpu.cpp.

struct Settings {
    uint count;
    uint add;
    uint2 pad;
};
[[vk::binding(0, 0)]] ConstantBuffer<Settings> settings; // from a ring, at an offset
[[vk::binding(1, 0)]] RWStructuredBuffer<uint> numbers;

[shader("compute")]
[numthreads(16, 1, 1)]
void csSquares(uint3 id : SV_DispatchThreadID) {
    if (id.x < settings.count) numbers[id.x] = id.x * id.x + settings.add;
}

// Each number and the one before it: only right when it sees what csSquares wrote.
[[vk::binding(2, 0)]] RWStructuredBuffer<uint> sums;
[shader("compute")]
[numthreads(16, 1, 1)]
void csSums(uint3 id : SV_DispatchThreadID) {
    if (id.x < settings.count) sums[id.x] = numbers[id.x] + (id.x > 0 ? numbers[id.x - 1] : 0);
}
