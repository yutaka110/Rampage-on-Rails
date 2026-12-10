#include "WeaponFeedbackSystem.h"
#include "RailRouteHazards.h"

#include "CourseSpawnRuntime.h"
#include "RailGroundBatteryAttack.h"
#include "RailPrimaryKillPresentation.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>

namespace {
bool Finite(const ge3::Vector3& value) {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

float LengthSquared(const ge3::Vector3& value) {
    return value.x * value.x + value.y * value.y + value.z * value.z;
}

bool PayloadMatchesDamage(
    const WeaponHitRequest& request,
    const DamageResult& damage) {
    if (request.shotId == 0 || request.shotId != damage.shotId ||
        request.targetActorId != damage.targetActorId ||
        request.hitKind != damage.hitKind || request.damageType != damage.damageType ||
        !Finite(request.hitPoint) || !Finite(request.hitNormal) ||
        LengthSquared(request.hitNormal) <= 0.000001f ||
        !std::isfinite(request.baseDamage) || request.baseDamage < 0.0f ||
        !std::isfinite(damage.requestedDamage) || damage.requestedDamage < 0.0f ||
        !std::isfinite(damage.appliedDamage) || damage.appliedDamage < 0.0f ||
        !std::isfinite(damage.remainingHitPoints) || damage.remainingHitPoints < 0.0f) {
        return false;
    }
    const float damageTolerance = (std::max)(0.001f, request.baseDamage * 0.001f);
    if (std::fabs(request.baseDamage - damage.requestedDamage) > damageTolerance ||
        damage.appliedDamage > damage.requestedDamage + damageTolerance ||
        (damage.damageApplied != (damage.appliedDamage > 0.0f)) ||
        (damage.destroyed && !damage.damageApplied) ||
        (damage.weakPointHit && !damage.damageApplied) ||
        (damage.blocked && damage.damageApplied) ||
        (damage.shieldHit && (!damage.blocked || damage.damageApplied || damage.destroyed ||
            !Finite(damage.surfacePosition) || !Finite(damage.surfaceNormal) || LengthSquared(damage.surfaceNormal)<.0001f ||
            !std::isfinite(damage.shieldDamage) || damage.shieldDamage<0 || damage.shieldDamage>damage.requestedDamage+.001f ||
            !std::isfinite(damage.remainingShield) || damage.remainingShield<0 ||
            damage.shieldBroken!=(damage.remainingShield<=0)))) {
        return false;
    }
    return true;
}

HitFeedbackKind ResolveFeedbackKind(const DamageResult& damage) {
    if (damage.destroyed) {
        return HitFeedbackKind::kDestroyed;
    }
    if (damage.blocked || damage.rejectReason == DamageRejectReason::kIndestructible) {
        return HitFeedbackKind::kBlocked;
    }
    if (damage.weakPointHit && damage.damageApplied) {
        return HitFeedbackKind::kWeakPointHit;
    }
    if (damage.armorReduced && damage.damageApplied) {
        return HitFeedbackKind::kArmorHit;
    }
    if (damage.damageApplied) {
        return HitFeedbackKind::kNormalHit;
    }
    if (damage.requestAccepted && damage.targetResolved &&
        damage.rejectReason == DamageRejectReason::kNone) {
        return HitFeedbackKind::kArmorHit;
    }
    return HitFeedbackKind::kNone;
}

ge3::Vector4 DamageTypeColor(WeaponDamageType damageType) {
    switch (damageType) {
    case WeaponDamageType::kKinetic: return {1.0f, 0.70f, 0.26f, 0.90f};
    case WeaponDamageType::kEnergy: return {0.56f, 0.92f, 1.0f, 0.90f};
    case WeaponDamageType::kExplosive: return {1.0f, 0.42f, 0.12f, 0.94f};
    case WeaponDamageType::kIce: return {0.48f, 0.86f, 1.0f, 0.92f};
    }
    return {1.0f, 1.0f, 1.0f, 0.90f};
}

struct DamageScaledValue {
    float base;
    float damageScale = 0.0f;

    float ScaleWithDamage(float damageIntensity) const {
        return damageScale == 0.0f ? base : base + damageIntensity * damageScale;
    }
};

struct WeaponFeedbackProfile {
    HitFeedbackKind kind;
    DamageScaledValue intensity;
    float hudDuration;
    DamageScaledValue cameraShake;
    std::optional<DamageScaledValue> hitStopSeconds;
    std::optional<DamageScaledValue> controllerLowFrequency;
    DamageScaledValue controllerHighFrequency;
    const char* impactCueId;
    const char* impactEffectName;
    const char* iceImpactEffectName = nullptr;
    const char* audioCueId;
    std::optional<ge3::Vector4> impactColor;
    DamageScaledValue impactRadius;
    float impactLifetime;
};

constexpr WeaponFeedbackProfile kWeaponFeedbackProfiles[]{
    {
        .kind = HitFeedbackKind::kBlocked,
        .intensity = {0.34f},
        .hudDuration = 0.12f,
        .cameraShake = {0.14f},
        .hitStopSeconds = DamageScaledValue{0.0f},
        .controllerLowFrequency = DamageScaledValue{0.18f},
        .controllerHighFrequency = {0.34f},
        .impactCueId = "weapon_feedback_blocked",
        .impactEffectName = "hit_plane_burst",
        .audioCueId = "weapon_impact_blocked",
        .impactColor = ge3::Vector4{1.0f, 0.62f, 0.18f, 0.88f},
        .impactRadius = {0.78f},
        .impactLifetime = 0.32f,
    }, {
        .kind = HitFeedbackKind::kNormalHit,
        .intensity = {0.45f, 0.25f},
        .hudDuration = 0.18f,
        .cameraShake = {0.20f, 0.10f},
        .hitStopSeconds = DamageScaledValue{0.015f, 0.015f},
        .controllerLowFrequency = DamageScaledValue{0.22f, 0.16f},
        .controllerHighFrequency = {0.48f, 0.18f},
        .impactCueId = "weapon_feedback_hit",
        .impactEffectName = "hit_ring",
        .iceImpactEffectName = "ice_impact",
        .audioCueId = "weapon_impact_confirmed",
        .impactRadius = {0.62f, 0.18f},
        .impactLifetime = 0.44f,
    }, {
        .kind = HitFeedbackKind::kWeakPointHit,
        .intensity = {0.82f},
        .hudDuration = 0.20f,
        .cameraShake = {0.36f},
        .hitStopSeconds = DamageScaledValue{0.045f},
        .controllerLowFrequency = DamageScaledValue{0.52f},
        .controllerHighFrequency = {0.82f},
        .impactCueId = "weapon_feedback_weak_point",
        .impactEffectName = "hit_ring",
        .audioCueId = "weapon_impact_weak_point",
        .impactColor = ge3::Vector4{1.0f, 0.90f, 0.24f, 0.96f},
        .impactRadius = {0.92f},
        .impactLifetime = 0.52f,
    }, {
        .kind = HitFeedbackKind::kArmorHit,
        .intensity = {0.28f},
        .hudDuration = 0.13f,
        .cameraShake = {0.12f},
        .controllerHighFrequency = {0.28f},
        .impactCueId = "weapon_feedback_armor",
        .impactEffectName = "hit_plane_burst",
        .audioCueId = "weapon_impact_armor",
        .impactColor = ge3::Vector4{0.72f, 0.76f, 0.82f, 0.86f},
        .impactRadius = {0.70f},
        .impactLifetime = 0.30f,
    }, {
        .kind = HitFeedbackKind::kDestroyed,
        .intensity = {1.0f},
        .hudDuration = 0.40f,
        .cameraShake = {0.48f, 0.16f},
        .hitStopSeconds = DamageScaledValue{0.055f, 0.025f},
        .controllerLowFrequency = DamageScaledValue{0.82f},
        .controllerHighFrequency = {0.74f},
        .impactCueId = "weapon_feedback_destroyed",
        .impactEffectName = "hit_ring",
        .audioCueId = "weapon_impact_destroyed",
        .impactColor = ge3::Vector4{1.0f, 0.82f, 0.30f, 0.98f},
        .impactRadius = {1.18f},
        .impactLifetime = 0.70f,
    },
};

void ConfigurePresentation(WeaponFeedbackEvent& event) {
    event.impactColor = DamageTypeColor(event.damageType);
    const auto profile = std::ranges::find(
        kWeaponFeedbackProfiles, event.feedbackKind, &WeaponFeedbackProfile::kind);
    if (profile == std::ranges::end(kWeaponFeedbackProfiles)) {
        return;
    }

    const float damageIntensity = (std::clamp)(event.appliedDamage / 40.0f, 0.0f, 1.0f);
    event.intensity = profile->intensity.ScaleWithDamage(damageIntensity);
    event.hudDuration = profile->hudDuration;
    event.cameraShake = profile->cameraShake.ScaleWithDamage(damageIntensity);
    if (profile->hitStopSeconds) {
        event.hitStopSeconds = profile->hitStopSeconds->ScaleWithDamage(damageIntensity);
    }
    if (profile->controllerLowFrequency) {
        event.controllerLowFrequency = profile->controllerLowFrequency->ScaleWithDamage(damageIntensity);
    }
    event.controllerHighFrequency = profile->controllerHighFrequency.ScaleWithDamage(damageIntensity);
    event.impactCueId = profile->impactCueId;
    event.impactEffectName = event.damageType == WeaponDamageType::kIce && profile->iceImpactEffectName
        ? profile->iceImpactEffectName : profile->impactEffectName;
    event.audioCueId = profile->audioCueId;
    if (profile->impactColor) {
        event.impactColor = *profile->impactColor;
    }
    event.impactRadius = profile->impactRadius.ScaleWithDamage(damageIntensity);
    event.impactLifetime = profile->impactLifetime;
    event.showHitMarker = true;
}

void SpawnImpactVfx(CourseSpawnRuntime& runtime, const WeaponFeedbackEvent& event) {
    CourseVfxCueDesc cue{};
    cue.id = event.impactCueId;
    cue.effectName = event.impactEffectName;
    cue.payload = "shotId=" + std::to_string(event.shotId) +
        ";feedback=" + ToHitFeedbackKindString(event.feedbackKind);
    cue.radius = event.impactRadius;
    cue.lifetime = event.impactLifetime;
    cue.color = event.impactColor;
    cue.worldPosition = event.worldPosition;
    cue.hasWorldPosition = true;
    runtime.SpawnVfxCue(std::move(cue));
}
} // namespace

void WeaponFeedbackSystem::Reset() {
    processedShotOrder_.clear();
    processedShotIds_.clear();
    recentEvents_.clear();
    lastResult_ = {};
    lastAcceptedEvent_ = {};
    hitMarkerTimeRemaining_ = 0.0f;
    nextSequence_ = 1;
    acceptedEventCount_ = 0;
    duplicateEventCount_ = 0;
}

void WeaponFeedbackSystem::Update(float deltaTime) {
    const float dt = std::isfinite(deltaTime) ? (std::max)(0.0f, deltaTime) : 0.0f;
    hitMarkerTimeRemaining_ = (std::max)(0.0f, hitMarkerTimeRemaining_ - dt);
}

bool WeaponFeedbackSystem::RememberShot(uint64_t shotId) {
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

WeaponFeedbackDispatchResult WeaponFeedbackSystem::Submit(
    CourseSpawnRuntime& runtime,
    const WeaponHitRequest& request,
    const DamageResult& damageResult) {
    return Submit(runtime, request, damageResult, false);
}

WeaponFeedbackDispatchResult WeaponFeedbackSystem::Submit(
    CourseSpawnRuntime& runtime,
    const WeaponHitRequest& request,
    const DamageResult& damageResult,
    bool nativePrimaryImpact) {
    WeaponFeedbackDispatchResult result{};
    if (!PayloadMatchesDamage(request, damageResult)) {
        result.rejectReason = WeaponFeedbackRejectReason::kInvalidPayload;
        lastResult_ = result;
        return result;
    }
    if (damageResult.duplicate ||
        damageResult.rejectReason == DamageRejectReason::kDuplicateShot ||
        processedShotIds_.contains(damageResult.shotId)) {
        ++duplicateEventCount_;
        result.rejectReason = WeaponFeedbackRejectReason::kDuplicateShot;
        result.duplicate = true;
        lastResult_ = result;
        return result;
    }
    if (!damageResult.requestAccepted) {
        result.rejectReason = WeaponFeedbackRejectReason::kDamageRejected;
        lastResult_ = result;
        return result;
    }
    if (!damageResult.targetResolved ||
        damageResult.rejectReason == DamageRejectReason::kTargetNotFound ||
        damageResult.rejectReason == DamageRejectReason::kTargetAlreadyDestroyed) {
        result.rejectReason = WeaponFeedbackRejectReason::kUnresolvedTarget;
        lastResult_ = result;
        return result;
    }

    const HitFeedbackKind feedbackKind = ResolveFeedbackKind(damageResult);
    if (feedbackKind == HitFeedbackKind::kNone) {
        result.rejectReason = WeaponFeedbackRejectReason::kNoFeedback;
        lastResult_ = result;
        return result;
    }
    if (!RememberShot(damageResult.shotId)) {
        ++duplicateEventCount_;
        result.rejectReason = WeaponFeedbackRejectReason::kDuplicateShot;
        result.duplicate = true;
        lastResult_ = result;
        return result;
    }

    WeaponFeedbackEvent& event = result.event;
    event.sequence = nextSequence_++;
    if (nextSequence_ == 0) {
        nextSequence_ = 1;
    }
    event.shotId = damageResult.shotId;
    event.targetActorId = damageResult.targetActorId;
    event.hitKind = damageResult.hitKind;
    event.damageType = damageResult.damageType;
    event.feedbackKind = feedbackKind;
    event.worldPosition = request.hitPoint;
    event.worldNormal = request.hitNormal;
    event.incomingDirection = request.rayDirection;
    event.requestedDamage = damageResult.requestedDamage;
    event.appliedDamage = damageResult.appliedDamage;
    // Rear panels break as a binary state and have no numeric durability.
    if (!damageResult.rearPanelBroken) {
        event.durabilityDamage = damageResult.shieldHit
            ? damageResult.shieldDamage : damageResult.appliedDamage;
    }
    event.remainingHitPoints = damageResult.remainingHitPoints;
    event.blocked = damageResult.blocked;
    event.weakPoint = damageResult.weakPointHit;
    event.destroyed = damageResult.destroyed;
    event.lockOnContact = request.lockOnContact && damageResult.damageApplied;
    ConfigurePresentation(event);
    if(event.hitKind==RailAimHitKind::kObstacle && event.appliedDamage>0 &&
        std::any_of(runtime.Obstacles().begin(),runtime.Obstacles().end(),[&](const auto& o) {
            return o.actorId==event.targetActorId && RailRouteHazards::IsBarricade(o);
        })) {
        event.impactEffectName="hit_plane_burst";
        event.impactColor={1,.72f,.38f,.68f};
        event.impactRadius=event.destroyed?1.6f:.55f;
        event.impactLifetime=event.destroyed?.30f:.14f;
    }
    if(!request.lockOnContact && event.damageType==WeaponDamageType::kEnergy && event.hitKind==RailAimHitKind::kEnemy &&
        (feedbackKind==HitFeedbackKind::kNormalHit || feedbackKind==HitFeedbackKind::kArmorHit)) {
        // The route battery's steel casing has its own contact material. This
        // leaves the damage result, hit stop and shake of the accepted hit intact.
        const bool plated=feedbackKind==HitFeedbackKind::kArmorHit ||
            std::any_of(runtime.Enemies().begin(),runtime.Enemies().end(),[&](const auto& actor){
                return actor.actorId==event.targetActorId && RailGroundBattery::IsBattery(actor.desc.actorAssetId);
            });
        if(plated) {
            event.impactCueId="weapon_feedback_armor";
            event.audioCueId="weapon_impact_armor";
            event.impactEffectName="hit_plane_burst";
        }
        event.impactColor=plated?ge3::Vector4{1.0f,.73f,.39f,.45f}:ge3::Vector4{.54f,.92f,1.0f,.48f};
        event.impactRadius=plated?.44f:.42f;
        event.impactLifetime=plated?.15f:.12f;
    }
    event.shieldHit=damageResult.shieldHit;event.shieldBroken=damageResult.shieldBroken;
    if(event.shieldHit) {
        // The shield owns its localized ripple/fracture; never report a hull
        // hit, kill, ice freeze or long orange world impact for an absorbed shot.
        event.worldPosition=damageResult.surfacePosition;event.worldNormal=damageResult.surfaceNormal;
        event.impactColor={.18f,.85f,1,.9f};event.impactEffectName.clear();
        event.impactCueId=event.shieldBroken?"energy_shield_break":"energy_shield_hit";
        event.audioCueId=request.lockOnContact?"energy_shield_lock_block":event.impactCueId;event.hitStopSeconds=0;
        event.cameraShake=event.shieldBroken?.20f:0;
        event.intensity=event.shieldBroken?.75f:.25f;
        event.hudDuration=event.shieldBroken?.22f:request.lockOnContact?.24f:.08f;
    }

    const bool droneCoreBreak=event.destroyed && event.hitKind==RailAimHitKind::kEnemy &&
        std::any_of(runtime.Enemies().begin(),runtime.Enemies().end(),[&](const auto& actor) {
            return actor.actorId==event.targetActorId && actor.desc.meshId=="twin_shield_hull";
        });
    if(droneCoreBreak || event.lockOnContact) {
        // Lock arrival owns the short contact; Defeated owns the core cut.
        // Neither should be covered by the old long yellow contact ring.
        event.impactCueId=droneCoreBreak ? "weapon_feedback_drone_core_break" : "weapon_feedback_lock_contact";
        event.impactEffectName.clear();
        event.hudDuration=0.18f;
    }
    const bool primaryTerrain=nativePrimaryImpact && !request.lockOnContact &&
        event.damageType==WeaponDamageType::kEnergy &&
        (event.hitKind==RailAimHitKind::kProceduralTerrain || event.hitKind==RailAimHitKind::kTerrainPlacement);
    if(primaryTerrain) {
        // The visible bolt arrival owns the surface response. Scenery is not a
        // confirmed enemy hit and must not add a marker or camera impulse.
        event.intensity=event.cameraShake=event.hitStopSeconds=event.hudDuration=0;
        event.controllerLowFrequency=event.controllerHighFrequency=0;
        event.showHitMarker=false;event.impactEffectName.clear();
        event.impactCueId="weapon_feedback_world_surface";
        event.audioCueId.clear();
    }
    const bool spawnImpact=!primaryTerrain && !droneCoreBreak && !event.lockOnContact && !event.shieldHit &&
        !(nativePrimaryImpact && (RailPrimaryContact::Matches(event) || RailPrimaryKill::Matches(event)));
    if(spawnImpact) SpawnImpactVfx(runtime, event);
    result.accepted = true;
    result.vfxSpawned = spawnImpact;
    ++acceptedEventCount_;
    lastAcceptedEvent_ = event;
    recentEvents_.push_back(event);
    while (recentEvents_.size() > kEventHistoryCapacity) {
        recentEvents_.pop_front();
    }
    hitMarkerTimeRemaining_ = event.showHitMarker ? event.hudDuration : 0.0f;
    lastResult_ = result;
    return result;
}

float WeaponFeedbackSystem::HitMarkerNormalizedTime() const {
    if (lastAcceptedEvent_.hudDuration <= 0.0f) {
        return 0.0f;
    }
    return (std::clamp)(
        hitMarkerTimeRemaining_ / lastAcceptedEvent_.hudDuration,
        0.0f,
        1.0f);
}

const char* ToHitFeedbackKindString(HitFeedbackKind kind) {
    switch (kind) {
    case HitFeedbackKind::kNone: return "None";
    case HitFeedbackKind::kBlocked: return "Blocked";
    case HitFeedbackKind::kNormalHit: return "Normal Hit";
    case HitFeedbackKind::kWeakPointHit: return "Weak Point Hit";
    case HitFeedbackKind::kArmorHit: return "Armor Hit";
    case HitFeedbackKind::kDestroyed: return "Destroyed";
    }
    return "Unknown";
}

const char* ToWeaponFeedbackRejectReasonString(WeaponFeedbackRejectReason reason) {
    switch (reason) {
    case WeaponFeedbackRejectReason::kNone: return "None";
    case WeaponFeedbackRejectReason::kInvalidPayload: return "Invalid Payload";
    case WeaponFeedbackRejectReason::kDamageRejected: return "Damage Rejected";
    case WeaponFeedbackRejectReason::kUnresolvedTarget: return "Unresolved Target";
    case WeaponFeedbackRejectReason::kDuplicateShot: return "Duplicate Shot";
    case WeaponFeedbackRejectReason::kNoFeedback: return "No Feedback";
    }
    return "Unknown";
}
