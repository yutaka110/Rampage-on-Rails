#include "EnemyCombatSystem.h"

#include "CourseSpawnRuntime.h"
#include "RailRearPursuitRules.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace {
void SetError(std::string* errorMessage, const char* message) {
    if (errorMessage != nullptr) {
        *errorMessage = message;
    }
}

bool FiniteNonNegative(float value) {
    return std::isfinite(value) && value >= 0.0f;
}

float Saturate(float value) {
    return (std::clamp)(value, 0.0f, 1.0f);
}

CourseEnemyActor* FindEnemy(std::span<CourseEnemyActor> actors, uint32_t actorId) {
    for (CourseEnemyActor& actor : actors) {
        if (actor.actorId == actorId) {
            return &actor;
        }
    }
    return nullptr;
}
} // namespace

EnemyCombatDefinition EnemyCombatDefinition::LegacyCompatible() {
    EnemyCombatDefinition result{};
    result.definitionId = "legacy_compatible";
    result.spawnScale = 1.0f;
    result.minimumDeathScale = 1.0f;
    result.targetableWhileSpawning = true;
    result.damageableWhileSpawning = true;
    return result;
}

EnemyCombatDefinition EnemyCombatDefinition::CommercialStandard() {
    EnemyCombatDefinition result{};
    result.definitionId = "commercial_standard";
    result.spawnDurationSeconds = 0.34f;
    result.engageDurationSeconds = 0.18f;
    result.telegraphLeadSeconds = 0.72f;
    result.attackCommitSeconds = 0.12f;
    result.recoverySeconds = 0.42f;
    result.hitReactSeconds = 0.11f;
    result.deathDurationSeconds = 0.46f;
    result.spawnScale = 0.72f;
    result.minimumDeathScale = 0.08f;
    result.commercialStateMachine = true;
    return result;
}

bool EnemyCombatDefinition::Validate(std::string* errorMessage) const {
    if (definitionId.empty()) {
        SetError(errorMessage, "EnemyCombatDefinition.definitionId must not be empty.");
        return false;
    }
    if (!std::isfinite(maximumHitPoints) || maximumHitPoints <= 0.0f) {
        SetError(errorMessage, "EnemyCombatDefinition.maximumHitPoints must be positive.");
        return false;
    }
    if (!FiniteNonNegative(spawnDurationSeconds) ||
        !FiniteNonNegative(engageDurationSeconds) ||
        !FiniteNonNegative(telegraphLeadSeconds) ||
        !FiniteNonNegative(attackCommitSeconds) ||
        !FiniteNonNegative(recoverySeconds) ||
        !FiniteNonNegative(hitReactSeconds) ||
        !FiniteNonNegative(deathDurationSeconds)) {
        SetError(errorMessage, "EnemyCombatDefinition contains an invalid duration.");
        return false;
    }
    if (!std::isfinite(spawnScale) || spawnScale <= 0.0f ||
        !std::isfinite(minimumDeathScale) || minimumDeathScale < 0.0f ||
        minimumDeathScale > 1.0f) {
        SetError(errorMessage, "EnemyCombatDefinition contains an invalid presentation scale.");
        return false;
    }
    return true;
}

EnemyCombatDefinition ResolveEnemyCombatDefinition(
    const CourseEnemyActorDesc& actorDescription) {
    const bool explicitDefinition =
        !actorDescription.combatDefinition.definitionId.empty();
    EnemyCombatDefinition definition = explicitDefinition
        ? actorDescription.combatDefinition
        : !actorDescription.actorAssetId.empty()
            ? EnemyCombatDefinition::CommercialStandard()
            : EnemyCombatDefinition::LegacyCompatible();

    definition.maximumHitPoints = definition.maximumHitPoints > 0.0f
        ? definition.maximumHitPoints
        : (std::max)(1.0f, actorDescription.hitPoints);
    if (!explicitDefinition) {
        definition.telegraphLeadSeconds = (std::max)(
            definition.commercialStateMachine ? 0.45f : 0.02f,
            actorDescription.firstShotDelay);
        if (definition.commercialStateMachine) {
            definition.recoverySeconds = (std::max)(
                0.18f,
                actorDescription.fireInterval -
                    definition.telegraphLeadSeconds -
                    definition.attackCommitSeconds);
        }
    }
    if (RailMothership::IsCombatActor(actorDescription.actorAssetId)) {
        definition.pauseAttackDuringHitReact = false;
        definition.hitReactSeconds = 0.04f;
        definition.spawnDurationSeconds = 0.65f;
    }
    std::string validationError;
    if (!definition.Validate(&validationError)) {
        definition = EnemyCombatDefinition::LegacyCompatible();
        definition.maximumHitPoints = (std::max)(1.0f, actorDescription.hitPoints);
        definition.telegraphLeadSeconds = (std::max)(0.02f, actorDescription.firstShotDelay);
    }
    return definition;
}

