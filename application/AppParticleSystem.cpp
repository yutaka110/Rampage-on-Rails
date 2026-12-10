#include "AppParticleSystem.h"

#include <cassert>

#include "utils/dx12/BufferHelper.h"

namespace {
constexpr bool kEnableBackgroundParticles = false;
}

AppParticleSystem::AppParticleSystem()
    : randomEngine_(seedGenerator_()) {}

Microsoft::WRL::ComPtr<ID3D12Resource> AppParticleSystem::CreateInstancingResource(
    ID3D12Device* device) const {
    return ge3::graphics::CreateBufferResource(device, sizeof(ParticleForGPU) * maxInstances_);
}

void AppParticleSystem::InitializeInstancingBuffer(
    ID3D12Resource* instancingResource,
    uint32_t maxInstances) {
    maxInstances_ = maxInstances;
    particles_.reserve(maxInstances_);

    ParticleForGPU* instancingData = nullptr;
    HRESULT hr = instancingResource->Map(
        0,
        nullptr,
        reinterpret_cast<void**>(&instancingData));
    assert(SUCCEEDED(hr));

    instancingData_ = instancingData;
    instancingSrvGpuHandle_ = {};

    if (instancingData_ == nullptr) {
        return;
    }

    for (uint32_t i = 0; i < maxInstances_; ++i) {
        instancingData_[i].world = ge3::MakeIdentity4x4();
        instancingData_[i].wvp = ge3::MakeIdentity4x4();
        instancingData_[i].uvRect = {0.0f, 0.0f, 1.0f, 1.0f};
        instancingData_[i].textureIndex = 1;
    }
}

void AppParticleSystem::CreateInstancingSrv(
    ID3D12Device* device,
    ID3D12Resource* instancingResource,
    D3D12_CPU_DESCRIPTOR_HANDLE cpuHandle,
    D3D12_GPU_DESCRIPTOR_HANDLE gpuHandle) {
    D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};
    srvDesc.Format = DXGI_FORMAT_UNKNOWN;
    srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srvDesc.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
    srvDesc.Buffer.FirstElement = 0;
    srvDesc.Buffer.Flags = D3D12_BUFFER_SRV_FLAG_NONE;
    srvDesc.Buffer.NumElements = maxInstances_;
    srvDesc.Buffer.StructureByteStride = sizeof(ParticleForGPU);

    device->CreateShaderResourceView(instancingResource, &srvDesc, cpuHandle);
    instancingSrvGpuHandle_ = gpuHandle;
}

D3D12_GPU_DESCRIPTOR_HANDLE AppParticleSystem::InstancingSrvGpuHandle() const {
    return instancingSrvGpuHandle_;
}

uint32_t AppParticleSystem::MaxInstances() const {
    return maxInstances_;
}

void AppParticleSystem::SetAccelerationField(const AccelerationField& accelerationField) {
    accelerationField_ = accelerationField;
}

void AppParticleSystem::AddParticle(const ge3::Vector3& baseTranslate) {
    if (!kEnableBackgroundParticles) {
        return;
    }
    particles_.push_back(MakeNewParticle(baseTranslate));
}

void AppParticleSystem::Emit(const Emitter& emitter) {
    if (!kEnableBackgroundParticles) {
        return;
    }
    for (uint32_t i = 0; i < emitter.count; ++i) {
        Particle particle = MakeNewParticle();
        particle.transform.translate = emitter.transform.translate;
        particles_.push_back(particle);
    }
}

Particle AppParticleSystem::MakeNewParticle() {
    std::uniform_real_distribution<float> distPos(-1.0f, 1.0f);
    std::uniform_real_distribution<float> distVel(-0.16f, 0.16f);
    std::uniform_real_distribution<float> distPalette(0.0f, 1.0f);
    std::uniform_real_distribution<float> distScale(0.1f, 0.28f);
    std::uniform_real_distribution<float> distTime(6.5f, 10.0f);

    Particle particle{};
    const float scale = distScale(randomEngine_);
    const float palette = distPalette(randomEngine_);
    const ge3::Vector4 coolColor = palette < 0.34f
        ? ge3::Vector4{0.02f, 0.62f, 0.74f, 0.1f}
        : (palette < 0.68f
            ? ge3::Vector4{0.02f, 0.22f, 0.62f, 0.08f}
            : ge3::Vector4{0.02f, 0.48f, 0.22f, 0.08f});

    particle.transform.scale = {scale, scale, 1.0f};
    particle.transform.rotate = {0.0f, 0.0f, 0.0f};
    particle.transform.translate = {
        distPos(randomEngine_),
        distPos(randomEngine_),
        2.0f + distPos(randomEngine_),
    };
    particle.velocity = {
        distVel(randomEngine_),
        distVel(randomEngine_),
        distVel(randomEngine_),
    };
    particle.color = coolColor;
    particle.lifeTime = distTime(randomEngine_);
    particle.currentTime = 0.0f;
    return particle;
}

Particle AppParticleSystem::MakeNewParticle(const ge3::Vector3& baseTranslate) {
    Particle particle = MakeNewParticle();
    std::uniform_real_distribution<float> dist(-1.0f, 1.0f);
    std::uniform_real_distribution<float> distScale(0.08f, 0.22f);

    float scale = distScale(randomEngine_);
    particle.transform.scale = {scale, scale, 1.0f};
    particle.transform.rotate = {0.0f, 0.0f, 0.0f};
    particle.transform.translate = {
        baseTranslate.x + dist(randomEngine_),
        baseTranslate.y + dist(randomEngine_),
        baseTranslate.z + dist(randomEngine_),
    };
    return particle;
}

uint32_t AppParticleSystem::UpdateInstances(
    const ge3::Matrix4x4& viewProj,
    float deltaTime) {
    if (!kEnableBackgroundParticles) {
        particles_.clear();
        return 0;
    }
    if (instancingData_ == nullptr) {
        return 0;
    }

    uint32_t numInstances = 0;

    for (auto it = particles_.begin(); it != particles_.end();) {
        if (it->currentTime >= it->lifeTime) {
            it = particles_.erase(it);
            continue;
        }

        if (IsCollision(accelerationField_.area, it->transform.translate)) {
            it->velocity.x += accelerationField_.acceleration.x * deltaTime;
            it->velocity.y += accelerationField_.acceleration.y * deltaTime;
            it->velocity.z += accelerationField_.acceleration.z * deltaTime;
        }

        it->transform.translate.x += it->velocity.x * deltaTime;
        it->transform.translate.y += it->velocity.y * deltaTime;
        it->currentTime += deltaTime;

        if (numInstances >= maxInstances_) {
            ++it;
            continue;
        }

        ge3::Matrix4x4 world = ge3::MakeAffineMatrix(
            it->transform.scale,
            it->transform.rotate,
            it->transform.translate);
        instancingData_[numInstances].world = world;
        instancingData_[numInstances].wvp = ge3::Multiply(world, viewProj);

        const float normalizedAge = it->currentTime / it->lifeTime;
        const float alpha = 1.0f - (normalizedAge * normalizedAge);
        ge3::Vector4 color = it->color;
        const float visibility = color.w * alpha;
        color.x *= visibility;
        color.y *= visibility;
        color.z *= visibility;
        color.w = visibility;
        instancingData_[numInstances].color = color;
        instancingData_[numInstances].uvRect = {0.0f, 0.0f, 1.0f, 1.0f};
        instancingData_[numInstances].textureIndex = 1;

        ++numInstances;
        ++it;
    }

    return numInstances;
}
