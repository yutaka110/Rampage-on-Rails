#include "ParticleComputeConfig.hlsli"

struct EmitterSpawnRequest
{
    uint spawnRequest;
    uint emitterKey;
    uint2 pad;
    float4 tint;
    float4 scaleAndParams;
    float4 effectParams;
    float4 particleShapeParams;
    float4 emitterParams;
    float4 uvRect;
    uint textureIndex;
    uint3 pad1;
};

struct DispatchArgs
{
    uint threadGroupCountX;
    uint threadGroupCountY;
    uint threadGroupCountZ;
};

cbuffer PoolConstants : register(b0)
{
    float4x4 gViewProjection;
    float gDeltaTime;
    float gTime;
    uint gMaxParticles;
    uint gSliceOffset;
    uint gSliceCount;
    uint gEmitterKey;
    uint gEmitterResetToken;
    float gTimelineAge;
    float4 gTint;
    float4 gScaleAndParams;
    float4 gEffectParams;
    float4 gParticleShapeParams;
    float4 gEmitterParams;
    float4 gUvRect;
    uint gTextureIndex;
    uint3 gTextureIndexPad;
};

RWByteAddressBuffer gCounters : register(u4);
RWStructuredBuffer<EmitterSpawnRequest> gEmitterSpawnRequests : register(u7);
RWStructuredBuffer<uint> gEmitterSpawnOffsets : register(u8);
RWStructuredBuffer<DispatchArgs> gSpawnDispatchArgs : register(u9);

groupshared uint sPrefix[GE3_PARTICLE_EMITTER_CAPACITY];

[numthreads(GE3_PARTICLE_EMITTER_CAPACITY, 1, 1)]
void main(uint3 groupThreadId : SV_GroupThreadID)
{
    uint emitterIndex = groupThreadId.x;
    EmitterSpawnRequest request = gEmitterSpawnRequests[emitterIndex];
    uint requestCount = request.emitterKey != 0 ? min(request.spawnRequest, gMaxParticles) : 0;
    sPrefix[emitterIndex] = requestCount;
    GroupMemoryBarrierWithGroupSync();

    [unroll]
    for (uint offset = 1; offset < GE3_PARTICLE_EMITTER_CAPACITY; offset <<= 1)
    {
        uint add = emitterIndex >= offset ? sPrefix[emitterIndex - offset] : 0;
        GroupMemoryBarrierWithGroupSync();
        sPrefix[emitterIndex] += add;
        GroupMemoryBarrierWithGroupSync();
    }

    uint inclusiveOffset = sPrefix[emitterIndex];
    gEmitterSpawnOffsets[emitterIndex] = inclusiveOffset;

    if (emitterIndex == GE3_PARTICLE_EMITTER_CAPACITY - 1)
    {
        uint totalSpawnRequest = inclusiveOffset;
        uint totalSpawn = min(totalSpawnRequest, gMaxParticles);
        uint availableDead = gCounters.Load(GE3_PARTICLE_COUNTER_DEAD_OFFSET);
        uint deadListShortage = totalSpawnRequest > availableDead ? totalSpawnRequest - availableDead : 0;
        gCounters.Store(GE3_PARTICLE_COUNTER_SPAWN_THREADS_OFFSET, totalSpawn);
        gCounters.Store(GE3_PARTICLE_COUNTER_SPAWN_REQUESTS_OFFSET, totalSpawnRequest);
        gCounters.Store(GE3_PARTICLE_COUNTER_DEAD_SHORTAGE_OFFSET, deadListShortage);

        DispatchArgs args;
        args.threadGroupCountX = max(1, (totalSpawn + GE3_PARTICLE_COMPUTE_THREAD_GROUP_SIZE - 1)
            / GE3_PARTICLE_COMPUTE_THREAD_GROUP_SIZE);
        args.threadGroupCountY = 1;
        args.threadGroupCountZ = 1;
        gSpawnDispatchArgs[0] = args;
    }
}