void EnemyCombatSystem::Reset() {
    pendingEvents_.clear();
    frameStats_ = {};
    revision_ = 0;
}

void EnemyCombatSystem::InitializeActor(CourseEnemyActor& actor) {
    actor.energyShield.Initialize(actor.desc.energyShield);
    actor.combatDefinition = ResolveEnemyCombatDefinition(actor.desc);
    EnemyCombatRuntimeState& state = actor.combatState;
    state = {};
    state.initialized = true;
    state.currentHitPoints = actor.combatDefinition.maximumHitPoints;
    state.observedFireSequence = actor.fireSequence;
    state.phase = actor.combatDefinition.commercialStateMachine
        ? EnemyCombatPhase::kSpawning
        : EnemyCombatPhase::kTelegraphing;
    state.revision = ++revision_;
    actor.desc.hitPoints = state.currentHitPoints;
    if (actor.combatDefinition.commercialStateMachine) {
        actor.fireTimer = (std::max)(actor.fireTimer,
            actor.combatDefinition.telegraphLeadSeconds);
    }
    ApplyPhaseGates(actor);
    if(actor.desc.stationaryActivationDistance<0) QueueEvent(actor, EnemyCombatEventKind::kSpawned);
}

void EnemyCombatSystem::Update(CourseSpawnRuntime& runtime,
    const EnemyCombatFrameInput& input) {
    runtime.UpdateEnemyCombat(*this, input);
}

void EnemyCombatSystem::UpdateActors(std::span<CourseEnemyActor> actors,
        CourseSpawnRuntime& runtime,
        const EnemyCombatFrameInput& input) {
    UpdateActors(actors, (std::max)(0.0f, input.deltaTime));
}

void EnemyCombatSystem::AdvancePoseForPrediction(CourseEnemyActor& actor, float deltaTime) {
    EnemyCombatSystem prediction;
    prediction.suppressEvents_ = true;
    prediction.UpdateActors(std::span<CourseEnemyActor>(&actor, 1), (std::max)(0.0f, deltaTime));
}

class EnemyCombatSystem::PhaseState {
public:
    virtual ~PhaseState() = default;
    virtual void Update(EnemyCombatSystem& system, CourseEnemyActor& actor) const = 0;
};

