#include "RailSceneryImpact.h"
#include "RailRearPursuitRules.h"
#include "CourseCollisionSystem.h"
#include "../AppLogFile.h"
#include "RailVehicleBodyCollisionSystem.h"
#include "RailVehicleCombatMountBridge.h"
#include "RailWorldRaycast.h"
#include "RailGatlingAttack.h"
#include "RailCavernShield.h"
#include "RailCavernLightning.h"
#include "RailHeavyAttack.h"
#include "RailGroundBatteryAttack.h"
#include "RailRouteHazards.h"

#include <Windows.h>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>
#include <utility>

namespace {
bool Finite(const ge3::Vector3& value) {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

ge3::Vector3 Add(const ge3::Vector3& a, const ge3::Vector3& b) {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}

ge3::Vector3 Scale(const ge3::Vector3& value, float scale) {
    return {value.x * scale, value.y * scale, value.z * scale};
}

float LengthSquared(const ge3::Vector3& value) {
    return value.x * value.x + value.y * value.y + value.z * value.z;
}

ge3::Vector3 NormalizeOr(const ge3::Vector3& value, const ge3::Vector3& fallback) {
    const float lengthSquared = LengthSquared(value);
    if (!std::isfinite(lengthSquared) || lengthSquared <= 0.000001f) {
        return fallback;
    }
    return Scale(value, 1.0f / std::sqrt(lengthSquared));
}

ge3::Vector3 PrimaryMuzzle(const CourseCollisionFrameInput& input,float forwardOffset) {
    if(input.combatMount && input.combatMount->valid)
        return Add(input.combatMount->weaponWorldPosition,Scale(input.combatMount->forward,forwardOffset));
    if(input.railPath) {
        const auto mount=input.railPath->Evaluate(input.player.distance);
        return Add(mount.position,Add(Scale(mount.right,input.player.lateralOffset),
            Add(Scale(mount.up,input.player.verticalOffset),Scale(mount.tangent,forwardOffset))));
    }
    return input.worldAim?input.worldAim->worldRayOrigin:ge3::Vector3{};
}

float Abs(float value) {
    return std::fabs(value);
}

float ActorDistance(const CourseEnemyActor& enemy) {
    return enemy.desc.spawnDistance + enemy.desc.distanceOffset;
}

bool PlayerOverlapsObstacle(
    const CourseCollisionPlayerState& player,
    const CourseObstacleActor& obstacle) {
    const bool slab=RailRouteHazards::IsSlab(obstacle);
    if(obstacle.age>=obstacle.desc.lifetime ||
        (slab?!RailRouteHazards::SlabBlocksCart(obstacle):obstacle.desc.breakable && obstacle.desc.hitPoints<=0))return false;
    const auto center=slab?RailRouteHazards::Stone(obstacle,obstacle.age).rail:
        ge3::Vector3{obstacle.desc.lateralOffset,obstacle.desc.verticalOffset,obstacle.desc.spawnDistance+obstacle.desc.distanceOffset};
    return Abs(player.distance - center.z) <= obstacle.desc.halfExtents.z + player.radius &&
        Abs(player.lateralOffset - center.x) <= obstacle.desc.halfExtents.x + player.radius &&
        Abs(player.verticalOffset - center.y) <= obstacle.desc.halfExtents.y + player.radius;
}

bool PlayerOverlapsTerrainPlacement(
    const CourseCollisionPlayerState& player,
    const CourseTerrainPlacement& placement) {
    if (placement.layer != CourseTerrainLayer::GameplayCollision ||
        placement.collisionMode == CourseTerrainCollisionMode::None) {
        return false;
    }

    const float distance = placement.distance + placement.forwardOffset;
    return Abs(player.distance - distance) <= placement.scale.z + player.radius &&
        Abs(player.lateralOffset - placement.lateralOffset) <= placement.scale.x + player.radius &&
        Abs(player.verticalOffset - placement.verticalOffset) <= placement.scale.y + player.radius;
}

} // namespace

CourseCollisionSystem::CourseCollisionSystem() {
    Reset();
}

void CourseCollisionSystem::Reset() {
    player_ = {};
    playerDamageSystem_.Reset(
        player_.maximumHitPoints,
        player_.hitPoints);
    playerHitboxSystem_.Reset();
    playerNearMissSystem_.Reset();
    projectileShootDownSystem_.Reset();
    projectileLockFramePrepared_=false;
    attackInterruptSystem_.Reset();
    weapon_ = {};
    lastFrameStats_ = {};
    lastShotDistance_ = 0.0f;
    lastShotLateralOffset_ = 0.0f;
    lastShotVerticalOffset_ = 0.0f;
    lastShotWorldPoint_ = {};
    lastShotWorldNormal_ = {};
    lastShotHitKind_ = RailAimHitKind::None;
    lastShotHitActorId_ = 0;
    lastShotHasWorldPoint_ = false;
    lastShotHasWorldHit_ = false;
    lastShotVisible_ = false;
    lastWeaponHitRequest_ = {};
    lastDamageResult_ = {};
    lastWeaponFeedbackResult_ = {};
    lastWeaponFireResult_ = {};
    playerShotTraces_.clear();
    projectileContacts_.clear();
    weaponFireSystem_.Reset();
    weaponDefinitionRegistry_.SynchronizeFireSystem(weaponFireSystem_);
    weaponFeedbackSystem_.Reset();
    damageReceiver_.Reset();
}

void CourseCollisionSystem::SynchronizePlayerHitPoints(
    float hitPoints,
    float maximumHitPoints) {
    playerDamageSystem_.SynchronizeHealth(hitPoints, maximumHitPoints);
    player_.hitPoints = playerDamageSystem_.State().hitPoints;
    player_.maximumHitPoints = playerDamageSystem_.State().maximumHitPoints;
    player_.invulnerabilityTime =
        playerDamageSystem_.State().invulnerabilityRemainingSeconds;
}

bool CourseCollisionSystem::LoadWeaponDefinitions(
    const std::filesystem::path& directory,
    std::string* errorMessage) {
    return weaponDefinitionRegistry_.LoadDirectory(
        directory,
        &weaponFireSystem_,
        errorMessage);
}

WeaponDefinitionReloadReport CourseCollisionSystem::ReloadChangedWeaponDefinitions() {
    return weaponDefinitionRegistry_.ReloadChangedAssets(&weaponFireSystem_);
}

// 大型弾へのロック着弾を、銃口からの射線と迎撃条件を確認して処理する。
EnemyProjectileShootDownResult CourseCollisionSystem::ApplyProjectileLockHit(CourseSpawnRuntime& runtime,const RailPath& rail,
    uint64_t projectileId,const WeaponShot& shot,ge3::Vector3 muzzle,const CourseAsset* course,
    const TerrainGenerationSettings* terrainSettings,const TerrainEditLayer* terrainPreview) {
    EnemyProjectileShootDownResult rejected;rejected.shotId=shot.shotId;
    rejected.rejectReason=EnemyProjectileShootDownRejectReason::InvalidShot;
    const auto found=std::find_if(runtime.Bullets().begin(),runtime.Bullets().end(),
        [projectileId](const auto& bullet){return bullet.projectileId==projectileId;});
    const auto* p=found==runtime.Bullets().end()?nullptr:&*found;
    if(!p || !p->active || p->hitConsumed || p->age>=p->lifetime || !p->shootDownEnabled ||
        !RailHeavy::IsProjectile(p->definitionId) || shot.shotId==0 || shot.damageType!=WeaponDamageType::Ice ||
        !Finite(muzzle) || !std::isfinite(shot.damage) || shot.damage<=0 || !std::isfinite(shot.range) || shot.range<=0)return rejected;
    const auto target=ResolveEnemyProjectileWorldPosition(rail,{p->lateralOffset,p->verticalOffset,p->spawnDistance+p->distanceOffset});
    const auto delta=Add(target,Scale(muzzle,-1));const float distance=std::sqrt(LengthSquared(delta));
    if(distance<.001f || distance>shot.range)return rejected;
    if(!projectileLockFramePrepared_) {projectileShootDownSystem_.BeginFrame();projectileLockFramePrepared_=true;}
    // 大型弾より先に当たる地形などがあれば、その距離までに迎撃を制限する。
    RailAimState ray;ray.valid=true;ray.worldRayOrigin=muzzle;ray.worldRayDirection=Scale(delta,1/distance);ray.maxDistance=distance+.01f;
    RailWorldRaycastInput cover;cover.aim=&ray;cover.railPath=&rail;cover.spawnRuntime=&runtime;cover.course=course;
    cover.terrainSettings=terrainSettings;cover.terrainEdits=course?&course->terrainEditLayer:nullptr;
    cover.terrainPreview=terrainPreview;cover.includeProceduralTerrain=terrainSettings!=nullptr;
    const auto worldHit=RailWorldRaycast::Query(cover);
    EnemyProjectileShootDownRequest request;request.shotId=shot.shotId;request.targetProjectileId=projectileId;
    request.rayOrigin=muzzle;request.rayDirection=ray.worldRayDirection;request.damage=shot.damage;request.maximumDistance=shot.range;
    request.maximumWorldHitDistance=worldHit.hit?worldHit.distance:shot.range;
    return runtime.ShootDownProjectile(projectileShootDownSystem_,rail,request);
}

// 確定した武器の接触を受け取り、ダメージ処理と演出通知へつなぐ。
DamageResult CourseCollisionSystem::ApplyWeaponHit(
    CourseSpawnRuntime& runtime,
    const CourseAsset* course,
    const WeaponHitRequest& contact) {
    return ApplyWeaponHit(runtime, course, contact, false);
}

DamageResult CourseCollisionSystem::ApplyWeaponHit(
    CourseSpawnRuntime& runtime,
    const CourseAsset* course,
    const WeaponHitRequest& contact,
    bool nativePrimaryImpact) {
    WeaponHitRequest request=contact;
    if(request.hitKind==RailAimHitKind::Enemy && request.sourceIndex==UINT32_MAX) {
        for(const auto& actor:runtime.Enemies()) {
            if(actor.actorId!=request.targetActorId) continue;
            if(actor.rearArmor.exposedRemaining>0) request.baseDamage*=1.7f;
            break;
        }
    }
    lastWeaponHitRequest_ = request;
    lastDamageResult_ = damageReceiver_.Apply(runtime, course, request);
    const bool subsystemContact=request.hitKind==RailAimHitKind::Enemy &&
        (IsRearSubsystemHit(request.sourceIndex) || IsRearPanelHit(request.sourceIndex));
    if (!subsystemContact && attackInterruptSystem_.Submit(runtime,lastDamageResult_).interrupted)
        ++lastFrameStats_.enemyAttacksInterrupted;
    lastWeaponFeedbackResult_ =
        weaponFeedbackSystem_.Submit(runtime, request, lastDamageResult_, nativePrimaryImpact);
    if (!subsystemContact) {
        runtime.NotifyEnemyDamage(
            lastDamageResult_,
            lastWeaponFeedbackResult_.accepted
                ? &lastWeaponFeedbackResult_.event
                : nullptr);
    }
    return lastDamageResult_;
}

bool CourseCollisionSystem::ConfigurePlayerHitbox(const PlayerHitboxDefinition& definition,
    std::string* errorMessage) {
    return playerHitboxSystem_.Initialize(definition, errorMessage);
}

bool CourseCollisionSystem::RestorePlayerNearMiss(const PlayerNearMissRuntimeState& state,
    std::string* errorMessage) {
    return playerNearMissSystem_.RestoreState(state, errorMessage);
}

WeaponFireResult CourseCollisionSystem::UpdateWeaponFire(const WeaponFireInput& input) {
    lastWeaponFireResult_ = weaponFireSystem_.Update(input);
    return lastWeaponFireResult_;
}

CourseCollisionFrameStats CourseCollisionSystem::Update(
    CourseSpawnRuntime& runtime,
    const CourseCollisionFrameInput& input) {
    return Update(runtime, input, nullptr);
}

CourseCollisionFrameStats CourseCollisionSystem::Update(
    CourseSpawnRuntime& runtime,
    const CourseCollisionFrameInput& input,
    RailCavernShield* cavernShield) {
    const float dt = (std::max)(0.0f, input.deltaTime);
    weaponFeedbackSystem_.Update(dt);
    lastFrameStats_ = {};
    if(!projectileLockFramePrepared_)projectileShootDownSystem_.BeginFrame();
    projectileLockFramePrepared_=false;
    lastFrameStats_.enemyProjectilesShotDown=projectileShootDownSystem_.Frame().projectilesDestroyed;
    playerShotTraces_.clear();
    projectileContacts_.clear();
    attackInterruptSystem_.BeginFrame();
    lastShotVisible_ = false;

    PlayerHitboxFrameInput hitboxInput{};
    hitboxInput.distance = input.player.distance;
    hitboxInput.lateralOffset = input.player.lateralOffset;
    hitboxInput.verticalOffset = input.player.verticalOffset;
    hitboxInput.dodgeActive = input.player.dodgeActive ||
        input.player.invulnerabilityTime > 0.0f;
    hitboxInput.invulnerable = input.player.invulnerabilityTime > 0.0f;
    hitboxInput.hurtRadiusScale = input.player.hurtRadiusScale;
    const PlayerHitboxRuntimeState& hitbox =
        playerHitboxSystem_.Update(hitboxInput);
    playerNearMissSystem_.Update(dt);
    player_.distance = hitbox.distance;
    player_.lateralOffset = hitbox.lateralOffset;
    player_.verticalOffset = hitbox.verticalOffset;
    player_.radius = hitbox.hurtRadius;
    playerDamageSystem_.SynchronizeHealth(
        input.player.hitPoints,
        input.player.maximumHitPoints);
    playerDamageSystem_.Update(dt, input.player.invulnerabilityTime);
    player_.hitPoints = playerDamageSystem_.State().hitPoints;
    player_.maximumHitPoints = playerDamageSystem_.State().maximumHitPoints;
    player_.invulnerabilityTime =
        playerDamageSystem_.State().invulnerabilityRemainingSeconds;

    weapon_.enabled = input.weapon.enabled;
    weapon_.triggerHeld = input.weapon.triggerHeld;
    weapon_.triggerPressed = input.weapon.triggerPressed;
    weapon_.triggerReleased = input.weapon.triggerReleased;
    weapon_.shotInterval = (std::max)(0.03f, input.weapon.shotInterval);
    weapon_.range = (std::max)(1.0f, input.weapon.range);
    weapon_.radius = (std::max)(0.1f, input.weapon.radius);
    weapon_.damage = (std::max)(0.0f, input.weapon.damage);
    weapon_.damageMultiplier =
        std::isfinite(input.weapon.damageMultiplier)
        ? (std::max)(0.0f, input.weapon.damageMultiplier)
        : 1.0f;
    weapon_.assistEnabled = input.weapon.assistEnabled;
    weapon_.assistLateralOffset = input.weapon.assistLateralOffset;
    weapon_.assistVerticalOffset = input.weapon.assistVerticalOffset;
    weapon_.muzzleForwardOffset = (std::max)(0.0f, input.weapon.muzzleForwardOffset);
    weapon_.tracerForwardDistance = (std::max)(4.0f, input.weapon.tracerForwardDistance);
    weapon_.muzzleRadius = (std::max)(0.05f, input.weapon.muzzleRadius);
    weapon_.tracerRadius = (std::max)(0.05f, input.weapon.tracerRadius);
    if (const WeaponDefinitionAsset* pulseCannon =
            weaponDefinitionRegistry_.Find(RailWeaponIds::PulseCannon)) {
        weapon_.shotInterval = pulseCannon->definition.shotInterval;
        weapon_.range = pulseCannon->definition.range;
        weapon_.damage = pulseCannon->definition.baseDamage;
        weapon_.radius = pulseCannon->projectileRadius;
        weapon_.muzzleForwardOffset = pulseCannon->muzzleForwardOffset;
        weapon_.tracerForwardDistance = pulseCannon->tracerForwardDistance;
        weapon_.muzzleRadius = pulseCannon->muzzleRadius;
        weapon_.tracerRadius = pulseCannon->tracerRadius;
    }

    // Resolve the player's authorized pulses before projectile/body contact.
    // A round dispersed on this frame cannot also damage the cart this frame.
    WeaponFireInput fireInput{};
    fireInput.weaponId = RailWeaponIds::PulseCannon;
    fireInput.deltaTime = dt;
    fireInput.enabled = weapon_.enabled;
    fireInput.triggerHeld = weapon_.triggerHeld;
    fireInput.triggerPressed = weapon_.triggerPressed;
    fireInput.triggerReleased = weapon_.triggerReleased;
    fireInput.damageMultiplier = weapon_.damageMultiplier;
    lastWeaponFireResult_ = UpdateWeaponFire(fireInput);
    weapon_.shotTimer = lastWeaponFireResult_.cooldownRemaining;
    lastFrameStats_.playerShotsFired +=
        static_cast<uint32_t>(lastWeaponFireResult_.shots.size());
    for (const WeaponShot& shot : lastWeaponFireResult_.shots) {
        FirePlayerShot(runtime, input, shot);
        if (lastShotHasWorldPoint_) {
            // Catch-up shots all resolve now and each starts its own visual flight.
            playerShotTraces_.push_back({shot.shotId,lastShotWorldPoint_,0,
                PrimaryMuzzle(input,weapon_.muzzleForwardOffset),weapon_.radius});
        }
    }

    for (const CourseBulletActor& bullet : runtime.Bullets()) {
        if (!bullet.active || bullet.age >= bullet.lifetime) {
            continue;
        }
        if (cavernShield && cavernShield->Active() && input.railPath && bullet.damage > 0.0f) {
            const auto start = ResolveEnemyProjectileWorldPosition(*input.railPath,
                {bullet.previousLateralOffset, bullet.previousVerticalOffset, bullet.spawnDistance + bullet.previousDistanceOffset});
            const auto end = ResolveEnemyProjectileWorldPosition(*input.railPath,
                {bullet.lateralOffset, bullet.verticalOffset, bullet.spawnDistance + bullet.distanceOffset});
            RailCavernShield::Contact shieldContact;
            if (cavernShield->Intersect(start, end, shieldContact) && runtime.ConsumeProjectile(bullet.projectileId)) {
                cavernShield->Record(shieldContact, bullet.damage);
                if (bullet.definitionId == RailCavernLightning::Projectile) {
                    EnemyProjectilePresentationEvent event{};
                    event.kind = EnemyProjectilePresentationEventKind::Impacted;
                    event.projectileId = bullet.projectileId;
                    event.ownerActorId = bullet.ownerActorId;
                    event.definitionId = bullet.definitionId;
                    event.trajectory = bullet.trajectory;
                    event.worldPosition = shieldContact.worldPosition;
                    event.motionDirection = shieldContact.incoming;
                    event.impactNormal = cavernShield->CurrentPose().Normal(shieldContact.unit);
                    event.color = bullet.color;
                    event.effectId = bullet.impactEffectId;
                    event.surfaceImpact = true;
                    event.bodyRadius = bullet.radius;
                    projectileContacts_.push_back(std::move(event));
                }
                continue;
            }
        }
        auto contact = playerHitboxSystem_.EvaluateProjectile(bullet);
        const bool crossfire = bullet.sourceRole==kFangCrossfireRole;
        if (crossfire && contact.kind==PlayerProjectileContactKind::Hit) {
            const float previous=bullet.spawnDistance+bullet.previousDistanceOffset-hitbox.previousDistance;
            const float current=bullet.spawnDistance+bullet.distanceOffset-hitbox.distance;
            if (previous>0 || current<0 || current<=previous) {
                contact.kind=PlayerProjectileContactKind::None;
            } else {
                // Sample the occupant as the round crosses their rail plane.
                // The warning edges are the lateral bounds for this attack.
                const float t=-previous/(current-previous);
                const float lane=std::lerp(hitbox.previousLateralOffset,hitbox.lateralOffset,t);
                if(std::abs(lane-bullet.lockedTargetLateralOffset)>kFangCrossfireHalfWidth) {
                    contact.kind=PlayerProjectileContactKind::NearMiss;
                    contact.nearMissCloseness=1.0f;
                }
            }
        }
        std::optional<RailVehicleProjectileContact> armour;
        if (IsFangChaseRound(bullet.definitionId) && input.railPath) {
            // Crossfire passes through the exposed occupant band. The wider
            // armour probe would stop it before it could reach that band.
            if (input.vehicleBody && !crossfire) {
                armour = SweepRailVehicleProjectileContact(*input.vehicleBody, bullet);
            }
            const float previous=bullet.spawnDistance+bullet.previousDistanceOffset;
            const float current=bullet.spawnDistance+bullet.distanceOffset;
            const auto point=[&](float distance,float lateral,float vertical) {
                const auto sample=input.railPath->Evaluate(distance);
                return Add(sample.position,Add(Scale(sample.right,lateral),Scale(sample.up,vertical)));
            };
            const auto start=point(previous,bullet.previousLateralOffset,bullet.previousVerticalOffset);
            const auto end=point(current,bullet.lateralOffset,bullet.verticalOffset);
            const auto travel=Add(end,Scale(start,-1));
            const float length=std::sqrt(LengthSquared(travel));
            const auto recordImpact = [&](ge3::Vector3 position, ge3::Vector3 normal, bool surface) {
                EnemyProjectilePresentationEvent event{};
                event.kind = EnemyProjectilePresentationEventKind::Impacted;
                event.projectileId = bullet.projectileId;
                event.ownerActorId = bullet.ownerActorId;
                event.definitionId = bullet.definitionId;
                event.trajectory = bullet.trajectory;
                event.worldPosition = position;
                event.motionDirection = NormalizeOr(travel, Scale(normal, -1.0f));
                event.impactNormal = normal;
                event.color = bullet.color;
                event.effectId = bullet.impactEffectId;
                event.surfaceImpact = surface;
                event.bodyRadius = bullet.radius;
                projectileContacts_.push_back(std::move(event));
            };
            if (length > .001f && (armour || contact.kind != PlayerProjectileContactKind::Hit)) {
                RailAimState aim;
                aim.valid=true;
                aim.worldRayOrigin=start;
                aim.worldRayDirection=Scale(travel,1/length);
                aim.maxDistance=length;
                RailWorldRaycastInput query;
                query.aim=&aim;query.railPath=input.railPath;query.course=input.course;
                query.playerDistance=input.player.distance;
                query.terrainSettings=input.primaryTerrainSettings;
                query.terrainEdits=input.course?&input.course->terrainEditLayer:nullptr;
                query.terrainPreview=input.primaryTerrainPreview;
                auto hit=RailWorldRaycast::Query(query);
                // The white bridge is placed procedurally for this encounter.
                // Its deck mesh is 8 units wide at -0.4 in the rail frame.
                constexpr float deck=-.4f;
                if(bullet.previousVerticalOffset>deck && bullet.verticalOffset<=deck) {
                    const float t=(bullet.previousVerticalOffset-deck)/
                        (bullet.previousVerticalOffset-bullet.verticalOffset);
                    const float distance=std::lerp(previous,current,t);
                    const float lane=std::lerp(bullet.previousLateralOffset,bullet.lateralOffset,t);
                    if(distance>=input.rearBridgeStart && distance<input.rearBridgeEnd &&
                        std::abs(lane)<=4 && (!hit.hit || t*length<hit.distance)) {
                        hit.hit=true;
                        hit.distance=t*length;
                        hit.position=point(distance,lane,deck);
                        hit.normal=input.railPath->Evaluate(distance).up;
                    }
                }
                if (hit.hit && (!armour || hit.distance < armour->fraction * length) &&
                    runtime.ConsumeProjectile(bullet.projectileId)) {
                    recordImpact(hit.position, hit.normal, true);
                    continue;
                }
            }
            if (armour) {
                if (!runtime.ConsumeProjectile(bullet.projectileId)) continue;
                recordImpact(armour->worldPosition, armour->worldNormal, false);
                projectileContacts_.back().vehicleImpactProbe = armour->currentVehicleProbe;
            }
        }
        // A successful lean can still leave the hull in the projectile path.
        const bool armourCanDamage = armour && !input.player.dodgeActive;
        if (!armourCanDamage && contact.kind == PlayerProjectileContactKind::None) {
            continue;
        }
        if (!armourCanDamage && contact.kind == PlayerProjectileContactKind::NearMiss) {
            if (bullet.damage<=0.0f) continue;
            PlayerNearMissRequest nearMiss{};
            nearMiss.projectileId = bullet.projectileId;
            nearMiss.sourceActorId = bullet.ownerActorId;
            nearMiss.attackIntentSequence = bullet.attackIntentSequence;
            nearMiss.attackTokenId = bullet.attackTokenId;
            nearMiss.trajectory = bullet.trajectory;
            nearMiss.sourceId = bullet.definitionId.empty()
                ? bullet.sourceRole
                : bullet.definitionId;
            nearMiss.closeness = contact.nearMissCloseness;
            nearMiss.surfaceSeparation = contact.surfaceSeparation;
            nearMiss.railDistance = contact.closestRailDistance;
            nearMiss.lateralOffset = contact.closestLateralOffset;
            nearMiss.verticalOffset = contact.closestVerticalOffset;
            const PlayerNearMissResult result =
                playerNearMissSystem_.Submit(nearMiss);
            if (result.accepted) {
                ++lastFrameStats_.playerNearMisses;
            }
            continue;
        }

        PlayerHitRequest request{};
        request.kind = PlayerHitKind::EnemyProjectile;
        request.sourceActorId = bullet.ownerActorId;
        request.sourceProjectileId = bullet.projectileId;
        request.attackIntentSequence = bullet.attackIntentSequence;
        request.attackTokenId = bullet.attackTokenId;
        request.sourceId = bullet.definitionId.empty()
            ? bullet.sourceRole
            : bullet.definitionId;
        request.impactEffectId = bullet.impactEffectId;
        request.rawDamage = bullet.damage;
        request.postHitInvulnerabilitySeconds = 0.65f;
        request.railDistance = hitbox.distance;
        request.lateralOffset = hitbox.lateralOffset;
        request.verticalOffset = hitbox.verticalOffset;
        if (armour) {
            request.railDistance = armour->railPosition.z;
            request.lateralOffset = armour->railPosition.x;
            request.verticalOffset = armour->railPosition.y;
            request.impactWorldPosition = armour->worldPosition;
            request.impactNormalWorld = armour->worldNormal;
            request.hasWorldImpact = true;
        } else if (input.railPath != nullptr) {
            // Entry into the swept hurt sphere, not the closest point (which
            // can be the center or already on the far side of a fast shot).
            const ge3::Vector3 start{bullet.previousLateralOffset - hitbox.previousLateralOffset,
                bullet.previousVerticalOffset - hitbox.previousVerticalOffset,
                bullet.spawnDistance + bullet.previousDistanceOffset - hitbox.previousDistance};
            const ge3::Vector3 end{bullet.lateralOffset - hitbox.lateralOffset,
                bullet.verticalOffset - hitbox.verticalOffset,
                bullet.spawnDistance + bullet.distanceOffset - hitbox.distance};
            const ge3::Vector3 delta{end.x-start.x,end.y-start.y,end.z-start.z};
            const float a = LengthSquared(delta);
            const float b = start.x*delta.x + start.y*delta.y + start.z*delta.z;
            const float radius = hitbox.hurtRadius + bullet.radius;
            const float c = LengthSquared(start) - radius*radius;
            float t = 0.0f;
            if (c > 0.0f && a > 0.000001f)
                t = (std::clamp)((-b-std::sqrt((std::max)(0.0f,b*b-a*c)))/a,0.0f,1.0f);
            const auto lerp = [t](float from,float to){return from+(to-from)*t;};
            request.railDistance = bullet.spawnDistance + lerp(bullet.previousDistanceOffset,bullet.distanceOffset);
            request.lateralOffset = lerp(bullet.previousLateralOffset,bullet.lateralOffset);
            request.verticalOffset = lerp(bullet.previousVerticalOffset,bullet.verticalOffset);
            const auto sample = input.railPath->Evaluate(request.railDistance);
            request.impactWorldPosition = Add(sample.position,Add(Scale(sample.right,request.lateralOffset),
                Scale(sample.up,request.verticalOffset)));
            const ge3::Vector3 outward = NormalizeOr(Add(start,Scale(delta,t)),
                NormalizeOr(Scale(delta,-1.0f),{0,0,0}));
            request.impactNormalWorld = Add(Add(Scale(sample.right,outward.x),Scale(sample.up,outward.y)),
                Scale(sample.tangent,outward.z));
            request.hasWorldImpact = Finite(request.impactWorldPosition);
        }
        const PlayerDamageResult result = SubmitPlayerHit(request);
        if (armour) {
            projectileContacts_.back().lethal = result.lethal;
        } else if (result.projectileConsumed) {
            runtime.ConsumeProjectile(bullet.projectileId);
        }
        if (!result.accepted) {
            ++lastFrameStats_.playerHitsRejected;
            continue;
        }
        lastFrameStats_.enemyBulletHits++;
        lastFrameStats_.playerDamage += result.appliedDamage;
    }

    if (!input.externalBodyCollisionAuthority) {
        constexpr float kBodyContactInvulnerabilitySeconds = 0.80f;
        for (const CourseObstacleActor& obstacle : runtime.Obstacles()) {
            if (!PlayerOverlapsObstacle(player_, obstacle)) {
                continue;
            }

            constexpr float kObstacleContactDamage = 24.0f;
            PlayerHitRequest request{};
            request.kind = PlayerHitKind::ObstacleContact;
            request.sourceActorId = obstacle.actorId;
            request.sourceId = obstacle.desc.id;
            request.impactEffectId = "hit_ring";
            request.rawDamage = kObstacleContactDamage;
            request.postHitInvulnerabilitySeconds = kBodyContactInvulnerabilitySeconds;
            request.railDistance = player_.distance;
            request.lateralOffset = player_.lateralOffset;
            request.verticalOffset = player_.verticalOffset;
            const PlayerDamageResult result = SubmitPlayerHit(request);
            if (!result.accepted) {
                ++lastFrameStats_.playerHitsRejected;
                break;
            }
            lastFrameStats_.obstacleHits++;
            lastFrameStats_.playerDamage += result.appliedDamage;
            break;
        }

        if (input.course != nullptr) {
            for (const CourseTerrainPlacement& placement : input.course->terrainPlacements) {
                if (!PlayerOverlapsTerrainPlacement(player_, placement)) {
                    continue;
                }

                constexpr float kTerrainContactDamage = 20.0f;
                PlayerHitRequest request{};
                request.kind = PlayerHitKind::TerrainContact;
                request.sourceId = placement.editorGuid.empty()
                    ? placement.id
                    : placement.editorGuid;
                request.impactEffectId = "hit_ring";
                request.rawDamage = kTerrainContactDamage;
                request.postHitInvulnerabilitySeconds = kBodyContactInvulnerabilitySeconds;
                request.railDistance = player_.distance;
                request.lateralOffset = player_.lateralOffset;
                request.verticalOffset = player_.verticalOffset;
                const PlayerDamageResult result = SubmitPlayerHit(request);
                if (!result.accepted) {
                    ++lastFrameStats_.playerHitsRejected;
                    break;
                }
                lastFrameStats_.obstacleHits++;
                lastFrameStats_.playerDamage += result.appliedDamage;
                break;
            }
        }
    }

    runtime.PruneDestroyedActors();
    LogFrameStats(lastFrameStats_);
    return lastFrameStats_;
}

PlayerDamageResult CourseCollisionSystem::SubmitPlayerHit(
    const PlayerHitRequest& request) {
    const PlayerDamageResult result = playerDamageSystem_.Submit(request);
    if (result.accepted && result.appliedDamage > 0.0f) {
        // Body contacts arrive after Update/LogFrameStats; record at the
        // shared acceptance boundary so those hits cannot disappear from logs.
        std::ofstream log = app::OpenRotatingLog("logs/player_damage.log");
        if (log) {
            log << "[PlayerDamage] sequence=" << result.sequence
                << " kind=" << ToString(request.kind)
                << " source=" << std::quoted(request.sourceId)
                << " actor=" << request.sourceActorId
                << " distance=" << request.railDistance
                << " damage=" << result.appliedDamage
                << " hpBefore=" << result.hitPointsBefore
                << " hpAfter=" << result.hitPointsAfter
                << " lethal=" << result.lethal << '\n';
        }
    }
    player_.hitPoints = playerDamageSystem_.State().hitPoints;
    player_.maximumHitPoints = playerDamageSystem_.State().maximumHitPoints;
    player_.invulnerabilityTime =
        playerDamageSystem_.State().invulnerabilityRemainingSeconds;
    return result;
}

PlayerDamageResult CourseCollisionSystem::ApplyPlayerHit(
    const PlayerHitRequest& request) {
    const PlayerDamageResult result = SubmitPlayerHit(request);
    if (result.accepted) {
        if(request.kind!=PlayerHitKind::ScriptedHazard)++lastFrameStats_.obstacleHits;
        lastFrameStats_.playerDamage += result.appliedDamage;
    } else {
        ++lastFrameStats_.playerHitsRejected;
    }
    return result;
}

void CourseCollisionSystem::FirePlayerShot(
    CourseSpawnRuntime& runtime,
    const CourseCollisionFrameInput& input,
    const WeaponShot& shot) {
    const float aimLateral = input.weapon.assistEnabled
        ? input.weapon.assistLateralOffset
        : input.player.lateralOffset;
    const float aimVertical = input.weapon.assistEnabled
        ? input.weapon.assistVerticalOffset
        : input.player.verticalOffset;
    lastShotDistance_ = input.player.distance + shot.range;
    lastShotLateralOffset_ = aimLateral;
    lastShotVerticalOffset_ = aimVertical;
    lastShotWorldNormal_ = {};
    lastShotHitKind_ = RailAimHitKind::None;
    lastShotHitActorId_ = 0;
    lastShotHasWorldPoint_ = false;
    lastShotHasWorldHit_ = false;
    lastShotVisible_ = true;
    lastWeaponHitRequest_ = {};
    lastDamageResult_ = {};
    lastWeaponFeedbackResult_ = {};

    RailAimState shotAim = input.worldAim ? *input.worldAim : RailAimState{};
    const RailAimState* aim = &shotAim;
    if (aim == nullptr || !aim->valid || !Finite(aim->worldRayOrigin) ||
        !Finite(aim->worldRayDirection)) {
        return;
    }

    // Hull reach and the close-range interception window are independent.
    const float primaryInterceptDistance = (std::min)(shot.range, 92.0f);
    bool focusedGatlingClash=true;
    if (input.railPath != nullptr) {
        // Select the exact visible stone before converging the muzzle onto the
        // cursor. Triangle hits preserve arch openings and pillar silhouettes.
        const auto cameraAxis=NormalizeOr(shotAim.worldRayDirection,{0,0,1});
        const auto muzzle=PrimaryMuzzle(input,weapon_.muzzleForwardOffset);
        const auto muzzleDelta=RailSceneryImpact::Sub(muzzle,shotAim.worldRayOrigin);
        const float cameraNear=(std::max)(0.0f,RailSceneryImpact::Dot(muzzleDelta,cameraAxis));
        auto scenery=input.TraceScenery(Add(shotAim.worldRayOrigin,Scale(cameraAxis,cameraNear)),cameraAxis,
            (std::max)(0.0f,shotAim.maxDistance-cameraNear));
        scenery.distance+=cameraNear;
        if(scenery.hit && (!shotAim.hasWorldHit || scenery.distance<shotAim.aimDistance-.001f))ApplyRailAimHit(shotAim,scenery);
        bool aimedAtGatling=false;
        float nearest=shotAim.hasWorldHit ? shotAim.aimDistance : shotAim.maxDistance;
        if(nearest<=0)nearest=shot.range+64;
        for(const auto& bullet:runtime.Bullets()) {
            if(!bullet.active || bullet.hitConsumed || !bullet.shootDownEnabled ||
                bullet.shootDownHitPoints<=0 || bullet.age>=bullet.lifetime ||
                RailHeavy::IsProjectile(bullet.definitionId))continue;
            const bool gatling=RailGatling::IsProjectile(bullet.definitionId);
            if(gatling && !input.convergePrimaryOnGatling)continue;
            const auto center=ResolveEnemyProjectileWorldPosition(*input.railPath,
                {bullet.lateralOffset,bullet.verticalOffset,bullet.spawnDistance+bullet.distanceOffset});
            const auto delta=RailSceneryImpact::Sub(center,shotAim.worldRayOrigin);
            const float along=RailSceneryImpact::Dot(delta,cameraAxis);
            const auto closest=Add(shotAim.worldRayOrigin,Scale(cameraAxis,along));
            const float offSquared=LengthSquared(RailSceneryImpact::Sub(center,closest));
            const float bodyRadius=(std::max)(.05f,bullet.radius*bullet.shootDownRadiusScale);
            const float contactRadius=bodyRadius+weapon_.radius;
            const bool usesDefenseTolerance=gatling || RailGroundBattery::IsProjectile(bullet.definitionId) ||
                IsFangChaseRound(bullet.definitionId);
            const float aimRadius=usesDefenseTolerance ? contactRadius : bodyRadius;
            if(along<=0 || offSquared>aimRadius*aimRadius)continue;
            const float entry=along-std::sqrt((std::max)(0.0f,aimRadius*aimRadius-offSquared));
            if(entry>=nearest)continue;

            const auto muzzleToAim=RailSceneryImpact::Sub(closest,muzzle);
            if(RailSceneryImpact::Dot(muzzleToAim,cameraAxis)<=0)continue;
            const auto muzzleDirection=NormalizeOr(muzzleToAim,cameraAxis);
            const auto muzzleToCenter=RailSceneryImpact::Sub(center,muzzle);
            const float onShot=(std::clamp)(RailSceneryImpact::Dot(muzzleToCenter,muzzleDirection),
                0.0f,primaryInterceptDistance);
            if(LengthSquared(RailSceneryImpact::Sub(muzzleToCenter,Scale(muzzleDirection,onShot)))>
                contactRadius*contactRadius)continue;

            nearest=entry;
            shotAim.worldAimPoint=closest;
            aimedAtGatling=gatling;
        }
        if(input.convergePrimaryOnGatling)focusedGatlingClash=aimedAtGatling;
        // The camera selects the visible point, but weapon reach starts at the
        // cart's muzzle. Pulling the camera back must not shorten the gun.
        shotAim.worldRayOrigin=muzzle;
        const ge3::Vector3 delta{shotAim.worldAimPoint.x-shotAim.worldRayOrigin.x,
            shotAim.worldAimPoint.y-shotAim.worldRayOrigin.y,shotAim.worldAimPoint.z-shotAim.worldRayOrigin.z};
        const auto rawDirection=shotAim.worldRayDirection;
        const float ahead=delta.x*rawDirection.x+delta.y*rawDirection.y+delta.z*rawDirection.z;
        shotAim.worldRayDirection=ahead>0?NormalizeOr(delta,rawDirection):rawDirection;
        shotAim.maxDistance=shot.range;
        RailWorldRaycastInput muzzleQuery;
        muzzleQuery.aim=&shotAim;
        muzzleQuery.railPath=input.railPath;
        muzzleQuery.spawnRuntime=&runtime;
        muzzleQuery.course=input.course;
        muzzleQuery.playerDistance=input.player.distance;
        muzzleQuery.terrainSettings=input.primaryTerrainSettings;
        muzzleQuery.terrainEdits=input.course?&input.course->terrainEditLayer:nullptr;
        muzzleQuery.terrainPreview=input.primaryTerrainPreview;
        muzzleQuery.includeProceduralTerrain=input.primaryTerrainSettings!=nullptr;
        ApplyRailAimHit(shotAim,RailWorldRaycast::Query(muzzleQuery));
        const auto surface=input.TraceScenery(shotAim.worldRayOrigin,shotAim.worldRayDirection,shot.range);
        if(surface.hit && (!shotAim.hasWorldHit || surface.distance<shotAim.aimDistance-.001f))ApplyRailAimHit(shotAim,surface);
    }

    const ge3::Vector3 direction = NormalizeOr(aim->worldRayDirection, {0.0f, 0.0f, 1.0f});
    lastShotWorldPoint_ = Add(aim->worldRayOrigin, Scale(direction, shot.range));
    lastShotHasWorldPoint_ = true;
    if (input.railPath != nullptr) {
        EnemyProjectileShootDownRequest shootDownRequest{};
        shootDownRequest.shotId = shot.shotId;
        shootDownRequest.rayOrigin = aim->worldRayOrigin;
        shootDownRequest.rayDirection = direction;
        shootDownRequest.maximumDistance = primaryInterceptDistance;
        shootDownRequest.maximumWorldHitDistance =
            aim->hasWorldHit ? aim->aimDistance : shot.range;
        shootDownRequest.damage = shot.damage;
        shootDownRequest.primaryRadius = weapon_.radius;
        shootDownRequest.focusedGatlingClash=focusedGatlingClash;
        shootDownRequest.firstGatlingDefense=input.firstGatlingDefense;
        const auto destroyedBefore=projectileShootDownSystem_.Frame().projectilesDestroyed;
        const EnemyProjectileShootDownResult shootDown =
            runtime.ShootDownPrimaryProjectile(
                projectileShootDownSystem_,
                *input.railPath,
                shootDownRequest);
        if (shootDown.accepted) {
            if(shootDown.appliedDamage==0) {
                CourseVfxCueDesc shield;shield.id="heavy_shell_deflect";shield.effectName="ice_impact";
                shield.hasWorldPosition=true;shield.worldPosition=Add(shootDown.worldHitPoint,Scale(shootDown.worldHitNormal,-shootDown.primaryRadius));shield.radius=.45f;
                shield.lifetime=.12f;shield.color={.65f,.88f,1,1};runtime.SpawnVfxCue(std::move(shield));
            }
            lastShotWorldPoint_ = shootDown.worldHitPoint;
            lastShotWorldNormal_ = shootDown.worldHitNormal;
            lastShotDistance_ = input.player.distance + shootDown.hitDistance;
            lastShotHasWorldHit_ = true;
            lastFrameStats_.enemyProjectilesShotDown+=projectileShootDownSystem_.Frame().projectilesDestroyed-destroyedBefore;
            ++lastFrameStats_.playerShotWorldHits;
            return;
        }
    }
    if (!aim->hasWorldHit || aim->hitKind == RailAimHitKind::None ||
        !Finite(aim->worldAimPoint) || !Finite(aim->worldAimNormal) ||
        !std::isfinite(aim->aimDistance) || aim->aimDistance < 0.0f ||
        aim->aimDistance > shot.range + 0.001f) {
        return;
    }

    // The tracer stops at physical cover even if that surface rejects damage.
    lastShotWorldPoint_=aim->worldAimPoint;
    WeaponHitRequest request{};
    request.shotId = shot.shotId;
    request.targetActorId = aim->hitActorId;
    request.sourceIndex = aim->hitSourceIndex;
    request.hitKind = aim->hitKind;
    request.damageType = shot.damageType;
    request.rayOrigin = aim->worldRayOrigin;
    request.rayDirection = direction;
    request.hitPoint = aim->worldAimPoint;
    request.hitNormal = aim->worldAimNormal;
    request.hitDistance = aim->aimDistance;
    request.baseDamage = shot.damage;
    if(request.hitKind==RailAimHitKind::Enemy && request.targetActorId!=0) {
        const bool fangHull=request.sourceIndex==UINT32_MAX &&
            request.targetActorId==input.fangHullCounterTargetActorId;
        const bool bonus=request.targetActorId==input.bonusTargetActorId &&
            std::isfinite(input.bonusDamageMultiplier);
        const float multiplier=fangHull ? kFangHullCounterDamageMultiplier :
            bonus ? (std::clamp)(input.bonusDamageMultiplier,1.0f,4.0f) : 1.0f;
        request.baseDamage*=multiplier;
        if(multiplier>1)request.counterTargetActorId=request.targetActorId;
    }
    ApplyWeaponHit(runtime, input.course, request, input.combatMount && input.combatMount->valid);

    if (!lastWeaponFeedbackResult_.accepted) {
        lastFrameStats_.playerShotStaleHits++;
        return;
    }

    if (aim->hitKind == RailAimHitKind::Enemy &&
        lastDamageResult_.damageApplied) {
        lastFrameStats_.playerShotEnemyHits++;
    } else if (aim->hitKind == RailAimHitKind::Obstacle &&
               lastDamageResult_.damageApplied) {
        lastFrameStats_.playerShotObstacleHits++;
    } else if (aim->hitKind == RailAimHitKind::TerrainPlacement ||
               aim->hitKind == RailAimHitKind::ProceduralTerrain) {
        lastFrameStats_.playerShotTerrainHits++;
    }

    lastFrameStats_.playerShotWorldHits++;
    const WeaponFeedbackEvent& feedback = lastWeaponFeedbackResult_.event;
    lastShotWorldPoint_ = feedback.worldPosition;
    lastShotWorldNormal_ = feedback.worldNormal;
    lastShotHitKind_ = feedback.hitKind;
    lastShotHitActorId_ = feedback.targetActorId;
    lastShotHasWorldHit_ = true;
    lastShotDistance_ = input.player.distance + aim->aimDistance;
}

void CourseCollisionSystem::AppendDebugDraw(
    ge3::debug::DebugDrawSystem& debugDraw,
    const RailPath& railPath) const {
    if (railPath.Length() <= 0.0f) {
        return;
    }

    const PlayerHitboxRuntimeState& hitbox = playerHitboxSystem_.State();
    if (!hitbox.initialized) return;
    const RailPathSample playerSample = railPath.Evaluate(hitbox.distance);
    const ge3::Vector3 playerCenter{
        playerSample.position.x + playerSample.right.x * hitbox.lateralOffset + playerSample.up.x * hitbox.verticalOffset,
        playerSample.position.y + playerSample.right.y * hitbox.lateralOffset + playerSample.up.y * hitbox.verticalOffset,
        playerSample.position.z + playerSample.right.z * hitbox.lateralOffset + playerSample.up.z * hitbox.verticalOffset,
    };
    const ge3::Vector4 playerColor =
        player_.invulnerabilityTime > 0.0f ?
            ge3::Vector4{1.0f, 0.35f, 0.15f, 1.0f} :
            ge3::Vector4{0.2f, 1.0f, 0.75f, 1.0f};
    debugDraw.AddCircle(
        playerCenter,
        playerSample.right,
        playerSample.up,
        hitbox.nearMissOuterRadius,
        {0.18f, 0.62f, 1.0f, 0.28f},
        32);
    debugDraw.AddCircle(
        playerCenter,
        playerSample.right,
        playerSample.up,
        hitbox.hurtRadius,
        playerColor,
        24);
}

void CourseCollisionSystem::LogFrameStats(const CourseCollisionFrameStats& stats) const {
    if (stats.enemyBulletHits == 0 &&
        stats.obstacleHits == 0 &&
        stats.playerNearMisses == 0 &&
        stats.playerShotWorldHits == 0 &&
        stats.playerShotStaleHits == 0 &&
        stats.playerShotEnemyHits == 0 &&
        stats.playerShotObstacleHits == 0 &&
        stats.enemyProjectilesShotDown == 0 &&
        stats.enemyAttacksInterrupted == 0) {
        return;
    }

    std::ostringstream line;
    line << "[CourseCollision] playerHp=" << player_.hitPoints
         << " damage=" << stats.playerDamage
         << " enemyBulletHits=" << stats.enemyBulletHits
         << " nearMisses=" << stats.playerNearMisses
         << " obstacleHits=" << stats.obstacleHits
         << " shots=" << stats.playerShotsFired
         << " worldShotHits=" << stats.playerShotWorldHits
         << " enemyShotHits=" << stats.playerShotEnemyHits
         << " obstacleShotHits=" << stats.playerShotObstacleHits
         << " terrainShotHits=" << stats.playerShotTerrainHits
         << " staleShotHits=" << stats.playerShotStaleHits
         << " projectilesShotDown=" << stats.enemyProjectilesShotDown
         << " attacksInterrupted=" << stats.enemyAttacksInterrupted
         << "\n";
    OutputDebugStringA(line.str().c_str());
    std::ofstream log = app::OpenRotatingLog("logs/course_collision.log");
    if (log) {
        log << line.str();
    }
}
