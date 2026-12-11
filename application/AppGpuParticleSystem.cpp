#include "AppGpuParticleSystem.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {
constexpr uint32_t kParticleComputeThreadGroupSize = GE3_PARTICLE_COMPUTE_THREAD_GROUP_SIZE;
constexpr uint32_t kTrailViewProjectionStride = D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT;
static_assert(sizeof(ge3::Matrix4x4) <= kTrailViewProjectionStride);

constexpr uint32_t ParticleComputeGroupCount(uint32_t threadCount) {
    return (threadCount + (kParticleComputeThreadGroupSize - 1)) / kParticleComputeThreadGroupSize;
}

struct ParticleForGpuLayout {
    ge3::Matrix4x4 wvp;
    ge3::Matrix4x4 world;
    ge3::Vector4 color;
    ge3::Vector4 uvRect;
    uint32_t textureIndex;
    uint32_t pad[3];
};

constexpr UINT kGpuManagedParticleConstantDwordCount = 52;

struct TrailHistoryPointLayout {
    ge3::Vector4 position;
};

static_assert(sizeof(uint32_t) == GE3_PARTICLE_COUNTER_WORD_BYTES);
constexpr size_t kParticlePoolCounterBytes = GE3_PARTICLE_COUNTER_BUFFER_BYTES;

void LogGpuEmitterSlotOverflow(
    uint32_t emitterKey,
    uint32_t fallbackSlot,
    uint32_t capacity,
    uint64_t overflowTotal) {
    char message[256]{};
    std::snprintf(
        message,
        sizeof(message),
        "[AppGpuParticleSystem] GPU emitter slot overflow: key=%u fallbackSlot=%u capacity=%u overflowTotal=%llu\n",
        emitterKey,
        fallbackSlot,
        capacity,
        static_cast<unsigned long long>(overflowTotal));
    OutputDebugStringA(message);
}

Microsoft::WRL::ComPtr<ID3D12Resource> CreateDefaultBuffer(
    ID3D12Device* device,
    size_t size,
    D3D12_RESOURCE_FLAGS flags) {
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;

    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = (size + 0xFF) & ~static_cast<size_t>(0xFF);
    desc.Height = 1;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.Format = DXGI_FORMAT_UNKNOWN;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    desc.Flags = flags;

    Microsoft::WRL::ComPtr<ID3D12Resource> resource;
    if (FAILED(device->CreateCommittedResource(
            &heap,
            D3D12_HEAP_FLAG_NONE,
            &desc,
            D3D12_RESOURCE_STATE_COMMON,
            nullptr,
            IID_PPV_ARGS(&resource)))) {
        return nullptr;
    }
    return resource;
}

Microsoft::WRL::ComPtr<ID3D12Resource> CreateUploadBuffer(ID3D12Device* device, size_t size) {
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_UPLOAD;

    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = (size + 0xFF) & ~static_cast<size_t>(0xFF);
    desc.Height = 1;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.Format = DXGI_FORMAT_UNKNOWN;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

    Microsoft::WRL::ComPtr<ID3D12Resource> resource;
    if (FAILED(device->CreateCommittedResource(
            &heap,
            D3D12_HEAP_FLAG_NONE,
            &desc,
            D3D12_RESOURCE_STATE_GENERIC_READ,
            nullptr,
            IID_PPV_ARGS(&resource)))) {
        return nullptr;
    }
    return resource;
}

Microsoft::WRL::ComPtr<ID3D12Resource> CreateReadbackBuffer(ID3D12Device* device, size_t size) {
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_READBACK;

    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = (size + 0xFF) & ~static_cast<size_t>(0xFF);
    desc.Height = 1;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.Format = DXGI_FORMAT_UNKNOWN;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

    Microsoft::WRL::ComPtr<ID3D12Resource> resource;
    if (FAILED(device->CreateCommittedResource(
            &heap,
            D3D12_HEAP_FLAG_NONE,
            &desc,
            D3D12_RESOURCE_STATE_COPY_DEST,
            nullptr,
            IID_PPV_ARGS(&resource)))) {
        return nullptr;
    }
    return resource;
}

D3D12_RESOURCE_BARRIER MakeTransition(
    ID3D12Resource* resource,
    D3D12_RESOURCE_STATES before,
    D3D12_RESOURCE_STATES after) {
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition.pResource = resource;
    barrier.Transition.StateBefore = before;
    barrier.Transition.StateAfter = after;
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    return barrier;
}

D3D12_RESOURCE_BARRIER MakeUavBarrier(ID3D12Resource* resource) {
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    barrier.UAV.pResource = resource;
    return barrier;
}

void TransitionIfNeeded(
    ID3D12GraphicsCommandList* commandList,
    ID3D12Resource* resource,
    D3D12_RESOURCE_STATES& currentState,
    D3D12_RESOURCE_STATES nextState) {
    if (commandList == nullptr || resource == nullptr || currentState == nextState) {
        return;
    }

    D3D12_RESOURCE_BARRIER barrier = MakeTransition(resource, currentState, nextState);
    commandList->ResourceBarrier(1, &barrier);
    currentState = nextState;
}

bool EnsureDefaultBuffer(
    ID3D12Device* device,
    const ge3::graphics::TransientBufferDesc& desc,
    Microsoft::WRL::ComPtr<ID3D12Resource>& resource,
    size_t& currentBytes,
    D3D12_RESOURCE_STATES& currentState) {
    if (resource != nullptr && currentBytes == desc.sizeInBytes) {
        return true;
    }

    resource = CreateDefaultBuffer(device, desc.sizeInBytes, desc.flags);
    if (resource == nullptr) {
        currentBytes = 0;
        return false;
    }

    currentBytes = desc.sizeInBytes;
    currentState = D3D12_RESOURCE_STATE_COMMON;
    return true;
}

std::vector<AppGpuParticleSystem::ParticleStateSample> BuildInitialParticleStates(uint32_t maxParticles) {
    std::vector<AppGpuParticleSystem::ParticleStateSample> initial(maxParticles);
    for (uint32_t i = 0; i < maxParticles; ++i) {
        const float seed = static_cast<float>((i * 1664525u + 1013904223u) & 0xffffu) / 65535.0f;
        initial[i].position = {
            (static_cast<float>(i % 256) / 255.0f - 0.5f) * 8.0f,
            (static_cast<float>((i / 256) % 256) / 255.0f - 0.5f) * 4.0f,
            2.0f + seed * 4.0f};
        initial[i].velocity = {
            seed * 0.6f - 0.3f,
            0.4f + seed * 0.8f,
            seed * 0.4f - 0.2f};
        initial[i].lifetime = 2.0f + seed * 3.0f;
        initial[i].age = seed * initial[i].lifetime;
        initial[i].color = {0.25f + seed * 0.75f, 0.55f, 1.0f, 1.0f};
        initial[i].scale = {0.08f + seed * 0.08f, 0.08f + seed * 0.08f, 1.0f};
        initial[i].seed = seed;
        initial[i].shape = {};
        initial[i].emitterKey = 0;
    }
    return initial;
}

void UploadInitialParticleState(
    ID3D12GraphicsCommandList* commandList,
    ID3D12Resource* destination,
    ID3D12Resource* upload,
    D3D12_RESOURCE_STATES& destinationState,
    uint32_t maxParticles) {
    if (commandList == nullptr || destination == nullptr || upload == nullptr || maxParticles == 0) {
        return;
    }

    D3D12_RESOURCE_BARRIER stateCopy =
        MakeTransition(destination, destinationState, D3D12_RESOURCE_STATE_COPY_DEST);
    commandList->ResourceBarrier(1, &stateCopy);
    destinationState = D3D12_RESOURCE_STATE_COPY_DEST;

    commandList->CopyBufferRegion(
        destination,
        0,
        upload,
        0,
        sizeof(AppGpuParticleSystem::ParticleStateSample) * maxParticles);

    D3D12_RESOURCE_BARRIER stateReady =
        MakeTransition(destination, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    commandList->ResourceBarrier(1, &stateReady);
    destinationState = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
}
} // namespace

size_t AppGpuParticleSystem::ParticleRenderBufferBytes(uint32_t maxParticles) {
    return sizeof(ParticleForGpuLayout) * maxParticles;
}

size_t AppGpuParticleSystem::ParticleStateBytes(uint32_t maxParticles) {
    return sizeof(ParticleStateSample) * maxParticles;
}

void AppGpuParticleSystem::ResetGpuManagedEmitterAllocator() {
    gpuManagedEmitterAllocatorEpoch_ = 0;
    gpuManagedEmitterSlotKeys_.fill(0);
    gpuManagedEmitterSlotTouched_.fill(0);
    gpuManagedEmitterSlotByKey_.clear();
    gpuManagedEmitterOverflowThisFrame_ = 0;
    gpuManagedEmitterOverflowTotal_ = 0;
}

uint32_t AppGpuParticleSystem::CountGpuManagedActiveEmitterSlots() const {
    uint32_t activeSlots = 0;
    for (uint64_t touchedEpoch : gpuManagedEmitterSlotTouched_) {
        if (touchedEpoch == gpuManagedEmitterAllocatorEpoch_) {
            ++activeSlots;
        }
    }
    return activeSlots;
}

uint32_t AppGpuParticleSystem::ResolveGpuManagedEmitterSlot(
    uint32_t emitterKey,
    uint32_t fallbackSlot,
    bool beginFrame) {
    if (beginFrame) {
        ++gpuManagedEmitterAllocatorEpoch_;
        gpuManagedEmitterOverflowThisFrame_ = 0;
        if (gpuManagedEmitterAllocatorEpoch_ == 0) {
            ResetGpuManagedEmitterAllocator();
            gpuManagedEmitterAllocatorEpoch_ = 1;
        }
    }

    const uint32_t key = emitterKey != 0 ? emitterKey : fallbackSlot + 1;
    const auto existing = gpuManagedEmitterSlotByKey_.find(key);
    if (existing != gpuManagedEmitterSlotByKey_.end() &&
        existing->second < kMaxGpuParticleEmitters &&
        gpuManagedEmitterSlotKeys_[existing->second] == key) {
        gpuManagedEmitterSlotTouched_[existing->second] = gpuManagedEmitterAllocatorEpoch_;
        return existing->second;
    }

    uint32_t selectedSlot = kMaxGpuParticleEmitters;
    for (uint32_t slot = 0; slot < kMaxGpuParticleEmitters; ++slot) {
        if (gpuManagedEmitterSlotKeys_[slot] == 0) {
            selectedSlot = slot;
            break;
        }
    }

    if (selectedSlot == kMaxGpuParticleEmitters) {
        uint64_t oldestTouch = gpuManagedEmitterAllocatorEpoch_;
        for (uint32_t slot = 0; slot < kMaxGpuParticleEmitters; ++slot) {
            if (gpuManagedEmitterSlotTouched_[slot] != gpuManagedEmitterAllocatorEpoch_ &&
                gpuManagedEmitterSlotTouched_[slot] <= oldestTouch) {
                oldestTouch = gpuManagedEmitterSlotTouched_[slot];
                selectedSlot = slot;
            }
        }
    }

    if (selectedSlot == kMaxGpuParticleEmitters) {
        if (gpuManagedEmitterOverflowThisFrame_ == 0) {
            LogGpuEmitterSlotOverflow(
                key,
                fallbackSlot,
                kMaxGpuParticleEmitters,
                gpuManagedEmitterOverflowTotal_ + 1);
        }
        ++gpuManagedEmitterOverflowThisFrame_;
        ++gpuManagedEmitterOverflowTotal_;
        selectedSlot = fallbackSlot % kMaxGpuParticleEmitters;
    }

    const uint32_t previousKey = gpuManagedEmitterSlotKeys_[selectedSlot];
    if (previousKey != 0) {
        gpuManagedEmitterSlotByKey_.erase(previousKey);
    }
    gpuManagedEmitterSlotKeys_[selectedSlot] = key;
    gpuManagedEmitterSlotTouched_[selectedSlot] = gpuManagedEmitterAllocatorEpoch_;
    gpuManagedEmitterSlotByKey_[key] = selectedSlot;
    return selectedSlot;
}

size_t AppGpuParticleSystem::TrailControlPointBufferBytes(uint32_t maxSegments) {
    return sizeof(TrailMeshStreamControlPointSample) * (static_cast<size_t>(maxSegments) + 1);
}

size_t AppGpuParticleSystem::TrailSegmentBufferBytes(uint32_t maxSegments) {
    return sizeof(TrailMeshStreamSegmentSample) * maxSegments;
}

size_t AppGpuParticleSystem::TrailVertexBufferBytes(uint32_t maxSegments) {
    return sizeof(TrailMeshStreamVertexSample) * (static_cast<size_t>(maxSegments) + 1) * 2;
}

size_t AppGpuParticleSystem::TrailIndexBufferBytes(uint32_t maxSegments) {
    return sizeof(uint32_t) * static_cast<size_t>(maxSegments) * 6;
}

size_t AppGpuParticleSystem::TrailDrawArgsBufferBytes() {
    return sizeof(D3D12_DRAW_INDEXED_ARGUMENTS);
}

size_t AppGpuParticleSystem::TrailHistoryBufferBytes(uint32_t maxControlPoints) {
    return sizeof(TrailHistoryPointLayout) * maxControlPoints;
}

bool AppGpuParticleSystem::CreateParticleOutputViews(ID3D12Device* device) {
    if (device == nullptr || particleOutput_ == nullptr || !particleSrv_.IsValid() || !particleUav_.IsValid()) {
        return false;
    }

    D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};
    srvDesc.Format = DXGI_FORMAT_UNKNOWN;
    srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srvDesc.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
    srvDesc.Buffer.NumElements = maxParticles_;
    srvDesc.Buffer.StructureByteStride = sizeof(ParticleForGpuLayout);
    device->CreateShaderResourceView(particleOutput_.Get(), &srvDesc, particleSrv_.cpu);

    D3D12_UNORDERED_ACCESS_VIEW_DESC outputUav{};
    outputUav.Format = DXGI_FORMAT_UNKNOWN;
    outputUav.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
    outputUav.Buffer.NumElements = maxParticles_;
    outputUav.Buffer.StructureByteStride = sizeof(ParticleForGpuLayout);
    device->CreateUnorderedAccessView(particleOutput_.Get(), nullptr, &outputUav, particleUav_.cpu);
    return true;
}

bool AppGpuParticleSystem::CreateDedicatedParticleOutputViews(ID3D12Device* device) {
    if (device == nullptr ||
        dedicatedParticleOutput_ == nullptr ||
        !dedicatedParticleSrv_.IsValid() ||
        !dedicatedParticleUav_.IsValid()) {
        return false;
    }

    D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};
    srvDesc.Format = DXGI_FORMAT_UNKNOWN;
    srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srvDesc.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
    srvDesc.Buffer.NumElements = maxParticles_;
    srvDesc.Buffer.StructureByteStride = sizeof(ParticleForGpuLayout);
    device->CreateShaderResourceView(dedicatedParticleOutput_.Get(), &srvDesc, dedicatedParticleSrv_.cpu);

    D3D12_UNORDERED_ACCESS_VIEW_DESC outputUav{};
    outputUav.Format = DXGI_FORMAT_UNKNOWN;
    outputUav.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
    outputUav.Buffer.NumElements = maxParticles_;
    outputUav.Buffer.StructureByteStride = sizeof(ParticleForGpuLayout);
    device->CreateUnorderedAccessView(
        dedicatedParticleOutput_.Get(),
        nullptr,
        &outputUav,
        dedicatedParticleUav_.cpu);
    return true;
}

bool AppGpuParticleSystem::CreateDedicatedDistortionOutputViews(ID3D12Device* device) {
    if (device == nullptr ||
        dedicatedDistortionOutput_ == nullptr ||
        !dedicatedDistortionSrv_.IsValid() ||
        !dedicatedDistortionUav_.IsValid()) {
        return false;
    }

    D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};
    srvDesc.Format = DXGI_FORMAT_UNKNOWN;
    srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srvDesc.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
    srvDesc.Buffer.NumElements = maxParticles_;
    srvDesc.Buffer.StructureByteStride = sizeof(ParticleForGpuLayout);
    device->CreateShaderResourceView(dedicatedDistortionOutput_.Get(), &srvDesc, dedicatedDistortionSrv_.cpu);

    D3D12_UNORDERED_ACCESS_VIEW_DESC outputUav{};
    outputUav.Format = DXGI_FORMAT_UNKNOWN;
    outputUav.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
    outputUav.Buffer.NumElements = maxParticles_;
    outputUav.Buffer.StructureByteStride = sizeof(ParticleForGpuLayout);
    device->CreateUnorderedAccessView(
        dedicatedDistortionOutput_.Get(),
        nullptr,
        &outputUav,
        dedicatedDistortionUav_.cpu);
    return true;
}

bool AppGpuParticleSystem::CreateDedicatedBeamOutputViews(ID3D12Device* device) {
    if (device == nullptr ||
        dedicatedBeamOutput_ == nullptr ||
        !dedicatedBeamSrv_.IsValid() ||
        !dedicatedBeamUav_.IsValid()) {
        return false;
    }

    D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};
    srvDesc.Format = DXGI_FORMAT_UNKNOWN;
    srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srvDesc.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
    srvDesc.Buffer.NumElements = maxParticles_;
    srvDesc.Buffer.StructureByteStride = sizeof(ParticleForGpuLayout);
    device->CreateShaderResourceView(dedicatedBeamOutput_.Get(), &srvDesc, dedicatedBeamSrv_.cpu);

    D3D12_UNORDERED_ACCESS_VIEW_DESC outputUav{};
    outputUav.Format = DXGI_FORMAT_UNKNOWN;
    outputUav.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
    outputUav.Buffer.NumElements = maxParticles_;
    outputUav.Buffer.StructureByteStride = sizeof(ParticleForGpuLayout);
    device->CreateUnorderedAccessView(
        dedicatedBeamOutput_.Get(),
        nullptr,
        &outputUav,
        dedicatedBeamUav_.cpu);
    return true;
}

