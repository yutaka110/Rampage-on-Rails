#pragma once

#include <cstdint>
#include <span>
#include <deque>
#include <unordered_set>

#include "RailAimState.h"

class CourseSpawnRuntime;
struct CourseEnemyActor;
struct CourseAsset;
struct CourseObstacleActor;

enum class WeaponDamageType : uint8_t {
    kKinetic,
    kEnergy,
    kExplosive,
    kIce,
};

enum class DamageRejectReason : uint8_t {
    kNone,
    kInvalidRequest,
    kDuplicateShot,
    kUnsupportedHitKind,
    kTargetNotFound,
    kTargetAlreadyDestroyed,
    kTargetNotDamageable,
    kIndestructible,
};

// Immutable description of a single confirmed weapon contact. Consumers must
// use shotId for idempotency and targetActorId for actor resolution; spatial
// fallback targeting is intentionally forbidden.
struct WeaponHitRequest {
    uint64_t shotId = 0;
    uint32_t attackerActorId = 0; // 0 is the local player/system attacker.
    uint32_t targetActorId = 0;
    uint32_t sourceIndex = UINT32_MAX;
    RailAimHitKind hitKind = RailAimHitKind::kNone;
    WeaponDamageType damageType = WeaponDamageType::kKinetic;
    ge3::Vector3 rayOrigin{};
    ge3::Vector3 rayDirection{0.0f, 0.0f, 1.0f};
    ge3::Vector3 hitPoint{};
    ge3::Vector3 hitNormal{};
    float hitDistance = 0.0f;
    float baseDamage = 0.0f;
    // Presentation source only; damage acceptance remains actor/shot-ID based.
    bool lockOnContact = false;
    // Earned firing-time counter authorization; never inferred from damage.
    uint32_t counterTargetActorId = 0;
};

struct DamageResult {
    uint64_t shotId = 0;
    uint32_t targetActorId = 0;
    RailAimHitKind hitKind = RailAimHitKind::kNone;
    WeaponDamageType damageType = WeaponDamageType::kKinetic;
    DamageRejectReason rejectReason = DamageRejectReason::kNone;
    float requestedDamage = 0.0f;
    float appliedDamage = 0.0f;
    float hitPointsBefore = 0.0f;
    float remainingHitPoints = 0.0f;
    bool requestAccepted = false;
    bool targetResolved = false;
    bool damageApplied = false;
    bool blocked = false;
    bool weakPointHit = false;
    bool destroyed = false;
    bool duplicate = false;
    bool armorReduced = false;
    bool shieldHit = false;
    bool shieldBroken = false;
    bool rearPanelBroken = false;
    bool preserveEnemyAttack = false;
    float shieldDamage = 0.0f;
    float remainingShield = 0.0f;
    ge3::Vector3 surfacePosition{},surfaceNormal{};
};

// Actor-ID based damage reception boundary for runtime Course actors and
// indestructible world surfaces. Keeps a bounded shot-id history so retries do
// not apply damage twice.
class CourseActorDamageReceiver {
public:
    void Reset();
    DamageResult Apply(
        CourseSpawnRuntime& runtime,
        const CourseAsset* course,
        const WeaponHitRequest& request);

    uint64_t ProcessedRequestCount() const { return processedRequestCount_; }
    uint64_t DuplicateRequestCount() const { return duplicateRequestCount_; }

private:
    // Only the owning Runtime supplies mutable storage to these algorithms.
    friend class CourseSpawnRuntime;
    DamageResult ApplyActors(std::span<CourseEnemyActor> actors, std::span<CourseObstacleActor> obstacles,
        CourseSpawnRuntime& runtime,
        const CourseAsset* course,
        const WeaponHitRequest& request);

    bool RememberShot(uint64_t shotId);

    static constexpr size_t kShotHistoryCapacity = 4096;
    std::deque<uint64_t> processedShotOrder_;
    std::unordered_set<uint64_t> processedShotIds_;
    uint64_t processedRequestCount_ = 0;
    uint64_t duplicateRequestCount_ = 0;
};

const char* ToDamageRejectReasonString(DamageRejectReason reason);