const EnemyCombatSystem::PhaseState& EnemyCombatSystem::StateFor(EnemyCombatPhase phase) noexcept {
    using Counter = uint32_t EnemyCombatFrameStats::*;
    class HoldingState final : public PhaseState {
    public:
        explicit HoldingState(Counter counter = nullptr) : counter_(counter) {}
    private:
        void Update(EnemyCombatSystem& system, CourseEnemyActor&) const override {
            if (counter_) ++(system.frameStats_.*counter_);
        }
        Counter counter_;
    };
    class TimedState final : public PhaseState {
    public:
        TimedState(float EnemyCombatDefinition::* duration, EnemyCombatPhase next, EnemyCombatEventKind event,
            Counter counter = nullptr, bool publish = true, bool allowImmediate = false)
            : duration_(duration), next_(next), event_(event), counter_(counter),
              publish_(publish), allowImmediate_(allowImmediate) {}
    private:
        void Update(EnemyCombatSystem& system, CourseEnemyActor& actor) const override {
            if (counter_) ++(system.frameStats_.*counter_);
            const float duration = actor.combatDefinition.*duration_;
            if ((allowImmediate_ && duration <= 0.0f) || actor.combatState.phaseElapsedSeconds >= duration)
                system.EnterPhase(actor, next_, event_, publish_);
        }
        float EnemyCombatDefinition::* duration_;
        EnemyCombatPhase next_;
        EnemyCombatEventKind event_;
        Counter counter_;
        bool publish_;
        bool allowImmediate_;
    };
    class HitReactionState final : public PhaseState {
        void Update(EnemyCombatSystem& system, CourseEnemyActor& actor) const override {
            ++system.frameStats_.reactingActors;
            const auto& state = actor.combatState;
            if (state.phaseElapsedSeconds >= actor.combatDefinition.hitReactSeconds) {
                const bool resumeTelegraph = state.resumePhase == EnemyCombatPhase::kTelegraphing;
                system.EnterPhase(actor, state.resumePhase, resumeTelegraph
                    ? EnemyCombatEventKind::kTelegraphStarted : EnemyCombatEventKind::kEngaged, resumeTelegraph);
            }
        }
    };
    class DyingState final : public PhaseState {
        void Update(EnemyCombatSystem& system, CourseEnemyActor& actor) const override {
            ++system.frameStats_.dyingActors;
            auto& state = actor.combatState;
            const float duration = actor.combatDefinition.deathDurationSeconds;
            state.deathProgress = duration > 0.0f ? Saturate(state.phaseElapsedSeconds / duration) : 1.0f;
            if (state.deathProgress >= 1.0f)
                system.EnterPhase(actor, EnemyCombatPhase::kRetired, EnemyCombatEventKind::kRetired);
        }
    };
    static const TimedState sSpawning(&EnemyCombatDefinition::spawnDurationSeconds, EnemyCombatPhase::kEngaging,
        EnemyCombatEventKind::kEngaged, &EnemyCombatFrameStats::spawningActors, true, true);
    static const TimedState sEngaging(&EnemyCombatDefinition::engageDurationSeconds, EnemyCombatPhase::kTelegraphing,
        EnemyCombatEventKind::kTelegraphStarted, nullptr, true, true);
    static const HoldingState sTelegraphing(&EnemyCombatFrameStats::telegraphingActors);
    static const TimedState sAttacking(&EnemyCombatDefinition::attackCommitSeconds, EnemyCombatPhase::kRecovering,
        EnemyCombatEventKind::kTelegraphStarted, &EnemyCombatFrameStats::attackingActors, false);
    static const TimedState sRecovering(&EnemyCombatDefinition::recoverySeconds, EnemyCombatPhase::kTelegraphing,
        EnemyCombatEventKind::kTelegraphStarted);
    static const HitReactionState sHitReaction;
    static const DyingState sDying;
    static const HoldingState sRetired;
    switch (phase) {
    case EnemyCombatPhase::kSpawning: return sSpawning;
    case EnemyCombatPhase::kEngaging: return sEngaging;
    case EnemyCombatPhase::kTelegraphing: return sTelegraphing;
    case EnemyCombatPhase::kAttacking: return sAttacking;
    case EnemyCombatPhase::kRecovering: return sRecovering;
    case EnemyCombatPhase::kHitReact: return sHitReaction;
    case EnemyCombatPhase::kDying: return sDying;
    case EnemyCombatPhase::kRetired: return sRetired;
    }
    return sRetired;
}

void EnemyCombatSystem::UpdateActors(std::span<CourseEnemyActor> actors, float dt) {
    frameStats_ = {};

    for (CourseEnemyActor& actor : actors) {
        if(actor.stationaryDormant) continue;
        if (!actor.combatState.initialized) {
            InitializeActor(actor);
        }
        EnemyCombatRuntimeState& state = actor.combatState;
        ++frameStats_.activeActors;

        state.phaseElapsedSeconds += dt;
        actor.energyShield.Update(dt);
        state.hitFlash = (std::max)(0.0f, state.hitFlash - dt * 8.0f);
        if (actor.desc.hitPoints < state.currentHitPoints) {
            state.currentHitPoints = (std::max)(0.0f, actor.desc.hitPoints);
        } else {
            actor.desc.hitPoints = state.currentHitPoints;
        }

        if (state.currentHitPoints <= 0.0f &&
            state.phase != EnemyCombatPhase::kDying &&
            state.phase != EnemyCombatPhase::kRetired) {
            EnterPhase(actor, EnemyCombatPhase::kDying, EnemyCombatEventKind::kDefeated);
            state.defeatEventPublished = true;
        }

        const bool fired = actor.fireSequence > state.observedFireSequence;
        state.observedFireSequence = actor.fireSequence;
        if (fired && state.phase != EnemyCombatPhase::kDying &&
            state.phase != EnemyCombatPhase::kRetired) {
            EnterPhase(actor, EnemyCombatPhase::kAttacking,
                EnemyCombatEventKind::kAttackCommitted);
        }

        const PhaseState& combat = StateFor(state.phase);
        combat.Update(*this, actor);

        ApplyPhaseGates(actor);
        state.revision = ++revision_;
    }

    frameStats_.eventsPublished = static_cast<uint32_t>(pendingEvents_.size());
    frameStats_.revision = revision_;
}

