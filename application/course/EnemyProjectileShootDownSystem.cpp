#include <cstdint>
#include "EnemyProjectileShootDownSystem.h"
#include "RailGatlingAttack.h"
#include "RailHeavyAttack.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace {
float Dot(ge3::Vector3 a, ge3::Vector3 b) noexcept {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}
ge3::Vector3 Add(ge3::Vector3 a, ge3::Vector3 b) noexcept {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}
ge3::Vector3 Subtract(ge3::Vector3 a, ge3::Vector3 b) noexcept {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}
ge3::Vector3 Scale(ge3::Vector3 value, float scale) noexcept {
    return {value.x * scale, value.y * scale, value.z * scale};
}
ge3::Vector3 NormalizeOr(ge3::Vector3 value, ge3::Vector3 fallback) noexcept {
    const float lengthSquared = Dot(value, value);
    if (!std::isfinite(lengthSquared) || lengthSquared <= 0.000001f) return fallback;
    return Scale(value, 1.0f / std::sqrt(lengthSquared));
}
bool Finite(ge3::Vector3 value) noexcept {
    return std::isfinite(value.x) && std::isfinite(value.y) &&
        std::isfinite(value.z);
}

float GatlingClashRadius(const EnemyProjectileShootDownRequest& request) {
    return request.firstGatlingDefense ? 5.5f : RailGatling::kClashRadius;
}

float GatlingClashArmTime(const EnemyProjectileShootDownRequest& request) {
    return request.firstGatlingDefense ? .16f : RailGatling::kClashArmSeconds;
}
}

void EnemyProjectileShootDownSystem::Reset() {
    lastResult_ = {};
    frame_ = {};
    revision_ = 0;
}

void EnemyProjectileShootDownSystem::BeginFrame() {
    frame_ = {};
    frame_.revision = revision_;
}

EnemyProjectileShootDownResult EnemyProjectileShootDownSystem::Submit(
    std::vector<EnemyProjectileRuntimeState>& projectiles,
    const RailPath& railPath,
    const EnemyProjectileShootDownRequest& request) {
    return SubmitRay(projectiles,railPath,request,false);
}

EnemyProjectileShootDownResult EnemyProjectileShootDownSystem::SubmitPrimary(
    std::vector<EnemyProjectileRuntimeState>& projectiles,
    const RailPath& railPath,
    const EnemyProjectileShootDownRequest& request) {
    auto first=SubmitRay(projectiles,railPath,request,true);
    if(!first.destroyed)return first;
    const auto anchor=std::find_if(projectiles.begin(),projectiles.end(),[&](const auto& p) {
        return p.projectileId==first.projectileId;
    });
    if(anchor!=projectiles.end() && first.clashRadius>0) {
        const auto sample=railPath.Evaluate(anchor->spawnDistance+anchor->distanceOffset);
        first.clashCenter=Add(sample.position,Add(Scale(sample.right,anchor->lateralOffset),Scale(sample.up,anchor->verticalOffset)));
        frame_.results.back()=first;
        const std::int32_t nearbyRounds=request.firstGatlingDefense?2:1;
        for(std::int32_t i=0;i<nearbyRounds;++i) {
            const auto adjacent=SubmitRay(projectiles,railPath,request,true,&*anchor);
            if(!adjacent.accepted)break;
            frame_.results.back().clashCenter=first.clashCenter;
            frame_.results.back().secondaryClash=true;
        }
    }
    lastResult_=first;
    return first;
}

