#include <cstdint>
#include "RailTurretGeometry.h"
#include "RailGroundBatteryAttack.h"
#include "RailRouteHazards.h"
#include "EnemyCombatPresentationBridge.h"
#include "RailEnemyEnergyPalette.h"
#include "RailCavernLightning.h"
#include "RailCavernVortexCharge.h"
#include "RailBatteryThermalPresentation.h"
#include "RailPrimaryKillPresentation.h"
#include "RailEnemyCrashVisual.h"
#include "RailLockVolley.h"

#include "CourseSpawnRuntime.h"
#include "RailRearPursuitRules.h"
#include "EnemyEncounterReadabilityDirector.h"
#include "../diagnostics/DebugDrawSystem.h"

#include <algorithm>
#include <cmath>

namespace {
constexpr float kPi = 3.14159265358979323846f;

float Saturate(float value) noexcept {
    return (std::clamp)(value, 0.0f, 1.0f);
}

float SmoothStep(float value) noexcept {
    const float t = Saturate(value);
    return t * t * (3.0f - 2.0f * t);
}

float EaseOutBack(float value) noexcept {
    const float t = Saturate(value) - 1.0f;
    constexpr float kOvershoot = 1.70158f;
    return 1.0f + (kOvershoot + 1.0f) * t * t * t +
        kOvershoot * t * t;
}

float PhaseDuration(
    EnemyCombatPhase phase,
    const EnemyCombatDefinition& definition) noexcept {
    switch (phase) {
    case EnemyCombatPhase::kSpawning: return definition.spawnDurationSeconds;
    case EnemyCombatPhase::kEngaging: return definition.engageDurationSeconds;
    case EnemyCombatPhase::kTelegraphing: return definition.telegraphLeadSeconds;
    case EnemyCombatPhase::kAttacking: return definition.attackCommitSeconds;
    case EnemyCombatPhase::kRecovering: return definition.recoverySeconds;
    case EnemyCombatPhase::kHitReact: return definition.hitReactSeconds;
    case EnemyCombatPhase::kDying: return definition.deathDurationSeconds;
    case EnemyCombatPhase::kRetired: return 0.0f;
    }
    return 0.0f;
}

EnemyCombatAnimationState ResolveAnimation(EnemyCombatPhase phase) noexcept {
    switch (phase) {
    case EnemyCombatPhase::kSpawning: return EnemyCombatAnimationState::kSpawn;
    case EnemyCombatPhase::kEngaging: return EnemyCombatAnimationState::kEngage;
    case EnemyCombatPhase::kTelegraphing: return EnemyCombatAnimationState::kTelegraph;
    case EnemyCombatPhase::kAttacking: return EnemyCombatAnimationState::kAttack;
    case EnemyCombatPhase::kRecovering: return EnemyCombatAnimationState::kRecover;
    case EnemyCombatPhase::kHitReact: return EnemyCombatAnimationState::kHitReact;
    case EnemyCombatPhase::kDying: return EnemyCombatAnimationState::kDeath;
    case EnemyCombatPhase::kRetired: return EnemyCombatAnimationState::kHidden;
    }
    return EnemyCombatAnimationState::kHidden;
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

float Dot(ge3::Vector3 a, ge3::Vector3 b) noexcept {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

float Length(ge3::Vector3 value) noexcept {
    return std::sqrt(Dot(value, value));
}

const CourseEnemyActor* FindEnemy(
    const CourseSpawnRuntime& runtime,
    uint32_t actorId) noexcept {
    for (const CourseEnemyActor& actor : runtime.Enemies()) {
        if (actor.actorId == actorId) return &actor;
    }
    return nullptr;
}

ge3::Vector3 ResolveWorldPosition(
    const CourseEnemyActor& actor,
    const RailPath& railPath) noexcept {
    const RailPathSample sample = railPath.Evaluate(
        actor.desc.spawnDistance + actor.desc.distanceOffset);
    return Add(
        Add(sample.position, Scale(sample.right, actor.desc.lateralOffset)),
        Scale(sample.up, actor.desc.verticalOffset));
}

void ApplyProceduralAnimation(
    EnemyCombatActorPresentation& output,
    const CourseEnemyActor& actor,
    const EnemyCombatPresentationSettings& settings) noexcept {
    const EnemyCombatRuntimeState& state = actor.combatState;
    const float duration = PhaseDuration(state.phase, actor.combatDefinition);
    const float progress = duration > 0.0f
        ? Saturate(state.phaseElapsedSeconds / duration)
        : 0.0f;
    const float pulse = std::sin(progress * kPi);
    const bool individualHover = actor.desc.meshId == "twin_shield_hull" &&
        actor.behaviorDefinition.maintainForwardEngagementBand &&
        !actor.behaviorDefinition.choreographedAttackPass;
    const float ambientPhase = individualHover
        ? actor.behaviorState.hoverMotionSeconds * (0.8f +
            0.22f * std::sin(actor.behaviorState.deterministicPhase)) +
            actor.behaviorState.deterministicPhase
        : actor.age * 3.2f + static_cast<float>(actor.actorId % 11u) * 0.43f;

    output.actorId = actor.actorId;
    output.animation = ResolveAnimation(state.phase);
    output.animationNormalizedTime = progress;
    output.visible = state.phase != EnemyCombatPhase::kRetired &&
        state.presentationAlpha > 0.001f;
    output.scaleMultiplier = 1.0f;
    output.bodyScale = {1.0f, 1.0f, 1.0f};
    output.materialColor = {1.0f, 1.0f, 1.0f, state.presentationAlpha};
    output.coreColor = {0.30f, 0.92f, 1.0f, state.presentationAlpha};
    output.flashStrength = Saturate(state.hitFlash);
    output.emissiveStrength = 0.35f;
    output.silhouetteSpread = settings.dronePodSpread;
    output.contrastBackdropStrength = 0.28f;
    output.commercialSilhouette =
        actor.combatDefinition.commercialStateMachine;
    output.sourceCombatRevision = state.revision;
    output.sourceBehaviorRevision = actor.behaviorState.revision;
    output.sourceAttackRevision = actor.attackState.revision;
    output.attackTokenReserved = actor.attackState.tokenReserved;
    output.attackCommittedThisFrame = actor.attackState.committedThisFrame;

    switch (state.phase) {
    case EnemyCombatPhase::kSpawning: {
        const float reveal = SmoothStep(progress);
        const float arrival = EaseOutBack(progress);
        const float spawnAlpha = (std::max)(
            settings.minimumSpawnAlpha,
            settings.minimumSpawnAlpha +
                (1.0f - settings.minimumSpawnAlpha) * reveal);
        output.visible = true;
        output.verticalOffset = -(1.0f - reveal) * 0.82f;
        output.rotationOffset.y = (1.0f - reveal) * 0.56f;
        output.rotationOffset.z = (1.0f - reveal) * -0.18f;
        output.scaleMultiplier = 0.82f + arrival * 0.18f;
        output.bodyScale = {
            0.68f + reveal * 0.32f,
            1.42f - reveal * 0.42f,
            0.74f + reveal * 0.26f};
        output.silhouetteSpread = settings.dronePodSpread *
            (0.56f + reveal * 0.44f);
        output.materialColor = {0.34f, 0.82f, 1.0f, spawnAlpha};
        output.coreColor = {0.82f, 0.98f, 1.0f, spawnAlpha};
        output.emissiveStrength = 3.4f - reveal * 2.1f;
        output.contrastBackdropStrength = 0.34f + reveal * 0.12f;
        break;
    }
    case EnemyCombatPhase::kEngaging:
        output.verticalOffset = std::sin(ambientPhase) *
            settings.idleBobAmplitude * progress;
        output.rotationOffset.z = std::sin(progress * kPi * 2.0f) * 0.055f;
        output.bodyScale = {
            1.0f + pulse * 0.06f,
            1.0f - pulse * 0.08f,
            1.0f + pulse * 0.04f};
        output.coreColor = {0.34f, 0.88f, 1.0f, state.presentationAlpha};
        output.emissiveStrength = 0.75f + pulse * 0.55f;
        output.contrastBackdropStrength = 0.42f;
        break;
    case EnemyCombatPhase::kTelegraphing: {
        const float heartbeat = 0.5f + 0.5f * std::sin(ambientPhase * 5.6f);
        output.weaponCharge = Saturate(0.18f + progress * 0.70f + heartbeat * 0.12f);
        output.verticalOffset = std::sin(ambientPhase) * settings.idleBobAmplitude;
        output.forwardOffset = -output.weaponCharge * 0.12f;
        output.rotationOffset.x = -output.weaponCharge * 0.085f;
        output.scaleMultiplier = 1.0f +
            output.weaponCharge * settings.telegraphPulseStrength;
        output.bodyScale = {
            1.0f + output.weaponCharge * 0.12f,
            1.0f - output.weaponCharge * 0.07f,
            1.0f + output.weaponCharge * 0.09f};
        output.materialColor = {
            1.0f,
            0.68f + 0.18f * heartbeat,
            0.30f + 0.18f * heartbeat,
            state.presentationAlpha};
        output.coreColor = {1.0f, 0.90f, 0.42f, state.presentationAlpha};
        output.emissiveStrength = 1.2f + output.weaponCharge * 2.8f;
        output.contrastBackdropStrength =
            0.54f + output.weaponCharge * 0.30f;
        break;
    }
    case EnemyCombatPhase::kAttacking: {
        // The muzzle frame must carry the strongest silhouette change.  A pure
        // sin(progress * pi) envelope starts at zero and made the exact shot
        // frame look neutral even though the projectile and flash had fired.
        const float shotKick = 1.0f - progress;
        output.forwardOffset =
            -(shotKick * 0.72f + pulse * 0.28f) * settings.attackRecoilDistance;
        output.rotationOffset.x =
            -(shotKick * 0.08f + pulse * 0.04f);
        output.scaleMultiplier = 1.0f + shotKick * 0.05f + pulse * 0.03f;
        output.bodyScale = {
            1.0f - shotKick * 0.08f - pulse * 0.02f,
            1.0f - shotKick * 0.06f - pulse * 0.02f,
            1.0f + shotKick * 0.24f + pulse * 0.08f};
        output.materialColor = {1.0f, 0.58f, 0.30f, state.presentationAlpha};
        output.coreColor = {1.0f, 1.0f, 0.86f, state.presentationAlpha};
        output.weaponCharge = 1.0f - progress;
        output.emissiveStrength = 4.8f * (1.0f - progress) + 0.8f;
        output.contrastBackdropStrength = 0.90f;
        break;
    }
    case EnemyCombatPhase::kRecovering:
        output.verticalOffset = std::sin(ambientPhase) * settings.idleBobAmplitude;
        output.rotationOffset.x = std::sin(progress * kPi) * 0.045f;
        output.bodyScale = {
            1.0f + pulse * 0.04f,
            1.0f + pulse * 0.07f,
            1.0f - pulse * 0.10f};
        output.weaponCharge = (1.0f - progress) * 0.28f;
        output.coreColor = {0.74f, 0.80f, 1.0f, state.presentationAlpha};
        output.contrastBackdropStrength = 0.48f;
        break;
    case EnemyCombatPhase::kHitReact: {
        const float decay = 1.0f - progress;
        output.lateralOffset = std::sin(progress * kPi * 7.0f) *
            settings.hitShakeAmplitude * decay;
        output.rotationOffset.z = output.lateralOffset * 0.32f;
        output.scaleMultiplier = 1.0f - pulse * 0.08f;
        output.bodyScale = {
            0.82f + progress * 0.18f,
            1.14f - progress * 0.14f,
            0.90f + progress * 0.10f};
        output.materialColor = {
            1.0f,
            1.0f - output.flashStrength * 0.76f,
            1.0f - output.flashStrength * 0.88f,
            state.presentationAlpha};
        output.coreColor = {1.0f, 1.0f, 1.0f, state.presentationAlpha};
        output.emissiveStrength = 4.5f * decay;
        output.contrastBackdropStrength = 0.78f * decay + 0.42f;
        break;
    }
    case EnemyCombatPhase::kDying:
        output.verticalOffset = -state.deathProgress * settings.deathDropDistance;
        output.rotationOffset.z = state.deathProgress * 2.2f;
        output.rotationOffset.x = state.deathProgress * 0.55f;
        output.scaleMultiplier = (1.0f + pulse * 0.12f) *
            (1.0f - SmoothStep(state.deathProgress) * 0.88f);
        output.bodyScale = {
            1.0f + pulse * 0.32f,
            1.0f - state.deathProgress * 0.42f,
            1.0f + pulse * 0.18f};
        output.silhouetteSpread = settings.dronePodSpread *
            (1.0f + state.deathProgress * 0.46f);
        output.materialColor = {
            1.0f,
            0.48f * (1.0f - state.deathProgress),
            0.14f,
            state.presentationAlpha};
        output.coreColor = {1.0f, 0.82f, 0.22f, state.presentationAlpha};
        output.emissiveStrength = 2.0f + (1.0f - state.deathProgress) * 3.0f;
        output.contrastBackdropStrength = 0.94f;
        break;
    case EnemyCombatPhase::kRetired:
        output.visible = false;
        output.scaleMultiplier = 0.0f;
        output.bodyScale = {};
        output.materialColor.w = 0.0f;
        output.coreColor.w = 0.0f;
        output.contrastBackdropStrength = 0.0f;
        break;
    }
    if (actor.behaviorDefinition.choreographedAttackPass &&
        state.phase != EnemyCombatPhase::kSpawning &&
        state.phase != EnemyCombatPhase::kHitReact &&
        state.phase != EnemyCombatPhase::kDying &&
        state.phase != EnemyCombatPhase::kRetired) {
        // Combat may remain in Telegraphing while waiting for an admitted
        // Behavior intent. Waiting escorts must not look like charging guns.
        const EnemyBehaviorRuntimeState& behavior = actor.behaviorState;
        output.animation = EnemyCombatAnimationState::kEngage;
        output.forwardOffset = 0.0f;
        output.lateralOffset = 0.0f;
        output.verticalOffset = 0.0f;
        output.rotationOffset = {};
        output.bodyScale = {1.0f, 1.0f, 1.0f};
        output.scaleMultiplier = 1.0f;
        output.materialColor = {0.60f, 0.78f, 0.94f, state.presentationAlpha};
        output.coreColor = {1.0f, 0.48f, 0.12f, state.presentationAlpha};
        output.weaponCharge = 0.0f;
        output.emissiveStrength = 0.50f;
        output.silhouetteSpread = settings.dronePodSpread;
        output.contrastBackdropStrength = 0.48f;
        if (behavior.state == EnemyBehaviorState::kAiming ||
            behavior.state == EnemyBehaviorState::kRequestingAttack) {
            const float pose = behavior.state == EnemyBehaviorState::kAiming
                ? SmoothStep(behavior.stateElapsedSeconds /
                    actor.behaviorDefinition.aimingDurationSeconds) : 1.0f;
            const float charge = behavior.state == EnemyBehaviorState::kRequestingAttack &&
                actor.attackState.tokenReserved
                ? Saturate(1.0f - behavior.attackTimeRemaining /
                    (std::max)(0.05f, actor.behaviorDefinition.attackLeadSeconds))
                : 0.0f;
            output.animation = EnemyCombatAnimationState::kTelegraph;
            output.animationNormalizedTime = charge;
            output.rotationOffset.x = -0.12f * pose;
            output.bodyScale = {1.0f + 0.12f * pose,
                1.0f - 0.14f * pose, 1.0f + 0.10f * pose};
            output.silhouetteSpread *= 1.0f + 0.18f * pose;
            output.weaponCharge = 0.08f * pose + 0.92f * charge;
            output.coreColor = {1.0f, 0.38f + 0.60f * charge,
                0.06f + 0.76f * charge, state.presentationAlpha};
            output.emissiveStrength = 0.8f + charge * 3.6f;
            output.contrastBackdropStrength = 0.62f + charge * 0.20f;
        } else if (behavior.state == EnemyBehaviorState::kEvading) {
            const float recoil = 1.0f - Saturate(behavior.stateElapsedSeconds /
                actor.behaviorDefinition.attackPassRecoilSeconds);
            output.animation = EnemyCombatAnimationState::kRecover;
            output.forwardOffset = settings.attackRecoilDistance * recoil;
            output.rotationOffset.x = -0.10f * recoil;
            output.weaponCharge = recoil;
            output.coreColor = {1.0f, 0.98f, 0.82f, state.presentationAlpha};
            output.emissiveStrength = 0.6f + recoil * 4.2f;
        } else if (behavior.state == EnemyBehaviorState::kRetreating) {
            output.animation = EnemyCombatAnimationState::kRecover;
            output.coreColor = {0.08f, 0.26f, 0.44f, state.presentationAlpha};
        }
    }
    if (actor.behaviorState.initialized &&
        actor.behaviorDefinition.commercialBehavior) {
        output.rotationOffset.x +=
            actor.behaviorState.presentationPitchRadians;
        output.rotationOffset.y +=
            actor.behaviorState.presentationYawRadians;
        output.rotationOffset.z +=
            actor.behaviorState.presentationBankRadians;
        if (actor.behaviorState.state == EnemyBehaviorState::kAiming ||
            actor.behaviorState.state == EnemyBehaviorState::kRequestingAttack) {
            output.scaleMultiplier *= 1.025f;
        }
        if (actor.attackState.tokenReserved &&
            actor.attackState.phase != EnemyAttackRuntimePhase::kRecovery) {
            output.materialColor.x = (std::max)(output.materialColor.x, 0.92f);
            output.materialColor.y *= 0.92f;
            output.materialColor.z *= 0.82f;
            output.weaponCharge = (std::max)(output.weaponCharge, 0.24f);
        }
        if (actor.attackState.committedThisFrame) {
            output.animation = EnemyCombatAnimationState::kAttack;
            output.forwardOffset -= settings.attackRecoilDistance;
            output.rotationOffset.x -= 0.12f;
            output.scaleMultiplier *= 1.08f;
            output.bodyScale.z *= 1.18f;
            output.coreColor = {1.0f, 1.0f, 0.88f, output.materialColor.w};
            output.emissiveStrength = (std::max)(
                output.emissiveStrength, 4.8f);
        }
    }
    if (actor.behaviorDefinition.commercialBehavior &&
        state.phase != EnemyCombatPhase::kSpawning &&
        state.phase != EnemyCombatPhase::kAttacking &&
        state.phase != EnemyCombatPhase::kHitReact &&
        state.phase != EnemyCombatPhase::kDying && state.phase != EnemyCombatPhase::kRetired &&
        !actor.attackState.committedThisFrame &&
        actor.behaviorState.state != EnemyBehaviorState::kEvading) {
        const bool charging = actor.fireEnvironmentReady &&
            actor.behaviorState.attackIntentActive && actor.attackState.tokenReserved &&
            actor.behaviorState.telegraphPresented;
        const float charge = charging ? Saturate(1.0f - actor.behaviorState.attackTimeRemaining /
            (std::max)(0.05f, actor.behaviorDefinition.attackLeadSeconds)) : 0.0f;
        output.weaponCharge = charging ? 0.12f + 0.88f * charge : 0.0f;
        output.emissiveStrength = charging ? 0.85f + 3.8f * charge : 0.5f;
        output.coreColor = charging
            ? ge3::Vector4{1.0f, 0.40f + 0.58f * charge, 0.06f + 0.72f * charge, output.materialColor.w}
            : ge3::Vector4{0.10f, 0.26f, 0.36f, output.materialColor.w};
        output.contrastBackdropStrength = charging ? 0.62f + 0.18f * charge : 0.38f;
    }
    if (((actor.behaviorDefinition.maintainForwardEngagementBand &&
          actor.behaviorState.engagementBandExitRequested) ||
         actor.entranceExitState.exitRequested) &&
        state.phase != EnemyCombatPhase::kDying && state.phase != EnemyCombatPhase::kRetired) {
        // Departure is not another charge-up. Combat's pending Telegraphing
        // phase must not leave an apparently armed muzzle on a canceled threat.
        output.animation = EnemyCombatAnimationState::kRecover;
        output.weaponCharge = 0.0f;
        output.emissiveStrength = 0.5f;
        output.coreColor = {0.08f, 0.30f, 0.42f, output.materialColor.w};
        output.contrastBackdropStrength = 0.22f;
    }
    if (actor.desc.meshId == "twin_shield_hull" &&
        state.phase != EnemyCombatPhase::kSpawning &&
        state.phase != EnemyCombatPhase::kDying && state.phase != EnemyCombatPhase::kRetired) {
        // Rigid floating machinery: charge/recoil move the pose and shields,
        // not the hull's size. Keep banking gentle enough to track and aim.
        output.scaleMultiplier = 1.0f;
        output.bodyScale = {1,1,1};
        output.rotationOffset.z = (std::clamp)(output.rotationOffset.z,-0.16f,0.16f);
    }
    if (actor.entranceExitState.initialized) {
        output.scaleMultiplier *= actor.entranceExitState.presentationScale;
        output.materialColor.w *= actor.entranceExitState.presentationAlpha;
        output.coreColor.w *= actor.entranceExitState.presentationAlpha;
        output.visible = output.visible &&
            actor.entranceExitState.presentationAlpha > 0.001f &&
            !actor.entranceExitState.exitComplete;
    }
    if (state.phase == EnemyCombatPhase::kSpawning &&
        !actor.entranceExitState.exitComplete) {
        output.materialColor.w = (std::max)(
            output.materialColor.w, settings.minimumSpawnAlpha);
        output.coreColor.w = (std::max)(
            output.coreColor.w, settings.minimumSpawnAlpha);
        output.visible = true;
    }
    if(actor.carrierDeployment.initialized && !actor.carrierDeployment.finished) {
        output.visible=actor.carrierDeployment.elapsed>=actor.carrierDeployment.delay;
        output.materialColor.w=output.coreColor.w=output.visible ? 1.0f : 0.0f;
        output.scaleMultiplier=1.0f;
        output.bodyScale={1,1,1};
        output.forwardOffset=output.lateralOffset=output.verticalOffset=0.0f;
        output.rotationOffset={};
    }
    if((actor.terrainIngress.waiting || actor.terrainIngress.initialized) && !actor.terrainIngress.finished) {
        output.visible=!actor.terrainIngress.waiting && actor.terrainIngress.elapsed>=actor.terrainIngress.delay;
        output.materialColor={1,1,1,output.visible?1.0f:0.0f};output.coreColor.w=output.materialColor.w;
        output.scaleMultiplier=1;output.bodyScale={1,1,1};
        output.forwardOffset=output.lateralOffset=output.verticalOffset=0;output.rotationOffset={};
    }
    if(actor.terrainIngress.finished && state.phase!=EnemyCombatPhase::kDying &&
            state.phase!=EnemyCombatPhase::kRetired && state.phase!=EnemyCombatPhase::kHitReact) {
        const auto& entry=actor.terrainIngress;
        const float blend=SmoothStep((entry.elapsed-entry.delay-entry.duration)/0.30f);
        output.rotationOffset=Scale(output.rotationOffset,blend);
        output.forwardOffset*=blend;output.lateralOffset*=blend;output.verticalOffset*=blend;
    }
}

struct SpatialMix final {
    ge3::Vector3 position{};
    float attenuation = 1.0f;
    float pan = 0.0f;
};

SpatialMix BuildSpatialMix(
    const CourseEnemyActor& actor,
    const EnemyCombatPresentationInput& input) noexcept {
    SpatialMix result{};
    result.position = ResolveWorldPosition(actor, *input.railPath);
    const ge3::Vector3 offset = Subtract(result.position, input.listenerPosition);
    const float reference = (std::max)(1.0f, input.settings.audioReferenceDistance);
    const float distanceRatio = Length(offset) / reference;
    result.attenuation = 1.0f / (1.0f + distanceRatio * distanceRatio);
    result.pan = (std::clamp)(
        Dot(offset, input.listenerRight) /
            (std::max)(1.0f, input.settings.audioPanWidth),
        -1.0f,
        1.0f);
    return result;
}

std::int32_t EventPriority(EnemyCombatEventKind kind) noexcept {
    switch (kind) {
    case EnemyCombatEventKind::kDefeated: return 0;
    case EnemyCombatEventKind::kHitReacted: return 1;
    case EnemyCombatEventKind::kAttackCommitted: return 2;
    case EnemyCombatEventKind::kEngaged: return 3;
    case EnemyCombatEventKind::kSpawned: return 4;
    case EnemyCombatEventKind::kTelegraphStarted: return 5;
    case EnemyCombatEventKind::kRetired: return 6;
    }
    return 7;
}
} // namespace

EnemyCombatActorPresentation ResolveEnemyCombatActorPresentation(
    const CourseEnemyActor& actor, const EnemyCombatPresentationSettings& settings) {
    EnemyCombatActorPresentation output{};
    ApplyProceduralAnimation(output, actor, settings);
    return output;
}

void EnemyCombatPresentationBridge::Reset() {
    frame_ = {};
    revision_ = 0;
}

void EnemyCombatPresentationBridge::Update(
    const EnemyCombatPresentationInput& input) {
    Update(input,{});
}

void EnemyCombatPresentationBridge::Update(
    const EnemyCombatPresentationInput& input, std::span<const RailLockContact> lockContacts) {
    std::array<std::pair<uint32_t,RailBatteryThermalFrame>,2> previousThermals{};size_t previousCount=0;
    for(const auto& actor:frame_.actors)if(actor.batteryThermal.valid && previousCount<previousThermals.size())
        previousThermals[previousCount++]={actor.actorId,actor.batteryThermal};
    frame_.actors.clear();
    frame_.audioCues.clear();
    frame_.vfxCommands.clear();
    frame_.droppedAudioCues = 0;
    frame_.droppedVfxCommands = 0;
    frame_.cameraShakeImpulse = 0.0f;
    frame_.cameraFovImpulseRadians = 0.0f;
    frame_.cameraRollImpulseRadians = 0.0f;

    if (!input.settings.enabled || input.runtime == nullptr ||
        input.railPath == nullptr || input.railPath->Length() <= 0.0f) {
        frame_.destructionBursts.clear();
        frame_.revision = ++revision_;
        return;
    }

    if (input.gameplayActive) {
        for (auto& burst : frame_.destructionBursts) {
            const float age=burst.age;
            burst.age += std::isfinite(input.deltaTime) ? (std::max)(0.0f,input.deltaTime) : 0.0f;
            if(age<0 && burst.age>=-0.000001f)burst.age=0;
            const float impactAge=burst.groundTurret.Active()?RailGroundTurretCollapse::kSlam:burst.frozenPose.destructionImpactAge;
            if((!burst.HasAirframeWreck() && !burst.groundTurret.Active()) || impactAge<0 || burst.age<impactAge || burst.crashEmitted) continue;
            burst.crashEmitted=true;
            // An overdue effect must not replay after a long frame or resume.
            if(burst.age-impactAge>=0.50f) continue;
            const auto offset=Subtract(burst.crashPosition,input.listenerPosition);
            const float distance=Length(offset);
            const float reference=(std::max)(1.0f,input.settings.audioReferenceDistance);
            const float attenuation=reference/(reference+distance);
            EnemyCombatPresentationAudioCue cue;
            cue.kind=EnemyCombatPresentationAudioCueKind::kCrash;
            cue.actorId=burst.actorId; cue.worldPosition=burst.crashPosition;
            cue.volume=0.78f*input.settings.masterAudioVolume*attenuation;
            cue.pitch=0.72f+0.025f*float(burst.actorId%5);
            cue.pan=(std::clamp)(Dot(offset,input.listenerRight)/
                (std::max)(1.0f,input.settings.audioPanWidth),-1.0f,1.0f);
            if(frame_.audioCues.size()<input.settings.maximumAudioCuesPerFrame) frame_.audioCues.push_back(cue);
            else ++frame_.droppedAudioCues;
            frame_.cameraShakeImpulse=(std::max)(frame_.cameraShakeImpulse,0.32f*attenuation);
        }
        std::erase_if(frame_.destructionBursts,
            [](const EnemyDestructionBurst& burst) {
                const float impactAge=burst.frozenPose.destructionImpactAge;
                const float lifetime=burst.HasAirframeWreck() ? (impactAge>=0 ? impactAge+RailEnemyCrash::kLifetime :
                    TwinShieldDroneSmokePuff::kFallbackStop+TwinShieldDroneSmokePuff::kLifetime) : 0.65f;
                return burst.age>=(burst.groundTurret.Active()?RailGroundTurretCollapse::kLifetime:lifetime);
            });
    }
    frame_.actors.reserve(input.runtime->Enemies().size());
    for (const CourseEnemyActor& actor : input.runtime->Enemies()) {
        if (!actor.combatState.initialized) continue;
        EnemyCombatActorPresentation output{};
        ApplyProceduralAnimation(output, actor, input.settings);
        const auto hit=std::find_if(input.primaryContacts.rbegin(),input.primaryContacts.rend(),
            [&](const auto& contact){return contact.actorId==actor.actorId;});
        if(actor.combatState.phase==EnemyCombatPhase::kHitReact &&
            (hit!=input.primaryContacts.rend() ||
                (input.primaryPresentation && input.primaryPresentation->HasPendingContact(actor.actorId)))) {
            output.flashStrength=0.0f;
            output.emissiveStrength=0.0f;
            output.lateralOffset=0.0f;
            output.rotationOffset.z=0.0f;
            output.scaleMultiplier=1.0f;
            output.bodyScale={1,1,1};
            output.materialColor={1,1,1,output.materialColor.w};
        }
        if (RailTurret::IsMesh(actor.desc.meshId)) {
            output.turret = true;
            const auto sample = input.railPath->Evaluate(actor.desc.spawnDistance+actor.desc.distanceOffset);
            const ge3::Vector3 local = actor.targetingState.turretAimDirection;
            const ge3::Vector3 forward = Add(Add(Scale(sample.right,local.x),Scale(sample.up,local.y)),Scale(sample.tangent,local.z));
            output.turretWorldRotation = {std::asin((std::clamp)(forward.y,-1.0f,1.0f)),
                std::atan2(-forward.x,-forward.z),0};
            const bool alive = actor.desc.hitPoints > 0 && actor.combatState.phase != EnemyCombatPhase::kDying &&
                actor.combatState.phase != EnemyCombatPhase::kRetired;
            const bool warning = alive && actor.fireEnvironmentReady && actor.behaviorState.attackIntentActive &&
                actor.attackState.tokenReserved && actor.behaviorState.telegraphPresented;
            const bool burstFiring=actor.desc.meshId=="gatling_turret" && std::any_of(
                input.runtime->Bullets().begin(),input.runtime->Bullets().end(),[&](const auto& bullet) {
                    return bullet.ownerActorId==actor.actorId && !bullet.hitConsumed &&
                        (bullet.launchDelayRemaining>0 || (bullet.active && bullet.age<.09f));
                });
            const bool firing = alive && (burstFiring || actor.attackState.committedThisFrame ||
                (actor.attackState.phase == EnemyAttackRuntimePhase::kRecovery &&
                 actor.behaviorState.stateElapsedSeconds < 0.14f));
            output.turretMuzzleActive = warning || firing;
            output.weaponCharge = warning ? 0.18f + 0.82f*Saturate(1.0f-actor.behaviorState.attackTimeRemaining /
                (std::max)(0.05f,actor.behaviorDefinition.attackLeadSeconds)) : (firing ? 1.0f : 0.0f);
            output.coreColor = firing ? ge3::Vector4{1.0f,1.0f,0.90f,output.materialColor.w} :
                ge3::Vector4{1.0f,0.32f+0.60f*output.weaponCharge,0.06f,output.materialColor.w};
            if(actor.desc.actorAssetId=="short_mothership_rapid" || actor.desc.actorAssetId=="short_mothership_heavy") {
                output.batteryThermal=BuildRailBatteryThermalFrame(actor,*input.runtime,input.minibossCombat,input.attackWarnings,
                    input.counterActorId,input.counterAmount);
                if(input.deltaTime<=0 && input.attackWarnings && alive)for(size_t i=0;i<previousCount;++i)
                    if(previousThermals[i].first==actor.actorId && previousThermals[i].second.clock==actor.age)
                        output.batteryThermal=previousThermals[i].second;
                const auto phase=output.batteryThermal.phase;
                const bool charge=phase==RailBatteryThermalPhase::kCharging || phase==RailBatteryThermalPhase::kImminent;
                const bool emitted=phase==RailBatteryThermalPhase::kFiring;
                output.turretMuzzleActive=charge || emitted;
                output.weaponCharge=charge?.18f+.82f*output.batteryThermal.charge:emitted?1.0f:0;
                const auto& palette=RailEnemyEnergy::ForActor(actor.desc.actorAssetId);
                output.coreColor=RailEnemyEnergy::Alpha(emitted?palette.hot:palette.surface,output.materialColor.w);
            }
            if (alive) {
                // A planted pedestal and rotating head, not a hovering drone.
                output.forwardOffset = output.lateralOffset = output.verticalOffset = 0;
                output.rotationOffset = {};
                output.bodyScale = {1,1,1};
                output.scaleMultiplier = 1;
                output.materialColor = {0.85f,0.91f,1.0f,1.0f};
                output.visible=true;
                if(actor.actorId==input.counterActorId && input.counterAmount>0) {
                    const float hit=actor.actorId==input.counterHitActorId ? (std::clamp)(input.counterHitPulse,0.0f,1.0f) : 0;
                    // Steady warm overload, distinct from the red firing tell.
                    // Never strobe the painted armour or alter the aiming pose.
                    output.materialColor={1.0f,.68f+hit*.24f,.22f+hit*.55f,1};
                    output.emissiveStrength=1.4f+hit;
                    output.turretMuzzleActive=true;
                    output.weaponCharge=.65f;
                    output.coreColor={2.2f,1.35f+hit*.5f,.30f+hit*.4f,1};
                }
                if(actor.actorId==input.counterHitActorId && input.counterHitPulse>0) {
                    // Credited lasers can arrive after the counter closes;
                    // their contact still belongs to this gun, not the next one.
                    const float hit=(std::clamp)(input.counterHitPulse,0.0f,1.0f);
                    output.materialColor={.85f+.15f*hit,.91f+.05f*hit,1-.22f*hit,1};
                    output.emissiveStrength=1.4f+hit;
                    output.coreColor={2.2f,1.85f,.7f+hit*.5f,1};
                }
            }
        }
        if(hit!=input.primaryContacts.rend() && actor.desc.hitPoints>0 &&
            !output.attackCommittedThisFrame && !IsRailElitePursuer(actor.desc.actorAssetId)) {
            const auto rail=input.railPath->Evaluate(actor.desc.spawnDistance+actor.desc.distanceOffset);
            const auto center=Add(rail.position,Add(Scale(rail.right,actor.desc.lateralOffset),
                Scale(rail.up,actor.desc.verticalOffset)));
            const auto offset=Subtract(hit->position,center);
            const float size=(std::max)(.5f,actor.desc.radius);
            const float side=(std::clamp)(Dot(offset,rail.right)/size,-1.0f,1.0f);
            const float high=(std::clamp)(Dot(offset,rail.up)/size,-1.0f,1.0f);
            const float duration=hit->plated?.082f:.138f;
            const float t=Saturate(hit->age/duration);
            const float recovery=(1-SmoothStep(t))*(1-1.28f*t);
            const float impulse=recovery/std::sqrt(1+.28f*float(hit->streak));
            if(!output.turret)
                output.primaryImpactOffset=Scale(hit->incoming,impulse*(hit->plated?.07f:.22f));
            const float angle=impulse*(output.turret?.031f:hit->plated?.050f:.102f);
            output.primaryImpactRotation={angle*(.26f+high),angle*side,-angle*side*.75f};
        }
        if(output.batteryThermal.valid && output.batteryThermal.phase!=RailBatteryThermalPhase::kDestroyed &&
            actor.actorId==input.counterHitActorId && input.counterHitAge>=0) {
            auto& thermal=output.batteryThermal;
            const float age=input.counterHitAge;
            thermal.counterHitAge=age;
            const float sag=1-SmoothStep(Saturate((age-.18f)/.59f));
            const float kick=1-SmoothStep(Saturate(age/.19f));
            output.primaryImpactRotation.x-=.19f*sag+.09f*kick;
            output.primaryImpactRotation.y+=(thermal.heavy?.075f:-.075f)*sag;
            thermal.ventOpen=(std::max)(thermal.ventOpen,.96f*sag);
        }
        frame_.actors.push_back(output);
    }

    if (input.gameplayActive) {
        std::vector<const EnemyCombatEvent*> prioritized;
        prioritized.reserve(input.events.size());
        for (const EnemyCombatEvent& event : input.events) {
            prioritized.push_back(&event);
        }
        std::stable_sort(
            prioritized.begin(),
            prioritized.end(),
            [](const EnemyCombatEvent* left, const EnemyCombatEvent* right) {
                return EventPriority(left->kind) < EventPriority(right->kind);
            });

        for (const EnemyCombatEvent* event : prioritized) {
            const CourseEnemyActor* actor = FindEnemy(*input.runtime, event->actorId);
            if (actor == nullptr) continue;
            if((actor->terrainIngress.waiting || actor->terrainIngress.initialized) &&
                (event->kind==EnemyCombatEventKind::kSpawned || event->kind==EnemyCombatEventKind::kEngaged)) continue;
            if(event->kind==EnemyCombatEventKind::kDefeated &&
                std::any_of(frame_.destructionBursts.begin(),frame_.destructionBursts.end(),
                    [&](const auto& burst) {return burst.actorId==event->actorId;})) continue;
            if (actor->desc.hitPoints <= 0 &&
                (event->kind == EnemyCombatEventKind::kAttackCommitted ||
                 event->kind == EnemyCombatEventKind::kTelegraphStarted)) continue;
            if (event->kind == EnemyCombatEventKind::kTelegraphStarted &&
                actor->behaviorDefinition.commercialBehavior &&
                !(actor->fireEnvironmentReady && actor->behaviorState.attackIntentActive &&
                  actor->behaviorState.telegraphPresented && actor->attackState.tokenReserved)) {
                continue;
            }
            const SpatialMix mix = BuildSpatialMix(*actor, input);
            const float rollSign = (actor->actorId & 1u) != 0u ? 1.0f : -1.0f;
            const auto* pendingPrimary=input.primaryPresentation?input.primaryPresentation->FindPending(event->shotId):nullptr;
            const bool primaryImpact=event->kind==EnemyCombatEventKind::kHitReacted &&
                (pendingPrimary || std::any_of(input.primaryContacts.begin(),input.primaryContacts.end(),[&](const auto& hit) {
                    return hit.actorId==event->actorId && hit.age==0;
                }));
            const bool primaryKill=event->kind==EnemyCombatEventKind::kDefeated && pendingPrimary &&
                RailPrimaryKill::Matches(pendingPrimary->event);
            const bool scoutLockImpact=std::any_of(lockContacts.begin(),lockContacts.end(),[&](const auto& contact) {
                return contact.scoutImpact && contact.age==0 && contact.shotId==event->shotId;
            });
            switch (event->kind) {
            case EnemyCombatEventKind::kSpawned:
                frame_.cameraShakeImpulse = (std::max)(
                    frame_.cameraShakeImpulse, 0.10f);
                frame_.cameraFovImpulseRadians -= 0.006f;
                frame_.cameraRollImpulseRadians += rollSign * 0.003f;
                break;
            case EnemyCombatEventKind::kTelegraphStarted:
                if(IsRailElitePursuer(actor->desc.actorAssetId))break;
                frame_.cameraShakeImpulse = (std::max)(
                    frame_.cameraShakeImpulse, 0.06f);
                frame_.cameraFovImpulseRadians -= 0.004f;
                break;
            case EnemyCombatEventKind::kAttackCommitted:
                if(IsRailElitePursuer(actor->desc.actorAssetId))break;
                frame_.cameraShakeImpulse = (std::max)(
                    frame_.cameraShakeImpulse, 0.22f);
                frame_.cameraFovImpulseRadians += 0.008f;
                frame_.cameraRollImpulseRadians += rollSign * 0.006f;
                break;
            case EnemyCombatEventKind::kHitReacted:
                if(primaryImpact || scoutLockImpact)break;
                frame_.cameraShakeImpulse = (std::max)(
                    frame_.cameraShakeImpulse, 0.16f);
                frame_.cameraFovImpulseRadians -= 0.004f;
                frame_.cameraRollImpulseRadians -= rollSign * 0.005f;
                break;
            case EnemyCombatEventKind::kDefeated:
                if(primaryKill || scoutLockImpact)break;
                frame_.cameraShakeImpulse = (std::max)(
                    frame_.cameraShakeImpulse, 0.42f);
                frame_.cameraFovImpulseRadians -= 0.014f;
                frame_.cameraRollImpulseRadians += rollSign * 0.012f;
                break;
            case EnemyCombatEventKind::kEngaged:
            case EnemyCombatEventKind::kRetired:
                break;
            }
            EnemyCombatPresentationAudioCue cue{};
            cue.actorId = actor->actorId;
            cue.worldPosition = mix.position;
            cue.pan = mix.pan;
            bool emitAudio = true;
            switch (event->kind) {
            case EnemyCombatEventKind::kSpawned:
                cue.kind = EnemyCombatPresentationAudioCueKind::kSpawn;
                cue.volume = 0.22f;
                cue.pitch = 1.04f;
                break;
            case EnemyCombatEventKind::kEngaged:
                cue.kind = EnemyCombatPresentationAudioCueKind::kEngage;
                cue.volume = 0.20f;
                cue.pitch = 0.96f;
                break;
            case EnemyCombatEventKind::kAttackCommitted:
                cue.kind = EnemyCombatPresentationAudioCueKind::kAttack;
                cue.volume = 0.30f;
                cue.pitch = 1.0f;
                emitAudio = input.settings.emitAttackAudio;
                break;
            case EnemyCombatEventKind::kHitReacted:
                if(primaryImpact) {emitAudio=false;break;}
                cue.kind = EnemyCombatPresentationAudioCueKind::kHitReact;
                cue.volume = 0.36f;
                cue.pitch = event->feedbackKind == HitFeedbackKind::kWeakPointHit
                    ? 1.22f : 1.0f;
                break;
            case EnemyCombatEventKind::kDefeated:
                if(primaryKill) {emitAudio=false;break;}
                if(actor->desc.meshId=="twin_shield_hull") {
                    cue.kind=EnemyCombatPresentationAudioCueKind::kCoreBreak;
                    const auto simultaneous=std::count_if(frame_.audioCues.begin(),frame_.audioCues.end(),
                        [](const auto& sound) {return sound.kind==EnemyCombatPresentationAudioCueKind::kCoreBreak;});
                    cue.volume=0.56f/std::sqrt(1.0f+0.60f*float(simultaneous));
                    cue.pitch=0.98f+float(actor->actorId%5u)*0.02f;
                } else {
                    cue.kind = EnemyCombatPresentationAudioCueKind::kDeath;
                    cue.volume = 0.62f;
                    cue.pitch = 0.88f + static_cast<float>(actor->actorId % 5u) * 0.035f;
                }
                break;
            case EnemyCombatEventKind::kTelegraphStarted:
            case EnemyCombatEventKind::kRetired:
                emitAudio = false;
                break;
            }
            if (emitAudio) {
                cue.volume *= input.settings.masterAudioVolume * mix.attenuation;
                if (frame_.audioCues.size() <
                    input.settings.maximumAudioCuesPerFrame) {
                    frame_.audioCues.push_back(cue);
                } else {
                    ++frame_.droppedAudioCues;
                }
            }

            const bool spawnVfx = event->kind == EnemyCombatEventKind::kSpawned &&
                actor->combatDefinition.commercialStateMachine;
            const bool chargeVfx =
                event->kind == EnemyCombatEventKind::kTelegraphStarted &&
                actor->combatDefinition.commercialStateMachine &&
                actor->fireEnvironmentReady && actor->behaviorState.attackIntentActive &&
                actor->behaviorState.telegraphPresented && actor->attackState.tokenReserved;
            const bool attackVfx =
                event->kind == EnemyCombatEventKind::kAttackCommitted &&
                actor->combatDefinition.commercialStateMachine;
            const bool deathVfx = event->kind == EnemyCombatEventKind::kDefeated;
            const bool vortexWeapon = actor->desc.actorAssetId == RailCavernVortexCharge::kActor;
            if (spawnVfx || deathVfx || (!vortexWeapon && (chargeVfx || attackVfx))) {
                EnemyCombatPresentationVfxCommand vfx{};
                vfx.actorId = actor->actorId;
                vfx.worldPosition = mix.position;
                if (deathVfx) {
                    const bool rigidAirframe=actor->desc.meshId=="combat_interceptor_hull" ||
                        actor->desc.meshId=="combat_sniper_hull" || actor->desc.meshId=="combat_assault_hull";
                    // Bounded moving debris survives actor retirement and does
                    // not depend on optional particle textures/effect assets.
                    const bool alreadyVisible = std::any_of(
                        frame_.destructionBursts.begin(), frame_.destructionBursts.end(),
                        [&](const EnemyDestructionBurst& burst) { return burst.actorId == actor->actorId; });
                    if (!alreadyVisible && frame_.destructionBursts.size() < 16) {
                        EnemyDestructionBurst burst{actor->actorId,mix.position,
                            (std::clamp)(actor->desc.radius,0.6f,4.0f),
                            primaryKill ? -pendingPrimary->duration : 0.0f};
                        burst.twinShield=actor->desc.meshId=="twin_shield_hull" &&
                            !IsRailElitePursuer(actor->desc.actorAssetId);
                        if(rigidAirframe)burst.rigidAirframeMesh=actor->desc.meshId;
                        if(RailGroundBattery::IsBattery(actor->desc.actorAssetId) &&
                            actor->groundPlacementResolved && RailTurret::IsMesh(actor->desc.meshId)) {
                            auto& wreck=burst.groundTurret;
                            wreck.meshId=RailGroundBattery::UsesMarkedPedestal(actor->desc.waveId,actor->desc.spawnDistance)
                                ? RailTurret::kRidgeBatteryWreckMesh : actor->desc.meshId;
                            wreck.center=mix.position;
                            const auto rail=input.railPath->Evaluate(actor->desc.spawnDistance+actor->desc.distanceOffset);
                            wreck.baseRotation={0,std::atan2(rail.tangent.x,rail.tangent.z),0};
                            const auto* visual=FindActor(actor->actorId);
                            wreck.headRotation=visual && visual->turret?visual->turretWorldRotation:wreck.baseRotation;
                            wreck.side=rollSign;
                            wreck.scale=actor->desc.radius;
                            wreck.rotor=wreck.meshId=="gatling_turret"?RailTurret::RotorAngle(actor->turretMotion,actor->age):0;
                            wreck.recoil=RailTurret::Recoil(actor->turretMotion,wreck.meshId,actor->age);
                            wreck.contact=RailGroundTurretCollapse::Point({wreck.side*.25f,.2f,-.65f},
                                RailGroundTurretCollapse::Evaluate(wreck,0).head);
                            if(pendingPrimary)wreck.contact=pendingPrimary->event.worldPosition;
                            else if(input.weaponFeedback) {
                                const auto& recent=input.weaponFeedback->RecentEvents();
                                const auto feedback=std::find_if(recent.begin(),recent.end(),[&](const auto& hit) {
                                    return hit.targetActorId==actor->actorId && hit.shotId==event->shotId && hit.destroyed;
                                });
                                if(feedback!=recent.end())wreck.contact=feedback->worldPosition;
                            }
                            if(actor->desc.waveId==RailRouteHazards::kShelfBatteryWave && event->shotId!=0 &&
                                std::any_of(input.runtime->Obstacles().begin(),input.runtime->Obstacles().end(),[&](const auto& obstacle) {
                                    return RailRouteHazards::IsShelf(obstacle) &&
                                        RailRouteHazards::SlabTriggerShot(obstacle)==event->shotId;
                                })) {
                                // The slab is already bearing down on the head at defeat.
                                // Start at the end of the hinge travel so the chassis folds on contact.
                                burst.age=RailGroundTurretCollapse::kSlam-.04f;
                            }
                            burst.crashPosition=RailGroundTurretCollapse::Evaluate(wreck,RailGroundTurretCollapse::kSlam).strike;
                        }
                        if(burst.HasAirframeWreck()) {
                            auto& pose=burst.frozenPose;
                            if(actor->hasDefeatedPose) pose=actor->defeatedPose;
                            else if(rigidAirframe && actor->weaponMount.ready)pose=actor->weaponMount.dronePose;
                            else {
                                const auto sample=input.railPath->Evaluate(actor->desc.spawnDistance+actor->desc.distanceOffset);
                                pose.visible=true; pose.position=mix.position;
                                pose.rotation=ResolveTwinShieldDroneFacing(sample.tangent,pose.position,
                                    input.listenerPosition,actor->desc.localRotation,{},false);
                                const float size=actor->desc.radius*(burst.twinShield?kTwinShieldGameplayModelScale:1.0f);
                                pose.scale={size*actor->desc.localScale.x,size*actor->desc.localScale.y,size*actor->desc.localScale.z};
                            }
                            const auto sample=input.railPath->Evaluate(actor->desc.spawnDistance+actor->desc.distanceOffset);
                            pose.primaryDestruction=actor->defeatedPose.primaryDestruction;
                            pose.destructionAge=0; pose.destructionSeed=actor->actorId;
                            if(pose.destructionHitSide==0)
                                ConfigureTwinShieldDroneDestructionHit(pose,pose.position,{},actor->actorId);
                            pose.destructionDrift=pose.hasFlightVelocity ? pose.flightVelocity :
                                Scale(sample.tangent,(std::clamp)(actor->behaviorState.engagementBandVelocity,-30.0f,45.0f));
                            pose.flash=0; pose.death=0; pose.alpha=1;
                            burst.worldPosition=pose.position;
                            pose.destructionImpactAge=-1;
                            if(input.traceDestructionGround) {
                                // Sweep the ballistic lower hull in bounded 0.25s
                                // segments, once. The callback uses the shared terrain BVH.
                                const auto trajectory=[&](float t) {
                                    return EvaluateTwinShieldDroneGroundProbe(pose,t);
                                };
                                auto previous=trajectory(0);
                                for(std::int32_t segment=1;segment<=12;++segment) {
                                    const float endAge=0.25f*float(segment);
                                    const auto next=trajectory(endAge);
                                    ge3::Vector3 contact{},normal{};
                                    if(input.traceDestructionGround(previous,next,
                                            actor->desc.spawnDistance+actor->desc.distanceOffset+
                                                Dot(Subtract(next,pose.position),sample.tangent),contact,normal)) {
                                        const float length=Length(Subtract(next,previous));
                                        const float fraction=length>0.0001f ? Dot(Subtract(contact,previous),Subtract(next,previous))/(length*length) : -1;
                                        if(std::isfinite(fraction) && fraction>=0 && fraction<=1.001f && normal.y>0.20f) {
                                            float low=endAge-0.25f,high=endAge;
                                            // Refine against the contact plane using the actual
                                            // recoiling/slipping path, without more terrain queries.
                                            for(std::int32_t refinement=0;refinement<10;++refinement) {
                                                const float middle=(low+high)*0.5f;
                                                if(Dot(Subtract(trajectory(middle),contact),normal)>0) low=middle;
                                                else high=middle;
                                            }
                                            pose.destructionImpactAge=(low+high)*0.5f;
                                            burst.crashPosition=contact; burst.crashNormal=normal;
                                        }
                                        // Stop at the first solid surface, including walls.
                                        break;
                                    }
                                    previous=next;
                                }
                            }
                        }
                        frame_.destructionBursts.push_back(burst);
                    }
                    // Airframe sparks belong to the hit; their only blast is at terrain contact.
                    if(primaryKill || actor->desc.meshId=="twin_shield_hull" || rigidAirframe ||
                        (RailGroundBattery::IsBattery(actor->desc.actorAssetId) &&
                         actor->groundPlacementResolved && RailTurret::IsMesh(actor->desc.meshId)))continue;
                    // WeaponFeedback owns the contact impact. This is a larger,
                    // actor-centered destruction burst and is emitted once.
                    vfx.cueId = "enemy_combat_death";
                    vfx.effectName = "enemy_death_burst";
                    vfx.color = {1.0f, 0.34f, 0.08f, 0.96f};
                    vfx.radius = (std::max)(1.25f, actor->desc.radius * (actor->desc.meshId=="twin_shield_hull"?0.75f:1.72f));
                    vfx.lifetime = 0.90f;
                } else if (attackVfx) {
                    const RailPathSample sample = input.railPath->Evaluate(
                        actor->desc.spawnDistance + actor->desc.distanceOffset);
                    vfx.worldPosition = Add(
                        mix.position,
                        Scale(sample.tangent, -actor->desc.radius * 0.88f));
                    if (RailTurret::IsMesh(actor->desc.meshId)) {
                        const ge3::Vector3 muzzle = ResolveTurretMuzzleRailPosition(*actor,0);
                        const auto muzzleSample = input.railPath->Evaluate(muzzle.z);
                        vfx.worldPosition = Add(muzzleSample.position,
                            Add(Scale(muzzleSample.right,muzzle.x),Scale(muzzleSample.up,muzzle.y)));
                    }
                    if(actor->weaponMount.ready) vfx.worldPosition=ResolveEnemyProjectileWorldPosition(
                        *input.railPath,ResolveEnemyProjectileMuzzleRailPosition(*actor,0));
                    vfx.cueId = "enemy_combat_muzzle";
                    vfx.effectName = "enemy_muzzle_burst";
                    vfx.color = {1.0f, 0.72f, 0.20f, 0.96f};
                    vfx.radius = (std::max)(0.72f, actor->desc.radius * 0.78f);
                    vfx.lifetime = 0.30f;
                } else if (chargeVfx) {
                    // Turrets use a continuous, cancellable muzzle glow. A
                    // detached one-shot charging particle could outlive defeat.
                    if (RailTurret::IsMesh(actor->desc.meshId) ||
                        actor->behaviorDefinition.choreographedAttackPass) continue;
                    vfx.cueId = "enemy_combat_charge";
                    vfx.effectName = "enemy_charge_pulse";
                    vfx.color = {1.0f, 0.48f, 0.12f, 0.82f};
                    vfx.radius = (std::max)(0.82f, actor->desc.radius * 1.08f);
                    vfx.lifetime = 0.48f;
                } else {
                    if (actor->desc.actorAssetId == RailCavernLightning::kActor) continue;
                    vfx.cueId = "enemy_combat_spawn";
                    vfx.effectName = "enemy_spawn_reveal";
                    vfx.color = {0.24f, 0.82f, 1.0f, 0.76f};
                    vfx.radius = (std::max)(0.78f, actor->desc.radius * 1.12f);
                    vfx.lifetime = 0.58f;
                }
                if (frame_.vfxCommands.size() <
                    input.settings.maximumVfxCommandsPerFrame) {
                    frame_.vfxCommands.push_back(vfx);
                    if(attackVfx && actor->weaponMount.ready && actor->desc.bulletCount>1) {
                        vfx.worldPosition=ResolveEnemyProjectileWorldPosition(*input.railPath,
                            ResolveEnemyProjectileMuzzleRailPosition(*actor,1));
                        if(frame_.vfxCommands.size()<input.settings.maximumVfxCommandsPerFrame)
                            frame_.vfxCommands.push_back(vfx);
                        else ++frame_.droppedVfxCommands;
                    }
                } else {
                    ++frame_.droppedVfxCommands;
                }
            }
        }
    }
    frame_.revision = ++revision_;
}

void EnemyCombatPresentationBridge::AppendDestructionPrimitives(
    ge3::debug::DebugDrawSystem& draw) const {
    for (const auto& burst : frame_.destructionBursts) {
        const float sparkAge=burst.age-(burst.HasAirframeWreck()?0.14f:0.0f);
        if(sparkAge<0 || sparkAge>=0.65f) continue;
        const float t = sparkAge / 0.65f;
        const float alpha = (1.0f - t) * (1.0f - t);
        for (std::int32_t i = 0; i < 10; ++i) {
            const float angle = i * 2.399963f + static_cast<float>(burst.actorId % 13u);
            const float y = -0.75f + 1.5f * static_cast<float>(i) / 9.0f;
            const float radial = std::sqrt(1.0f - y * y);
            const ge3::Vector3 direction{std::cos(angle) * radial, y, std::sin(angle) * radial};
            ge3::Vector3 position = Add(burst.worldPosition,
                Scale(direction, burst.radius * (0.25f + 3.5f * t)));
            position.y -= burst.radius * t * t;
            const ge3::Vector3 tail = Subtract(position, Scale(direction, burst.radius * 0.35f));
            const ge3::Vector4 color{1.0f, 0.64f - t * 0.36f, 0.12f, alpha};
            draw.AddLine(tail, position, {0.65f, 0.14f, 0.02f, alpha * 0.35f}, color);
            draw.AddPoint(position, burst.radius * 0.055f * (1.0f - t), color);
        }
    }
}

const EnemyCombatActorPresentation*
EnemyCombatPresentationBridge::FindActor(uint32_t actorId) const noexcept {
    for (const EnemyCombatActorPresentation& actor : frame_.actors) {
        if (actor.actorId == actorId) return &actor;
    }
    return nullptr;
}

const char* ToString(EnemyCombatAnimationState state) noexcept {
    switch (state) {
    case EnemyCombatAnimationState::kSpawn: return "Spawn";
    case EnemyCombatAnimationState::kEngage: return "Engage";
    case EnemyCombatAnimationState::kTelegraph: return "Telegraph";
    case EnemyCombatAnimationState::kAttack: return "Attack";
    case EnemyCombatAnimationState::kRecover: return "Recover";
    case EnemyCombatAnimationState::kHitReact: return "HitReact";
    case EnemyCombatAnimationState::kDeath: return "Death";
    case EnemyCombatAnimationState::kHidden: return "Hidden";
    }
    return "Unknown";
}

const char* ToString(EnemyCombatPresentationAudioCueKind kind) noexcept {
    switch (kind) {
    case EnemyCombatPresentationAudioCueKind::kSpawn: return "Spawn";
    case EnemyCombatPresentationAudioCueKind::kEngage: return "Engage";
    case EnemyCombatPresentationAudioCueKind::kAttack: return "Attack";
    case EnemyCombatPresentationAudioCueKind::kHitReact: return "HitReact";
    case EnemyCombatPresentationAudioCueKind::kDeath: return "Death";
    case EnemyCombatPresentationAudioCueKind::kCoreBreak: return "Core Break";
    case EnemyCombatPresentationAudioCueKind::kCrash: return "Crash";
    }
    return "Unknown";
}