bool EnemyCombatSystem::SubmitDamageResult(CourseSpawnRuntime& runtime,
    const DamageResult& damageResult,
    const WeaponFeedbackEvent* feedbackEvent) {
    return runtime.NotifyEnemyDamage(*this, damageResult, feedbackEvent);
}

bool EnemyCombatSystem::SubmitDamageResultActors(std::span<CourseEnemyActor> actors,
        CourseSpawnRuntime& runtime,
        const DamageResult& damageResult,
        const WeaponFeedbackEvent* feedbackEvent) {
    if (!damageResult.requestAccepted || !damageResult.targetResolved ||
        damageResult.hitKind != RailAimHitKind::kEnemy ||
        !damageResult.damageApplied || damageResult.targetActorId == 0) {
        return false;
    }
    CourseEnemyActor* actor = FindEnemy(actors, damageResult.targetActorId);
    if (actor == nullptr) {
        return false;
    }
    const float currentHealth = actor->combatState.initialized
        ? actor->combatState.currentHitPoints : actor->desc.hitPoints;
    if (!std::isfinite(damageResult.remainingHitPoints) || damageResult.remainingHitPoints < 0.0f ||
        !std::isfinite(damageResult.appliedDamage) || damageResult.appliedDamage <= 0.0f ||
        damageResult.remainingHitPoints > currentHealth ||
        (damageResult.shotId != 0 && actor->combatState.lastDamageShotId == damageResult.shotId)) {
        return false;
    }
    if (!actor->combatState.initialized) {
        InitializeActor(*actor);
    }

    EnemyCombatRuntimeState& state = actor->combatState;
    state.currentHitPoints = (std::max)(0.0f, damageResult.remainingHitPoints);
    state.lastDamageShotId = damageResult.shotId;
    // The lock laser owns a short, localized contact flash. A full-body white
    // wash would hide both the metal faces and the subsequent core cut.
    state.hitFlash = feedbackEvent && feedbackEvent->lockOnContact ? 0.18f : 1.0f;
    actor->desc.hitPoints = state.currentHitPoints;
    const HitFeedbackKind feedbackKind = feedbackEvent != nullptr
        ? feedbackEvent->feedbackKind
        : damageResult.destroyed
            ? HitFeedbackKind::kDestroyed
            : damageResult.weakPointHit
                ? HitFeedbackKind::kWeakPointHit
                : HitFeedbackKind::kNormalHit;

    if (damageResult.destroyed || state.currentHitPoints <= 0.0f) {
        if (state.phase != EnemyCombatPhase::kDying &&
            state.phase != EnemyCombatPhase::kRetired) {
            EnterPhase(*actor, EnemyCombatPhase::kDying,
                EnemyCombatEventKind::kDefeated, false);
            actor->defeatedPose.primaryDestruction=feedbackEvent && !feedbackEvent->lockOnContact &&
                feedbackEvent->damageType==WeaponDamageType::kEnergy;
            if(actor->hasDefeatedPose && feedbackEvent) {
                ConfigureTwinShieldDroneDestructionHit(actor->defeatedPose,
                    feedbackEvent->worldPosition,feedbackEvent->incomingDirection,actor->actorId);
            }
        }
        if (!state.defeatEventPublished) {
            QueueEvent(*actor, EnemyCombatEventKind::kDefeated,
                damageResult.shotId, damageResult.appliedDamage, feedbackKind);
            state.defeatEventPublished = true;
        }
    } else if (damageResult.preserveEnemyAttack || RailMothership::IsCombatActor(actor->desc.actorAssetId)) {
        // Publish the impact while the active warning or cooldown keeps its clock.
        QueueEvent(*actor, EnemyCombatEventKind::kHitReacted,
            damageResult.shotId, damageResult.appliedDamage, feedbackKind);
    } else {
        state.resumePhase = EnemyCombatPhase::kRecovering;
        EnterPhase(*actor, EnemyCombatPhase::kHitReact,
            EnemyCombatEventKind::kHitReacted, false);
        QueueEvent(*actor, EnemyCombatEventKind::kHitReacted,
            damageResult.shotId, damageResult.appliedDamage, feedbackKind);
    }
    ApplyPhaseGates(*actor);
    state.revision = ++revision_;
    return true;
}