bool AppGpuParticleSystem::CreateTrailMeshStreamViews(ID3D12Device* device) {
    if (device == nullptr ||
        trailControlPointBuffer_ == nullptr ||
        trailSegmentBuffer_ == nullptr ||
        trailVertexBuffer_ == nullptr ||
        trailIndexBuffer_ == nullptr ||
        trailDrawArgs_ == nullptr ||
        !trailControlPointSrv_.IsValid() ||
        !trailControlPointUav_.IsValid() ||
        !trailSegmentSrv_.IsValid() ||
        !trailSegmentUav_.IsValid() ||
        !trailVertexSrv_.IsValid() ||
        !trailVertexUav_.IsValid() ||
        !trailIndexSrv_.IsValid() ||
        !trailIndexUav_.IsValid() ||
        !trailDrawArgsUav_.IsValid()) {
        return false;
    }

    D3D12_SHADER_RESOURCE_VIEW_DESC controlSrv{};
    controlSrv.Format = DXGI_FORMAT_UNKNOWN;
    controlSrv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    controlSrv.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
    controlSrv.Buffer.NumElements = maxParticles_ + 1;
    controlSrv.Buffer.StructureByteStride = sizeof(TrailMeshStreamControlPointSample);
    device->CreateShaderResourceView(trailControlPointBuffer_.Get(), &controlSrv, trailControlPointSrv_.cpu);

    D3D12_UNORDERED_ACCESS_VIEW_DESC controlUav{};
    controlUav.Format = DXGI_FORMAT_UNKNOWN;
    controlUav.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
    controlUav.Buffer.NumElements = maxParticles_ + 1;
    controlUav.Buffer.StructureByteStride = sizeof(TrailMeshStreamControlPointSample);
    device->CreateUnorderedAccessView(trailControlPointBuffer_.Get(), nullptr, &controlUav, trailControlPointUav_.cpu);

    D3D12_SHADER_RESOURCE_VIEW_DESC segmentSrv{};
    segmentSrv.Format = DXGI_FORMAT_UNKNOWN;
    segmentSrv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    segmentSrv.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
    segmentSrv.Buffer.NumElements = maxParticles_;
    segmentSrv.Buffer.StructureByteStride = sizeof(TrailMeshStreamSegmentSample);
    device->CreateShaderResourceView(trailSegmentBuffer_.Get(), &segmentSrv, trailSegmentSrv_.cpu);

    D3D12_UNORDERED_ACCESS_VIEW_DESC segmentUav{};
    segmentUav.Format = DXGI_FORMAT_UNKNOWN;
    segmentUav.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
    segmentUav.Buffer.NumElements = maxParticles_;
    segmentUav.Buffer.StructureByteStride = sizeof(TrailMeshStreamSegmentSample);
    device->CreateUnorderedAccessView(trailSegmentBuffer_.Get(), nullptr, &segmentUav, trailSegmentUav_.cpu);

    D3D12_SHADER_RESOURCE_VIEW_DESC vertexSrv{};
    vertexSrv.Format = DXGI_FORMAT_UNKNOWN;
    vertexSrv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    vertexSrv.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
    vertexSrv.Buffer.NumElements = (maxParticles_ + 1) * 2;
    vertexSrv.Buffer.StructureByteStride = sizeof(TrailMeshStreamVertexSample);
    device->CreateShaderResourceView(trailVertexBuffer_.Get(), &vertexSrv, trailVertexSrv_.cpu);

    D3D12_UNORDERED_ACCESS_VIEW_DESC vertexUav{};
    vertexUav.Format = DXGI_FORMAT_UNKNOWN;
    vertexUav.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
    vertexUav.Buffer.NumElements = (maxParticles_ + 1) * 2;
    vertexUav.Buffer.StructureByteStride = sizeof(TrailMeshStreamVertexSample);
    device->CreateUnorderedAccessView(trailVertexBuffer_.Get(), nullptr, &vertexUav, trailVertexUav_.cpu);

    D3D12_SHADER_RESOURCE_VIEW_DESC indexSrv{};
    indexSrv.Format = DXGI_FORMAT_UNKNOWN;
    indexSrv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    indexSrv.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
    indexSrv.Buffer.NumElements = maxParticles_ * 6;
    indexSrv.Buffer.StructureByteStride = sizeof(uint32_t);
    device->CreateShaderResourceView(trailIndexBuffer_.Get(), &indexSrv, trailIndexSrv_.cpu);

    D3D12_UNORDERED_ACCESS_VIEW_DESC indexUav{};
    indexUav.Format = DXGI_FORMAT_UNKNOWN;
    indexUav.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
    indexUav.Buffer.NumElements = maxParticles_ * 6;
    indexUav.Buffer.StructureByteStride = sizeof(uint32_t);
    device->CreateUnorderedAccessView(trailIndexBuffer_.Get(), nullptr, &indexUav, trailIndexUav_.cpu);

    D3D12_UNORDERED_ACCESS_VIEW_DESC drawArgsUav{};
    drawArgsUav.Format = DXGI_FORMAT_UNKNOWN;
    drawArgsUav.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
    drawArgsUav.Buffer.NumElements = 1;
    drawArgsUav.Buffer.StructureByteStride = sizeof(D3D12_DRAW_INDEXED_ARGUMENTS);
    device->CreateUnorderedAccessView(trailDrawArgs_.Get(), nullptr, &drawArgsUav, trailDrawArgsUav_.cpu);
    return true;
}

bool AppGpuParticleSystem::CreateTrailHistoryViews(
    ID3D12Device* device, ge3::core::DescriptorHeap& srvHeap, uint32_t frameCount) {
    D3D12_SHADER_RESOURCE_VIEW_DESC historySrv{};
    historySrv.Format = DXGI_FORMAT_UNKNOWN;
    historySrv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    historySrv.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
    historySrv.Buffer.NumElements = maxParticles_ + 1;
    historySrv.Buffer.StructureByteStride = sizeof(TrailHistoryPointLayout);
    trailHistorySrvs_.reserve(frameCount);
    for (uint32_t i = 0; i < frameCount; ++i) {
        const auto handle = srvHeap.Allocate();
        if (!handle.IsValid()) {
            for (const auto& allocated : trailHistorySrvs_) {
                srvHeap.Free(allocated.index);
            }
            trailHistorySrvs_.clear();
            return false;
        }
        historySrv.Buffer.FirstElement = static_cast<uint64_t>(i) * historySrv.Buffer.NumElements;
        device->CreateShaderResourceView(trailHistoryBuffer_.Get(), &historySrv, handle.cpu);
        trailHistorySrvs_.push_back(handle);
    }
    return true;
}

bool AppGpuParticleSystem::CreateParticlePoolViews(ID3D12Device* device) {
    if (device == nullptr ||
        particleAliveList_ == nullptr ||
        particleDeadList_ == nullptr ||
        particleCounters_ == nullptr ||
        particleEmitterStates_ == nullptr ||
        particleEmitterSpawnRequests_ == nullptr ||
        particleEmitterSpawnOffsets_ == nullptr ||
        particleSpawnDispatchArgs_ == nullptr ||
        indirectArgs_ == nullptr ||
        !particleAliveListSrv_.IsValid() ||
        !particleAliveListUav_.IsValid() ||
        !particleDeadListUav_.IsValid() ||
        !particleCountersUav_.IsValid() ||
        !particleIndirectArgsUav_.IsValid() ||
        !particleEmitterStatesUav_.IsValid() ||
        !particleEmitterSpawnRequestsUav_.IsValid() ||
        !particleEmitterSpawnOffsetsUav_.IsValid() ||
        !particleSpawnDispatchArgsUav_.IsValid()) {
        return false;
    }

    D3D12_SHADER_RESOURCE_VIEW_DESC aliveSrv{};
    aliveSrv.Format = DXGI_FORMAT_UNKNOWN;
    aliveSrv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    aliveSrv.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
    aliveSrv.Buffer.NumElements = maxParticles_;
    aliveSrv.Buffer.StructureByteStride = sizeof(uint32_t);
    device->CreateShaderResourceView(particleAliveList_.Get(), &aliveSrv, particleAliveListSrv_.cpu);

    D3D12_UNORDERED_ACCESS_VIEW_DESC listUav{};
    listUav.Format = DXGI_FORMAT_UNKNOWN;
    listUav.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
    listUav.Buffer.NumElements = maxParticles_;
    listUav.Buffer.StructureByteStride = sizeof(uint32_t);
    device->CreateUnorderedAccessView(particleAliveList_.Get(), nullptr, &listUav, particleAliveListUav_.cpu);
    device->CreateUnorderedAccessView(particleDeadList_.Get(), nullptr, &listUav, particleDeadListUav_.cpu);

    D3D12_UNORDERED_ACCESS_VIEW_DESC counterUav{};
    counterUav.Format = DXGI_FORMAT_R32_TYPELESS;
    counterUav.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
    counterUav.Buffer.NumElements = static_cast<UINT>(kParticlePoolCounterBytes / sizeof(uint32_t));
    counterUav.Buffer.Flags = D3D12_BUFFER_UAV_FLAG_RAW;
    device->CreateUnorderedAccessView(particleCounters_.Get(), nullptr, &counterUav, particleCountersUav_.cpu);

    D3D12_UNORDERED_ACCESS_VIEW_DESC argsUav{};
    argsUav.Format = DXGI_FORMAT_UNKNOWN;
    argsUav.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
    argsUav.Buffer.NumElements = 1;
    argsUav.Buffer.StructureByteStride = sizeof(D3D12_DRAW_INDEXED_ARGUMENTS);
    device->CreateUnorderedAccessView(indirectArgs_.Get(), nullptr, &argsUav, particleIndirectArgsUav_.cpu);

    D3D12_UNORDERED_ACCESS_VIEW_DESC emitterUav{};
    emitterUav.Format = DXGI_FORMAT_UNKNOWN;
    emitterUav.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
    emitterUav.Buffer.NumElements = kMaxGpuParticleEmitters;
    emitterUav.Buffer.StructureByteStride = sizeof(ParticleEmitterStateSample);
    device->CreateUnorderedAccessView(particleEmitterStates_.Get(), nullptr, &emitterUav, particleEmitterStatesUav_.cpu);

    D3D12_UNORDERED_ACCESS_VIEW_DESC spawnRequestUav{};
    spawnRequestUav.Format = DXGI_FORMAT_UNKNOWN;
    spawnRequestUav.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
    spawnRequestUav.Buffer.NumElements = kMaxGpuParticleEmitters;
    spawnRequestUav.Buffer.StructureByteStride = sizeof(ParticleEmitterSpawnRequestSample);
    device->CreateUnorderedAccessView(
        particleEmitterSpawnRequests_.Get(),
        nullptr,
        &spawnRequestUav,
        particleEmitterSpawnRequestsUav_.cpu);

    D3D12_UNORDERED_ACCESS_VIEW_DESC spawnOffsetUav{};
    spawnOffsetUav.Format = DXGI_FORMAT_UNKNOWN;
    spawnOffsetUav.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
    spawnOffsetUav.Buffer.NumElements = kMaxGpuParticleEmitters;
    spawnOffsetUav.Buffer.StructureByteStride = sizeof(uint32_t);
    device->CreateUnorderedAccessView(
        particleEmitterSpawnOffsets_.Get(),
        nullptr,
        &spawnOffsetUav,
        particleEmitterSpawnOffsetsUav_.cpu);

    D3D12_UNORDERED_ACCESS_VIEW_DESC spawnDispatchArgsUav{};
    spawnDispatchArgsUav.Format = DXGI_FORMAT_UNKNOWN;
    spawnDispatchArgsUav.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
    spawnDispatchArgsUav.Buffer.NumElements = 1;
    spawnDispatchArgsUav.Buffer.StructureByteStride = sizeof(D3D12_DISPATCH_ARGUMENTS);
    device->CreateUnorderedAccessView(
        particleSpawnDispatchArgs_.Get(),
        nullptr,
        &spawnDispatchArgsUav,
        particleSpawnDispatchArgsUav_.cpu);
    return true;
}

bool AppGpuParticleSystem::EnsureInitialStateUpload() {
    if (initialStateUploadReady_) {
        return true;
    }
    if (uploadState_ == nullptr || maxParticles_ == 0) {
        return false;
    }

    const std::vector<ParticleStateSample> initial = BuildInitialParticleStates(maxParticles_);
    void* mapped = nullptr;
    if (FAILED(uploadState_->Map(0, nullptr, &mapped))) {
        return false;
    }

    std::memcpy(mapped, initial.data(), sizeof(ParticleStateSample) * maxParticles_);
    uploadState_->Unmap(0, nullptr);
    initialStateUploadReady_ = true;
    return true;
}

