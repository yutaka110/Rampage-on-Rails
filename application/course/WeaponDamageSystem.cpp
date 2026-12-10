#include "RailSceneryImpact.h"
#include "RailCrystalCavern.h"
#include "RailSideRock.h"
#include "RailRearPursuitRules.h"
#include "WeaponDamageSystem.h"
#include "RailRouteHazards.h"

#include "CourseAsset.h"
#include "CourseSpawnRuntime.h"
#include "RailBatteryDamagePolicy.h"
#include "RailGroundBatteryAttack.h"

#include <algorithm>
#include <cmath>

namespace {
bool Finite(const ge3::Vector3& value) {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

float LengthSquared(const ge3::Vector3& value) {
    return value.x * value.x + value.y * value.y + value.z * value.z;
}

bool ValidRequest(const WeaponHitRequest& request) {
    if (request.shotId == 0 || request.hitKind == RailAimHitKind::kNone ||
        !Finite(request.rayOrigin) || !Finite(request.rayDirection) ||
        !Finite(request.hitPoint) || !Finite(request.hitNormal) ||
        !std::isfinite(request.hitDistance) || request.hitDistance < 0.0f ||
        !std::isfinite(request.baseDamage) || request.baseDamage < 0.0f) {
        return false;
    }
    const float directionLengthSquared = LengthSquared(request.rayDirection);
    if (!std::isfinite(directionLengthSquared) || directionLengthSquared <= 0.000001f) {
        return false;
    }
    const float normalLengthSquared = LengthSquared(request.hitNormal);
    if (!std::isfinite(normalLengthSquared) || normalLengthSquared <= 0.000001f) {
        return false;
    }
    const float inverseDirectionLength = 1.0f / std::sqrt(directionLengthSquared);
    const ge3::Vector3 expectedHitPoint{
        request.rayOrigin.x + request.rayDirection.x * inverseDirectionLength * request.hitDistance,
        request.rayOrigin.y + request.rayDirection.y * inverseDirectionLength * request.hitDistance,
        request.rayOrigin.z + request.rayDirection.z * inverseDirectionLength * request.hitDistance};
    const ge3::Vector3 hitPointError{
        expectedHitPoint.x - request.hitPoint.x,
        expectedHitPoint.y - request.hitPoint.y,
        expectedHitPoint.z - request.hitPoint.z};
    const float allowedError = (std::max)(0.05f, request.hitDistance * 0.002f);
    if (LengthSquared(hitPointError) > allowedError * allowedError) {
        return false;
    }
    if ((request.hitKind == RailAimHitKind::kEnemy ||
         request.hitKind == RailAimHitKind::kObstacle) &&
        request.targetActorId == 0) {
        return false;
    }
    return true;
}

void ApplyHitPoints(float& hitPoints, DamageResult& result) {
    result.hitPointsBefore = (std::max)(hitPoints, 0.0f);
    const float effectiveDamage = result.requestedDamage *
        (result.armorReduced ? RailBatteryDamage::kArmoredMultiplier : 1.0f);
    result.appliedDamage = (std::min)(effectiveDamage, result.hitPointsBefore);
    hitPoints = (std::max)(0.0f, result.hitPointsBefore - result.appliedDamage);
    result.remainingHitPoints = hitPoints;
    result.damageApplied = result.appliedDamage > 0.0f;
    result.destroyed = result.hitPointsBefore > 0.0f && hitPoints <= 0.0f;
}
} // namespace

void CourseActorDamageReceiver::Reset() {
    processedShotOrder_.clear();
    processedShotIds_.clear();
    processedRequestCount_ = 0;
    duplicateRequestCount_ = 0;
}

bool CourseActorDamageReceiver::RememberShot(uint64_t shotId) {
    if (processedShotIds_.contains(shotId)) {
        return false;
    }
    processedShotIds_.insert(shotId);
    processedShotOrder_.push_back(shotId);
    while (processedShotOrder_.size() > kShotHistoryCapacity) {
        processedShotIds_.erase(processedShotOrder_.front());
        processedShotOrder_.pop_front();
    }
    return true;
}

DamageResult CourseActorDamageReceiver::Apply(CourseSpawnRuntime& runtime,
    const CourseAsset* course,
    const WeaponHitRequest& request) {
    return runtime.ApplyWeaponHit(*this, course, request);
}

DamageResult CourseActorDamageReceiver::ApplyActors(std::span<CourseEnemyActor> actors, std::span<CourseObstacleActor> obstacles,
        CourseSpawnRuntime& runtime,
        const CourseAsset* course,
        const WeaponHitRequest& request) {
    DamageResult result{};
    result.shotId = request.shotId;
    result.targetActorId = request.targetActorId;
    result.hitKind = request.hitKind;
    result.damageType = request.damageType;
    result.requestedDamage = request.baseDamage;

    if (!ValidRequest(request)) {
        result.rejectReason = DamageRejectReason::kInvalidRequest;
        return result;
    }
    if (!RememberShot(request.shotId)) {
        ++duplicateRequestCount_;
        result.rejectReason = DamageRejectReason::kDuplicateShot;
        result.duplicate = true;
        return result;
    }

    ++processedRequestCount_;
    result.requestAccepted = true;
    switch (request.hitKind) {
    case RailAimHitKind::kEnemy:
        for (CourseEnemyActor& enemy : actors) {
            if (enemy.actorId != request.targetActorId) {
                continue;
            }
            result.targetResolved = true;
            const float currentHitPoints = enemy.combatState.initialized
                ? enemy.combatState.currentHitPoints
                : enemy.desc.hitPoints;
            if (currentHitPoints <= 0.0f) {
                result.rejectReason = DamageRejectReason::kTargetAlreadyDestroyed;
                result.remainingHitPoints = 0.0f;
                return result;
            }
            if (enemy.combatState.initialized &&
                !enemy.combatState.canReceiveDamage) {
                result.rejectReason = DamageRejectReason::kTargetNotDamageable;
                result.hitPointsBefore = currentHitPoints;
                result.remainingHitPoints = currentHitPoints;
                return result;
            }
            if (enemy.entranceExitState.initialized &&
                !enemy.entranceExitState.targetable) {
                result.rejectReason = DamageRejectReason::kTargetNotDamageable;
                result.hitPointsBefore = currentHitPoints;
                result.remainingHitPoints = currentHitPoints;
                return result;
            }
            if (IsRearPanelHit(request.sourceIndex)) {
                result.hitPointsBefore=result.remainingHitPoints=currentHitPoints;
                const size_t panel=request.sourceIndex-kRearPanelSourceBase;
                if (!request.lockOnContact || request.baseDamage<=0 ||
                    !enemy.rearArmor.Break(panel,IsFangWingPanel(enemy.desc.actorAssetId,panel))) {
                    result.rejectReason=DamageRejectReason::kTargetNotDamageable;
                    return result;
                }
                result.rearPanelBroken=result.damageApplied=true;
                result.appliedDamage=request.baseDamage;
                return result;
            }
            if (IsRearSubsystemHit(request.sourceIndex)) {
                float& hitPoints=enemy.veilSensorHitPoints;
                result.hitPointsBefore=currentHitPoints;
                result.remainingHitPoints=currentHitPoints;
                if (!enemy.veilSensorExposed || hitPoints<=0 ||
                    (!request.lockOnContact && request.damageType!=WeaponDamageType::kEnergy)) {
                    result.rejectReason=DamageRejectReason::kTargetNotDamageable;
                    return result;
                }
                result.appliedDamage=(std::min)(hitPoints,request.baseDamage);
                hitPoints-=result.appliedDamage;
                result.damageApplied=result.appliedDamage>0;
                result.weakPointHit=result.damageApplied;
                return result;
            }
            if(enemy.energyShield.lastShotId==request.shotId) {
                result.rejectReason=DamageRejectReason::kDuplicateShot;result.duplicate=true;
                return result;
            }
            if(enemy.energyShield.Active(enemy.desc.energyShield) && enemy.weaponMount.ready) {
                const auto contact=EnemyEnergyShield::Intersect(enemy.weaponMount.dronePose,
                    request.rayOrigin,request.rayDirection,request.hitDistance);
                if(contact.hit) {
                    result.hitPointsBefore=result.remainingHitPoints=currentHitPoints;
                    result.blocked=result.shieldHit=true;
                    result.surfacePosition=contact.position;result.surfaceNormal=contact.normal;
                    result.shieldDamage=request.lockOnContact?0.0f:(std::min)(enemy.energyShield.hitPoints,request.baseDamage);
                    enemy.energyShield.Contact(request.shotId,contact.uv,request.lockOnContact,result.shieldDamage);
                    result.remainingShield=enemy.energyShield.hitPoints;
                    result.shieldBroken=result.remainingShield<=0;
                    return result;
                }
            }
            const bool counter = request.counterTargetActorId==enemy.actorId &&
                RailBatteryDamage::IsCounterWeapon(enemy.desc.actorAssetId,request.lockOnContact) &&
                request.damageType==(request.lockOnContact?WeaponDamageType::kIce:WeaponDamageType::kEnergy);
            result.armorReduced = RailBatteryDamage::IsBattery(enemy.desc.actorAssetId) && !counter;
            if (enemy.combatState.initialized) {
                ApplyHitPoints(enemy.combatState.currentHitPoints, result);
                enemy.desc.hitPoints = enemy.combatState.currentHitPoints;
            } else {
                ApplyHitPoints(enemy.desc.hitPoints, result);
            }
            result.preserveEnemyAttack = result.damageApplied && !result.destroyed &&
                (RailGroundBattery::IsBattery(enemy.desc.actorAssetId) ||
                 (enemy.veilBeamCharging && request.lockOnContact) ||
                 (enemy.desc.actorAssetId == "rear_fang" &&
                  request.damageType == WeaponDamageType::kEnergy && !request.lockOnContact));
            return result;
        }
        result.rejectReason = DamageRejectReason::kTargetNotFound;
        return result;

    case RailAimHitKind::kObstacle:
        for (CourseObstacleActor& obstacle : obstacles) {
            if (obstacle.actorId != request.targetActorId) {
                continue;
            }
            result.targetResolved = true;
            result.hitPointsBefore = (std::max)(obstacle.desc.hitPoints, 0.0f);
            result.remainingHitPoints = result.hitPointsBefore;
            if (!obstacle.desc.breakable || (RailRouteHazards::IsBarricade(obstacle) && request.lockOnContact) ||
                (RailRouteHazards::IsSlab(obstacle) && (request.lockOnContact ||
                    !RailRouteHazards::SlabCanBeReleased(obstacle))) ||
                (obstacle.desc.payload=="bridge_escape_release" && !request.lockOnContact)) {
                result.blocked = true;
                result.rejectReason = DamageRejectReason::kIndestructible;
                return result;
            }
            if (obstacle.desc.hitPoints <= 0.0f) {
                result.rejectReason = DamageRejectReason::kTargetAlreadyDestroyed;
                return result;
            }
            ApplyHitPoints(obstacle.desc.hitPoints, result);
            if(RailSideRock::Is(obstacle))RailSideRock::Hit(obstacle,request.hitPoint,request.hitNormal);
            if(obstacle.desc.hitPoints<=0) {
                if(RailRouteHazards::IsBarricade(obstacle))RailRouteHazards::OpenBarricade(obstacle);
                if(RailRouteHazards::IsSlab(obstacle))RailRouteHazards::ReleaseSlab(obstacle,request.shotId);
            }
            return result;
        }
        result.rejectReason = DamageRejectReason::kTargetNotFound;
        return result;

    case RailAimHitKind::kTerrainPlacement:
        if (course == nullptr || request.sourceIndex >= course->terrainPlacements.size()) {
            result.rejectReason = DamageRejectReason::kTargetNotFound;
            return result;
        }
        if (!RailCrystalCavern::IsCrystalMesh(course->terrainPlacements[request.sourceIndex].meshId) &&
            !RailSceneryImpact::IsStone(course->terrainPlacements[request.sourceIndex].meshId) &&
            (course->terrainPlacements[request.sourceIndex].layer !=
                CourseTerrainLayer::kGameplayCollision ||
            course->terrainPlacements[request.sourceIndex].collisionMode ==
                CourseTerrainCollisionMode::kNone)) {
            result.rejectReason = DamageRejectReason::kTargetNotFound;
            return result;
        }
        result.targetResolved = true;
        result.blocked = true;
        result.rejectReason = DamageRejectReason::kIndestructible;
        return result;

    case RailAimHitKind::kProceduralTerrain:
        result.targetResolved = true;
        result.blocked = true;
        result.rejectReason = DamageRejectReason::kIndestructible;
        return result;

    case RailAimHitKind::kNone:
        result.rejectReason = DamageRejectReason::kUnsupportedHitKind;
        return result;
    }

    result.rejectReason = DamageRejectReason::kUnsupportedHitKind;
    return result;
}

const char* ToDamageRejectReasonString(DamageRejectReason reason) {
    switch (reason) {
    case DamageRejectReason::kNone: return "None";
    case DamageRejectReason::kInvalidRequest: return "Invalid Request";
    case DamageRejectReason::kDuplicateShot: return "Duplicate Shot";
    case DamageRejectReason::kUnsupportedHitKind: return "Unsupported Hit Kind";
    case DamageRejectReason::kTargetNotFound: return "Target Not Found";
    case DamageRejectReason::kTargetAlreadyDestroyed: return "Target Already Destroyed";
    case DamageRejectReason::kTargetNotDamageable: return "Target Not Damageable";
    case DamageRejectReason::kIndestructible: return "Indestructible";
    }
    return "Unknown";
}