bool EnemyCombatSystem::ForceDefeat(CourseSpawnRuntime& runtime,
    uint32_t actorId) {
    return runtime.DefeatEnemy(*this, actorId);
}

bool EnemyCombatSystem::ForceDefeatActors(std::span<CourseEnemyActor> actors,
        CourseSpawnRuntime& runtime,
        uint32_t actorId) {
    CourseEnemyActor* actor = FindEnemy(actors, actorId);
    if (actor == nullptr) {
        return false;
    }
    if (!actor->combatState.initialized) {
        InitializeActor(*actor);
    }
    EnemyCombatRuntimeState& state = actor->combatState;
    if (state.phase == EnemyCombatPhase::kDying ||
        state.phase == EnemyCombatPhase::kRetired) {
        return false;
    }
    state.currentHitPoints = 0.0f;
    actor->desc.hitPoints = 0.0f;
    EnterPhase(*actor, EnemyCombatPhase::kDying,
        EnemyCombatEventKind::kDefeated, false);
    if (!state.defeatEventPublished) {
        QueueEvent(*actor, EnemyCombatEventKind::kDefeated);
        state.defeatEventPublished = true;
    }
    ApplyPhaseGates(*actor);
    return true;
}

std::vector<EnemyCombatEvent> EnemyCombatSystem::ConsumeEvents() {
    std::vector<EnemyCombatEvent> result = std::move(pendingEvents_);
    pendingEvents_.clear();
    return result;
}

void EnemyCombatSystem::EnterPhase(
    CourseEnemyActor& actor,
    EnemyCombatPhase phase,
    EnemyCombatEventKind eventKind,
    bool publishEvent) {
    EnemyCombatRuntimeState& state = actor.combatState;
    if (state.phase == phase) {
        return;
    }
    if(phase==EnemyCombatPhase::kDying && actor.desc.meshId=="twin_shield_hull" &&
        !IsRailElitePursuer(actor.desc.actorAssetId)) {
        actor.hasDefeatedPose=actor.weaponMount.ready;
        if(actor.hasDefeatedPose) actor.defeatedPose=actor.weaponMount.dronePose;
    }
    state.phase = phase;
    state.phaseElapsedSeconds = 0.0f;
    if (phase == EnemyCombatPhase::kTelegraphing &&
        actor.combatDefinition.commercialStateMachine) {
        actor.fireTimer = (std::max)(
            actor.fireTimer,
            actor.combatDefinition.telegraphLeadSeconds);
    }
    ApplyPhaseGates(actor);
    if (publishEvent) {
        QueueEvent(actor, eventKind);
    }
}