bool AppGpuParticleSystem::Initialize(
    ID3D12Device* device,
    ID3D12GraphicsCommandList* commandList,
    ge3::core::DescriptorHeapSet& heaps,
    uint32_t frameCount,
    uint32_t maxParticles,
    ID3D12RootSignature* resetRootSignature,
    ID3D12PipelineState* resetPipelineState) {
    if (initialized_) {
        return true;
    }
    if (device == nullptr || commandList == nullptr || maxParticles == 0 || frameCount == 0) {
        return false;
    }

    maxParticles_ = maxParticles;
    const size_t outputBytes = ParticleRenderBufferBytes(maxParticles_);
    const size_t stateBytes = ParticleStateBytes(maxParticles_);

    particleState_ = CreateDefaultBuffer(
        device,
        stateBytes,
        D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    particleAliveList_ = CreateDefaultBuffer(
        device,
        sizeof(uint32_t) * maxParticles_,
        D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    particleDeadList_ = CreateDefaultBuffer(
        device,
        sizeof(uint32_t) * maxParticles_,
        D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    particleCounters_ = CreateDefaultBuffer(
        device,
        kParticlePoolCounterBytes,
        D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    particleEmitterStates_ = CreateDefaultBuffer(
        device,
        sizeof(ParticleEmitterStateSample) * kMaxGpuParticleEmitters,
        D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    particleEmitterSpawnRequests_ = CreateDefaultBuffer(
        device,
        sizeof(ParticleEmitterSpawnRequestSample) * kMaxGpuParticleEmitters,
        D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    particleEmitterSpawnOffsets_ = CreateDefaultBuffer(
        device,
        sizeof(uint32_t) * kMaxGpuParticleEmitters,
        D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    particleSpawnDispatchArgs_ = CreateDefaultBuffer(
        device,
        sizeof(D3D12_DISPATCH_ARGUMENTS),
        D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    uploadState_ = CreateUploadBuffer(device, stateBytes);
    indirectArgs_ = CreateDefaultBuffer(
        device,
        sizeof(D3D12_DRAW_INDEXED_ARGUMENTS),
        D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    uploadIndirectArgs_ = CreateUploadBuffer(device, sizeof(D3D12_DRAW_INDEXED_ARGUMENTS));
    trailHistoryBuffer_ = CreateUploadBuffer(device, TrailHistoryBufferBytes(maxParticles_ + 1) * frameCount);
    trailViewProjection_ = CreateUploadBuffer(device, static_cast<size_t>(kTrailViewProjectionStride) * frameCount);
    trailControlPointReadback_ = CreateReadbackBuffer(
        device,
        sizeof(TrailMeshStreamControlPointSample) * kTrailTelemetryControlPointSampleCount);
    trailSegmentReadback_ = CreateReadbackBuffer(
        device,
        sizeof(TrailMeshStreamSegmentSample) * kTrailTelemetrySegmentSampleCount);
    trailDrawArgsReadback_ = CreateReadbackBuffer(device, TrailDrawArgsBufferBytes());
    trailVertexReadback_ = CreateReadbackBuffer(
        device,
        sizeof(TrailMeshStreamVertexSample) * kTrailTelemetryVertexSampleCount);
    trailIndexReadback_ = CreateReadbackBuffer(
        device,
        sizeof(uint32_t) * kTrailTelemetryIndexSampleCount);
    particleDedicatedRenderReadback_ = CreateReadbackBuffer(
        device,
        sizeof(ParticleRenderSample) * kParticleDedicatedTelemetrySampleCount);
    particleDedicatedStateReadback_ = CreateReadbackBuffer(
        device,
        sizeof(ParticleStateSample) * kParticleDedicatedTelemetrySampleCount);
    particleDedicatedIndirectArgsReadback_ = CreateReadbackBuffer(
        device,
        sizeof(D3D12_DRAW_INDEXED_ARGUMENTS));
    particleCountersReadback_ = CreateReadbackBuffer(
        device,
        kParticlePoolCounterBytes);
    particleSpawnDispatchArgsReadback_ = CreateReadbackBuffer(
        device,
        sizeof(D3D12_DISPATCH_ARGUMENTS));
    distortionDedicatedRenderReadback_ = CreateReadbackBuffer(
        device,
        sizeof(ParticleRenderSample) * kParticleDedicatedTelemetrySampleCount);
    distortionDedicatedIndirectArgsReadback_ = CreateReadbackBuffer(
        device,
        sizeof(D3D12_DRAW_INDEXED_ARGUMENTS));
    beamDedicatedRenderReadback_ = CreateReadbackBuffer(
        device,
        sizeof(ParticleRenderSample) * kParticleDedicatedTelemetrySampleCount);
    beamDedicatedIndirectArgsReadback_ = CreateReadbackBuffer(
        device,
        sizeof(D3D12_DRAW_INDEXED_ARGUMENTS));
    if (particleState_ == nullptr ||
        particleAliveList_ == nullptr ||
        particleDeadList_ == nullptr ||
        particleCounters_ == nullptr ||
        particleEmitterStates_ == nullptr ||
        particleEmitterSpawnRequests_ == nullptr ||
        particleEmitterSpawnOffsets_ == nullptr ||
        particleSpawnDispatchArgs_ == nullptr ||
        uploadState_ == nullptr ||
        indirectArgs_ == nullptr ||
        uploadIndirectArgs_ == nullptr ||
        trailHistoryBuffer_ == nullptr ||
        trailViewProjection_ == nullptr ||
        trailControlPointReadback_ == nullptr ||
        trailSegmentReadback_ == nullptr ||
        trailDrawArgsReadback_ == nullptr ||
        trailVertexReadback_ == nullptr ||
        trailIndexReadback_ == nullptr ||
        particleDedicatedRenderReadback_ == nullptr ||
        particleDedicatedStateReadback_ == nullptr ||
        particleDedicatedIndirectArgsReadback_ == nullptr ||
        particleCountersReadback_ == nullptr ||
        particleSpawnDispatchArgsReadback_ == nullptr ||
        distortionDedicatedRenderReadback_ == nullptr ||
        distortionDedicatedIndirectArgsReadback_ == nullptr ||
        beamDedicatedRenderReadback_ == nullptr ||
        beamDedicatedIndirectArgsReadback_ == nullptr) {
        return false;
    }

    const D3D12_RANGE noCpuReads{0, 0};
    if (FAILED(trailHistoryBuffer_->Map(
            0,
            &noCpuReads,
            reinterpret_cast<void**>(&mappedTrailHistory_)))) {
        mappedTrailHistory_ = nullptr;
        return false;
    }
    std::fill_n(mappedTrailHistory_, static_cast<size_t>(maxParticles_ + 1) * frameCount,
        ge3::Vector4{0.0f, 0.0f, 0.0f, 1.0f});

    if (FAILED(trailViewProjection_->Map(
            0,
            &noCpuReads,
            reinterpret_cast<void**>(&mappedTrailViewProjection_)))) {
        mappedTrailViewProjection_ = nullptr;
        return false;
    }
    const auto identity = ge3::MakeIdentity4x4();
    for (uint32_t i = 0; i < frameCount; ++i) {
        std::memcpy(mappedTrailViewProjection_ + static_cast<size_t>(i) * kTrailViewProjectionStride,
            &identity, sizeof(identity));
    }

    particleOutputState_ = D3D12_RESOURCE_STATE_COMMON;

    D3D12_DRAW_INDEXED_ARGUMENTS args{};
    args.IndexCountPerInstance = 6;
    args.InstanceCount = maxParticles_;
    void* argsMapped = nullptr;
    if (SUCCEEDED(uploadIndirectArgs_->Map(0, nullptr, &argsMapped))) {
        std::memcpy(argsMapped, &args, sizeof(args));
        uploadIndirectArgs_->Unmap(0, nullptr);
    }
    D3D12_RESOURCE_BARRIER argsCopy =
        MakeTransition(indirectArgs_.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST);
    commandList->ResourceBarrier(1, &argsCopy);
    indirectArgsState_ = D3D12_RESOURCE_STATE_COPY_DEST;
    commandList->CopyBufferRegion(indirectArgs_.Get(), 0, uploadIndirectArgs_.Get(), 0, sizeof(args));
    D3D12_RESOURCE_BARRIER argsReady =
        MakeTransition(indirectArgs_.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT);
    commandList->ResourceBarrier(1, &argsReady);
    indirectArgsState_ = D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT;

    particleSrv_ = heaps.srv.Allocate();
    particleUav_ = heaps.srv.Allocate();
    dedicatedParticleSrv_ = heaps.srv.Allocate();
    dedicatedParticleUav_ = heaps.srv.Allocate();
    dedicatedDistortionSrv_ = heaps.srv.Allocate();
    dedicatedDistortionUav_ = heaps.srv.Allocate();
    dedicatedBeamSrv_ = heaps.srv.Allocate();
    dedicatedBeamUav_ = heaps.srv.Allocate();
    trailControlPointSrv_ = heaps.srv.Allocate();
    trailControlPointUav_ = heaps.srv.Allocate();
    trailSegmentSrv_ = heaps.srv.Allocate();
    trailSegmentUav_ = heaps.srv.Allocate();
    trailVertexSrv_ = heaps.srv.Allocate();
    trailVertexUav_ = heaps.srv.Allocate();
    trailIndexSrv_ = heaps.srv.Allocate();
    trailIndexUav_ = heaps.srv.Allocate();
    trailDrawArgsUav_ = heaps.srv.Allocate();
    stateUav_ = heaps.srv.Allocate();
    particleAliveListSrv_ = heaps.srv.Allocate();
    particleAliveListUav_ = heaps.srv.Allocate();
    particleDeadListUav_ = heaps.srv.Allocate();
    particleCountersUav_ = heaps.srv.Allocate();
    particleIndirectArgsUav_ = heaps.srv.Allocate();
    particleEmitterStatesUav_ = heaps.srv.Allocate();
    particleEmitterSpawnRequestsUav_ = heaps.srv.Allocate();
    particleEmitterSpawnOffsetsUav_ = heaps.srv.Allocate();
    particleSpawnDispatchArgsUav_ = heaps.srv.Allocate();
    dedicatedStateUav_ = heaps.srv.Allocate();
    dedicatedDistortionStateUav_ = heaps.srv.Allocate();
    dedicatedBeamStateUav_ = heaps.srv.Allocate();

    D3D12_UNORDERED_ACCESS_VIEW_DESC stateUav{};
    stateUav.Format = DXGI_FORMAT_UNKNOWN;
    stateUav.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
    stateUav.Buffer.NumElements = maxParticles_;
    stateUav.Buffer.StructureByteStride = sizeof(ParticleStateSample);
    device->CreateUnorderedAccessView(particleState_.Get(), nullptr, &stateUav, stateUav_.cpu);
    if (!CreateParticlePoolViews(device)) {
        return false;
    }
    if (!ResetParticlePool(
            commandList,
            heaps.srv.GetHeap(),
            resetRootSignature,
            resetPipelineState,
            "ParticleState", {},
            0.0f,
            4.0f,
            0.0f,
            0.0f,
            1.0f,
            1.0f, {0.0f, 0.0f, 1.0f, 1.0f},
            1, {0.25f, 0.55f, 1.0f, 1.0f})) {
        if (EnsureInitialStateUpload()) {
            UploadInitialParticleState(
                commandList,
                particleState_.Get(),
                uploadState_.Get(),
                particleStateState_,
                maxParticles_);
        }
    }
    D3D12_INDIRECT_ARGUMENT_DESC argumentDesc{};
    argumentDesc.Type = D3D12_INDIRECT_ARGUMENT_TYPE_DRAW_INDEXED;
    D3D12_COMMAND_SIGNATURE_DESC signatureDesc{};
    signatureDesc.ByteStride = sizeof(D3D12_DRAW_INDEXED_ARGUMENTS);
    signatureDesc.NumArgumentDescs = 1;
    signatureDesc.pArgumentDescs = &argumentDesc;
    if (FAILED(device->CreateCommandSignature(
            &signatureDesc,
            nullptr,
            IID_PPV_ARGS(&commandSignature_)))) {
        return false;
    }

    D3D12_INDIRECT_ARGUMENT_DESC dispatchArgumentDesc{};
    dispatchArgumentDesc.Type = D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH;
    D3D12_COMMAND_SIGNATURE_DESC dispatchSignatureDesc{};
    dispatchSignatureDesc.ByteStride = sizeof(D3D12_DISPATCH_ARGUMENTS);
    dispatchSignatureDesc.NumArgumentDescs = 1;
    dispatchSignatureDesc.pArgumentDescs = &dispatchArgumentDesc;
    if (FAILED(device->CreateCommandSignature(
            &dispatchSignatureDesc,
            nullptr,
            IID_PPV_ARGS(&dispatchCommandSignature_)))) {
        return false;
    }

    if (!CreateTrailHistoryViews(device, heaps.srv, frameCount)) {
        return false;
    }
    initialized_ = true;
    return true;
}

bool AppGpuParticleSystem::ResetParticlePool(
    ID3D12GraphicsCommandList* commandList,
    ID3D12DescriptorHeap* srvDescriptorHeap,
    ID3D12RootSignature* rootSignature,
    ID3D12PipelineState* pipelineState,
    std::string_view stateBufferResource,
    const ge3::Vector3& emitterPosition,
    float particleLifetime,
    float spawnRadius,
    float spawnCount,
    float randomRotation,
    float scaleYMin,
    float scaleYMax,
    const ge3::Vector4& uvRect,
    uint32_t textureIndex,
    const ge3::Vector4& tint,
    uint32_t sliceOffset,
    uint32_t sliceCount) {
    if (commandList == nullptr ||
        srvDescriptorHeap == nullptr ||
        rootSignature == nullptr ||
        pipelineState == nullptr ||
        maxParticles_ == 0) {
        return false;
    }

    ID3D12Resource* stateResource = nullptr;
    D3D12_RESOURCE_STATES* stateState = nullptr;
    D3D12_GPU_DESCRIPTOR_HANDLE stateUav{};
    if (stateBufferResource == "ParticleDedicatedState") {
        stateResource = dedicatedParticleState_.Get();
        stateState = &dedicatedParticleStateState_;
        stateUav = dedicatedStateUav_.gpu;
    } else if (stateBufferResource == "DistortionDedicatedState") {
        stateResource = dedicatedDistortionState_.Get();
        stateState = &dedicatedDistortionStateState_;
        stateUav = dedicatedDistortionStateUav_.gpu;
    } else if (stateBufferResource == "BeamDedicatedState") {
        stateResource = dedicatedBeamState_.Get();
        stateState = &dedicatedBeamStateState_;
        stateUav = dedicatedBeamStateUav_.gpu;
    } else if (stateBufferResource == "ParticleState") {
        stateResource = particleState_.Get();
        stateState = &particleStateState_;
        stateUav = stateUav_.gpu;
    }

    if (stateResource == nullptr || stateState == nullptr || stateUav.ptr == 0) {
        return false;
    }

    struct Constants {
        ge3::Matrix4x4 viewProjection;
        float deltaTime;
        float time;
        uint32_t maxParticles;
        uint32_t sliceOffset;
        uint32_t sliceCount;
        uint32_t emitterKey;
        uint32_t emitterResetToken;
        float timelineAge;
        ge3::Vector4 tint;
        ge3::Vector4 scaleAndParams;
        ge3::Vector4 effectParams;
        ge3::Vector4 particleShapeParams;
        ge3::Vector4 emitterParams;
        ge3::Vector4 uvRect;
        uint32_t textureIndex;
        uint32_t pad[3];
    } constants{};
    constants.viewProjection = ge3::MakeIdentity4x4();
    constants.deltaTime = 0.0f;
    constants.time = 0.0f;
    constants.maxParticles = maxParticles_;
    constants.sliceOffset = (std::min)(sliceOffset, maxParticles_);
    constants.sliceCount = sliceCount == 0
        ? maxParticles_ - constants.sliceOffset
        : (std::min)(sliceCount, maxParticles_ - constants.sliceOffset);
    constants.tint = tint;
    constants.scaleAndParams = {1.0f, 1.0f, 1.0f, 0.0f};
    constants.effectParams = {1.0f, spawnRadius, 0.0f, 0.0f};
    constants.particleShapeParams = {spawnCount, randomRotation, scaleYMin, scaleYMax};
    constants.emitterParams = {emitterPosition.x, emitterPosition.y, emitterPosition.z, particleLifetime};
    constants.uvRect = uvRect;
    constants.textureIndex = textureIndex;

    TransitionIfNeeded(
        commandList,
        stateResource,
        *stateState,
        D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

    ID3D12DescriptorHeap* descriptorHeaps[] = {srvDescriptorHeap};
    commandList->SetDescriptorHeaps(1, descriptorHeaps);
    commandList->SetComputeRootSignature(rootSignature);
    commandList->SetPipelineState(pipelineState);
    if (constants.sliceCount == 0) {
        return false;
    }

    commandList->SetComputeRoot32BitConstants(0, kGpuManagedParticleConstantDwordCount, &constants, 0);
    commandList->SetComputeRootDescriptorTable(2, stateUav);
    const uint32_t dispatchGroupCount = ParticleComputeGroupCount(constants.sliceCount);
    commandList->Dispatch(dispatchGroupCount, 1, 1);
    return true;
}

bool AppGpuParticleSystem::ResetGpuManagedParticlePool(
    ID3D12GraphicsCommandList* commandList,
    ID3D12DescriptorHeap* srvDescriptorHeap,
    ID3D12RootSignature* rootSignature,
    ID3D12PipelineState* pipelineState) {
    if (!initialized_ ||
        commandList == nullptr ||
        srvDescriptorHeap == nullptr ||
        rootSignature == nullptr ||
        pipelineState == nullptr ||
        particleOutput_ == nullptr ||
        particleState_ == nullptr ||
        particleAliveList_ == nullptr ||
        particleDeadList_ == nullptr ||
        particleCounters_ == nullptr ||
        particleEmitterStates_ == nullptr ||
        particleEmitterSpawnRequests_ == nullptr ||
        particleEmitterSpawnOffsets_ == nullptr ||
        particleSpawnDispatchArgs_ == nullptr ||
        particleUav_.gpu.ptr == 0 ||
        stateUav_.gpu.ptr == 0 ||
        particleAliveListUav_.gpu.ptr == 0 ||
        particleDeadListUav_.gpu.ptr == 0 ||
        particleCountersUav_.gpu.ptr == 0 ||
        particleEmitterStatesUav_.gpu.ptr == 0 ||
        particleEmitterSpawnRequestsUav_.gpu.ptr == 0 ||
        particleEmitterSpawnOffsetsUav_.gpu.ptr == 0 ||
        particleSpawnDispatchArgsUav_.gpu.ptr == 0 ||
        maxParticles_ == 0) {
        return false;
    }

    struct Constants {
        ge3::Matrix4x4 viewProjection;
        float deltaTime;
        float time;
        uint32_t maxParticles;
        uint32_t sliceOffset;
        uint32_t sliceCount;
        uint32_t emitterKey;
        uint32_t emitterResetToken;
        float timelineAge;
        ge3::Vector4 tint;
        ge3::Vector4 scaleAndParams;
        ge3::Vector4 effectParams;
        ge3::Vector4 particleShapeParams;
        ge3::Vector4 emitterParams;
        ge3::Vector4 uvRect;
    } constants{};
    constants.viewProjection = ge3::MakeIdentity4x4();
    constants.maxParticles = maxParticles_;
    constants.sliceCount = maxParticles_;
    constants.tint = {1.0f, 1.0f, 1.0f, 1.0f};
    constants.scaleAndParams = {1.0f, 1.0f, 1.0f, 0.0f};
    constants.uvRect = {0.0f, 0.0f, 1.0f, 1.0f};

    TransitionIfNeeded(commandList, particleOutput_.Get(), particleOutputState_, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    TransitionIfNeeded(commandList, particleState_.Get(), particleStateState_, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    TransitionIfNeeded(commandList, particleAliveList_.Get(), particleAliveListState_, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    TransitionIfNeeded(commandList, particleDeadList_.Get(), particleDeadListState_, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    TransitionIfNeeded(commandList, particleCounters_.Get(), particleCountersState_, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    TransitionIfNeeded(commandList, particleEmitterStates_.Get(), particleEmitterStatesState_, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    TransitionIfNeeded(
        commandList,
        particleEmitterSpawnRequests_.Get(),
        particleEmitterSpawnRequestsState_,
        D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    TransitionIfNeeded(
        commandList,
        particleEmitterSpawnOffsets_.Get(),
        particleEmitterSpawnOffsetsState_,
        D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    TransitionIfNeeded(
        commandList,
        particleSpawnDispatchArgs_.Get(),
        particleSpawnDispatchArgsState_,
        D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

    ID3D12DescriptorHeap* descriptorHeaps[] = {srvDescriptorHeap};
    commandList->SetDescriptorHeaps(1, descriptorHeaps);
    commandList->SetComputeRootSignature(rootSignature);
    commandList->SetPipelineState(pipelineState);
    commandList->SetComputeRoot32BitConstants(0, kGpuManagedParticleConstantDwordCount, &constants, 0);
    commandList->SetComputeRootDescriptorTable(1, particleUav_.gpu);
    commandList->SetComputeRootDescriptorTable(2, stateUav_.gpu);
    commandList->SetComputeRootDescriptorTable(3, particleAliveListUav_.gpu);
    commandList->SetComputeRootDescriptorTable(4, particleDeadListUav_.gpu);
    commandList->SetComputeRootDescriptorTable(5, particleCountersUav_.gpu);
    commandList->SetComputeRootDescriptorTable(7, particleEmitterStatesUav_.gpu);
    commandList->SetComputeRootDescriptorTable(8, particleEmitterSpawnRequestsUav_.gpu);
    commandList->SetComputeRootDescriptorTable(9, particleEmitterSpawnOffsetsUav_.gpu);
    commandList->SetComputeRootDescriptorTable(10, particleSpawnDispatchArgsUav_.gpu);
    commandList->Dispatch(ParticleComputeGroupCount(maxParticles_), 1, 1);
    D3D12_RESOURCE_BARRIER barriers[] = {
        MakeUavBarrier(particleOutput_.Get()),
        MakeUavBarrier(particleState_.Get()),
        MakeUavBarrier(particleAliveList_.Get()),
        MakeUavBarrier(particleDeadList_.Get()),
        MakeUavBarrier(particleCounters_.Get()),
        MakeUavBarrier(particleEmitterStates_.Get()),
        MakeUavBarrier(particleEmitterSpawnRequests_.Get()),
        MakeUavBarrier(particleEmitterSpawnOffsets_.Get()),
        MakeUavBarrier(particleSpawnDispatchArgs_.Get()),
    };
    commandList->ResourceBarrier(_countof(barriers), barriers);
    ResetGpuManagedEmitterAllocator();
    particlePoolInitialized_ = true;
    return true;
}

AppGpuParticleSystem::GpuManagedParticleConstants AppGpuParticleSystem::MakeGpuManagedParticleConstants(
    const ge3::Matrix4x4& viewProjection,
    float deltaTime,
    float time,
    const ge3::Vector4& tint,
    const ge3::Vector3& scale,
    float emissive,
    float turbulence,
    float pulseSpeed,
    float spawnRadius,
    float uvScrollSpeed,
    float particleLifetime,
    float spawnCount,
    float spawnFrequency,
    float randomRotation,
    float scaleYMin,
    float scaleYMax,
    const ge3::Vector4& uvRect,
    uint32_t textureIndex,
    const ge3::Vector3& emitterPosition,
    uint32_t sliceOffset,
    uint32_t emitterKey,
    uint32_t emitterResetToken,
    float emitterTimelineAge) const {
    GpuManagedParticleConstants constants{};
    constants.viewProjection = viewProjection;
    constants.deltaTime = deltaTime;
    constants.time = time;
    constants.maxParticles = maxParticles_;
    constants.sliceOffset = sliceOffset;
    constants.sliceCount = maxParticles_;
    constants.emitterKey = emitterKey;
    constants.emitterResetToken = emitterResetToken;
    constants.timelineAge = (std::max)(0.0f, emitterTimelineAge);
    constants.tint = tint;
    constants.scaleAndParams = {scale.x, scale.y, emissive, turbulence};
    constants.effectParams = {pulseSpeed, spawnRadius, uvScrollSpeed, spawnFrequency};
    constants.particleShapeParams = {spawnCount, randomRotation, scaleYMin, scaleYMax};
    constants.emitterParams = {emitterPosition.x, emitterPosition.y, emitterPosition.z, particleLifetime};
    constants.uvRect = uvRect;
    constants.textureIndex = textureIndex;
    return constants;
}

void AppGpuParticleSystem::TransitionGpuManagedParticleResources(
    ID3D12GraphicsCommandList* commandList,
    bool includeIndirectArgs) {
    TransitionIfNeeded(commandList, particleOutput_.Get(), particleOutputState_, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    TransitionIfNeeded(commandList, particleState_.Get(), particleStateState_, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    TransitionIfNeeded(commandList, particleAliveList_.Get(), particleAliveListState_, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    TransitionIfNeeded(commandList, particleDeadList_.Get(), particleDeadListState_, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    TransitionIfNeeded(commandList, particleCounters_.Get(), particleCountersState_, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    TransitionIfNeeded(commandList, particleEmitterStates_.Get(), particleEmitterStatesState_, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    TransitionIfNeeded(
        commandList,
        particleEmitterSpawnRequests_.Get(),
        particleEmitterSpawnRequestsState_,
        D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    TransitionIfNeeded(
        commandList,
        particleEmitterSpawnOffsets_.Get(),
        particleEmitterSpawnOffsetsState_,
        D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    TransitionIfNeeded(
        commandList,
        particleSpawnDispatchArgs_.Get(),
        particleSpawnDispatchArgsState_,
        D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    if (includeIndirectArgs) {
        TransitionIfNeeded(commandList, indirectArgs_.Get(), indirectArgsState_, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    }
}

void AppGpuParticleSystem::BindGpuManagedParticleRoot(
    ID3D12GraphicsCommandList* commandList,
    ID3D12DescriptorHeap* srvDescriptorHeap,
    ID3D12RootSignature* rootSignature,
    const GpuManagedParticleConstants& constants) {
    ID3D12DescriptorHeap* descriptorHeaps[] = {srvDescriptorHeap};
    commandList->SetDescriptorHeaps(1, descriptorHeaps);
    commandList->SetComputeRootSignature(rootSignature);
    commandList->SetComputeRoot32BitConstants(0, kGpuManagedParticleConstantDwordCount, &constants, 0);
    commandList->SetComputeRootDescriptorTable(1, particleUav_.gpu);
    commandList->SetComputeRootDescriptorTable(2, stateUav_.gpu);
    commandList->SetComputeRootDescriptorTable(3, particleAliveListUav_.gpu);
    commandList->SetComputeRootDescriptorTable(4, particleDeadListUav_.gpu);
    commandList->SetComputeRootDescriptorTable(5, particleCountersUav_.gpu);
    commandList->SetComputeRootDescriptorTable(6, particleIndirectArgsUav_.gpu);
    commandList->SetComputeRootDescriptorTable(7, particleEmitterStatesUav_.gpu);
    commandList->SetComputeRootDescriptorTable(8, particleEmitterSpawnRequestsUav_.gpu);
    commandList->SetComputeRootDescriptorTable(9, particleEmitterSpawnOffsetsUav_.gpu);
    commandList->SetComputeRootDescriptorTable(10, particleSpawnDispatchArgsUav_.gpu);
}

void AppGpuParticleSystem::DispatchGpuManagedFrameBegin(
    ID3D12GraphicsCommandList* commandList,
    ID3D12PipelineState* beginPipelineState) {
    commandList->SetPipelineState(beginPipelineState);
    commandList->Dispatch(ParticleComputeGroupCount(kMaxGpuParticleEmitters), 1, 1);
    D3D12_RESOURCE_BARRIER beginBarriers[] = {
        MakeUavBarrier(particleCounters_.Get()),
        MakeUavBarrier(particleEmitterSpawnRequests_.Get()),
        MakeUavBarrier(particleEmitterSpawnOffsets_.Get()),
        MakeUavBarrier(particleSpawnDispatchArgs_.Get()),
    };
    commandList->ResourceBarrier(_countof(beginBarriers), beginBarriers);
}

void AppGpuParticleSystem::DispatchGpuManagedEmitterUpdateAndReset(
    ID3D12GraphicsCommandList* commandList,
    ID3D12PipelineState* emitterUpdatePipelineState,
    ID3D12PipelineState* emitterResetPipelineState,
    uint32_t dispatchGroupCount) {
    D3D12_RESOURCE_BARRIER emitterUpdateBarriers[] = {
        MakeUavBarrier(particleCounters_.Get()),
        MakeUavBarrier(particleEmitterStates_.Get()),
        MakeUavBarrier(particleEmitterSpawnRequests_.Get()),
        MakeUavBarrier(particleEmitterSpawnOffsets_.Get()),
        MakeUavBarrier(particleSpawnDispatchArgs_.Get()),
    };
    commandList->SetPipelineState(emitterUpdatePipelineState);
    commandList->Dispatch(1, 1, 1);
    commandList->ResourceBarrier(_countof(emitterUpdateBarriers), emitterUpdateBarriers);

    D3D12_RESOURCE_BARRIER emitterResetBarriers[] = {
        MakeUavBarrier(particleOutput_.Get()),
        MakeUavBarrier(particleState_.Get()),
        MakeUavBarrier(particleCounters_.Get()),
    };
    commandList->SetPipelineState(emitterResetPipelineState);
    commandList->Dispatch(dispatchGroupCount, 1, 1);
    commandList->ResourceBarrier(_countof(emitterResetBarriers), emitterResetBarriers);
}

void AppGpuParticleSystem::DispatchGpuManagedParticleUpdate(
    ID3D12GraphicsCommandList* commandList,
    ID3D12PipelineState* updatePipelineState,
    uint32_t dispatchGroupCount) {
    D3D12_RESOURCE_BARRIER updateBarriers[] = {
        MakeUavBarrier(particleOutput_.Get()),
        MakeUavBarrier(particleState_.Get()),
        MakeUavBarrier(particleAliveList_.Get()),
        MakeUavBarrier(particleDeadList_.Get()),
        MakeUavBarrier(particleCounters_.Get()),
    };
    commandList->SetPipelineState(updatePipelineState);
    commandList->Dispatch(dispatchGroupCount, 1, 1);
    commandList->ResourceBarrier(_countof(updateBarriers), updateBarriers);
}

void AppGpuParticleSystem::DispatchGpuManagedSpawnPrepare(
    ID3D12GraphicsCommandList* commandList,
    ID3D12PipelineState* spawnPreparePipelineState) {
    commandList->SetPipelineState(spawnPreparePipelineState);
    commandList->Dispatch(1, 1, 1);
    D3D12_RESOURCE_BARRIER spawnPrepareBarriers[] = {
        MakeUavBarrier(particleCounters_.Get()),
        MakeUavBarrier(particleEmitterSpawnRequests_.Get()),
        MakeUavBarrier(particleEmitterSpawnOffsets_.Get()),
        MakeUavBarrier(particleSpawnDispatchArgs_.Get()),
    };
    commandList->ResourceBarrier(_countof(spawnPrepareBarriers), spawnPrepareBarriers);
}

void AppGpuParticleSystem::DispatchGpuManagedSpawn(
    ID3D12GraphicsCommandList* commandList,
    ID3D12PipelineState* spawnPipelineState) {
    TransitionIfNeeded(
        commandList,
        particleSpawnDispatchArgs_.Get(),
        particleSpawnDispatchArgsState_,
        D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT);

    commandList->SetPipelineState(spawnPipelineState);
    commandList->ExecuteIndirect(
        dispatchCommandSignature_.Get(),
        1,
        particleSpawnDispatchArgs_.Get(),
        0,
        nullptr,
        0);
    D3D12_RESOURCE_BARRIER spawnBarriers[] = {
        MakeUavBarrier(particleOutput_.Get()),
        MakeUavBarrier(particleState_.Get()),
        MakeUavBarrier(particleAliveList_.Get()),
        MakeUavBarrier(particleDeadList_.Get()),
        MakeUavBarrier(particleCounters_.Get()),
        MakeUavBarrier(particleEmitterSpawnOffsets_.Get()),
        MakeUavBarrier(particleEmitterSpawnRequests_.Get()),
    };
    commandList->ResourceBarrier(_countof(spawnBarriers), spawnBarriers);
}

void AppGpuParticleSystem::DispatchGpuManagedDrawArgs(
    ID3D12GraphicsCommandList* commandList,
    ID3D12PipelineState* argsPipelineState) {
    TransitionIfNeeded(
        commandList,
        particleSpawnDispatchArgs_.Get(),
        particleSpawnDispatchArgsState_,
        D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    commandList->SetPipelineState(argsPipelineState);
    commandList->Dispatch(1, 1, 1);
    D3D12_RESOURCE_BARRIER argsBarrier = MakeUavBarrier(indirectArgs_.Get());
    commandList->ResourceBarrier(1, &argsBarrier);
}

void AppGpuParticleSystem::SimulateGpuManagedParticles(
    ID3D12GraphicsCommandList* commandList,
    ID3D12DescriptorHeap* srvDescriptorHeap,
    ID3D12RootSignature* rootSignature,
    ID3D12PipelineState* beginPipelineState,
    ID3D12PipelineState* updatePipelineState,
    ID3D12PipelineState* emitterUpdatePipelineState,
    ID3D12PipelineState* emitterResetPipelineState,
    const ge3::Matrix4x4& viewProjection,
    float deltaTime,
    float time,
    const ge3::Vector4& tint,
    const ge3::Vector3& scale,
    float emissive,
    float turbulence,
    float pulseSpeed,
    float spawnRadius,
    float uvScrollSpeed,
    float particleLifetime,
    float spawnCount,
    float spawnFrequency,
    float randomRotation,
    float scaleYMin,
    float scaleYMax,
    const ge3::Vector4& uvRect,
    uint32_t textureIndex,
    const ge3::Vector3& emitterPosition,
    bool updateExistingParticles,
    uint32_t emitterIndex,
    uint32_t emitterKey,
    uint32_t emitterResetToken,
    float emitterTimelineAge) {
    if (!initialized_ ||
        !particlePoolInitialized_ ||
        commandList == nullptr ||
        srvDescriptorHeap == nullptr ||
        rootSignature == nullptr ||
        beginPipelineState == nullptr ||
        updatePipelineState == nullptr ||
        emitterUpdatePipelineState == nullptr ||
        emitterResetPipelineState == nullptr ||
        particleOutput_ == nullptr ||
        particleState_ == nullptr ||
        particleAliveList_ == nullptr ||
        particleDeadList_ == nullptr ||
        particleCounters_ == nullptr ||
        particleEmitterStates_ == nullptr ||
        particleEmitterSpawnRequests_ == nullptr ||
        particleEmitterSpawnOffsets_ == nullptr ||
        particleSpawnDispatchArgs_ == nullptr ||
        indirectArgs_ == nullptr ||
        particleIndirectArgsUav_.gpu.ptr == 0 ||
        particleEmitterStatesUav_.gpu.ptr == 0 ||
        particleEmitterSpawnRequestsUav_.gpu.ptr == 0 ||
        particleEmitterSpawnOffsetsUav_.gpu.ptr == 0 ||
        particleSpawnDispatchArgsUav_.gpu.ptr == 0) {
        return;
    }

    const uint32_t requestedEmitterKey = emitterKey != 0 ? emitterKey : emitterIndex + 1;
    const uint32_t resolvedEmitterSlot =
        ResolveGpuManagedEmitterSlot(requestedEmitterKey, emitterIndex, updateExistingParticles);

    const GpuManagedParticleConstants constants = MakeGpuManagedParticleConstants(
        viewProjection,
        deltaTime,
        time,
        tint,
        scale,
        emissive,
        turbulence,
        pulseSpeed,
        spawnRadius,
        uvScrollSpeed,
        particleLifetime,
        spawnCount,
        spawnFrequency,
        randomRotation,
        scaleYMin,
        scaleYMax,
        uvRect,
        textureIndex,
        emitterPosition,
        resolvedEmitterSlot,
        requestedEmitterKey,
        emitterResetToken,
        emitterTimelineAge);
    const uint32_t dispatchGroupCount = ParticleComputeGroupCount(maxParticles_);
    TransitionGpuManagedParticleResources(commandList, true);
    BindGpuManagedParticleRoot(commandList, srvDescriptorHeap, rootSignature, constants);
    if (updateExistingParticles) {
        DispatchGpuManagedFrameBegin(commandList, beginPipelineState);
    }
    DispatchGpuManagedEmitterUpdateAndReset(
        commandList,
        emitterUpdatePipelineState,
        emitterResetPipelineState,
        dispatchGroupCount);
}

void AppGpuParticleSystem::FinishGpuManagedParticleFrame(
    ID3D12GraphicsCommandList* commandList,
    ID3D12DescriptorHeap* srvDescriptorHeap,
    ID3D12RootSignature* rootSignature,
    ID3D12PipelineState* updatePipelineState,
    ID3D12PipelineState* spawnPreparePipelineState,
    ID3D12PipelineState* spawnPipelineState,
    ID3D12PipelineState* argsPipelineState,
    const ge3::Matrix4x4& viewProjection,
    float deltaTime,
    float time,
    const ge3::Vector4& tint,
    const ge3::Vector3& scale,
    float emissive,
    float turbulence,
    float pulseSpeed,
    float spawnRadius,
    float uvScrollSpeed,
    const ge3::Vector4& uvRect,
    uint32_t textureIndex) {
    if (!initialized_ ||
        !particlePoolInitialized_ ||
        commandList == nullptr ||
        srvDescriptorHeap == nullptr ||
        rootSignature == nullptr ||
        updatePipelineState == nullptr ||
        spawnPreparePipelineState == nullptr ||
        spawnPipelineState == nullptr ||
        argsPipelineState == nullptr ||
        dispatchCommandSignature_ == nullptr ||
        particleOutput_ == nullptr ||
        particleState_ == nullptr ||
        particleAliveList_ == nullptr ||
        particleDeadList_ == nullptr ||
        particleCounters_ == nullptr ||
        particleEmitterStates_ == nullptr ||
        particleEmitterSpawnRequests_ == nullptr ||
        particleEmitterSpawnOffsets_ == nullptr ||
        particleSpawnDispatchArgs_ == nullptr ||
        indirectArgs_ == nullptr ||
        particleIndirectArgsUav_.gpu.ptr == 0 ||
        particleEmitterStatesUav_.gpu.ptr == 0 ||
        particleEmitterSpawnRequestsUav_.gpu.ptr == 0 ||
        particleEmitterSpawnOffsetsUav_.gpu.ptr == 0 ||
        particleSpawnDispatchArgsUav_.gpu.ptr == 0) {
        return;
    }

    const GpuManagedParticleConstants constants = MakeGpuManagedParticleConstants(
        viewProjection,
        deltaTime,
        time,
        tint,
        scale,
        emissive,
        turbulence,
        pulseSpeed,
        spawnRadius,
        uvScrollSpeed,
        0.0f,
        0.0f,
        0.0f,
        0.0f,
        1.0f,
        1.0f,
        uvRect,
        textureIndex, {},
        0,
        0,
        0,
        0.0f);
    const uint32_t dispatchGroupCount = ParticleComputeGroupCount(maxParticles_);
    TransitionGpuManagedParticleResources(commandList, true);
    BindGpuManagedParticleRoot(commandList, srvDescriptorHeap, rootSignature, constants);
    DispatchGpuManagedParticleUpdate(commandList, updatePipelineState, dispatchGroupCount);
    DispatchGpuManagedSpawnPrepare(commandList, spawnPreparePipelineState);
    DispatchGpuManagedSpawn(commandList, spawnPipelineState);
    DispatchGpuManagedDrawArgs(commandList, argsPipelineState);

    particleSimulationTelemetry_.valid = true;
    particleSimulationTelemetry_.usedDedicatedResources = false;
    particleSimulationTelemetry_.renderBufferResource = "ParticleRenderBuffer";
    particleSimulationTelemetry_.stateBufferResource = "ParticleState";
    particleSimulationTelemetry_.renderBufferUav = particleUav_.gpu;
    particleSimulationTelemetry_.stateBufferUav = stateUav_.gpu;
    particleSimulationTelemetry_.dispatchGroupCount = dispatchGroupCount;
    particleSimulationTelemetry_.maxParticles = maxParticles_;
    particleSimulationTelemetry_.activeEmitterSlots = CountGpuManagedActiveEmitterSlots();
    particleSimulationTelemetry_.emitterSlotCapacity = kMaxGpuParticleEmitters;
    particleSimulationTelemetry_.emitterSlotOverflowCount = gpuManagedEmitterOverflowThisFrame_;
    particleSimulationTelemetry_.emitterSlotOverflowTotal = gpuManagedEmitterOverflowTotal_;
}

void AppGpuParticleSystem::DeclareGraphBuffers(ge3::graphics::RenderGraph& renderGraph) const {
    if (!initialized_ || maxParticles_ == 0) {
        return;
    }

    renderGraph.DeclarePersistentBuffer(
        "ParticleState",
        ParticleStateBytes(maxParticles_),
        D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
        D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    renderGraph.DeclareTransientBuffer(
        "ParticleRenderBuffer",
        ParticleRenderBufferBytes(maxParticles_),
        D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
        D3D12_RESOURCE_STATE_COMMON);
    renderGraph.DeclarePersistentBuffer(
        "ParticleIndirectArgs",
        sizeof(D3D12_DRAW_INDEXED_ARGUMENTS),
        D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
        D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT);
    renderGraph.DeclarePersistentBuffer(
        "ParticleDedicatedState",
        ParticleStateBytes(maxParticles_),
        D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
        D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    renderGraph.DeclarePersistentBuffer(
        "DistortionDedicatedState",
        ParticleStateBytes(maxParticles_),
        D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
        D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    renderGraph.DeclarePersistentBuffer(
        "BeamDedicatedState",
        ParticleStateBytes(maxParticles_),
        D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
        D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    renderGraph.DeclareTransientBuffer(
        "ParticleDedicatedRenderBuffer",
        ParticleRenderBufferBytes(maxParticles_),
        D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
        D3D12_RESOURCE_STATE_COMMON);
    renderGraph.DeclarePersistentBuffer(
        "ParticleDedicatedIndirectArgs",
        sizeof(D3D12_DRAW_INDEXED_ARGUMENTS),
        D3D12_RESOURCE_FLAG_NONE,
        D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT);
    renderGraph.DeclareTransientBuffer(
        "DistortionDedicatedRenderBuffer",
        ParticleRenderBufferBytes(maxParticles_),
        D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
        D3D12_RESOURCE_STATE_COMMON);
    renderGraph.DeclarePersistentBuffer(
        "DistortionDedicatedIndirectArgs",
        sizeof(D3D12_DRAW_INDEXED_ARGUMENTS),
        D3D12_RESOURCE_FLAG_NONE,
        D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT);
    renderGraph.DeclareTransientBuffer(
        "BeamDedicatedRenderBuffer",
        ParticleRenderBufferBytes(maxParticles_),
        D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
        D3D12_RESOURCE_STATE_COMMON);
    renderGraph.DeclarePersistentBuffer(
        "BeamDedicatedIndirectArgs",
        sizeof(D3D12_DRAW_INDEXED_ARGUMENTS),
        D3D12_RESOURCE_FLAG_NONE,
        D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT);

    const uint32_t trailSegmentCapacity = maxParticles_;
    renderGraph.DeclareTransientBuffer(
        "TrailControlPointBuffer",
        TrailControlPointBufferBytes(trailSegmentCapacity),
        D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
        D3D12_RESOURCE_STATE_COMMON);
    renderGraph.DeclareTransientBuffer(
        "TrailSegmentBuffer",
        TrailSegmentBufferBytes(trailSegmentCapacity),
        D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
        D3D12_RESOURCE_STATE_COMMON);
    renderGraph.DeclareTransientBuffer(
        "TrailVertexBuffer",
        TrailVertexBufferBytes(trailSegmentCapacity),
        D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
        D3D12_RESOURCE_STATE_COMMON);
    renderGraph.DeclareTransientBuffer(
        "TrailIndexBuffer",
        TrailIndexBufferBytes(trailSegmentCapacity),
        D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
        D3D12_RESOURCE_STATE_COMMON);
    renderGraph.DeclareTransientBuffer(
        "TrailDrawArgs",
        TrailDrawArgsBufferBytes(),
        D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
        D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT);
}

bool AppGpuParticleSystem::EnsureGraphBuffers(
    ID3D12Device* device,
    const ge3::graphics::RenderGraph& renderGraph) {
    if (!initialized_ || device == nullptr) {
        return false;
    }

    const std::vector<ge3::graphics::TransientBufferDesc> bufferPlan =
        renderGraph.BuildTransientBufferPlan();
    bool particleOutputReady = particleOutput_ != nullptr;
    bool dedicatedParticleStateReady = dedicatedParticleState_ != nullptr;
    bool dedicatedDistortionStateReady = dedicatedDistortionState_ != nullptr;
    bool dedicatedBeamStateReady = dedicatedBeamState_ != nullptr;
    bool dedicatedParticleOutputReady = dedicatedParticleOutput_ != nullptr;
    bool dedicatedIndirectArgsReady = dedicatedIndirectArgs_ != nullptr;
    bool dedicatedDistortionOutputReady = dedicatedDistortionOutput_ != nullptr;
    bool dedicatedDistortionIndirectArgsReady = dedicatedDistortionIndirectArgs_ != nullptr;
    bool dedicatedBeamOutputReady = dedicatedBeamOutput_ != nullptr;
    bool dedicatedBeamIndirectArgsReady = dedicatedBeamIndirectArgs_ != nullptr;
    bool trailControlPointReady = trailControlPointBuffer_ != nullptr;
    bool trailSegmentReady = trailSegmentBuffer_ != nullptr;
    bool trailVertexReady = trailVertexBuffer_ != nullptr;
    bool trailIndexReady = trailIndexBuffer_ != nullptr;
    bool trailDrawArgsReady = trailDrawArgs_ != nullptr;
    bool trailControlPointRequired = false;
    bool trailSegmentRequired = false;
    bool trailVertexRequired = false;
    bool trailIndexRequired = false;
    bool trailDrawArgsRequired = false;
    bool dedicatedParticleStateRequired = false;
    bool dedicatedDistortionStateRequired = false;
    bool dedicatedBeamStateRequired = false;
    bool dedicatedParticleOutputRequired = false;
    bool dedicatedIndirectArgsRequired = false;
    bool dedicatedDistortionOutputRequired = false;
    bool dedicatedDistortionIndirectArgsRequired = false;
    bool dedicatedBeamOutputRequired = false;
    bool dedicatedBeamIndirectArgsRequired = false;
    bool trailViewsDirty = false;

    for (const ge3::graphics::TransientBufferDesc& buffer : bufferPlan) {
        if (buffer.name == "ParticleRenderBuffer") {
            const bool needsParticleViews =
                particleOutput_ == nullptr || particleOutputBytes_ != buffer.sizeInBytes;
            if (!EnsureDefaultBuffer(
                    device,
                    buffer,
                    particleOutput_,
                    particleOutputBytes_,
                    particleOutputState_)) {
                return false;
            }
            if (needsParticleViews) {
                if (!CreateParticleOutputViews(device)) {
                    return false;
                }
                particlePoolInitialized_ = false;
            }
            particleOutputReady = true;
        } else if (buffer.name == "ParticleDedicatedState") {
            dedicatedParticleStateRequired = true;
            const bool needsDedicatedStateView =
                dedicatedParticleState_ == nullptr || dedicatedParticleStateBytes_ != buffer.sizeInBytes;
            if (!EnsureDefaultBuffer(
                    device,
                    buffer,
                    dedicatedParticleState_,
                    dedicatedParticleStateBytes_,
                    dedicatedParticleStateState_)) {
                return false;
            }
            if (needsDedicatedStateView) {
                dedicatedParticleStateInitialized_ = false;
            }
            if (needsDedicatedStateView) {
                if (!dedicatedStateUav_.IsValid()) {
                    return false;
                }
                D3D12_UNORDERED_ACCESS_VIEW_DESC stateUav{};
                stateUav.Format = DXGI_FORMAT_UNKNOWN;
                stateUav.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
                stateUav.Buffer.NumElements = maxParticles_;
                stateUav.Buffer.StructureByteStride = sizeof(ParticleStateSample);
                device->CreateUnorderedAccessView(
                    dedicatedParticleState_.Get(),
                    nullptr,
                    &stateUav,
                    dedicatedStateUav_.cpu);
            }
            dedicatedParticleStateReady = true;
        } else if (buffer.name == "DistortionDedicatedState") {
            dedicatedDistortionStateRequired = true;
            const bool needsDedicatedDistortionStateView =
                dedicatedDistortionState_ == nullptr || dedicatedDistortionStateBytes_ != buffer.sizeInBytes;
            if (!EnsureDefaultBuffer(
                    device,
                    buffer,
                    dedicatedDistortionState_,
                    dedicatedDistortionStateBytes_,
                    dedicatedDistortionStateState_)) {
                return false;
            }
            if (needsDedicatedDistortionStateView) {
                dedicatedDistortionStateInitialized_ = false;
                if (!dedicatedDistortionStateUav_.IsValid()) {
                    return false;
                }
                D3D12_UNORDERED_ACCESS_VIEW_DESC stateUav{};
                stateUav.Format = DXGI_FORMAT_UNKNOWN;
                stateUav.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
                stateUav.Buffer.NumElements = maxParticles_;
                stateUav.Buffer.StructureByteStride = sizeof(ParticleStateSample);
                device->CreateUnorderedAccessView(
                    dedicatedDistortionState_.Get(),
                    nullptr,
                    &stateUav,
                    dedicatedDistortionStateUav_.cpu);
            }
            dedicatedDistortionStateReady = true;
        } else if (buffer.name == "BeamDedicatedState") {
            dedicatedBeamStateRequired = true;
            const bool needsDedicatedBeamStateView =
                dedicatedBeamState_ == nullptr || dedicatedBeamStateBytes_ != buffer.sizeInBytes;
            if (!EnsureDefaultBuffer(
                    device,
                    buffer,
                    dedicatedBeamState_,
                    dedicatedBeamStateBytes_,
                    dedicatedBeamStateState_)) {
                return false;
            }
            if (needsDedicatedBeamStateView) {
                dedicatedBeamStateInitialized_ = false;
                if (!dedicatedBeamStateUav_.IsValid()) {
                    return false;
                }
                D3D12_UNORDERED_ACCESS_VIEW_DESC stateUav{};
                stateUav.Format = DXGI_FORMAT_UNKNOWN;
                stateUav.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
                stateUav.Buffer.NumElements = maxParticles_;
                stateUav.Buffer.StructureByteStride = sizeof(ParticleStateSample);
                device->CreateUnorderedAccessView(
                    dedicatedBeamState_.Get(),
                    nullptr,
                    &stateUav,
                    dedicatedBeamStateUav_.cpu);
            }
            dedicatedBeamStateReady = true;
        } else if (buffer.name == "ParticleDedicatedRenderBuffer") {
            dedicatedParticleOutputRequired = true;
            const bool needsDedicatedParticleViews =
                dedicatedParticleOutput_ == nullptr || dedicatedParticleOutputBytes_ != buffer.sizeInBytes;
            if (!EnsureDefaultBuffer(
                    device,
                    buffer,
                    dedicatedParticleOutput_,
                    dedicatedParticleOutputBytes_,
                    dedicatedParticleOutputState_)) {
                return false;
            }
            if (needsDedicatedParticleViews) {
                if (!CreateDedicatedParticleOutputViews(device)) {
                    return false;
                }
            }
            dedicatedParticleOutputReady = true;
        } else if (buffer.name == "ParticleDedicatedIndirectArgs") {
            dedicatedIndirectArgsRequired = true;
            const bool needsDedicatedIndirectArgs =
                dedicatedIndirectArgs_ == nullptr || dedicatedIndirectArgsBytes_ != buffer.sizeInBytes;
            if (!EnsureDefaultBuffer(
                    device,
                    buffer,
                    dedicatedIndirectArgs_,
                    dedicatedIndirectArgsBytes_,
                    dedicatedIndirectArgsState_)) {
                return false;
            }
            if (needsDedicatedIndirectArgs) {
                dedicatedIndirectArgsInitialized_ = false;
            }
            dedicatedIndirectArgsReady = true;
        } else if (buffer.name == "DistortionDedicatedRenderBuffer") {
            dedicatedDistortionOutputRequired = true;
            const bool needsDedicatedDistortionViews =
                dedicatedDistortionOutput_ == nullptr || dedicatedDistortionOutputBytes_ != buffer.sizeInBytes;
            if (!EnsureDefaultBuffer(
                    device,
                    buffer,
                    dedicatedDistortionOutput_,
                    dedicatedDistortionOutputBytes_,
                    dedicatedDistortionOutputState_)) {
                return false;
            }
            if (needsDedicatedDistortionViews) {
                if (!CreateDedicatedDistortionOutputViews(device)) {
                    return false;
                }
            }
            dedicatedDistortionOutputReady = true;
        } else if (buffer.name == "DistortionDedicatedIndirectArgs") {
            dedicatedDistortionIndirectArgsRequired = true;
            const bool needsDedicatedDistortionIndirectArgs =
                dedicatedDistortionIndirectArgs_ == nullptr ||
                dedicatedDistortionIndirectArgsBytes_ != buffer.sizeInBytes;
            if (!EnsureDefaultBuffer(
                    device,
                    buffer,
                    dedicatedDistortionIndirectArgs_,
                    dedicatedDistortionIndirectArgsBytes_,
                    dedicatedDistortionIndirectArgsState_)) {
                return false;
            }
            if (needsDedicatedDistortionIndirectArgs) {
                dedicatedDistortionIndirectArgsInitialized_ = false;
            }
            dedicatedDistortionIndirectArgsReady = true;
        } else if (buffer.name == "BeamDedicatedRenderBuffer") {
            dedicatedBeamOutputRequired = true;
            const bool needsDedicatedBeamViews =
                dedicatedBeamOutput_ == nullptr || dedicatedBeamOutputBytes_ != buffer.sizeInBytes;
            if (!EnsureDefaultBuffer(
                    device,
                    buffer,
                    dedicatedBeamOutput_,
                    dedicatedBeamOutputBytes_,
                    dedicatedBeamOutputState_)) {
                return false;
            }
            if (needsDedicatedBeamViews) {
                if (!CreateDedicatedBeamOutputViews(device)) {
                    return false;
                }
            }
            dedicatedBeamOutputReady = true;
        } else if (buffer.name == "BeamDedicatedIndirectArgs") {
            dedicatedBeamIndirectArgsRequired = true;
            const bool needsDedicatedBeamIndirectArgs =
                dedicatedBeamIndirectArgs_ == nullptr ||
                dedicatedBeamIndirectArgsBytes_ != buffer.sizeInBytes;
            if (!EnsureDefaultBuffer(
                    device,
                    buffer,
                    dedicatedBeamIndirectArgs_,
                    dedicatedBeamIndirectArgsBytes_,
                    dedicatedBeamIndirectArgsState_)) {
                return false;
            }
            if (needsDedicatedBeamIndirectArgs) {
                dedicatedBeamIndirectArgsInitialized_ = false;
            }
            dedicatedBeamIndirectArgsReady = true;
        } else if (buffer.name == "TrailControlPointBuffer") {
            trailControlPointRequired = true;
            const bool needsTrailControlPointViews =
                trailControlPointBuffer_ == nullptr || trailControlPointBytes_ != buffer.sizeInBytes;
            if (!EnsureDefaultBuffer(
                    device,
                    buffer,
                    trailControlPointBuffer_,
                    trailControlPointBytes_,
                    trailControlPointState_)) {
                return false;
            }
            trailViewsDirty = trailViewsDirty || needsTrailControlPointViews;
            trailControlPointReady = true;
        } else if (buffer.name == "TrailSegmentBuffer") {
            trailSegmentRequired = true;
            const bool needsTrailSegmentViews =
                trailSegmentBuffer_ == nullptr || trailSegmentBytes_ != buffer.sizeInBytes;
            if (!EnsureDefaultBuffer(
                    device,
                    buffer,
                    trailSegmentBuffer_,
                    trailSegmentBytes_,
                    trailSegmentState_)) {
                return false;
            }
            trailViewsDirty = trailViewsDirty || needsTrailSegmentViews;
            trailSegmentReady = true;
        } else if (buffer.name == "TrailVertexBuffer") {
            trailVertexRequired = true;
            const bool needsTrailVertexViews =
                trailVertexBuffer_ == nullptr || trailVertexBytes_ != buffer.sizeInBytes;
            if (!EnsureDefaultBuffer(
                    device,
                    buffer,
                    trailVertexBuffer_,
                    trailVertexBytes_,
                    trailVertexState_)) {
                return false;
            }
            trailViewsDirty = trailViewsDirty || needsTrailVertexViews;
            trailVertexReady = true;
        } else if (buffer.name == "TrailIndexBuffer") {
            trailIndexRequired = true;
            const bool needsTrailIndexViews =
                trailIndexBuffer_ == nullptr || trailIndexBytes_ != buffer.sizeInBytes;
            if (!EnsureDefaultBuffer(
                    device,
                    buffer,
                    trailIndexBuffer_,
                    trailIndexBytes_,
                    trailIndexState_)) {
                return false;
            }
            trailViewsDirty = trailViewsDirty || needsTrailIndexViews;
            trailIndexReady = true;
        } else if (buffer.name == "TrailDrawArgs") {
            trailDrawArgsRequired = true;
            const bool needsTrailDrawArgsViews =
                trailDrawArgs_ == nullptr || trailDrawArgsBytes_ != buffer.sizeInBytes;
            if (!EnsureDefaultBuffer(
                    device,
                    buffer,
                    trailDrawArgs_,
                    trailDrawArgsBytes_,
                    trailDrawArgsState_)) {
                return false;
            }
            trailViewsDirty = trailViewsDirty || needsTrailDrawArgsViews;
            trailDrawArgsReady = true;
        }
    }

    if ((trailControlPointRequired || trailSegmentRequired || trailVertexRequired || trailIndexRequired || trailDrawArgsRequired) &&
        trailControlPointReady &&
        trailSegmentReady &&
        trailVertexReady &&
        trailIndexReady &&
        trailDrawArgsReady &&
        trailViewsDirty &&
        !CreateTrailMeshStreamViews(device)) {
        return false;
    }

    return particleOutputReady &&
        (!dedicatedParticleStateRequired || dedicatedParticleStateReady) &&
        (!dedicatedDistortionStateRequired || dedicatedDistortionStateReady) &&
        (!dedicatedBeamStateRequired || dedicatedBeamStateReady) &&
        (!dedicatedParticleOutputRequired || dedicatedParticleOutputReady) &&
        (!dedicatedIndirectArgsRequired || dedicatedIndirectArgsReady) &&
        (!dedicatedDistortionOutputRequired || dedicatedDistortionOutputReady) &&
        (!dedicatedDistortionIndirectArgsRequired || dedicatedDistortionIndirectArgsReady) &&
        (!dedicatedBeamOutputRequired || dedicatedBeamOutputReady) &&
        (!dedicatedBeamIndirectArgsRequired || dedicatedBeamIndirectArgsReady) &&
        (!trailControlPointRequired || trailControlPointReady) &&
        (!trailSegmentRequired || trailSegmentReady) &&
        (!trailVertexRequired || trailVertexReady) &&
        (!trailIndexRequired || trailIndexReady) &&
        (!trailDrawArgsRequired || trailDrawArgsReady);
}

void AppGpuParticleSystem::InitializeDedicatedParticleResources(
    ID3D12GraphicsCommandList* commandList,
    ID3D12DescriptorHeap* srvDescriptorHeap,
    ID3D12RootSignature* resetRootSignature,
    ID3D12PipelineState* resetPipelineState) {
    if (!initialized_ || commandList == nullptr) {
        return;
    }

    if (dedicatedParticleState_ != nullptr && !dedicatedParticleStateInitialized_) {
        if (!ResetParticlePool(
                commandList,
                srvDescriptorHeap,
                resetRootSignature,
                resetPipelineState,
                "ParticleDedicatedState")) {
            if (EnsureInitialStateUpload()) {
                UploadInitialParticleState(
                    commandList,
                    dedicatedParticleState_.Get(),
                    uploadState_.Get(),
                    dedicatedParticleStateState_,
                    maxParticles_);
            }
        }
        dedicatedParticleStateInitialized_ = true;
    }

    if (dedicatedDistortionState_ != nullptr && !dedicatedDistortionStateInitialized_) {
        if (!ResetParticlePool(
                commandList,
                srvDescriptorHeap,
                resetRootSignature,
                resetPipelineState,
                "DistortionDedicatedState")) {
            if (EnsureInitialStateUpload()) {
                UploadInitialParticleState(
                    commandList,
                    dedicatedDistortionState_.Get(),
                    uploadState_.Get(),
                    dedicatedDistortionStateState_,
                    maxParticles_);
            }
        }
        dedicatedDistortionStateInitialized_ = true;
    }

    if (dedicatedBeamState_ != nullptr && !dedicatedBeamStateInitialized_) {
        if (!ResetParticlePool(
                commandList,
                srvDescriptorHeap,
                resetRootSignature,
                resetPipelineState,
                "BeamDedicatedState")) {
            if (EnsureInitialStateUpload()) {
                UploadInitialParticleState(
                    commandList,
                    dedicatedBeamState_.Get(),
                    uploadState_.Get(),
                    dedicatedBeamStateState_,
                    maxParticles_);
            }
        }
        dedicatedBeamStateInitialized_ = true;
    }

    if (dedicatedIndirectArgs_ != nullptr &&
        uploadIndirectArgs_ != nullptr &&
        !dedicatedIndirectArgsInitialized_) {
        D3D12_RESOURCE_BARRIER argsCopy =
            MakeTransition(
                dedicatedIndirectArgs_.Get(),
                dedicatedIndirectArgsState_,
                D3D12_RESOURCE_STATE_COPY_DEST);
        commandList->ResourceBarrier(1, &argsCopy);
        dedicatedIndirectArgsState_ = D3D12_RESOURCE_STATE_COPY_DEST;
        commandList->CopyBufferRegion(
            dedicatedIndirectArgs_.Get(),
            0,
            uploadIndirectArgs_.Get(),
            0,
            sizeof(D3D12_DRAW_INDEXED_ARGUMENTS));
        D3D12_RESOURCE_BARRIER argsReady =
            MakeTransition(
                dedicatedIndirectArgs_.Get(),
                D3D12_RESOURCE_STATE_COPY_DEST,
                D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT);
        commandList->ResourceBarrier(1, &argsReady);
        dedicatedIndirectArgsState_ = D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT;
        dedicatedIndirectArgsInitialized_ = true;
    }

    if (dedicatedDistortionIndirectArgs_ != nullptr &&
        uploadIndirectArgs_ != nullptr &&
        !dedicatedDistortionIndirectArgsInitialized_) {
        D3D12_RESOURCE_BARRIER argsCopy =
            MakeTransition(
                dedicatedDistortionIndirectArgs_.Get(),
                dedicatedDistortionIndirectArgsState_,
                D3D12_RESOURCE_STATE_COPY_DEST);
        commandList->ResourceBarrier(1, &argsCopy);
        dedicatedDistortionIndirectArgsState_ = D3D12_RESOURCE_STATE_COPY_DEST;
        commandList->CopyBufferRegion(
            dedicatedDistortionIndirectArgs_.Get(),
            0,
            uploadIndirectArgs_.Get(),
            0,
            sizeof(D3D12_DRAW_INDEXED_ARGUMENTS));
        D3D12_RESOURCE_BARRIER argsReady =
            MakeTransition(
                dedicatedDistortionIndirectArgs_.Get(),
                D3D12_RESOURCE_STATE_COPY_DEST,
                D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT);
        commandList->ResourceBarrier(1, &argsReady);
        dedicatedDistortionIndirectArgsState_ = D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT;
        dedicatedDistortionIndirectArgsInitialized_ = true;
    }

    if (dedicatedBeamIndirectArgs_ != nullptr &&
        uploadIndirectArgs_ != nullptr &&
        !dedicatedBeamIndirectArgsInitialized_) {
        D3D12_RESOURCE_BARRIER argsCopy =
            MakeTransition(
                dedicatedBeamIndirectArgs_.Get(),
                dedicatedBeamIndirectArgsState_,
                D3D12_RESOURCE_STATE_COPY_DEST);
        commandList->ResourceBarrier(1, &argsCopy);
        dedicatedBeamIndirectArgsState_ = D3D12_RESOURCE_STATE_COPY_DEST;
        commandList->CopyBufferRegion(
            dedicatedBeamIndirectArgs_.Get(),
            0,
            uploadIndirectArgs_.Get(),
            0,
            sizeof(D3D12_DRAW_INDEXED_ARGUMENTS));
        D3D12_RESOURCE_BARRIER argsReady =
            MakeTransition(
                dedicatedBeamIndirectArgs_.Get(),
                D3D12_RESOURCE_STATE_COPY_DEST,
                D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT);
        commandList->ResourceBarrier(1, &argsReady);
        dedicatedBeamIndirectArgsState_ = D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT;
        dedicatedBeamIndirectArgsInitialized_ = true;
    }
}

void AppGpuParticleSystem::Simulate(
    ID3D12GraphicsCommandList* commandList,
    ID3D12RootSignature* rootSignature,
    ID3D12PipelineState* pipelineState,
    const ge3::Matrix4x4& viewProjection,
    float deltaTime,
    float time,
    const ge3::Vector4& tint,
    const ge3::Vector3& scale,
        float emissive,
        float turbulence,
        float pulseSpeed,
        float spawnRadius,
        float uvScrollSpeed,
        std::string_view renderBufferResource,
        std::string_view stateBufferResource,
        float particleLifetime,
        float spawnCount,
        float randomRotation,
        float scaleYMin,
        float scaleYMax,
        const ge3::Vector4& uvRect,
        uint32_t textureIndex,
        const ge3::Vector3& emitterPosition,
        uint32_t sliceOffset,
        uint32_t sliceCount) {
    if (!initialized_ || commandList == nullptr || rootSignature == nullptr || pipelineState == nullptr) {
        return;
    }
    ID3D12Resource* outputResource = nullptr;
    D3D12_RESOURCE_STATES* outputState = nullptr;
    if (renderBufferResource == "ParticleDedicatedRenderBuffer") {
        outputResource = dedicatedParticleOutput_.Get();
        outputState = &dedicatedParticleOutputState_;
    } else if (renderBufferResource == "DistortionDedicatedRenderBuffer") {
        outputResource = dedicatedDistortionOutput_.Get();
        outputState = &dedicatedDistortionOutputState_;
    } else if (renderBufferResource == "BeamDedicatedRenderBuffer") {
        outputResource = dedicatedBeamOutput_.Get();
        outputState = &dedicatedBeamOutputState_;
    } else if (renderBufferResource == "ParticleRenderBuffer") {
        outputResource = particleOutput_.Get();
        outputState = &particleOutputState_;
    }

    ID3D12Resource* stateResource = nullptr;
    D3D12_RESOURCE_STATES* stateState = nullptr;
    if (stateBufferResource == "ParticleDedicatedState") {
        stateResource = dedicatedParticleState_.Get();
        stateState = &dedicatedParticleStateState_;
    } else if (stateBufferResource == "DistortionDedicatedState") {
        stateResource = dedicatedDistortionState_.Get();
        stateState = &dedicatedDistortionStateState_;
    } else if (stateBufferResource == "BeamDedicatedState") {
        stateResource = dedicatedBeamState_.Get();
        stateState = &dedicatedBeamStateState_;
    } else if (stateBufferResource == "ParticleState") {
        stateResource = particleState_.Get();
        stateState = &particleStateState_;
    }

    const D3D12_GPU_DESCRIPTOR_HANDLE outputUav = UavHandleForResource(renderBufferResource);
    const D3D12_GPU_DESCRIPTOR_HANDLE stateUav = UavHandleForResource(stateBufferResource);
    if (outputResource == nullptr ||
        outputState == nullptr ||
        outputUav.ptr == 0 ||
        stateResource == nullptr ||
        stateState == nullptr ||
        stateUav.ptr == 0) {
        return;
    }

    struct Constants {
        ge3::Matrix4x4 viewProjection;
        float deltaTime;
        float time;
        uint32_t maxParticles;
        uint32_t sliceOffset;
        uint32_t sliceCount;
        uint32_t emitterKey;
        uint32_t emitterResetToken;
        float timelineAge;
        ge3::Vector4 tint;
        ge3::Vector4 scaleAndParams;
        ge3::Vector4 effectParams;
        ge3::Vector4 particleShapeParams;
        ge3::Vector4 emitterParams;
        ge3::Vector4 uvRect;
        uint32_t textureIndex;
        uint32_t pad[3];
    } constants{};
    constants.viewProjection = viewProjection;
    constants.deltaTime = deltaTime;
    constants.time = time;
    constants.maxParticles = maxParticles_;
    constants.sliceOffset = (std::min)(sliceOffset, maxParticles_);
    constants.sliceCount = sliceCount == 0
        ? maxParticles_ - constants.sliceOffset
        : (std::min)(sliceCount, maxParticles_ - constants.sliceOffset);
    constants.tint = tint;
    constants.scaleAndParams = {scale.x, scale.y, emissive, turbulence};
    constants.effectParams = {pulseSpeed, spawnRadius, uvScrollSpeed, 0.0f};
    constants.particleShapeParams = {spawnCount, randomRotation, scaleYMin, scaleYMax};
    constants.emitterParams = {emitterPosition.x, emitterPosition.y, emitterPosition.z, particleLifetime};
    constants.uvRect = uvRect;
    constants.textureIndex = textureIndex;

    if (*outputState != D3D12_RESOURCE_STATE_UNORDERED_ACCESS) {
        D3D12_RESOURCE_BARRIER outputReady =
            MakeTransition(outputResource, *outputState, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        commandList->ResourceBarrier(1, &outputReady);
        *outputState = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    }
    if (*stateState != D3D12_RESOURCE_STATE_UNORDERED_ACCESS) {
        D3D12_RESOURCE_BARRIER stateReady =
            MakeTransition(stateResource, *stateState, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        commandList->ResourceBarrier(1, &stateReady);
        *stateState = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    }

    commandList->SetComputeRootSignature(rootSignature);
    commandList->SetPipelineState(pipelineState);
    if (constants.sliceCount == 0) {
        return;
    }

    commandList->SetComputeRoot32BitConstants(0, kGpuManagedParticleConstantDwordCount, &constants, 0);
    commandList->SetComputeRootDescriptorTable(1, outputUav);
    commandList->SetComputeRootDescriptorTable(2, stateUav);
    const uint32_t dispatchGroupCount = ParticleComputeGroupCount(constants.sliceCount);
    particleSimulationTelemetry_.valid = true;
    particleSimulationTelemetry_.usedDedicatedResources =
        renderBufferResource == "ParticleDedicatedRenderBuffer" ||
        stateBufferResource == "ParticleDedicatedState";
    particleSimulationTelemetry_.renderBufferResource =
        particleSimulationTelemetry_.usedDedicatedResources && renderBufferResource == "ParticleDedicatedRenderBuffer"
            ? "ParticleDedicatedRenderBuffer"
            : "ParticleRenderBuffer";
    particleSimulationTelemetry_.stateBufferResource =
        particleSimulationTelemetry_.usedDedicatedResources && stateBufferResource == "ParticleDedicatedState"
            ? "ParticleDedicatedState"
            : "ParticleState";
    particleSimulationTelemetry_.renderBufferUav = outputUav;
    particleSimulationTelemetry_.stateBufferUav = stateUav;
    particleSimulationTelemetry_.dispatchGroupCount = dispatchGroupCount;
    particleSimulationTelemetry_.maxParticles = maxParticles_;
    commandList->Dispatch(dispatchGroupCount, 1, 1);
}

void AppGpuParticleSystem::RegisterGraphResources(ge3::graphics::RenderGraph& renderGraph) const {
    if (!initialized_ || particleOutput_ == nullptr) {
        return;
    }

    renderGraph.RegisterResource(
        "ParticleRenderBuffer",
        particleOutput_.Get(),
        particleOutputState_);
    if (dedicatedParticleOutput_ != nullptr) {
        renderGraph.RegisterResource(
            "ParticleDedicatedRenderBuffer",
            dedicatedParticleOutput_.Get(),
            dedicatedParticleOutputState_);
    }
    if (dedicatedDistortionOutput_ != nullptr) {
        renderGraph.RegisterResource(
            "DistortionDedicatedRenderBuffer",
            dedicatedDistortionOutput_.Get(),
            dedicatedDistortionOutputState_);
    }
    if (dedicatedBeamOutput_ != nullptr) {
        renderGraph.RegisterResource(
            "BeamDedicatedRenderBuffer",
            dedicatedBeamOutput_.Get(),
            dedicatedBeamOutputState_);
    }
    renderGraph.RegisterResource(
        "TrailRenderBuffer",
        particleOutput_.Get(),
        particleOutputState_,
        "ParticleRenderBuffer");
    renderGraph.RegisterResource(
        "TrailControlPointBuffer",
        trailControlPointBuffer_.Get(),
        trailControlPointState_);
    renderGraph.RegisterResource(
        "TrailSegmentBuffer",
        trailSegmentBuffer_.Get(),
        trailSegmentState_);
    renderGraph.RegisterResource(
        "TrailVertexBuffer",
        trailVertexBuffer_.Get(),
        trailVertexState_);
    renderGraph.RegisterResource(
        "TrailIndexBuffer",
        trailIndexBuffer_.Get(),
        trailIndexState_);
    renderGraph.RegisterResource(
        "DistortionRenderBuffer",
        particleOutput_.Get(),
        particleOutputState_,
        "ParticleRenderBuffer");
    renderGraph.RegisterResource(
        "ParticleState",
        particleState_.Get(),
        particleStateState_);
    renderGraph.RegisterResource(
        "ParticleAliveList",
        particleAliveList_.Get(),
        particleAliveListState_);
    renderGraph.RegisterResource(
        "ParticleDeadList",
        particleDeadList_.Get(),
        particleDeadListState_);
    renderGraph.RegisterResource(
        "ParticleCounters",
        particleCounters_.Get(),
        particleCountersState_);
    renderGraph.RegisterResource(
        "ParticleEmitterStates",
        particleEmitterStates_.Get(),
        particleEmitterStatesState_);
    renderGraph.RegisterResource(
        "ParticleEmitterSpawnRequests",
        particleEmitterSpawnRequests_.Get(),
        particleEmitterSpawnRequestsState_);
    renderGraph.RegisterResource(
        "ParticleEmitterSpawnOffsets",
        particleEmitterSpawnOffsets_.Get(),
        particleEmitterSpawnOffsetsState_);
    renderGraph.RegisterResource(
        "ParticleSpawnDispatchArgs",
        particleSpawnDispatchArgs_.Get(),
        particleSpawnDispatchArgsState_);
    if (dedicatedParticleState_ != nullptr) {
        renderGraph.RegisterResource(
            "ParticleDedicatedState",
            dedicatedParticleState_.Get(),
            dedicatedParticleStateState_);
    }
    if (dedicatedDistortionState_ != nullptr) {
        renderGraph.RegisterResource(
            "DistortionDedicatedState",
            dedicatedDistortionState_.Get(),
            dedicatedDistortionStateState_);
    }
    if (dedicatedBeamState_ != nullptr) {
        renderGraph.RegisterResource(
            "BeamDedicatedState",
            dedicatedBeamState_.Get(),
            dedicatedBeamStateState_);
    }
    renderGraph.RegisterResource(
        "ParticleIndirectArgs",
        indirectArgs_.Get(),
        indirectArgsState_);
    if (dedicatedIndirectArgs_ != nullptr) {
        renderGraph.RegisterResource(
            "ParticleDedicatedIndirectArgs",
            dedicatedIndirectArgs_.Get(),
            dedicatedIndirectArgsState_);
    }
    if (dedicatedDistortionIndirectArgs_ != nullptr) {
        renderGraph.RegisterResource(
            "DistortionDedicatedIndirectArgs",
            dedicatedDistortionIndirectArgs_.Get(),
            dedicatedDistortionIndirectArgsState_);
    }
    if (dedicatedBeamIndirectArgs_ != nullptr) {
        renderGraph.RegisterResource(
            "BeamDedicatedIndirectArgs",
            dedicatedBeamIndirectArgs_.Get(),
            dedicatedBeamIndirectArgsState_);
    }
    renderGraph.RegisterResource(
        "TrailIndirectArgs",
        indirectArgs_.Get(),
        indirectArgsState_,
        "ParticleIndirectArgs");
    renderGraph.RegisterResource(
        "TrailDrawArgs",
        trailDrawArgs_.Get(),
        trailDrawArgsState_);
    renderGraph.RegisterResource(
        "DistortionIndirectArgs",
        indirectArgs_.Get(),
        indirectArgsState_,
        "ParticleIndirectArgs");
}

D3D12_GPU_DESCRIPTOR_HANDLE AppGpuParticleSystem::SrvHandleForResource(std::string_view name) const {
    if (name == "ParticleRenderBuffer" || name == "TrailRenderBuffer" || name == "DistortionRenderBuffer") {
        return particleSrv_.gpu;
    }
    if (name == "ParticleDedicatedRenderBuffer") {
        return dedicatedParticleSrv_.gpu;
    }
    if (name == "ParticleAliveList") {
        return particleAliveListSrv_.gpu;
    }
    if (name == "DistortionDedicatedRenderBuffer") {
        return dedicatedDistortionSrv_.gpu;
    }
    if (name == "BeamDedicatedRenderBuffer") {
        return dedicatedBeamSrv_.gpu;
    }
    if (name == "TrailControlPointBuffer") {
        return trailControlPointSrv_.gpu;
    }
    if (name == "TrailSegmentBuffer") {
        return trailSegmentSrv_.gpu;
    }
    if (name == "TrailVertexBuffer") {
        return trailVertexSrv_.gpu;
    }
    if (name == "TrailIndexBuffer") {
        return trailIndexSrv_.gpu;
    }
    return {};
}

D3D12_GPU_DESCRIPTOR_HANDLE AppGpuParticleSystem::UavHandleForResource(std::string_view name) const {
    if (name == "ParticleRenderBuffer" || name == "TrailRenderBuffer" || name == "DistortionRenderBuffer") {
        return particleUav_.gpu;
    }
    if (name == "ParticleDedicatedRenderBuffer") {
        return dedicatedParticleUav_.gpu;
    }
    if (name == "DistortionDedicatedRenderBuffer") {
        return dedicatedDistortionUav_.gpu;
    }
    if (name == "BeamDedicatedRenderBuffer") {
        return dedicatedBeamUav_.gpu;
    }
    if (name == "TrailControlPointBuffer") {
        return trailControlPointUav_.gpu;
    }
    if (name == "TrailSegmentBuffer") {
        return trailSegmentUav_.gpu;
    }
    if (name == "TrailVertexBuffer") {
        return trailVertexUav_.gpu;
    }
    if (name == "TrailIndexBuffer") {
        return trailIndexUav_.gpu;
    }
    if (name == "TrailDrawArgs") {
        return trailDrawArgsUav_.gpu;
    }
    if (name == "ParticleState") {
        return stateUav_.gpu;
    }
    if (name == "ParticleAliveList") {
        return particleAliveListUav_.gpu;
    }
    if (name == "ParticleDeadList") {
        return particleDeadListUav_.gpu;
    }
    if (name == "ParticleCounters") {
        return particleCountersUav_.gpu;
    }
    if (name == "ParticleEmitterStates") {
        return particleEmitterStatesUav_.gpu;
    }
    if (name == "ParticleEmitterSpawnRequests") {
        return particleEmitterSpawnRequestsUav_.gpu;
    }
    if (name == "ParticleEmitterSpawnOffsets") {
        return particleEmitterSpawnOffsetsUav_.gpu;
    }
    if (name == "ParticleSpawnDispatchArgs") {
        return particleSpawnDispatchArgsUav_.gpu;
    }
    if (name == "ParticleDedicatedState") {
        return dedicatedStateUav_.gpu;
    }
    if (name == "DistortionDedicatedState") {
        return dedicatedDistortionStateUav_.gpu;
    }
    if (name == "BeamDedicatedState") {
        return dedicatedBeamStateUav_.gpu;
    }
    return {};
}

void AppGpuParticleSystem::SelectFrameUploads(uint32_t frameIndex) {
    if (initialized_) {
        assert(frameIndex < trailHistorySrvs_.size());
        uploadFrameIndex_ = frameIndex;
    }
}

D3D12_GPU_DESCRIPTOR_HANDLE AppGpuParticleSystem::UpdateTrailHistory(const ge3::Vector4* points, uint32_t count) {
    if (!initialized_) {
        return {};
    }

    const uint32_t maxPoints = maxParticles_ + 1;
    const uint32_t copyCount = (std::min)(count, maxPoints);
    auto* history = mappedTrailHistory_ + static_cast<size_t>(uploadFrameIndex_) * maxPoints;
    const ge3::Vector4 emptyPoint{0.0f, 0.0f, 0.0f, 1.0f};
    if (points == nullptr || copyCount == 0) {
        std::fill_n(history, maxPoints, emptyPoint);
    } else {
        std::copy_n(points, copyCount, history);
        std::fill_n(history + copyCount, maxPoints - copyCount, points[copyCount - 1]);
    }
    return trailHistorySrvs_[uploadFrameIndex_].gpu;
}

ID3D12Resource* AppGpuParticleSystem::IndirectArgsForResource(std::string_view name) const {
    if (name == "ParticleIndirectArgs" || name == "TrailIndirectArgs" || name == "DistortionIndirectArgs") {
        return indirectArgs_.Get();
    }
    if (name == "ParticleDedicatedIndirectArgs") {
        return dedicatedIndirectArgs_.Get();
    }
    if (name == "DistortionDedicatedIndirectArgs") {
        return dedicatedDistortionIndirectArgs_.Get();
    }
    if (name == "BeamDedicatedIndirectArgs") {
        return dedicatedBeamIndirectArgs_.Get();
    }
    if (name == "TrailDrawArgs") {
        return trailDrawArgs_.Get();
    }
    return nullptr;
}

bool AppGpuParticleSystem::WriteIndirectArgsForResource(
    ID3D12GraphicsCommandList* commandList,
    std::string_view name,
    const D3D12_DRAW_INDEXED_ARGUMENTS& args) {
    if (!initialized_ || commandList == nullptr || uploadIndirectArgs_ == nullptr) {
        return false;
    }

    ID3D12Resource* argsResource = nullptr;
    D3D12_RESOURCE_STATES* argsState = nullptr;
    if (name == "ParticleIndirectArgs" || name == "TrailIndirectArgs" || name == "DistortionIndirectArgs") {
        argsResource = indirectArgs_.Get();
        argsState = &indirectArgsState_;
    } else if (name == "ParticleDedicatedIndirectArgs") {
        argsResource = dedicatedIndirectArgs_.Get();
        argsState = &dedicatedIndirectArgsState_;
    } else if (name == "DistortionDedicatedIndirectArgs") {
        argsResource = dedicatedDistortionIndirectArgs_.Get();
        argsState = &dedicatedDistortionIndirectArgsState_;
    } else if (name == "BeamDedicatedIndirectArgs") {
        argsResource = dedicatedBeamIndirectArgs_.Get();
        argsState = &dedicatedBeamIndirectArgsState_;
        dedicatedBeamIndirectArgsInitialized_ = true;
    }
    if (argsResource == nullptr || argsState == nullptr) {
        return false;
    }

    void* mapped = nullptr;
    if (FAILED(uploadIndirectArgs_->Map(0, nullptr, &mapped)) || mapped == nullptr) {
        return false;
    }
    std::memcpy(mapped, &args, sizeof(args));
    uploadIndirectArgs_->Unmap(0, nullptr);

    if (*argsState != D3D12_RESOURCE_STATE_COPY_DEST) {
        D3D12_RESOURCE_BARRIER argsCopy =
            MakeTransition(argsResource, *argsState, D3D12_RESOURCE_STATE_COPY_DEST);
        commandList->ResourceBarrier(1, &argsCopy);
        *argsState = D3D12_RESOURCE_STATE_COPY_DEST;
    }
    commandList->CopyBufferRegion(argsResource, 0, uploadIndirectArgs_.Get(), 0, sizeof(args));

    D3D12_RESOURCE_BARRIER argsReady =
        MakeTransition(argsResource, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT);
    commandList->ResourceBarrier(1, &argsReady);
    *argsState = D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT;
    return true;
}

D3D12_VERTEX_BUFFER_VIEW AppGpuParticleSystem::TrailVertexBufferView() const {
    D3D12_VERTEX_BUFFER_VIEW view{};
    if (trailVertexBuffer_ == nullptr || trailVertexBytes_ == 0) {
        return view;
    }
    view.BufferLocation = trailVertexBuffer_->GetGPUVirtualAddress();
    view.SizeInBytes = static_cast<UINT>(trailVertexBytes_);
    view.StrideInBytes = sizeof(TrailMeshStreamVertexSample);
    return view;
}

D3D12_INDEX_BUFFER_VIEW AppGpuParticleSystem::TrailIndexBufferView() const {
    D3D12_INDEX_BUFFER_VIEW view{};
    if (trailIndexBuffer_ == nullptr || trailIndexBytes_ == 0) {
        return view;
    }
    view.BufferLocation = trailIndexBuffer_->GetGPUVirtualAddress();
    view.SizeInBytes = static_cast<UINT>(trailIndexBytes_);
    view.Format = DXGI_FORMAT_R32_UINT;
    return view;
}

bool AppGpuParticleSystem::HasTrailViewProjectionBuffer() const {
    return initialized_;
}

D3D12_GPU_VIRTUAL_ADDRESS AppGpuParticleSystem::UpdateTrailViewProjection(const ge3::Matrix4x4& viewProjection) {
    if (!HasTrailViewProjectionBuffer()) {
        return 0;
    }

    const size_t offset = static_cast<size_t>(uploadFrameIndex_) * kTrailViewProjectionStride;
    std::memcpy(mappedTrailViewProjection_ + offset, &viewProjection, sizeof(viewProjection));
    return trailViewProjection_->GetGPUVirtualAddress() + offset;
}

void AppGpuParticleSystem::CaptureTrailMeshStreamTelemetry(ID3D12GraphicsCommandList* commandList) {
    trailTelemetry_.copiedThisFrame = false;
    trailTelemetryPending_ = false;
    if (commandList == nullptr ||
        trailControlPointBuffer_ == nullptr ||
        trailSegmentBuffer_ == nullptr ||
        trailDrawArgs_ == nullptr ||
        trailVertexBuffer_ == nullptr ||
        trailIndexBuffer_ == nullptr ||
        trailControlPointReadback_ == nullptr ||
        trailSegmentReadback_ == nullptr ||
        trailDrawArgsReadback_ == nullptr ||
        trailVertexReadback_ == nullptr ||
        trailIndexReadback_ == nullptr ||
        trailControlPointBytes_ == 0 ||
        trailSegmentBytes_ == 0 ||
        trailDrawArgsBytes_ == 0 ||
        trailVertexBytes_ == 0 ||
        trailIndexBytes_ == 0) {
        return;
    }

    std::vector<D3D12_RESOURCE_BARRIER> barriers;
    if (trailControlPointState_ != D3D12_RESOURCE_STATE_COPY_SOURCE) {
        barriers.push_back(MakeTransition(
            trailControlPointBuffer_.Get(),
            trailControlPointState_,
            D3D12_RESOURCE_STATE_COPY_SOURCE));
        trailControlPointState_ = D3D12_RESOURCE_STATE_COPY_SOURCE;
    }
    if (trailSegmentState_ != D3D12_RESOURCE_STATE_COPY_SOURCE) {
        barriers.push_back(MakeTransition(
            trailSegmentBuffer_.Get(),
            trailSegmentState_,
            D3D12_RESOURCE_STATE_COPY_SOURCE));
        trailSegmentState_ = D3D12_RESOURCE_STATE_COPY_SOURCE;
    }
    if (trailDrawArgsState_ != D3D12_RESOURCE_STATE_COPY_SOURCE) {
        barriers.push_back(MakeTransition(
            trailDrawArgs_.Get(),
            trailDrawArgsState_,
            D3D12_RESOURCE_STATE_COPY_SOURCE));
        trailDrawArgsState_ = D3D12_RESOURCE_STATE_COPY_SOURCE;
    }
    if (trailVertexState_ != D3D12_RESOURCE_STATE_COPY_SOURCE) {
        barriers.push_back(MakeTransition(
            trailVertexBuffer_.Get(),
            trailVertexState_,
            D3D12_RESOURCE_STATE_COPY_SOURCE));
        trailVertexState_ = D3D12_RESOURCE_STATE_COPY_SOURCE;
    }
    if (trailIndexState_ != D3D12_RESOURCE_STATE_COPY_SOURCE) {
        barriers.push_back(MakeTransition(
            trailIndexBuffer_.Get(),
            trailIndexState_,
            D3D12_RESOURCE_STATE_COPY_SOURCE));
        trailIndexState_ = D3D12_RESOURCE_STATE_COPY_SOURCE;
    }
    if (!barriers.empty()) {
        commandList->ResourceBarrier(static_cast<UINT>(barriers.size()), barriers.data());
    }

    const size_t controlPointBytes = (std::min)(
        trailControlPointBytes_,
        sizeof(TrailMeshStreamControlPointSample) * kTrailTelemetryControlPointSampleCount);
    const size_t segmentBytes = (std::min)(
        trailSegmentBytes_,
        sizeof(TrailMeshStreamSegmentSample) * kTrailTelemetrySegmentSampleCount);
    const size_t vertexBytes = (std::min)(
        trailVertexBytes_,
        sizeof(TrailMeshStreamVertexSample) * kTrailTelemetryVertexSampleCount);
    const size_t indexBytes = (std::min)(
        trailIndexBytes_,
        sizeof(uint32_t) * kTrailTelemetryIndexSampleCount);
    commandList->CopyBufferRegion(
        trailControlPointReadback_.Get(),
        0,
        trailControlPointBuffer_.Get(),
        0,
        controlPointBytes);
    commandList->CopyBufferRegion(
        trailSegmentReadback_.Get(),
        0,
        trailSegmentBuffer_.Get(),
        0,
        segmentBytes);
    commandList->CopyBufferRegion(
        trailDrawArgsReadback_.Get(),
        0,
        trailDrawArgs_.Get(),
        0,
        sizeof(D3D12_DRAW_INDEXED_ARGUMENTS));
    commandList->CopyBufferRegion(
        trailVertexReadback_.Get(),
        0,
        trailVertexBuffer_.Get(),
        0,
        vertexBytes);
    commandList->CopyBufferRegion(
        trailIndexReadback_.Get(),
        0,
        trailIndexBuffer_.Get(),
        0,
        indexBytes);
    TransitionIfNeeded(
        commandList,
        trailDrawArgs_.Get(),
        trailDrawArgsState_,
        D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT);

    trailTelemetry_.sampledControlPointCount =
        static_cast<uint32_t>(controlPointBytes / sizeof(TrailMeshStreamControlPointSample));
    trailTelemetry_.sampledSegmentCount =
        static_cast<uint32_t>(segmentBytes / sizeof(TrailMeshStreamSegmentSample));
    trailTelemetry_.sampledVertexCount =
        static_cast<uint32_t>(vertexBytes / sizeof(TrailMeshStreamVertexSample));
    trailTelemetry_.sampledIndexCount =
        static_cast<uint32_t>(indexBytes / sizeof(uint32_t));
    trailTelemetryPending_ = true;
    trailTelemetry_.copiedThisFrame = true;
}

void AppGpuParticleSystem::ResolveTrailMeshStreamTelemetry() {
    if (!trailTelemetryPending_ ||
        trailControlPointReadback_ == nullptr ||
        trailSegmentReadback_ == nullptr ||
        trailDrawArgsReadback_ == nullptr ||
        trailVertexReadback_ == nullptr ||
        trailIndexReadback_ == nullptr) {
        trailTelemetry_.copiedThisFrame = false;
        return;
    }

    const size_t controlPointBytes =
        sizeof(TrailMeshStreamControlPointSample) * trailTelemetry_.sampledControlPointCount;
    D3D12_RANGE controlPointReadRange{0, controlPointBytes};
    void* mappedControlPoints = nullptr;
    if (controlPointBytes > 0 &&
        SUCCEEDED(trailControlPointReadback_->Map(0, &controlPointReadRange, &mappedControlPoints))) {
        if (mappedControlPoints != nullptr) {
            std::memcpy(trailTelemetry_.controlPoints, mappedControlPoints, controlPointBytes);
        }
        const D3D12_RANGE emptyWriteRange{0, 0};
        trailControlPointReadback_->Unmap(0, &emptyWriteRange);
    }

    const size_t segmentBytes =
        sizeof(TrailMeshStreamSegmentSample) * trailTelemetry_.sampledSegmentCount;
    D3D12_RANGE segmentReadRange{0, segmentBytes};
    void* mappedSegments = nullptr;
    if (segmentBytes > 0 &&
        SUCCEEDED(trailSegmentReadback_->Map(0, &segmentReadRange, &mappedSegments))) {
        if (mappedSegments != nullptr) {
            std::memcpy(trailTelemetry_.segments, mappedSegments, segmentBytes);
        }
        const D3D12_RANGE emptyWriteRange{0, 0};
        trailSegmentReadback_->Unmap(0, &emptyWriteRange);
    }

    D3D12_RANGE drawArgsReadRange{0, sizeof(D3D12_DRAW_INDEXED_ARGUMENTS)};
    void* mappedDrawArgs = nullptr;
    if (SUCCEEDED(trailDrawArgsReadback_->Map(0, &drawArgsReadRange, &mappedDrawArgs))) {
        if (mappedDrawArgs != nullptr) {
            std::memcpy(
                &trailTelemetry_.drawArgs,
                mappedDrawArgs,
                sizeof(D3D12_DRAW_INDEXED_ARGUMENTS));
        }
        const D3D12_RANGE emptyWriteRange{0, 0};
        trailDrawArgsReadback_->Unmap(0, &emptyWriteRange);
    }

    const size_t vertexBytes =
        sizeof(TrailMeshStreamVertexSample) * trailTelemetry_.sampledVertexCount;
    D3D12_RANGE vertexReadRange{0, vertexBytes};
    void* mappedVertices = nullptr;
    if (vertexBytes > 0 &&
        SUCCEEDED(trailVertexReadback_->Map(0, &vertexReadRange, &mappedVertices))) {
        if (mappedVertices != nullptr) {
            std::memcpy(trailTelemetry_.vertices, mappedVertices, vertexBytes);
        }
        const D3D12_RANGE emptyWriteRange{0, 0};
        trailVertexReadback_->Unmap(0, &emptyWriteRange);
    }

    const size_t indexBytes = sizeof(uint32_t) * trailTelemetry_.sampledIndexCount;
    D3D12_RANGE indexReadRange{0, indexBytes};
    void* mappedIndices = nullptr;
    if (indexBytes > 0 &&
        SUCCEEDED(trailIndexReadback_->Map(0, &indexReadRange, &mappedIndices))) {
        if (mappedIndices != nullptr) {
            std::memcpy(trailTelemetry_.indices, mappedIndices, indexBytes);
        }
        const D3D12_RANGE emptyWriteRange{0, 0};
        trailIndexReadback_->Unmap(0, &emptyWriteRange);
    }

    trailTelemetry_.valid = true;
    trailTelemetryPending_ = false;
}

void AppGpuParticleSystem::CaptureParticlePoolTelemetry(ID3D12GraphicsCommandList* commandList) {
    particleSimulationTelemetry_.gpuPoolTelemetryCopiedThisFrame = false;
    particlePoolTelemetryPending_ = false;
    if (commandList == nullptr ||
        particleCounters_ == nullptr ||
        particleSpawnDispatchArgs_ == nullptr ||
        particleCountersReadback_ == nullptr ||
        particleSpawnDispatchArgsReadback_ == nullptr) {
        return;
    }

    std::vector<D3D12_RESOURCE_BARRIER> barriers;
    if (particleCountersState_ != D3D12_RESOURCE_STATE_COPY_SOURCE) {
        barriers.push_back(MakeTransition(
            particleCounters_.Get(),
            particleCountersState_,
            D3D12_RESOURCE_STATE_COPY_SOURCE));
        particleCountersState_ = D3D12_RESOURCE_STATE_COPY_SOURCE;
    }
    if (particleSpawnDispatchArgsState_ != D3D12_RESOURCE_STATE_COPY_SOURCE) {
        barriers.push_back(MakeTransition(
            particleSpawnDispatchArgs_.Get(),
            particleSpawnDispatchArgsState_,
            D3D12_RESOURCE_STATE_COPY_SOURCE));
        particleSpawnDispatchArgsState_ = D3D12_RESOURCE_STATE_COPY_SOURCE;
    }
    if (!barriers.empty()) {
        commandList->ResourceBarrier(static_cast<UINT>(barriers.size()), barriers.data());
    }

    commandList->CopyBufferRegion(
        particleCountersReadback_.Get(),
        0,
        particleCounters_.Get(),
        0,
        kParticlePoolCounterBytes);
    commandList->CopyBufferRegion(
        particleSpawnDispatchArgsReadback_.Get(),
        0,
        particleSpawnDispatchArgs_.Get(),
        0,
        sizeof(D3D12_DISPATCH_ARGUMENTS));

    particlePoolTelemetryPending_ = true;
    particleSimulationTelemetry_.gpuPoolTelemetryCopiedThisFrame = true;
}

void AppGpuParticleSystem::ResolveParticlePoolTelemetry() {
    if (!particlePoolTelemetryPending_ ||
        particleCountersReadback_ == nullptr ||
        particleSpawnDispatchArgsReadback_ == nullptr) {
        particleSimulationTelemetry_.gpuPoolTelemetryCopiedThisFrame = false;
        return;
    }

    uint32_t counters[kParticlePoolCounterBytes / sizeof(uint32_t)]{};
    D3D12_RANGE countersReadRange{0, kParticlePoolCounterBytes};
    void* mappedCounters = nullptr;
    if (SUCCEEDED(particleCountersReadback_->Map(0, &countersReadRange, &mappedCounters))) {
        if (mappedCounters != nullptr) {
            std::memcpy(counters, mappedCounters, sizeof(counters));
        }
        const D3D12_RANGE emptyWriteRange{0, 0};
        particleCountersReadback_->Unmap(0, &emptyWriteRange);
    }

    D3D12_DISPATCH_ARGUMENTS dispatchArgs{};
    D3D12_RANGE dispatchReadRange{0, sizeof(D3D12_DISPATCH_ARGUMENTS)};
    void* mappedDispatchArgs = nullptr;
    if (SUCCEEDED(particleSpawnDispatchArgsReadback_->Map(0, &dispatchReadRange, &mappedDispatchArgs))) {
        if (mappedDispatchArgs != nullptr) {
            std::memcpy(&dispatchArgs, mappedDispatchArgs, sizeof(dispatchArgs));
        }
        const D3D12_RANGE emptyWriteRange{0, 0};
        particleSpawnDispatchArgsReadback_->Unmap(0, &emptyWriteRange);
    }

    particleSimulationTelemetry_.deadListAvailableBeforeSpawn =
        counters[GE3_PARTICLE_COUNTER_DEAD_OFFSET / sizeof(uint32_t)];
    particleSimulationTelemetry_.spawnThreadCount =
        counters[GE3_PARTICLE_COUNTER_SPAWN_THREADS_OFFSET / sizeof(uint32_t)];
    particleSimulationTelemetry_.totalSpawnRequest =
        counters[GE3_PARTICLE_COUNTER_SPAWN_REQUESTS_OFFSET / sizeof(uint32_t)];
    particleSimulationTelemetry_.deadListShortageCount =
        counters[GE3_PARTICLE_COUNTER_DEAD_SHORTAGE_OFFSET / sizeof(uint32_t)];
    particleSimulationTelemetry_.indirectDispatchGroups = dispatchArgs.ThreadGroupCountX;
    particleSimulationTelemetry_.gpuPoolTelemetryValid = true;
    particlePoolTelemetryPending_ = false;
}


void AppGpuParticleSystem::CaptureParticleDedicatedReadbackTelemetry(ID3D12GraphicsCommandList* commandList) {
    particleDedicatedReadbackTelemetry_.copiedThisFrame = false;
    particleDedicatedReadbackPending_ = false;
    if (commandList == nullptr ||
        dedicatedParticleOutput_ == nullptr ||
        dedicatedParticleState_ == nullptr ||
        dedicatedIndirectArgs_ == nullptr ||
        particleDedicatedRenderReadback_ == nullptr ||
        particleDedicatedStateReadback_ == nullptr ||
        particleDedicatedIndirectArgsReadback_ == nullptr ||
        dedicatedParticleOutputBytes_ == 0 ||
        dedicatedParticleStateBytes_ == 0 ||
        dedicatedIndirectArgsBytes_ < sizeof(D3D12_DRAW_INDEXED_ARGUMENTS)) {
        return;
    }

    std::vector<D3D12_RESOURCE_BARRIER> barriers;
    if (dedicatedParticleOutputState_ != D3D12_RESOURCE_STATE_COPY_SOURCE) {
        barriers.push_back(MakeTransition(
            dedicatedParticleOutput_.Get(),
            dedicatedParticleOutputState_,
            D3D12_RESOURCE_STATE_COPY_SOURCE));
        dedicatedParticleOutputState_ = D3D12_RESOURCE_STATE_COPY_SOURCE;
    }
    if (dedicatedParticleStateState_ != D3D12_RESOURCE_STATE_COPY_SOURCE) {
        barriers.push_back(MakeTransition(
            dedicatedParticleState_.Get(),
            dedicatedParticleStateState_,
            D3D12_RESOURCE_STATE_COPY_SOURCE));
        dedicatedParticleStateState_ = D3D12_RESOURCE_STATE_COPY_SOURCE;
    }
    if (dedicatedIndirectArgsState_ != D3D12_RESOURCE_STATE_COPY_SOURCE) {
        barriers.push_back(MakeTransition(
            dedicatedIndirectArgs_.Get(),
            dedicatedIndirectArgsState_,
            D3D12_RESOURCE_STATE_COPY_SOURCE));
        dedicatedIndirectArgsState_ = D3D12_RESOURCE_STATE_COPY_SOURCE;
    }
    if (!barriers.empty()) {
        commandList->ResourceBarrier(static_cast<UINT>(barriers.size()), barriers.data());
    }

    const size_t renderBytes = (std::min)(
        dedicatedParticleOutputBytes_,
        sizeof(ParticleRenderSample) * kParticleDedicatedTelemetrySampleCount);
    const size_t stateBytes = (std::min)(
        dedicatedParticleStateBytes_,
        sizeof(ParticleStateSample) * kParticleDedicatedTelemetrySampleCount);
    commandList->CopyBufferRegion(
        particleDedicatedRenderReadback_.Get(),
        0,
        dedicatedParticleOutput_.Get(),
        0,
        renderBytes);
    commandList->CopyBufferRegion(
        particleDedicatedStateReadback_.Get(),
        0,
        dedicatedParticleState_.Get(),
        0,
        stateBytes);
    commandList->CopyBufferRegion(
        particleDedicatedIndirectArgsReadback_.Get(),
        0,
        dedicatedIndirectArgs_.Get(),
        0,
        sizeof(D3D12_DRAW_INDEXED_ARGUMENTS));
    TransitionIfNeeded(
        commandList,
        dedicatedIndirectArgs_.Get(),
        dedicatedIndirectArgsState_,
        D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT);

    particleDedicatedReadbackTelemetry_.sampledRenderCount =
        static_cast<uint32_t>(renderBytes / sizeof(ParticleRenderSample));
    particleDedicatedReadbackTelemetry_.sampledStateCount =
        static_cast<uint32_t>(stateBytes / sizeof(ParticleStateSample));
    particleDedicatedReadbackTelemetry_.drawArgsValid = false;
    particleDedicatedReadbackPending_ = true;
    particleDedicatedReadbackTelemetry_.copiedThisFrame = true;
}

void AppGpuParticleSystem::ResolveParticleDedicatedReadbackTelemetry() {
    if (!particleDedicatedReadbackPending_ ||
        particleDedicatedRenderReadback_ == nullptr ||
        particleDedicatedStateReadback_ == nullptr ||
        particleDedicatedIndirectArgsReadback_ == nullptr) {
        particleDedicatedReadbackTelemetry_.copiedThisFrame = false;
        return;
    }

    const size_t renderBytes =
        sizeof(ParticleRenderSample) * particleDedicatedReadbackTelemetry_.sampledRenderCount;
    D3D12_RANGE renderReadRange{0, renderBytes};
    void* mappedRender = nullptr;
    if (renderBytes > 0 &&
        SUCCEEDED(particleDedicatedRenderReadback_->Map(0, &renderReadRange, &mappedRender))) {
        if (mappedRender != nullptr) {
            std::memcpy(particleDedicatedReadbackTelemetry_.renderSamples, mappedRender, renderBytes);
        }
        const D3D12_RANGE emptyWriteRange{0, 0};
        particleDedicatedRenderReadback_->Unmap(0, &emptyWriteRange);
    }

    const size_t stateBytes =
        sizeof(ParticleStateSample) * particleDedicatedReadbackTelemetry_.sampledStateCount;
    D3D12_RANGE stateReadRange{0, stateBytes};
    void* mappedState = nullptr;
    if (stateBytes > 0 &&
        SUCCEEDED(particleDedicatedStateReadback_->Map(0, &stateReadRange, &mappedState))) {
        if (mappedState != nullptr) {
            std::memcpy(particleDedicatedReadbackTelemetry_.stateSamples, mappedState, stateBytes);
        }
        const D3D12_RANGE emptyWriteRange{0, 0};
        particleDedicatedStateReadback_->Unmap(0, &emptyWriteRange);
    }

    D3D12_RANGE drawArgsReadRange{0, sizeof(D3D12_DRAW_INDEXED_ARGUMENTS)};
    void* mappedDrawArgs = nullptr;
    if (SUCCEEDED(particleDedicatedIndirectArgsReadback_->Map(0, &drawArgsReadRange, &mappedDrawArgs))) {
        if (mappedDrawArgs != nullptr) {
            std::memcpy(
                &particleDedicatedReadbackTelemetry_.drawArgs,
                mappedDrawArgs,
                sizeof(D3D12_DRAW_INDEXED_ARGUMENTS));
            particleDedicatedReadbackTelemetry_.drawArgsValid = true;
        }
        const D3D12_RANGE emptyWriteRange{0, 0};
        particleDedicatedIndirectArgsReadback_->Unmap(0, &emptyWriteRange);
    }

    particleDedicatedReadbackTelemetry_.valid = true;
    particleDedicatedReadbackPending_ = false;
}

void AppGpuParticleSystem::CaptureDistortionDedicatedReadbackTelemetry(ID3D12GraphicsCommandList* commandList) {
    distortionDedicatedReadbackTelemetry_.copiedThisFrame = false;
    distortionDedicatedReadbackPending_ = false;
    if (commandList == nullptr ||
        dedicatedDistortionOutput_ == nullptr ||
        dedicatedDistortionIndirectArgs_ == nullptr ||
        distortionDedicatedRenderReadback_ == nullptr ||
        distortionDedicatedIndirectArgsReadback_ == nullptr ||
        dedicatedDistortionOutputBytes_ == 0 ||
        dedicatedDistortionIndirectArgsBytes_ < sizeof(D3D12_DRAW_INDEXED_ARGUMENTS)) {
        return;
    }

    std::vector<D3D12_RESOURCE_BARRIER> barriers;
    if (dedicatedDistortionOutputState_ != D3D12_RESOURCE_STATE_COPY_SOURCE) {
        barriers.push_back(MakeTransition(
            dedicatedDistortionOutput_.Get(),
            dedicatedDistortionOutputState_,
            D3D12_RESOURCE_STATE_COPY_SOURCE));
        dedicatedDistortionOutputState_ = D3D12_RESOURCE_STATE_COPY_SOURCE;
    }
    if (dedicatedDistortionIndirectArgsState_ != D3D12_RESOURCE_STATE_COPY_SOURCE) {
        barriers.push_back(MakeTransition(
            dedicatedDistortionIndirectArgs_.Get(),
            dedicatedDistortionIndirectArgsState_,
            D3D12_RESOURCE_STATE_COPY_SOURCE));
        dedicatedDistortionIndirectArgsState_ = D3D12_RESOURCE_STATE_COPY_SOURCE;
    }
    if (!barriers.empty()) {
        commandList->ResourceBarrier(static_cast<UINT>(barriers.size()), barriers.data());
    }

    const size_t renderBytes = (std::min)(
        dedicatedDistortionOutputBytes_,
        sizeof(ParticleRenderSample) * kParticleDedicatedTelemetrySampleCount);
    commandList->CopyBufferRegion(
        distortionDedicatedRenderReadback_.Get(),
        0,
        dedicatedDistortionOutput_.Get(),
        0,
        renderBytes);
    commandList->CopyBufferRegion(
        distortionDedicatedIndirectArgsReadback_.Get(),
        0,
        dedicatedDistortionIndirectArgs_.Get(),
        0,
        sizeof(D3D12_DRAW_INDEXED_ARGUMENTS));
    TransitionIfNeeded(
        commandList,
        dedicatedDistortionIndirectArgs_.Get(),
        dedicatedDistortionIndirectArgsState_,
        D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT);

    distortionDedicatedReadbackTelemetry_.sampledRenderCount =
        static_cast<uint32_t>(renderBytes / sizeof(ParticleRenderSample));
    distortionDedicatedReadbackTelemetry_.drawArgsValid = false;
    distortionDedicatedReadbackPending_ = true;
    distortionDedicatedReadbackTelemetry_.copiedThisFrame = true;
}

void AppGpuParticleSystem::ResolveDistortionDedicatedReadbackTelemetry() {
    if (!distortionDedicatedReadbackPending_ ||
        distortionDedicatedRenderReadback_ == nullptr ||
        distortionDedicatedIndirectArgsReadback_ == nullptr) {
        distortionDedicatedReadbackTelemetry_.copiedThisFrame = false;
        return;
    }

    const size_t renderBytes =
        sizeof(ParticleRenderSample) * distortionDedicatedReadbackTelemetry_.sampledRenderCount;
    D3D12_RANGE renderReadRange{0, renderBytes};
    void* mappedRender = nullptr;
    if (renderBytes > 0 &&
        SUCCEEDED(distortionDedicatedRenderReadback_->Map(0, &renderReadRange, &mappedRender))) {
        if (mappedRender != nullptr) {
            std::memcpy(distortionDedicatedReadbackTelemetry_.renderSamples, mappedRender, renderBytes);
        }
        const D3D12_RANGE emptyWriteRange{0, 0};
        distortionDedicatedRenderReadback_->Unmap(0, &emptyWriteRange);
    }

    D3D12_RANGE drawArgsReadRange{0, sizeof(D3D12_DRAW_INDEXED_ARGUMENTS)};
    void* mappedDrawArgs = nullptr;
    if (SUCCEEDED(distortionDedicatedIndirectArgsReadback_->Map(0, &drawArgsReadRange, &mappedDrawArgs))) {
        if (mappedDrawArgs != nullptr) {
            std::memcpy(
                &distortionDedicatedReadbackTelemetry_.drawArgs,
                mappedDrawArgs,
                sizeof(D3D12_DRAW_INDEXED_ARGUMENTS));
            distortionDedicatedReadbackTelemetry_.drawArgsValid = true;
        }
        const D3D12_RANGE emptyWriteRange{0, 0};
        distortionDedicatedIndirectArgsReadback_->Unmap(0, &emptyWriteRange);
    }

    distortionDedicatedReadbackTelemetry_.valid = true;
    distortionDedicatedReadbackPending_ = false;
}

void AppGpuParticleSystem::CaptureBeamDedicatedReadbackTelemetry(ID3D12GraphicsCommandList* commandList) {
    beamDedicatedReadbackTelemetry_.copiedThisFrame = false;
    beamDedicatedReadbackPending_ = false;
    if (commandList == nullptr ||
        dedicatedBeamOutput_ == nullptr ||
        dedicatedBeamIndirectArgs_ == nullptr ||
        beamDedicatedRenderReadback_ == nullptr ||
        beamDedicatedIndirectArgsReadback_ == nullptr ||
        dedicatedBeamOutputBytes_ == 0 ||
        dedicatedBeamIndirectArgsBytes_ < sizeof(D3D12_DRAW_INDEXED_ARGUMENTS)) {
        return;
    }

    std::vector<D3D12_RESOURCE_BARRIER> barriers;
    if (dedicatedBeamOutputState_ != D3D12_RESOURCE_STATE_COPY_SOURCE) {
        barriers.push_back(MakeTransition(
            dedicatedBeamOutput_.Get(),
            dedicatedBeamOutputState_,
            D3D12_RESOURCE_STATE_COPY_SOURCE));
        dedicatedBeamOutputState_ = D3D12_RESOURCE_STATE_COPY_SOURCE;
    }
    if (dedicatedBeamIndirectArgsState_ != D3D12_RESOURCE_STATE_COPY_SOURCE) {
        barriers.push_back(MakeTransition(
            dedicatedBeamIndirectArgs_.Get(),
            dedicatedBeamIndirectArgsState_,
            D3D12_RESOURCE_STATE_COPY_SOURCE));
        dedicatedBeamIndirectArgsState_ = D3D12_RESOURCE_STATE_COPY_SOURCE;
    }
    if (!barriers.empty()) {
        commandList->ResourceBarrier(static_cast<UINT>(barriers.size()), barriers.data());
    }

    const size_t renderBytes = (std::min)(
        dedicatedBeamOutputBytes_,
        sizeof(ParticleRenderSample) * kParticleDedicatedTelemetrySampleCount);
    commandList->CopyBufferRegion(
        beamDedicatedRenderReadback_.Get(),
        0,
        dedicatedBeamOutput_.Get(),
        0,
        renderBytes);
    commandList->CopyBufferRegion(
        beamDedicatedIndirectArgsReadback_.Get(),
        0,
        dedicatedBeamIndirectArgs_.Get(),
        0,
        sizeof(D3D12_DRAW_INDEXED_ARGUMENTS));
    TransitionIfNeeded(
        commandList,
        dedicatedBeamIndirectArgs_.Get(),
        dedicatedBeamIndirectArgsState_,
        D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT);

    beamDedicatedReadbackTelemetry_.sampledRenderCount =
        static_cast<uint32_t>(renderBytes / sizeof(ParticleRenderSample));
    beamDedicatedReadbackTelemetry_.drawArgsValid = false;
    beamDedicatedReadbackPending_ = true;
    beamDedicatedReadbackTelemetry_.copiedThisFrame = true;
}

void AppGpuParticleSystem::ResolveBeamDedicatedReadbackTelemetry() {
    if (!beamDedicatedReadbackPending_ ||
        beamDedicatedRenderReadback_ == nullptr ||
        beamDedicatedIndirectArgsReadback_ == nullptr) {
        beamDedicatedReadbackTelemetry_.copiedThisFrame = false;
        return;
    }

    const size_t renderBytes =
        sizeof(ParticleRenderSample) * beamDedicatedReadbackTelemetry_.sampledRenderCount;
    D3D12_RANGE renderReadRange{0, renderBytes};
    void* mappedRender = nullptr;
    if (renderBytes > 0 &&
        SUCCEEDED(beamDedicatedRenderReadback_->Map(0, &renderReadRange, &mappedRender))) {
        if (mappedRender != nullptr) {
            std::memcpy(beamDedicatedReadbackTelemetry_.renderSamples, mappedRender, renderBytes);
        }
        const D3D12_RANGE emptyWriteRange{0, 0};
        beamDedicatedRenderReadback_->Unmap(0, &emptyWriteRange);
    }

    D3D12_RANGE drawArgsReadRange{0, sizeof(D3D12_DRAW_INDEXED_ARGUMENTS)};
    void* mappedDrawArgs = nullptr;
    if (SUCCEEDED(beamDedicatedIndirectArgsReadback_->Map(0, &drawArgsReadRange, &mappedDrawArgs))) {
        if (mappedDrawArgs != nullptr) {
            std::memcpy(
                &beamDedicatedReadbackTelemetry_.drawArgs,
                mappedDrawArgs,
                sizeof(D3D12_DRAW_INDEXED_ARGUMENTS));
            beamDedicatedReadbackTelemetry_.drawArgsValid = true;
        }
        const D3D12_RANGE emptyWriteRange{0, 0};
        beamDedicatedIndirectArgsReadback_->Unmap(0, &emptyWriteRange);
    }

    beamDedicatedReadbackTelemetry_.valid = true;
    beamDedicatedReadbackPending_ = false;
}

void AppGpuParticleSystem::SetResourceState(std::string_view name, D3D12_RESOURCE_STATES state) {
    if (name == "ParticleRenderBuffer") {
        particleOutputState_ = state;
    } else if (name == "ParticleDedicatedRenderBuffer") {
        dedicatedParticleOutputState_ = state;
    } else if (name == "DistortionDedicatedRenderBuffer") {
        dedicatedDistortionOutputState_ = state;
    } else if (name == "BeamDedicatedRenderBuffer") {
        dedicatedBeamOutputState_ = state;
    } else if (name == "TrailControlPointBuffer") {
        trailControlPointState_ = state;
    } else if (name == "TrailSegmentBuffer") {
        trailSegmentState_ = state;
    } else if (name == "TrailVertexBuffer") {
        trailVertexState_ = state;
    } else if (name == "TrailIndexBuffer") {
        trailIndexState_ = state;
    } else if (name == "TrailDrawArgs") {
        trailDrawArgsState_ = state;
    } else if (name == "ParticleState") {
        particleStateState_ = state;
    } else if (name == "ParticleAliveList") {
        particleAliveListState_ = state;
    } else if (name == "ParticleDeadList") {
        particleDeadListState_ = state;
    } else if (name == "ParticleCounters") {
        particleCountersState_ = state;
    } else if (name == "ParticleEmitterStates") {
        particleEmitterStatesState_ = state;
    } else if (name == "ParticleEmitterSpawnRequests") {
        particleEmitterSpawnRequestsState_ = state;
    } else if (name == "ParticleEmitterSpawnOffsets") {
        particleEmitterSpawnOffsetsState_ = state;
    } else if (name == "ParticleSpawnDispatchArgs") {
        particleSpawnDispatchArgsState_ = state;
    } else if (name == "ParticleDedicatedState") {
        dedicatedParticleStateState_ = state;
    } else if (name == "DistortionDedicatedState") {
        dedicatedDistortionStateState_ = state;
    } else if (name == "BeamDedicatedState") {
        dedicatedBeamStateState_ = state;
    } else if (name == "ParticleIndirectArgs") {
        indirectArgsState_ = state;
    } else if (name == "ParticleDedicatedIndirectArgs") {
        dedicatedIndirectArgsState_ = state;
    } else if (name == "DistortionDedicatedIndirectArgs") {
        dedicatedDistortionIndirectArgsState_ = state;
    } else if (name == "BeamDedicatedIndirectArgs") {
        dedicatedBeamIndirectArgsState_ = state;
    }
}