EnemyProjectileShootDownResult EnemyProjectileShootDownSystem::SubmitRay(
    std::vector<EnemyProjectileRuntimeState>& projectiles,
    const RailPath& railPath,
    const EnemyProjectileShootDownRequest& request,
    bool primaryPulse,
    const EnemyProjectileRuntimeState* adjacentTo) {
    lastResult_ = {};
    lastResult_.shotId = request.shotId;
    if(!adjacentTo)++frame_.shotsEvaluated;
    if (request.shotId == 0 || railPath.Length() <= 0.0f ||
        !Finite(request.rayOrigin) || !Finite(request.rayDirection) ||
        !std::isfinite(request.maximumDistance) ||
        request.maximumDistance <= 0.0f || !std::isfinite(request.damage) ||
        request.damage < 0.0f) {
        lastResult_.rejectReason =
            EnemyProjectileShootDownRejectReason::kInvalidShot;
        frame_.results.push_back(lastResult_);
        frame_.revision = ++revision_;
        return lastResult_;
    }
    const ge3::Vector3 direction = NormalizeOr(
        request.rayDirection, {0.0f, 0.0f, 1.0f});
    float distanceLimit = request.maximumDistance;
    if (std::isfinite(request.maximumWorldHitDistance) &&
        request.maximumWorldHitDistance > 0.0f) {
        distanceLimit = (std::min)(distanceLimit,
            request.maximumWorldHitDistance);
    }

    EnemyProjectileRuntimeState* best = nullptr;
    ge3::Vector3 bestCenter{};
    float bestDistance = std::numeric_limits<float>::max();
    for (EnemyProjectileRuntimeState& projectile : projectiles) {
        if(request.targetProjectileId && request.targetProjectileId!=projectile.projectileId)continue;
        if (!projectile.active || projectile.hitConsumed ||
            projectile.age >= projectile.lifetime ||
            !projectile.shootDownEnabled ||
            projectile.shootDownHitPoints <= 0.0f) {
            continue;
        }
        const float railDistance = projectile.spawnDistance +
            projectile.distanceOffset;
        const RailPathSample sample = railPath.Evaluate(railDistance);
        const ge3::Vector3 center = Add(
            Add(sample.position,
                Scale(sample.right, projectile.lateralOffset)),
            Scale(sample.up, projectile.verticalOffset));
        if(adjacentTo) {
            if(projectile.age+.0001f<GatlingClashArmTime(request))continue;
            if(projectile.ownerActorId!=adjacentTo->ownerActorId ||
                projectile.attackIntentSequence!=adjacentTo->attackIntentSequence ||
                projectile.attackTokenId!=adjacentTo->attackTokenId ||
                projectile.definitionId!=adjacentTo->definitionId)continue;
            const auto anchorSample=railPath.Evaluate(adjacentTo->spawnDistance+adjacentTo->distanceOffset);
            const auto anchorCenter=Add(anchorSample.position,Add(Scale(anchorSample.right,adjacentTo->lateralOffset),
                Scale(anchorSample.up,adjacentTo->verticalOffset)));
            const auto separation=Subtract(center,anchorCenter);
            const float clashRadius=GatlingClashRadius(request);
            if(Dot(separation,separation)>clashRadius*clashRadius)continue;
        }
        const ge3::Vector3 relative = Subtract(center, request.rayOrigin);
        const float projection = Dot(relative, direction);
        if (adjacentTo && (projection < 0.0f || projection > distanceLimit)) continue;
        const ge3::Vector3 closest = Add(request.rayOrigin,
            Scale(direction, projection));
        const ge3::Vector3 delta = Subtract(center, closest);
        const float radius = (std::max)(0.05f,
            projectile.radius * projectile.shootDownRadiusScale) +
            (primaryPulse ? (request.primaryRadius>0 && std::isfinite(request.primaryRadius) ?
                request.primaryRadius : RailPulseShot::kContactRadius) : 0.0f);
        // The first contact is a pulse/round collision. Its compact energy
        // burst may disperse adjacent rounds, including a slight sideways
        // offset between rotating barrels; it is not a second piercing ray.
        if (!adjacentTo && Dot(delta, delta) > radius * radius) continue;
        const float perpendicularSquared = Dot(delta, delta);
        const float entry = projection - std::sqrt((std::max)(
            0.0f, radius * radius - perpendicularSquared));
        const float exit = projection + std::sqrt((std::max)(
            0.0f, radius * radius - perpendicularSquared));
        if(!adjacentTo && (exit<0 || entry>distanceLimit))continue;
        const float hitDistance = adjacentTo ? projection : (std::max)(0.0f, entry);
        if (hitDistance < bestDistance) {
            best = &projectile;
            bestCenter = center;
            bestDistance = hitDistance;
        }
    }
    if (best == nullptr) {
        lastResult_.rejectReason =
            EnemyProjectileShootDownRejectReason::kNoTarget;
        if(adjacentTo)return lastResult_;
        frame_.results.push_back(lastResult_);
        frame_.revision = ++revision_;
        return lastResult_;
    }

    lastResult_.targetResolved = true;
    lastResult_.accepted = true;
    lastResult_.projectileId = best->projectileId;
    lastResult_.ownerActorId = best->ownerActorId;
    lastResult_.hitDistance = bestDistance;
    lastResult_.worldHitPoint = adjacentTo ? bestCenter : Add(request.rayOrigin,
        Scale(direction, bestDistance));
    lastResult_.worldHitNormal = NormalizeOr(
        Subtract(lastResult_.worldHitPoint, bestCenter),
        Scale(direction, -1.0f));
    lastResult_.primaryRadius=primaryPulse && !adjacentTo ?
        (request.primaryRadius>0 && std::isfinite(request.primaryRadius)?request.primaryRadius:RailPulseShot::kContactRadius) : 0.0f;
    if(primaryPulse && !adjacentTo && request.focusedGatlingClash &&
        RailGatling::IsProjectile(best->definitionId) && best->age+.0001f>=GatlingClashArmTime(request))
        lastResult_.clashRadius=GatlingClashRadius(request);
    // The heavy shell stops an energy pulse, but only lock lasers damage it.
    lastResult_.appliedDamage = primaryPulse && RailHeavy::IsProjectile(best->definitionId) ? 0.0f :
        (std::min)(request.damage, best->shootDownHitPoints);
    best->shootDownHitPoints = (std::max)(
        0.0f, best->shootDownHitPoints - lastResult_.appliedDamage);
    lastResult_.remainingHitPoints = best->shootDownHitPoints;
    lastResult_.destroyed = best->shootDownHitPoints <= 0.0f;
    ++frame_.projectilesHit;
    if (lastResult_.destroyed) {
        best->active = false;
        best->hitConsumed = true;
        best->age = best->lifetime;
        ++frame_.projectilesDestroyed;
    }
    frame_.results.push_back(lastResult_);
    frame_.revision = ++revision_;
    return lastResult_;
}

const char* ToString(EnemyProjectileShootDownRejectReason reason) noexcept {
    switch (reason) {
    case EnemyProjectileShootDownRejectReason::kNone: return "None";
    case EnemyProjectileShootDownRejectReason::kInvalidShot: return "InvalidShot";
    case EnemyProjectileShootDownRejectReason::kNoTarget: return "NoTarget";
    case EnemyProjectileShootDownRejectReason::kProjectileNotShootable:
        return "ProjectileNotShootable";
    }
    return "Unknown";
}