void EnemyCombatSystem::ApplyPhaseGates(CourseEnemyActor& actor) {
    EnemyCombatRuntimeState& state = actor.combatState;
    const EnemyCombatDefinition& definition = actor.combatDefinition;
    state.canBeTargeted = true;
    state.canReceiveDamage = true;
    state.canTelegraph = true;
    state.canFire = true;
    state.presentationAlpha = 1.0f;
    state.presentationScale = 1.0f;

    if (!definition.commercialStateMachine) {
        if (state.phase == EnemyCombatPhase::kDying ||
            state.phase == EnemyCombatPhase::kRetired) {
            state.canBeTargeted = false;
            state.canReceiveDamage = false;
            state.canTelegraph = false;
            state.canFire = false;
        }
        return;
    }

    switch (state.phase) {
    case EnemyCombatPhase::kSpawning: {
        const float progress = definition.spawnDurationSeconds > 0.0f
            ? Saturate(state.phaseElapsedSeconds / definition.spawnDurationSeconds)
            : 1.0f;
        state.canBeTargeted = definition.targetableWhileSpawning;
        state.canReceiveDamage = definition.damageableWhileSpawning;
        state.canTelegraph = false;
        state.canFire = false;
        state.presentationAlpha = progress;
        state.presentationScale = definition.spawnScale +
            (1.0f - definition.spawnScale) * progress;
        break;
    }
    case EnemyCombatPhase::kEngaging:
        state.canTelegraph = false;
        state.canFire = false;
        break;
    case EnemyCombatPhase::kTelegraphing:
        break;
    case EnemyCombatPhase::kAttacking:
        state.canFire = false;
        break;
    case EnemyCombatPhase::kRecovering:
        state.canTelegraph = false;
        state.canFire = false;
        break;
    case EnemyCombatPhase::kHitReact:
        state.canTelegraph = false;
        state.canFire = !definition.pauseAttackDuringHitReact;
        break;
    case EnemyCombatPhase::kDying:
        state.canBeTargeted = false;
        state.canReceiveDamage = false;
        state.canTelegraph = false;
        state.canFire = false;
        state.presentationAlpha = 1.0f - state.deathProgress;
        state.presentationScale = 1.0f -
            (1.0f - definition.minimumDeathScale) * state.deathProgress;
        break;
    case EnemyCombatPhase::kRetired:
        state.canBeTargeted = false;
        state.canReceiveDamage = false;
        state.canTelegraph = false;
        state.canFire = false;
        state.presentationAlpha = 0.0f;
        state.presentationScale = 0.0f;
        break;
    }
    if (state.phase == EnemyCombatPhase::kDying || state.phase == EnemyCombatPhase::kRetired) {
        // Damage can arrive after the attack update. Cancel immediately in the
        // same frame, so no retained warning or muzzle light survives defeat.
        actor.behaviorState.attackIntentActive = false;
        actor.behaviorState.telegraphPresented = false;
        actor.behaviorState.attackTimeRemaining = 0;
        actor.attackState.tokenReserved = false;
        actor.attackState.tokenId = 0;
        actor.attackState.telegraphPresented = false;
        actor.attackState.committedThisFrame = false;
        actor.attackState.phase = EnemyAttackRuntimePhase::kCancelled;
        actor.targetingState.solutionLocked = false;
        actor.fireEnvironmentReady = actor.fireSafetyAllowed = false;
    }
}

void EnemyCombatSystem::QueueEvent(
    const CourseEnemyActor& actor,
    EnemyCombatEventKind kind,
    uint64_t shotId,
    float appliedDamage,
    HitFeedbackKind feedbackKind) {
    if (suppressEvents_) return;
    constexpr size_t kMaximumPendingEvents = 512;
    if (pendingEvents_.size() >= kMaximumPendingEvents) {
        pendingEvents_.erase(pendingEvents_.begin());
    }
    EnemyCombatEvent event{};
    event.kind = kind;
    event.actorId = actor.actorId;
    event.shotId = shotId;
    event.definitionId = actor.combatDefinition.definitionId;
    event.actorAssetId = actor.desc.actorAssetId;
    event.placementGuid = actor.desc.sourcePlacementGuid;
    event.waveId = actor.desc.waveId;
    event.appliedDamage = appliedDamage;
    event.remainingHitPoints = actor.combatState.currentHitPoints;
    event.feedbackKind = feedbackKind;
    pendingEvents_.push_back(std::move(event));
}

const char* ToString(EnemyCombatPhase phase) noexcept {
    switch (phase) {
    case EnemyCombatPhase::kSpawning: return "Spawning";
    case EnemyCombatPhase::kEngaging: return "Engaging";
    case EnemyCombatPhase::kTelegraphing: return "Telegraphing";
    case EnemyCombatPhase::kAttacking: return "Attacking";
    case EnemyCombatPhase::kRecovering: return "Recovering";
    case EnemyCombatPhase::kHitReact: return "HitReact";
    case EnemyCombatPhase::kDying: return "Dying";
    case EnemyCombatPhase::kRetired: return "Retired";
    }
    return "Unknown";
}

const char* ToString(EnemyCombatEventKind kind) noexcept {
    switch (kind) {
    case EnemyCombatEventKind::kSpawned: return "Spawned";
    case EnemyCombatEventKind::kEngaged: return "Engaged";
    case EnemyCombatEventKind::kTelegraphStarted: return "TelegraphStarted";
    case EnemyCombatEventKind::kAttackCommitted: return "AttackCommitted";
    case EnemyCombatEventKind::kHitReacted: return "HitReacted";
    case EnemyCombatEventKind::kDefeated: return "Defeated";
    case EnemyCombatEventKind::kRetired: return "Retired";
    }
    return "Unknown";
}
