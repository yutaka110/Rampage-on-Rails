#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>
namespace ge3::debug { class DebugDrawSystem; }

#include "PlayerDamageSystem.h"
#include "RailVehicleMovementSystem.h"

struct RailVehicleCollisionFeedbackSettings final {
    bool enabled = true;
    bool audioEnabled = true;
    bool vfxEnabled = true;
    float bodyKickDistance = 0.10f;
    float maximumBankDegrees = 3.5f;
    float maximumPitchDegrees = 2.5f;
    float maximumYawDegrees = 0.6f;
    float responseDurationSeconds = 0.44f;
    float oscillationFrequencyHz = 2.27f;
    float cameraShake = 0.42f;
    float sparkRadius = 0.55f;
    float sparkLifetimeSeconds = 0.38f;
    float sparkSpread = 0.75f;
    uint32_t sparkBurstCount = 4;
    float impactVolume = 0.86f;
    float slowdownSpeedMultiplier = 0.55f;
    float slowdownDurationSeconds = 0.42f;

    bool Validate(std::string* errorMessage = nullptr) const;
};

enum class RailVehicleImpactKind : uint8_t {
    kContact,
    kProjectile,
    kGatling,
    kHeavy,
    kVeilLightning,
    kVeilBeam,
    kWing,
};

struct RailVehicleCollisionAudioCue final {
    uint64_t resultSequence = 0;
    float volume = 0.0f;
    float pitch = 1.0f;
    float pan = 0.0f;
    bool lethal = false;
    RailVehicleImpactKind kind = RailVehicleImpactKind::kContact;
};

struct RailVehicleCollisionVfxCommand final {
    uint64_t resultSequence = 0;
    std::string effectId = "hit_ring";
    ge3::Vector3 worldPosition{};
    ge3::Vector3 impactNormalWorld{0.0f, 1.0f, 0.0f};
    ge3::Vector4 color{1.0f, 0.58f, 0.12f, 1.0f};
    float radius = 0.55f;
    float lifetime = 0.38f;
};

struct RailVehicleImpactSlowdownCommand final {
    uint64_t resultSequence = 0;
    float speedMultiplier = 1.0f;
    float durationSeconds = 0.0f;
    bool valid = false;
};

struct RailVehicleCollisionFeedbackInput final {
    std::span<const PlayerDamageResult> damageResults;
    const RailVehicleRuntimeState* vehicleState = nullptr;
    float deltaTime = 0.0f;
    bool gameplayActive = true;
    bool presentProtectedProjectileContacts = false;
    ge3::Vector3 listenerRight{1,0,0};
    ge3::Vector3 listenerForward{0,0,1};
    RailVehicleCollisionFeedbackSettings settings{};
    // Normal rounds follow the gameplay clock so a short recoil remains
    // visible even when presentation time advances through a frame hitch.
    float ordinaryProjectileDeltaTime = -1.0f;
};

struct RailVehicleImpactParticle final {
    ge3::Vector3 origin{}, velocity{}, position{}, previousPosition{};
    float age = 0, lifetime = 0.3f, size = 0.03f;
    bool metal = false;
};

struct RailVehicleCollisionFeedbackFrame final {
    static constexpr size_t kMaximumAudioCues = 8;
    static constexpr size_t kMaximumVfxCommands = 8;
    static constexpr float kMaximumWheelLiftDistance = 0.12f;

    std::array<RailVehicleCollisionAudioCue, kMaximumAudioCues> audioCues{};
    std::array<RailVehicleCollisionVfxCommand, kMaximumVfxCommands> vfxCommands{};
    size_t audioCueCount = 0;
    size_t vfxCommandCount = 0;
    RailVehicleImpactSlowdownCommand slowdown{};
    ge3::Vector3 bodyTranslationWorld{};
    ge3::Vector3 impactWorldPosition{};
    ge3::Vector3 impactOffsetLocal{};
    ge3::Vector3 impactNormalWorld{0.0f, 1.0f, 0.0f};
    float bodyBankDegrees = 0.0f;
    float bodyPitchDegrees = 0.0f;
    float bodyYawDegrees = 0.0f;
    float cameraShake = 0.0f;
    float cameraPitchImpulse = 0.0f;
    float cameraYawImpulse = 0.0f;
    ge3::Vector2 heavyCameraOffset{};
    float activeResponseRemainingSeconds = 0.0f;
    // Rear left, rear right, front left, front right. Positive is upward.
    std::array<float, 4> wheelLiftOffsets{};
    ge3::Vector3 impactDirectionLocal{};
    bool hasImpactDirection = false;
    ge3::Vector2 impactDirectionScreen{};
    std::vector<RailVehicleImpactParticle> particles;
    uint64_t lastConsumedResultSequence = 0;
    uint64_t revision = 0;
};

// Presents accepted damage and eligible projectile contacts during post-hit
// protection. Only accepted vehicle contacts can request a speed change.
class RailVehicleCollisionFeedbackBridge final {
public:
    void Reset();
    void Update(const RailVehicleCollisionFeedbackInput& input);
    void AppendImpactPrimitives(ge3::debug::DebugDrawSystem& draw) const;

    const RailVehicleCollisionFeedbackFrame& Frame() const noexcept {
        return frame_;
    }

private:
    RailVehicleCollisionFeedbackFrame frame_{};
    ge3::Vector3 responseNormalWorld_{0.0f, 1.0f, 0.0f};
    ge3::Vector3 responseNormalRailLocal_{0.0f, 1.0f, 0.0f};
    ge3::Vector3 responseWorldPosition_{};
    ge3::Vector3 responseOffsetLocal_{};
    float responseIntensity_ = 0.0f;
    uint64_t lastConsumedResultSequence_ = 0;
    uint64_t revision_ = 0;
    struct ImpactResponse {
        ge3::Vector3 directionLocal{};
        float elapsed = 0.0f;
        float duration = 0.44f;
        float intensity = 0.0f;
        RailVehicleImpactKind kind = RailVehicleImpactKind::kContact;
    };
    std::array<ImpactResponse, 8> responses_{};
    // Keep an entire 24-round burst and overlapping contacts across frames.
    std::array<uint64_t, 64> presentedRounds_{};
    size_t nextPresentedRound_ = 0;
    std::vector<RailVehicleImpactParticle> particles_;
};
