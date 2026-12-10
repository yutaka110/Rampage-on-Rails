#include "EnemyProjectilePresentationBridge.h"

#include "CourseSpawnRuntime.h"
#include "RailGatlingAttack.h"
#include "RailGroundBatteryAttack.h"
#include "RailHeavyAttack.h"
#include "RailRearPursuitRules.h"

#include <algorithm>
#include <cmath>
#include <unordered_set>
#include <utility>

bool IsOrdinaryProjectileIntercept(std::string_view id) noexcept {
    return !id.empty() && !RailGroundBattery::IsProjectile(id) && !RailGatling::IsProjectile(id) &&
        !RailHeavy::IsProjectile(id) && !IsFangChaseRound(id) && id != "enemy_boss_arc" &&
        id != "enemy_mothership_energy";
}

namespace {

ge3::Vector3 Add(ge3::Vector3 a, ge3::Vector3 b) noexcept {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}

ge3::Vector3 Subtract(ge3::Vector3 a, ge3::Vector3 b) noexcept {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}

ge3::Vector3 Scale(ge3::Vector3 value, float scale) noexcept {
    return {value.x * scale, value.y * scale, value.z * scale};
}

float Dot(ge3::Vector3 a, ge3::Vector3 b) noexcept {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

float Length(ge3::Vector3 value) noexcept {
    return std::sqrt(Dot(value, value));
}

ge3::Vector3 NormalizeOr(ge3::Vector3 value, ge3::Vector3 fallback) noexcept {
    const float length = Length(value);
    return length > 0.00001f
        ? Scale(value, 1.0f / length)
        : fallback;
}

ge3::Vector3 ResolveRailLocal(
    const RailPath& railPath,
    float distance,
    float lateral,
    float vertical) noexcept {
    return ResolveEnemyProjectileWorldPosition(railPath,{lateral,vertical,distance});
}

EnemyProjectilePresentation BuildPresentation(
    const EnemyProjectileRuntimeState& projectile,
    const RailPath& railPath,
    ge3::Vector3 playerWorld,
    float playerDistance,
    const EnemyProjectilePresentationSettings& settings,
    bool spawnedThisFrame) {
    EnemyProjectilePresentation output{};
    const float distance = projectile.spawnDistance + projectile.distanceOffset;
    const float previousDistance =
        projectile.spawnDistance + projectile.previousDistanceOffset;
    const RailPathSample sample = railPath.Evaluate(distance);
    output.projectileId = projectile.projectileId;
    output.ownerActorId = projectile.ownerActorId;
    output.attackIntentSequence = projectile.attackIntentSequence;
    output.attackTokenId = projectile.attackTokenId;
    output.trajectory = projectile.trajectory;
    output.definitionId = projectile.definitionId;
    output.trailEffectId = projectile.trailEffectId;
    output.impactEffectId = projectile.impactEffectId;
    output.defenseResponses = projectile.defenseResponses;
    output.worldPosition = ResolveRailLocal(
        railPath,
        distance,
        projectile.lateralOffset,
        projectile.verticalOffset);
    output.previousWorldPosition = ResolveRailLocal(
        railPath,
        previousDistance,
        projectile.previousLateralOffset,
        projectile.previousVerticalOffset);
    ge3::Vector3 fallbackDirection = projectile.forwardSpeed < 0.0f
        ? Scale(sample.tangent, -1.0f)
        : sample.tangent;
    if (spawnedThisFrame && (RailGroundBattery::IsProjectile(projectile.definitionId) ||
            RailHeavy::IsProjectile(projectile.definitionId) || RailGatling::IsProjectile(projectile.definitionId))) {
        fallbackDirection = NormalizeOr(Add(Add(Scale(sample.right, projectile.lateralSpeed),
            Scale(sample.up, projectile.verticalSpeed)), Scale(sample.tangent, projectile.forwardSpeed)), fallbackDirection);
    }
    output.motionDirection = NormalizeOr(
        Subtract(output.worldPosition, output.previousWorldPosition),
        fallbackDirection);
    output.railRight = sample.right;
    output.railUp = sample.up;
    output.color = projectile.color;
    output.shootDownHitPoints=projectile.shootDownHitPoints;
    output.shootDownMaximumHitPoints=projectile.shootDownMaximumHitPoints;
    output.collisionRadius = (std::max)(0.02f, projectile.radius);
    output.interceptionRadius=projectile.shootDownEnabled && projectile.shootDownHitPoints>0 ?
        (std::max)(.05f,projectile.radius*projectile.shootDownRadiusScale) : 0.0f;
    output.normalizedAge = projectile.lifetime > 0.0f
        ? (std::clamp)(projectile.age / projectile.lifetime, 0.0f, 1.0f)
        : 1.0f;
    output.distanceToPlayer = Length(Subtract(output.worldPosition, playerWorld));
    output.forwardDistanceToPlayer = distance - playerDistance;
    const float lateralDistance = std::sqrt(
        projectile.lateralOffset * projectile.lateralOffset +
        projectile.verticalOffset * projectile.verticalOffset);
    output.threat = output.forwardDistanceToPlayer >= -2.0f &&
        output.forwardDistanceToPlayer <=
            (std::max)(1.0f, settings.threatForwardDistance) &&
        lateralDistance <= (std::max)(1.0f, settings.threatLateralDistance);
    output.spawnedThisFrame = spawnedThisFrame;
    return output;
}

} // namespace

void EnemyProjectilePresentationBridge::Reset() {
    frame_ = {};
    tracked_.clear();
    revision_ = 0;
}

void EnemyProjectilePresentationBridge::Update(
    const EnemyProjectilePresentationInput& input) {
    frame_ = {};
    if (!input.settings.enabled || input.runtime == nullptr ||
        input.railPath == nullptr || input.railPath->Length() <= 0.0f) {
        tracked_.clear();
        frame_.revision = ++revision_;
        return;
    }

    const ge3::Vector3 playerWorld = ResolveRailLocal(
        *input.railPath,
        input.playerDistance,
        input.playerLateralOffset,
        input.playerVerticalOffset);
    const size_t maximumProjectiles = (std::max)(
        static_cast<size_t>(1),
        input.settings.maximumVisibleProjectiles);
    std::unordered_map<uint64_t, EnemyProjectilePresentation> nextTracked;
    nextTracked.reserve((std::min)(
        maximumProjectiles,
        input.runtime->Bullets().size()));
    std::unordered_set<uint64_t> currentIds;
    currentIds.reserve(input.runtime->Bullets().size());

    for (const EnemyProjectileRuntimeState& projectile :
         input.runtime->Bullets()) {
        if (projectile.projectileId == 0) continue;
        const bool active=projectile.active && projectile.age<projectile.lifetime;
        // A primary shot can consume the shell before the first presentation update.
        // Its muzzle discharge still belongs to the committed launch.
        const bool interceptedAtLaunch=!active && input.gameplayActive && projectile.frameEndLaunch &&
            projectile.hitConsumed && RailGroundBattery::IsProjectile(projectile.definitionId) &&
            std::any_of(input.shootDownResults.begin(),input.shootDownResults.end(),[&](const auto& result) {
                return result.projectileId==projectile.projectileId && result.accepted && result.destroyed;
            });
        if (!active && !interceptedAtLaunch) continue;
        if (active) ++frame_.activeRuntimeProjectiles;
        currentIds.insert(projectile.projectileId);
        const bool spawned = tracked_.find(projectile.projectileId) == tracked_.end();
        EnemyProjectilePresentation visual = BuildPresentation(
            projectile,
            *input.railPath,
            playerWorld,
            input.playerDistance,
            input.settings,
            spawned);
        // Carrier rounds can already have advanced on their firing tick.
        // Emit from the bore at the start of that first sweep.
        const ge3::Vector3 eventPosition = (RailHeavy::IsProjectile(projectile.definitionId) ||
            RailGatling::IsProjectile(projectile.definitionId)) ?
            visual.previousWorldPosition : visual.worldPosition;
        const ge3::Vector3 eventMotionDirection = visual.motionDirection;
        if (interceptedAtLaunch) {
            visual.interceptionRadius=(std::max)(.05f,projectile.radius*projectile.shootDownRadiusScale);
        } else {
            if (frame_.projectiles.size() < maximumProjectiles) frame_.projectiles.push_back(visual);
            else ++frame_.droppedProjectiles;
        }
        nextTracked.emplace(projectile.projectileId, std::move(visual));
        if (spawned && input.gameplayActive) {
            EnemyProjectilePresentationEvent event{};
            event.kind = EnemyProjectilePresentationEventKind::kSpawned;
            event.projectileId = projectile.projectileId;
            event.ownerActorId = projectile.ownerActorId;
            event.trajectory = projectile.trajectory;
            event.worldPosition = eventPosition;
            event.motionDirection = eventMotionDirection;
            event.color = projectile.color;
            event.definitionId=projectile.definitionId;event.bodyRadius=visual.interceptionRadius;
            event.effectId = projectile.trailEffectId;
            PushEvent(std::move(event), input.settings.maximumEventsPerFrame);
        }
    }

    std::unordered_set<uint64_t> impactedIds;
    impactedIds.reserve(input.projectileContacts.size() + input.playerDamageResults.size());
    if (input.gameplayActive) {
        for(const auto& event:input.projectileContacts) {
            impactedIds.insert(event.projectileId);
            PushEvent(event,input.settings.maximumEventsPerFrame);
        }
        for (const PlayerDamageResult& result : input.playerDamageResults) {
            if (!result.accepted ||
                result.request.kind != PlayerHitKind::kEnemyProjectile ||
                result.request.sourceProjectileId == 0) {
                continue;
            }
            if (!impactedIds.insert(result.request.sourceProjectileId).second) {
                continue;
            }
            EnemyProjectilePresentationEvent event{};
            event.kind = EnemyProjectilePresentationEventKind::kImpacted;
            event.projectileId = result.request.sourceProjectileId;
            event.ownerActorId = result.request.sourceActorId;
            event.worldPosition = ResolveRailLocal(
                *input.railPath,
                result.request.railDistance,
                result.request.lateralOffset,
                result.request.verticalOffset);
            if(result.request.hasWorldImpact) {
                event.worldPosition=result.request.impactWorldPosition;
                event.impactNormal=result.request.impactNormalWorld;
            }
            event.definitionId=result.request.sourceId;
            event.effectId = result.request.impactEffectId;
            event.lethal = result.lethal;
            const auto tracked = tracked_.find(event.projectileId);
            if (tracked != tracked_.end()) {
                event.trajectory = tracked->second.trajectory;
                event.motionDirection = tracked->second.motionDirection;
                event.color = tracked->second.color;
                event.definitionId=tracked->second.definitionId;event.bodyRadius=tracked->second.interceptionRadius;
            }
            PushEvent(std::move(event), input.settings.maximumEventsPerFrame);
        }

        for (const EnemyProjectileShootDownResult& result :
             input.shootDownResults) {
            if (!result.accepted || (!result.destroyed && result.appliedDamage<=0) ||
                result.projectileId == 0) {
                continue;
            }
            const auto previous=tracked_.find(result.projectileId);
            const auto current=nextTracked.find(result.projectileId);
            const auto* source=previous!=tracked_.end()?&previous->second:current!=nextTracked.end()?&current->second:nullptr;
            if(!result.destroyed && (!source || !RailHeavy::IsProjectile(source->definitionId) ||
                (previous!=tracked_.end() && previous->second.shootDownHitPoints<=result.remainingHitPoints)))continue;
            if(!result.destroyed && source && source->shootDownHitPoints<source->shootDownMaximumHitPoints && previous!=tracked_.end())continue;
            impactedIds.insert(result.projectileId);
            EnemyProjectilePresentationEvent event{};
            event.kind = result.destroyed?EnemyProjectilePresentationEventKind::kIntercepted:EnemyProjectilePresentationEventKind::kShellCracked;
            event.projectileId = result.projectileId;
            event.ownerActorId = result.ownerActorId;
            // The trace ends at the pulse centre; the spark belongs to the
            // common surface of the two touching energy bodies.
            event.worldPosition = result.SurfaceContact();
            event.impactNormal = result.worldHitNormal;
            if(source){event.definitionId=source->definitionId;event.bodyRadius=source->interceptionRadius;
                if(!result.destroyed)event.worldPosition=current!=nextTracked.end()?current->second.worldPosition:source->worldPosition;}
            if (!source || (result.destroyed && IsOrdinaryProjectileIntercept(event.definitionId))) {
                const auto& bullets = input.runtime->Bullets();
                const auto bullet = std::find_if(bullets.begin(), bullets.end(),
                    [&](const auto& round) { return round.projectileId == result.projectileId; });
                if (bullet != bullets.end()) {
                    if (!source) {
                        event.definitionId = bullet->definitionId;
                        event.bodyRadius = (std::max)(.05f, bullet->radius * bullet->shootDownRadiusScale);
                        event.color = bullet->color;
                        event.trajectory = bullet->trajectory;
                        event.effectId = bullet->impactEffectId;
                    }
                    if (result.destroyed && IsOrdinaryProjectileIntercept(event.definitionId)) {
                        event.interceptedBodyCenter = ResolveRailLocal(*input.railPath,
                            bullet->spawnDistance + bullet->distanceOffset, bullet->lateralOffset, bullet->verticalOffset);
                    }
                }
            }
            // The runtime may already have retired the round. Recover its centre from the struck surface.
            if (result.destroyed && !event.interceptedBodyCenter && IsOrdinaryProjectileIntercept(event.definitionId) &&
                event.bodyRadius > 0.0f && Dot(event.impactNormal, event.impactNormal) > .5f) {
                event.interceptedBodyCenter = Subtract(event.worldPosition, Scale(event.impactNormal, event.bodyRadius));
            }
            event.clashCenter=result.clashCenter;
            event.clashRadius=result.clashRadius;
            event.secondaryClash=result.secondaryClash;
            const auto tracked = tracked_.find(event.projectileId);
            if (tracked != tracked_.end()) {
                event.trajectory = tracked->second.trajectory;
                event.motionDirection = tracked->second.motionDirection;
                event.color = tracked->second.color;
                event.effectId = tracked->second.impactEffectId;
            }
            PushEvent(std::move(event), input.settings.maximumEventsPerFrame);
        }
    }

    if (input.gameplayActive) {
        for (const auto& [projectileId, previous] : tracked_) {
            if (currentIds.contains(projectileId) ||
                impactedIds.contains(projectileId)) {
                continue;
            }
            EnemyProjectilePresentationEvent event{};
            event.kind = EnemyProjectilePresentationEventKind::kExpired;
            event.projectileId = projectileId;
            event.ownerActorId = previous.ownerActorId;
            event.trajectory = previous.trajectory;
            event.worldPosition = previous.worldPosition;
            event.motionDirection = previous.motionDirection;
            event.color = previous.color;
            PushEvent(std::move(event), input.settings.maximumEventsPerFrame);
        }
    }

    std::sort(
        frame_.projectiles.begin(),
        frame_.projectiles.end(),
        [](const EnemyProjectilePresentation& left,
           const EnemyProjectilePresentation& right) {
            if (left.threat != right.threat) return left.threat > right.threat;
            if (left.distanceToPlayer != right.distanceToPlayer) {
                return left.distanceToPlayer < right.distanceToPlayer;
            }
            return left.projectileId < right.projectileId;
        });
    tracked_ = std::move(nextTracked);
    frame_.sourceProjectileRevision =
        input.runtime->EnemyProjectiles().Frame().revision;
    frame_.revision = ++revision_;
}

const EnemyProjectilePresentation*
EnemyProjectilePresentationBridge::FindProjectile(
    uint64_t projectileId) const noexcept {
    const auto found = tracked_.find(projectileId);
    return found != tracked_.end() ? &found->second : nullptr;
}

void EnemyProjectilePresentationBridge::PushEvent(
    EnemyProjectilePresentationEvent event,
    size_t maximumEvents) {
    if (frame_.events.size() >= maximumEvents) {
        ++frame_.droppedEvents;
        return;
    }
    frame_.events.push_back(std::move(event));
}

const char* ToString(EnemyProjectilePresentationEventKind kind) noexcept {
    switch (kind) {
    case EnemyProjectilePresentationEventKind::kSpawned: return "Spawned";
    case EnemyProjectilePresentationEventKind::kImpacted: return "Impacted";
    case EnemyProjectilePresentationEventKind::kIntercepted: return "Intercepted";
    case EnemyProjectilePresentationEventKind::kExpired: return "Expired";
    case EnemyProjectilePresentationEventKind::kShellCracked: return "ShellCracked";
    }
    return "Unknown";
}
