#include <cstdint>
#include "RailRearPursuitRules.h"
#include "EnemyBehaviorSystem.h"

#include "CourseSpawnRuntime.h"
#include "RailGroundBatteryAttack.h"
#include "RailCavernLightning.h"

#include <algorithm>
#include <cmath>
#include <cctype>

namespace {
constexpr float kTau = 6.28318530717958647692f;

struct EnemyMovementOffset {
    float lateral = 0.0f;
    float vertical = 0.0f;
    float forward = 0.0f;
};

// Actor-local timers and engagement state remain in the runtime. A movement
// implementation only evaluates the base offset at the supplied phase.
class EnemyMovementPattern {
public:
    virtual ~EnemyMovementPattern() = default;
    virtual EnemyMovementOffset Evaluate(
        const EnemyBehaviorDefinition& definition, float phase, uint32_t actorId) const noexcept = 0;
};

class AssaultMovement final : public EnemyMovementPattern {
    EnemyMovementOffset Evaluate(const EnemyBehaviorDefinition& definition,
        float phase, uint32_t) const noexcept override {
        return {std::sin(phase) * definition.lateralAmplitude,
            std::sin(phase * 0.53f) * definition.verticalAmplitude};
    }
};

class FlankerMovement final : public EnemyMovementPattern {
    EnemyMovementOffset Evaluate(const EnemyBehaviorDefinition& definition,
        float phase, uint32_t actorId) const noexcept override {
        const float side = (actorId & 1u) != 0 ? 1.0f : -1.0f;
        return {side * definition.lateralAmplitude * (0.58f + 0.42f * std::sin(phase)),
            std::cos(phase * 0.64f) * definition.verticalAmplitude};
    }
};

class CosineVerticalMovement final : public EnemyMovementPattern {
public:
    explicit CosineVerticalMovement(float verticalFrequency) noexcept
        : verticalFrequency_(verticalFrequency) {}

private:
    EnemyMovementOffset Evaluate(const EnemyBehaviorDefinition& definition,
        float phase, uint32_t) const noexcept override {
        return {std::sin(phase) * definition.lateralAmplitude,
            std::cos(phase * verticalFrequency_) * definition.verticalAmplitude};
    }

    float verticalFrequency_;
};

class InterceptorMovement final : public EnemyMovementPattern {
    EnemyMovementOffset Evaluate(const EnemyBehaviorDefinition& definition,
        float phase, uint32_t) const noexcept override {
        return {std::sin(phase) * definition.lateralAmplitude,
            std::sin(phase * 2.0f) * definition.verticalAmplitude,
            std::cos(phase) * 1.1f};
    }
};

class BossMovement final : public EnemyMovementPattern {
    EnemyMovementOffset Evaluate(const EnemyBehaviorDefinition& definition,
        float phase, uint32_t) const noexcept override {
        return {std::sin(phase) * definition.lateralAmplitude,
            std::sin(phase * 0.5f) * definition.verticalAmplitude,
            std::cos(phase * 0.35f) * 0.8f};
    }
};

class StationaryMovement final : public EnemyMovementPattern {
    EnemyMovementOffset Evaluate(const EnemyBehaviorDefinition&,
        float, uint32_t) const noexcept override {
        return {};
    }
};

const EnemyMovementPattern& MovementPatternFor(EnemyBehaviorArchetype archetype) noexcept {
    static const AssaultMovement sAssault;
    static const FlankerMovement sFlanker;
    static const CosineVerticalMovement sSniper(0.72f);
    static const InterceptorMovement sInterceptor;
    static const StationaryMovement sStationary;
    static const CosineVerticalMovement sSupport(1.0f);
    static const BossMovement sBoss;
    switch (archetype) {
    case EnemyBehaviorArchetype::kAssault: return sAssault;
    case EnemyBehaviorArchetype::kFlanker: return sFlanker;
    case EnemyBehaviorArchetype::kSniper: return sSniper;
    case EnemyBehaviorArchetype::kInterceptor: return sInterceptor;
    case EnemyBehaviorArchetype::kTurret: return sStationary;
    case EnemyBehaviorArchetype::kSupport: return sSupport;
    case EnemyBehaviorArchetype::kBoss: return sBoss;
    }
    return sStationary;
}

bool FiniteNonNegative(float value) noexcept {
    return std::isfinite(value) && value >= 0.0f;
}

void SetError(std::string* errorMessage, const char* message) {
    if (errorMessage != nullptr) *errorMessage = message;
}

std::string Lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
        [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return value;
}

bool Contains(const std::string& text, const char* token) {
    return Lower(text).find(token) != std::string::npos;
}

EnemyBehaviorArchetype ArchetypeForDescription(
    const CourseEnemyActorDesc& description) noexcept {
    const std::string identity = description.actorAssetId + " " + description.role;
    if (Contains(identity, "boss") || Contains(identity, "gatekeeper")) {
        return EnemyBehaviorArchetype::kBoss;
    }
    if (Contains(identity, "turret") || Contains(identity, "anchor")) {
        return EnemyBehaviorArchetype::kTurret;
    }
    if (Contains(identity, "interceptor") || Contains(identity, "cross")) {
        return EnemyBehaviorArchetype::kInterceptor;
    }
    if (Contains(identity, "sniper") || Contains(identity, "probe")) {
        return EnemyBehaviorArchetype::kSniper;
    }
    if (Contains(identity, "chaser") || Contains(identity, "flank") ||
        Contains(identity, "pursuit")) {
        return EnemyBehaviorArchetype::kFlanker;
    }
    if (Contains(identity, "leader") || Contains(identity, "support")) {
        return EnemyBehaviorArchetype::kSupport;
    }
    return EnemyBehaviorArchetype::kAssault;
}

float Saturate(float value) noexcept {
    return (std::clamp)(value, 0.0f, 1.0f);
}

float SmoothStep(float value) noexcept {
    const float t = Saturate(value);
    return t * t * (3.0f - 2.0f * t);
}

float SeverityForArchetype(EnemyBehaviorArchetype archetype) noexcept {
    switch (archetype) {
    case EnemyBehaviorArchetype::kAssault: return 0.45f;
    case EnemyBehaviorArchetype::kFlanker: return 0.56f;
    case EnemyBehaviorArchetype::kSniper: return 0.74f;
    case EnemyBehaviorArchetype::kInterceptor: return 0.64f;
    case EnemyBehaviorArchetype::kTurret: return 0.60f;
    case EnemyBehaviorArchetype::kSupport: return 0.52f;
    case EnemyBehaviorArchetype::kBoss: return 1.0f;
    }
    return 0.5f;
}

bool HasAttackPassTurn(
    const CourseEnemyActor& actor, const CourseSpawnRuntime& runtime) {
    // Entry must finish before a readable stationary pose can begin.
    if (actor.entranceExitState.initialized &&
        actor.entranceExitState.phase != EnemyEntranceExitPhase::kActive) {
        return false;
    }
    for (const CourseEnemyActor& peer : runtime.Enemies()) {
        if (peer.actorId == actor.actorId || peer.desc.waveId != actor.desc.waveId ||
            !peer.behaviorDefinition.choreographedAttackPass ||
            peer.desc.hitPoints <= 0.0f ||
            peer.combatState.phase == EnemyCombatPhase::kDying ||
            peer.combatState.phase == EnemyCombatPhase::kRetired) continue;
        const EnemyBehaviorState peerState = peer.behaviorState.state;
        if (peerState == EnemyBehaviorState::kAiming) return false;
        // Prepare the next shooter during the tail of a visible warning.
        // Its own full warning still runs, under the shared attack budget.
        if (peerState == EnemyBehaviorState::kRequestingAttack &&
            (!peer.attackState.tokenReserved || !peer.behaviorState.telegraphPresented ||
             peer.behaviorState.attackTimeRemaining > peer.behaviorDefinition.attackPassHandoffLeadSeconds)) return false;
        if (peerState == EnemyBehaviorState::kEvading &&
            peer.behaviorDefinition.attackPassHandoffLeadSeconds <= 0.0f) return false;
        // Preserve leader/left/right order even if a preceding actor is still
        // establishing its band. A defeated or departing actor yields its turn.
        if (peerState != EnemyBehaviorState::kRetreating &&
            peerState != EnemyBehaviorState::kDisabled &&
            peerState != EnemyBehaviorState::kRequestingAttack &&
            peerState != EnemyBehaviorState::kEvading &&
            (peer.behaviorDefinition.attackPassStartDelaySeconds <
                actor.behaviorDefinition.attackPassStartDelaySeconds ||
             (peer.behaviorDefinition.attackPassStartDelaySeconds ==
                actor.behaviorDefinition.attackPassStartDelaySeconds &&
              peer.actorId < actor.actorId))) return false;
    }
    return true;
}
} // namespace

EnemyBehaviorDefinition EnemyBehaviorDefinition::LegacyDirect() {
    EnemyBehaviorDefinition result{};
    result.definitionId = "legacy_direct";
    result.entryDurationSeconds = 0.0f;
    result.positioningDurationSeconds = 0.0f;
    result.aimingDurationSeconds = 0.0f;
    result.attackLeadSeconds = 0.0f;
    result.evadeDurationSeconds = 0.0f;
    result.repositionDurationSeconds = 0.0f;
    result.lateralAmplitude = 0.0f;
    result.verticalAmplitude = 0.0f;
    result.movementFrequency = 0.0f;
    result.commercialBehavior = false;
    result.movementEnabled = false;
    result.requireTelegraphPresentation = false;
    return result;
}

EnemyBehaviorDefinition EnemyBehaviorDefinition::Commercial(
    EnemyBehaviorArchetype archetype) {
    static const EnemyBehaviorDefinition sKPresets[]{
        {.archetype = EnemyBehaviorArchetype::kAssault}, {
            .archetype = EnemyBehaviorArchetype::kFlanker,
            .entryDurationSeconds = 0.28f,
            .positioningDurationSeconds = 0.24f,
            .lateralAmplitude = 4.2f,
            .verticalAmplitude = 0.85f,
            .movementFrequency = 0.58f,
            .maximumBankRadians = 0.42f,
        }, {
            .archetype = EnemyBehaviorArchetype::kSniper,
            .positioningDurationSeconds = 0.46f,
            .aimingDurationSeconds = 0.52f,
            .attackLeadSeconds = 0.82f,
            .attackCooldownSeconds = 1.35f,
            .lateralAmplitude = 0.65f,
            .verticalAmplitude = 0.34f,
            .movementFrequency = 0.32f,
        }, {
            .archetype = EnemyBehaviorArchetype::kInterceptor,
            .entryDurationSeconds = 0.22f,
            .positioningDurationSeconds = 0.18f,
            .aimingDurationSeconds = 0.18f,
            .attackLeadSeconds = 0.46f,
            .lateralAmplitude = 5.5f,
            .verticalAmplitude = 1.25f,
            .movementFrequency = 0.92f,
            .maximumBankRadians = 0.50f,
        }, {
            .archetype = EnemyBehaviorArchetype::kTurret,
            .entryDurationSeconds = 0.18f,
            .positioningDurationSeconds = 0.18f,
            .aimingDurationSeconds = 0.34f,
            .attackLeadSeconds = 0.68f,
            .attackCooldownSeconds = 1.05f,
            .lateralAmplitude = 0.0f,
            .verticalAmplitude = 0.0f,
            .movementFrequency = 0.0f,
            .maximumBankRadians = 0.0f,
            .movementEnabled = false,
        }, {
            .archetype = EnemyBehaviorArchetype::kSupport,
            .positioningDurationSeconds = 0.38f,
            .attackCooldownSeconds = 1.10f,
            .lateralAmplitude = 2.6f,
            .verticalAmplitude = 1.4f,
            .movementFrequency = 0.44f,
        }, {
            .archetype = EnemyBehaviorArchetype::kBoss,
            .entryDurationSeconds = 0.52f,
            .positioningDurationSeconds = 0.42f,
            .aimingDurationSeconds = 0.38f,
            .attackLeadSeconds = 0.76f,
            .attackCooldownSeconds = 0.92f,
            .evadeDurationSeconds = 0.34f,
            .repositionDurationSeconds = 0.48f,
            .lateralAmplitude = 3.4f,
            .verticalAmplitude = 1.8f,
            .movementFrequency = 0.28f,
            .maximumBankRadians = 0.18f,
        },
    };

    const auto preset = std::ranges::find(sKPresets, archetype, &EnemyBehaviorDefinition::archetype);
    EnemyBehaviorDefinition result = preset != std::ranges::end(sKPresets)
        ? *preset : EnemyBehaviorDefinition{};
    result.archetype = archetype;
    result.commercialBehavior = true;
    result.definitionId = std::string("commercial_") + ToString(archetype);
    return result;
}

bool EnemyBehaviorDefinition::Validate(std::string* errorMessage) const {
    if (definitionId.empty()) {
        SetError(errorMessage, "EnemyBehaviorDefinition.definitionId must not be empty.");
        return false;
    }
    if (!FiniteNonNegative(entryDurationSeconds) ||
        !FiniteNonNegative(positioningDurationSeconds) ||
        !FiniteNonNegative(aimingDurationSeconds) ||
        !FiniteNonNegative(attackLeadSeconds) ||
        !FiniteNonNegative(attackCooldownSeconds) ||
        !FiniteNonNegative(evadeDurationSeconds) ||
        !FiniteNonNegative(repositionDurationSeconds) ||
        !FiniteNonNegative(lateralAmplitude) ||
        !FiniteNonNegative(verticalAmplitude) ||
        !FiniteNonNegative(movementFrequency) ||
        !FiniteNonNegative(forwardMotionScale) ||
        !FiniteNonNegative(maximumBankRadians) ||
        !FiniteNonNegative(engagementBandMinimumForwardDistance) ||
        !FiniteNonNegative(engagementBandPreferredForwardDistance) ||
        !FiniteNonNegative(engagementBandMaximumForwardDistance) ||
        !FiniteNonNegative(engagementBandDisengageForwardDistance) ||
        !FiniteNonNegative(engagementBandPositionGain) ||
        !FiniteNonNegative(engagementBandMaximumCorrectionSpeed) ||
        !FiniteNonNegative(engagementBandVelocityResponse) ||
        !FiniteNonNegative(attackPassStartDelaySeconds) ||
        !FiniteNonNegative(attackPassRecoilSeconds) ||
        !FiniteNonNegative(attackPassHandoffLeadSeconds) ||
        attackPassHandoffLeadSeconds > attackLeadSeconds) {
        SetError(errorMessage, "EnemyBehaviorDefinition contains an invalid value.");
        return false;
    }
    if (maintainForwardEngagementBand &&
        (!(engagementBandDisengageForwardDistance <
                engagementBandMinimumForwardDistance) ||
         !(engagementBandMinimumForwardDistance <
                engagementBandPreferredForwardDistance) ||
         !(engagementBandPreferredForwardDistance <
                engagementBandMaximumForwardDistance) ||
         engagementBandPositionGain <= 0.0f ||
         engagementBandMaximumCorrectionSpeed <= 0.0f ||
         engagementBandVelocityResponse <= 0.0f)) {
        SetError(errorMessage, "EnemyBehaviorDefinition engagement band is invalid.");
        return false;
    }
    if (choreographedAttackPass &&
        (!commercialBehavior || !maintainForwardEngagementBand ||
         aimingDurationSeconds <= 0.0f || attackPassRecoilSeconds <= 0.0f)) {
        SetError(errorMessage, "Attack pass requires commercial forward-band behavior and positive pose/recoil durations.");
        return false;
    }
    return true;
}

EnemyBehaviorDefinition ResolveEnemyBehaviorDefinition(
    const CourseEnemyActorDesc& actorDescription) {
    const bool explicitDefinition =
        !actorDescription.behaviorDefinition.definitionId.empty();
    EnemyBehaviorDefinition result = explicitDefinition
        ? actorDescription.behaviorDefinition
        : actorDescription.actorAssetId.empty()
            ? EnemyBehaviorDefinition::LegacyDirect()
            : EnemyBehaviorDefinition::Commercial(
                ArchetypeForDescription(actorDescription));
    if (result.commercialBehavior) {
        result.attackLeadSeconds = (std::max)(
            result.attackLeadSeconds,
            actorDescription.combatDefinition.telegraphLeadSeconds > 0.0f
                ? actorDescription.combatDefinition.telegraphLeadSeconds
                : 0.45f);
        if (actorDescription.waveId == RailGroundBattery::kArchBatteryWave)
            result.attackLeadSeconds = RailGroundBattery::kArchWarningSeconds;
        result.attackCooldownSeconds = (std::max)(
            result.attackCooldownSeconds,
            actorDescription.fireInterval);
    }
    std::string error;
    if (!result.Validate(&error)) {
        result = actorDescription.actorAssetId.empty()
            ? EnemyBehaviorDefinition::LegacyDirect()
            : EnemyBehaviorDefinition::Commercial(
                ArchetypeForDescription(actorDescription));
    }
    return result;
}

void EnemyBehaviorSystem::Reset() {
    frame_ = {};
    pendingEvents_.clear();
    revision_ = 0;
    previousPlayerDistance_ = 0.0f;
    hasPreviousPlayerDistance_ = false;
}

void EnemyBehaviorSystem::InitializeActor(CourseEnemyActor& actor) {
    actor.behaviorDefinition = ResolveEnemyBehaviorDefinition(actor.desc);
    EnemyBehaviorRuntimeState& state = actor.behaviorState;
    state = {};
    state.initialized = true;
    state.authoredForwardOffset = actor.desc.distanceOffset;
    state.authoredLateralOffset = actor.desc.lateralOffset;
    state.authoredVerticalOffset = actor.desc.verticalOffset;
    state.deterministicPhase =
        static_cast<float>((actor.actorId * 2654435761u) % 1024u) / 1024.0f * kTau;
    if (actor.desc.meshId == "twin_shield_hull" &&
        actor.behaviorDefinition.maintainForwardEngagementBand &&
        !actor.behaviorDefinition.choreographedAttackPass) {
        uint32_t bits=actor.actorId^0x74e132abu;
        bits^=bits>>16;bits*=0x7feb352du;bits^=bits>>15;
        bits*=0x846ca68bu;bits^=bits>>16;
        const float span=actor.behaviorDefinition.engagementBandMaximumForwardDistance-
            actor.behaviorDefinition.engagementBandMinimumForwardDistance;
        const float nearHome=actor.behaviorDefinition.engagementBandMinimumForwardDistance+
            (std::min)(6.0f,span*0.2f);
        const float farHome=(std::max)(nearHome,
            actor.behaviorDefinition.engagementBandMaximumForwardDistance-(std::min)(7.0f,span*0.2f));
        state.hoverPreferredForwardDistance=nearHome+(farHome-nearHome)*
            static_cast<float>(bits&0xffffu)/65535.0f;
    }
    state.attackCooldownRemaining = (std::max)(
        actor.desc.firstShotDelay,
        actor.behaviorDefinition.positioningDurationSeconds);
    if (actor.behaviorDefinition.choreographedAttackPass) {
        state.attackCooldownRemaining = (std::max)(
            state.attackCooldownRemaining,
            actor.behaviorDefinition.attackPassStartDelaySeconds);
    }
    state.engagementBandVelocity =
        actor.desc.forwardSpeed * actor.behaviorDefinition.forwardMotionScale;
    state.state = actor.behaviorDefinition.commercialBehavior
        ? EnemyBehaviorState::kDormant
        : EnemyBehaviorState::kAiming;
    state.revision = ++revision_;
}

void EnemyBehaviorSystem::Update(CourseSpawnRuntime& runtime,
    const EnemyBehaviorFrameInput& input) {
    runtime.UpdateEnemyBehavior(*this, input);
}

struct EnemyBehaviorSystem::BehaviorTick {
    EnemyBehaviorSystem& system;
    CourseEnemyActor& actor;
    CourseSpawnRuntime& runtime;
    float deltaTime;
    float playerDistance;
    float playerForwardSpeed;
};

class EnemyBehaviorSystem::BehaviorState {
public:
    virtual ~BehaviorState() = default;
    virtual void Update(const BehaviorTick& tick) const = 0;
};

const EnemyBehaviorSystem::BehaviorState& EnemyBehaviorSystem::StateFor(EnemyBehaviorState state) noexcept {
    class TimedState final : public BehaviorState {
    public:
        TimedState(float EnemyBehaviorDefinition::* duration, EnemyBehaviorState next)
            : duration_(duration), next_(next) {}

    private:
        void Update(const BehaviorTick& tick) const override {
            if (tick.actor.behaviorState.stateElapsedSeconds >= tick.actor.behaviorDefinition.*duration_) {
                tick.system.EnterState(tick.actor, next_);
            }
        }

        float EnemyBehaviorDefinition::* duration_;
        EnemyBehaviorState next_;
    };

    class PositioningState final : public BehaviorState {
        void Update(const BehaviorTick& tick) const override {
            const auto& actor = tick.actor;
            const auto& definition = actor.behaviorDefinition;
            const auto& state = actor.behaviorState;
            if (!(state.stateElapsedSeconds >= definition.positioningDurationSeconds &&
                state.attackCooldownRemaining <= 0.0f)) return;

            // Leave room for the aiming handoff and admission frames before
            // the visible warning starts, including during high-speed travel.
            if (RailGroundBattery::IsPredictive(actor.desc.actorAssetId)) {
                const float forward = actor.desc.spawnDistance + actor.desc.distanceOffset - tick.playerDistance;
                const float lead = tick.playerForwardSpeed *
                    (definition.aimingDurationSeconds + definition.attackLeadSeconds + 2.0f * tick.deltaTime);
                const float minimum = RailGroundBattery::MinimumFireDistanceFor(
                    actor.desc.waveId, actor.desc.spawnDistance, actor.fireSequence > 0) + lead;
                if (!(forward >= minimum)) return;
                if (actor.fireSequence == 0 &&
                    !(forward <= RailGroundBattery::FirstShotDistance(actor.desc.waveId, actor.desc.spawnDistance) + lead)) return;
            }
            if ((!definition.maintainForwardEngagementBand || state.engagementBandAttackAllowed) &&
                (!definition.choreographedAttackPass || HasAttackPassTurn(actor, tick.runtime))) {
                tick.system.EnterState(tick.actor, EnemyBehaviorState::kAiming);
            }
        }
    };

    class AimingState final : public BehaviorState {
        void Update(const BehaviorTick& tick) const override {
            const auto& definition = tick.actor.behaviorDefinition;
            const auto& state = tick.actor.behaviorState;
            if (state.stateElapsedSeconds >= definition.aimingDurationSeconds &&
                (!definition.maintainForwardEngagementBand || state.engagementBandAttackAllowed)) {
                tick.system.BeginAttackIntent(tick.actor);
            }
        }
    };

    class AttackRequestState final : public BehaviorState {
        void Update(const BehaviorTick& tick) const override {
            auto& actor = tick.actor;
            auto& state = actor.behaviorState;
            // Queuing must never consume the readable charge-up interval.
            if (actor.fireEnvironmentReady && actor.attackState.tokenReserved && state.telegraphPresented) {
                state.attackTimeRemaining = (std::max)(0.0f, state.attackTimeRemaining - tick.deltaTime);
            }
            actor.fireTimer = state.attackTimeRemaining;
        }
    };

    class EvadingState final : public BehaviorState {
        void Update(const BehaviorTick& tick) const override {
            auto& actor = tick.actor;
            const auto& definition = actor.behaviorDefinition;
            auto& state = actor.behaviorState;
            if (definition.choreographedAttackPass &&
                state.stateElapsedSeconds >= definition.attackPassRecoilSeconds) {
                if (actor.HoldsCombatPositionUntilResolved()) {
                    tick.system.EnterState(actor, EnemyBehaviorState::kRepositioning);
                    return;
                }
                tick.system.EnterState(actor, EnemyBehaviorState::kRetreating);
                tick.runtime.RequestEnemyExit(actor.actorId);
                state.engagementBandExitRequested = true;
            } else if (!definition.choreographedAttackPass &&
                state.stateElapsedSeconds >= definition.evadeDurationSeconds) {
                tick.system.EnterState(actor, EnemyBehaviorState::kRepositioning);
            }
        }
    };

    // Retreat and disable are driven by lifetime/combat notifications.
    class WaitingState final : public BehaviorState {
        void Update(const BehaviorTick&) const override {}
    };

    static const TimedState sEntering(&EnemyBehaviorDefinition::entryDurationSeconds, EnemyBehaviorState::kPositioning);
    static const PositioningState sPositioning;
    static const AimingState sAiming;
    static const AttackRequestState sRequestingAttack;
    static const EvadingState sEvading;
    static const TimedState sRepositioning(&EnemyBehaviorDefinition::repositionDurationSeconds, EnemyBehaviorState::kPositioning);
    static const WaitingState sWaiting;
    switch (state) {
    case EnemyBehaviorState::kEntering: return sEntering;
    case EnemyBehaviorState::kPositioning: return sPositioning;
    case EnemyBehaviorState::kAiming: return sAiming;
    case EnemyBehaviorState::kRequestingAttack: return sRequestingAttack;
    case EnemyBehaviorState::kEvading: return sEvading;
    case EnemyBehaviorState::kRepositioning: return sRepositioning;
    case EnemyBehaviorState::kRetreating:
    case EnemyBehaviorState::kDisabled:
    case EnemyBehaviorState::kDormant: return sWaiting;
    }
    return sWaiting;
}

void EnemyBehaviorSystem::UpdateActors(std::span<CourseEnemyActor> actors,
        CourseSpawnRuntime& runtime,
        const EnemyBehaviorFrameInput& input, uint32_t lateralHoldActorId) {
    frame_ = {};
    const float dt = std::isfinite(input.deltaTime)
        ? (std::clamp)(input.deltaTime, 0.0f, 0.25f)
        : 0.0f;
    const float playerDistance = std::isfinite(input.playerDistance)
        ? input.playerDistance : 0.0f;
    float playerForwardSpeed = 0.0f;
    if (hasPreviousPlayerDistance_ && dt > 0.0001f) {
        const float distanceDelta = playerDistance - previousPlayerDistance_;
        const float discontinuityThreshold = (std::max)(24.0f, dt * 96.0f);
        if (distanceDelta >= 0.0f && distanceDelta <= discontinuityThreshold) {
            playerForwardSpeed = (std::clamp)(
                distanceDelta / dt, 0.0f, 160.0f);
        }
    }
    previousPlayerDistance_ = playerDistance;
    hasPreviousPlayerDistance_ = true;
    for (CourseEnemyActor& actor : actors) {
        if (!actor.behaviorState.initialized) InitializeActor(actor);
        if(actor.stationaryDormant) continue;
        EnemyBehaviorRuntimeState& state = actor.behaviorState;
        const EnemyBehaviorDefinition& definition = actor.behaviorDefinition;
        ++frame_.activeActors;
        if (!definition.commercialBehavior || actor.startupFlightControlled) continue;

        const bool combatDisabled = actor.combatState.initialized &&
            (actor.combatState.phase == EnemyCombatPhase::kDying ||
             actor.combatState.phase == EnemyCombatPhase::kRetired);
        if (combatDisabled) {
            if (state.state != EnemyBehaviorState::kDisabled) {
                EnterState(actor, EnemyBehaviorState::kDisabled,
                    EnemyBehaviorEventKind::kDisabled);
            }
            state.attackIntentActive = false;
            actor.fireTimer = definition.attackCooldownSeconds;
            state.revision = ++revision_;
            continue;
        }
        const bool combatSpawning = actor.combatState.initialized &&
            actor.combatState.phase == EnemyCombatPhase::kSpawning;
        if (definition.maintainForwardEngagementBand &&
            ((actor.entranceExitState.initialized && actor.entranceExitState.exitRequested) ||
             state.engagementBandExitRequested)) {
            state.attackIntentActive = false;
            state.telegraphPresented = false;
            state.attackTimeRemaining = 0.0f;
            state.engagementBandExitRequested = true;
            EnterState(actor, EnemyBehaviorState::kRetreating);
        }
        if (combatSpawning) {
            // Spawning visuals must follow the cart too; otherwise a delayed
            // entrance can already be overtaken when combat becomes active.
            if (definition.maintainForwardEngagementBand) {
                ApplyMovement(actor, dt, playerDistance, playerForwardSpeed, false);
            }
            state.state = EnemyBehaviorState::kDormant;
            state.stateElapsedSeconds = 0.0f;
            actor.fireTimer = (std::max)(actor.fireTimer, definition.attackLeadSeconds);
            state.revision = ++revision_;
            continue;
        }
        if (state.state == EnemyBehaviorState::kDormant) {
            EnterState(actor, EnemyBehaviorState::kEntering);
        }

        state.stateElapsedSeconds += dt;
        state.attackCooldownRemaining = (std::max)(
            0.0f, state.attackCooldownRemaining - dt);
        const BehaviorState& behavior = StateFor(state.state);
        behavior.Update({*this, actor, runtime, dt, playerDistance, playerForwardSpeed});

        ApplyMovement(actor, dt, playerDistance, playerForwardSpeed,
            lateralHoldActorId!=0 && actor.actorId==lateralHoldActorId);
        if (definition.maintainForwardEngagementBand) {
            ++frame_.engagementBandActors;
            if (!state.engagementBandAttackAllowed &&
                state.attackIntentActive) {
                if (CancelAttackIntent(actor, 0.18f)) {
                    ++frame_.engagementBandSuppressedAttacks;
                }
            }
            if (!actor.HoldsCombatPositionUntilResolved() && !state.engagementBandExitRequested &&
                state.engagementBandForwardDistance <=
                    definition.engagementBandDisengageForwardDistance) {
                state.attackIntentActive = false;
                state.telegraphPresented = false;
                state.attackTimeRemaining = 0.0f;
                actor.fireTimer = (std::max)(
                    actor.fireTimer, definition.attackCooldownSeconds);
                EnterState(actor, EnemyBehaviorState::kRetreating,
                    EnemyBehaviorEventKind::kStateChanged);
                runtime.RequestEnemyExit(actor.actorId);
                state.engagementBandExitRequested = true;
                ++frame_.engagementBandForcedExits;
                state.revision = ++revision_;
            }
        }
        if (state.attackIntentActive) {
            EnemyAttackIntent intent{};
            intent.actorId = actor.actorId;
            intent.sequence = state.attackIntentSequence;
            intent.archetype = definition.archetype;
            intent.timeToCommit = state.attackTimeRemaining;
            intent.severity = SeverityForArchetype(definition.archetype);
            intent.waveId = actor.desc.waveId;
            intent.placementGuid = actor.desc.sourcePlacementGuid;
            intent.telegraphPresented = state.telegraphPresented;
            intent.readyToCommit = CanCommitAttack(actor);
            frame_.attackIntents.push_back(std::move(intent));
            if (state.telegraphPresented) {
                if (state.attackTimeRemaining <= 0.0f) ++frame_.readyAttacks;
            } else {
                ++frame_.waitingForTelegraph;
            }
        }
        if (definition.movementEnabled) ++frame_.movingActors;
        state.revision = ++revision_;
    }
    frame_.revision = revision_;
}

bool EnemyBehaviorSystem::MarkTelegraphPresented(CourseSpawnRuntime& runtime,
    uint32_t actorId,
    uint64_t attackIntentSequence) {
    return runtime.MarkEnemyBehaviorTelegraph(*this, actorId, attackIntentSequence);
}

bool EnemyBehaviorSystem::MarkTelegraphPresentedActors(std::span<CourseEnemyActor> actors,
        CourseSpawnRuntime& runtime,
        uint32_t actorId,
        uint64_t attackIntentSequence) {
    for (CourseEnemyActor& actor : actors) {
        EnemyBehaviorRuntimeState& state = actor.behaviorState;
        if (actor.actorId == actorId && state.attackIntentActive &&
            state.attackIntentSequence == attackIntentSequence) {
            state.telegraphPresented = true;
            state.revision = ++revision_;
            return true;
        }
    }
    return false;
}

bool EnemyBehaviorSystem::CanCommitAttack(
    const CourseEnemyActor& actor) const noexcept {
    const EnemyBehaviorDefinition& definition = actor.behaviorDefinition;
    const EnemyBehaviorRuntimeState& state = actor.behaviorState;
    if (!definition.commercialBehavior) return true;
    return actor.fireEnvironmentReady && state.attackIntentActive && state.attackTimeRemaining <= 0.0f &&
        (!definition.maintainForwardEngagementBand ||
            state.engagementBandAttackAllowed) &&
        (!definition.requireTelegraphPresentation || state.telegraphPresented);
}

bool EnemyBehaviorSystem::NotifyAttackCommitted(CourseEnemyActor& actor) {
    if (!actor.behaviorDefinition.commercialBehavior) return true;
    EnemyBehaviorRuntimeState& state = actor.behaviorState;
    if (!CanCommitAttack(actor)) return false;
    state.committedAttackSequence = state.attackIntentSequence;
    state.attackIntentActive = false;
    state.telegraphPresented = false;
    state.attackTimeRemaining = 0.0f;
    state.attackCooldownRemaining = (std::max)(
        actor.behaviorDefinition.attackCooldownSeconds,
        actor.desc.fireInterval);
    actor.fireTimer = state.attackCooldownRemaining;
    EnterState(actor, EnemyBehaviorState::kEvading,
        EnemyBehaviorEventKind::kAttackCommitted);
    return true;
}

bool EnemyBehaviorSystem::CancelAttackIntent(
    CourseEnemyActor& actor,
    float cooldownSeconds) {
    EnemyBehaviorRuntimeState& state = actor.behaviorState;
    if (!state.initialized || !state.attackIntentActive) return false;
    state.attackIntentActive = false;
    state.telegraphPresented = false;
    state.attackTimeRemaining = 0.0f;
    state.attackCooldownRemaining = (std::max)(
        state.attackCooldownRemaining,
        (std::max)(0.0f, cooldownSeconds));
    actor.fireTimer = state.attackCooldownRemaining;
    EnterState(actor, EnemyBehaviorState::kRepositioning,
        EnemyBehaviorEventKind::kStateChanged);
    state.revision = ++revision_;
    return true;
}

std::vector<EnemyBehaviorEvent> EnemyBehaviorSystem::ConsumeEvents() {
    std::vector<EnemyBehaviorEvent> result = std::move(pendingEvents_);
    pendingEvents_.clear();
    return result;
}

void EnemyBehaviorSystem::EnterState(
    CourseEnemyActor& actor,
    EnemyBehaviorState newState,
    EnemyBehaviorEventKind eventKind) {
    EnemyBehaviorRuntimeState& state = actor.behaviorState;
    if (state.state == newState) return;
    if (newState == EnemyBehaviorState::kAiming &&
        actor.behaviorDefinition.choreographedAttackPass) {
        state.attackPassHoldForwardDistance = state.engagementBandForwardDistance;
    }
    state.state = newState;
    state.stateElapsedSeconds = 0.0f;
    QueueEvent(actor, eventKind);
}

void EnemyBehaviorSystem::BeginAttackIntent(CourseEnemyActor& actor) {
    EnemyBehaviorRuntimeState& state = actor.behaviorState;
    ++state.attackIntentSequence;
    if (state.attackIntentSequence == 0) state.attackIntentSequence = 1;
    EnterState(actor, EnemyBehaviorState::kRequestingAttack,
        EnemyBehaviorEventKind::kAttackRequested);
    state.attackIntentActive = true;
    state.telegraphPresented = false;
    state.attackTimeRemaining = (std::max)(
        0.05f, actor.behaviorDefinition.attackLeadSeconds);
    actor.fireTimer = state.attackTimeRemaining;
}

static bool AdvanceEnemyBehaviorMovement(CourseEnemyActor& actor, float deltaTime,
    float playerDistance, float playerForwardSpeed, bool holdLateral);

void EnemyBehaviorSystem::ApplyMovement(
    CourseEnemyActor& actor,
    float deltaTime,
    float playerDistance,
    float playerForwardSpeed,
    bool holdLateral) {
    if (AdvanceEnemyBehaviorMovement(actor, deltaTime, playerDistance, playerForwardSpeed, holdLateral))
        ++frame_.engagementBandCorrections;
}

bool AdvanceEnemyBehaviorMovement(CourseEnemyActor& actor, float deltaTime,
        float playerDistance, float playerForwardSpeed) {
    return AdvanceEnemyBehaviorMovement(actor,deltaTime,playerDistance,playerForwardSpeed,false);
}

static bool AdvanceEnemyBehaviorMovement(CourseEnemyActor& actor, float deltaTime,
        float playerDistance, float playerForwardSpeed, bool holdLateral) {
    if(actor.startupFlightControlled) return false;
    if(deltaTime>0 && actor.terrainIngress.finished &&
        actor.terrainIngress.elapsed-actor.terrainIngress.delay-actor.terrainIngress.duration<deltaTime)
        return false; // The flight already advanced this frame's complete pose.
    bool bandCorrection = false;
    EnemyBehaviorRuntimeState& state = actor.behaviorState;
    const EnemyBehaviorDefinition& definition = actor.behaviorDefinition;
    if (definition.maintainForwardEngagementBand) {
        const float baseForwardDistance = actor.desc.spawnDistance +
            state.authoredForwardOffset + state.integratedForwardOffset -
            playerDistance;
        const bool holdingPose = definition.choreographedAttackPass &&
            state.attackPassHoldForwardDistance > 0.0f &&
            (state.state == EnemyBehaviorState::kAiming ||
             state.state == EnemyBehaviorState::kRequestingAttack ||
             state.state == EnemyBehaviorState::kEvading ||
             state.state == EnemyBehaviorState::kRetreating);
        const float desiredForwardDistance = holdingPose
            ? state.attackPassHoldForwardDistance
            : state.hoverPreferredForwardDistance > 0.0f
                ? state.hoverPreferredForwardDistance : definition.engagementBandPreferredForwardDistance;
        const float error = RailEnemyEngagementSign(actor.desc.actorAssetId)*desiredForwardDistance - baseForwardDistance;
        const float correction = (std::clamp)(
            error * definition.engagementBandPositionGain,
            -definition.engagementBandMaximumCorrectionSpeed,
            definition.engagementBandMaximumCorrectionSpeed);
        const float targetVelocity = (std::clamp)(
            playerForwardSpeed + correction,
            0.0f,
            playerForwardSpeed +
                definition.engagementBandMaximumCorrectionSpeed);
        const float velocityBlend = 1.0f - std::exp(
            -definition.engagementBandVelocityResponse * deltaTime);
        state.engagementBandVelocity +=
            (targetVelocity - state.engagementBandVelocity) *
            (std::clamp)(velocityBlend, 0.0f, 1.0f);
        if (holdingPose) {
            // Once aiming, match cart travel exactly; residual approach velocity
            // must not pull the muzzle through its newly acquired firing pose.
            state.integratedForwardOffset += error;
            state.engagementBandVelocity = playerForwardSpeed;
        } else {
            state.integratedForwardOffset += state.engagementBandVelocity * deltaTime;
        }
        if (std::abs(correction) > 0.10f) {
            bandCorrection = true;
        }
    } else {
        state.integratedForwardOffset +=
            actor.desc.forwardSpeed * definition.forwardMotionScale * deltaTime;
    }
    const float entryBlend = definition.entryDurationSeconds > 0.0f
        ? SmoothStep(actor.age / definition.entryDurationSeconds)
        : 1.0f;
    const bool tacticalAirframe=actor.desc.meshId==RailCavernLightning::kMesh ||
        actor.desc.meshId=="combat_sniper_hull" || actor.desc.meshId=="combat_interceptor_hull";
    if(tacticalAirframe) {
        const bool aiming=state.state==EnemyBehaviorState::kAiming ||
            state.state==EnemyBehaviorState::kRequestingAttack || actor.attackState.tokenReserved;
        const bool sniper=definition.archetype==EnemyBehaviorArchetype::kSniper;
        const float rate=aiming?(sniper?.035f:.36f):1.0f;
        state.hoverMotionRate+=(rate-state.hoverMotionRate)*(1-std::exp(-5.0f*deltaTime));
        state.hoverMotionSeconds+=deltaTime*state.hoverMotionRate;
    }
    const float phase = (tacticalAirframe?state.hoverMotionSeconds:actor.age) *
        definition.movementFrequency * kTau + state.deterministicPhase;
    const bool individualHover = actor.desc.meshId == "twin_shield_hull" &&
        definition.maintainForwardEngagementBand && !definition.choreographedAttackPass;
    EnemyMovementOffset movement;
    if (definition.movementEnabled && !definition.choreographedAttackPass) {
        const EnemyMovementPattern& pattern = MovementPatternFor(definition.archetype);
        movement = pattern.Evaluate(definition, phase, actor.actorId);
    }
    auto [lateral, vertical, forward] = movement;
    if (individualHover && definition.movementEnabled) {
        const bool aiming = state.state == EnemyBehaviorState::kAiming ||
            (state.attackIntentActive && actor.attackState.tokenReserved);
        if(!holdLateral) {
            state.hoverMotionRate += ((aiming ? 0.24f : 1.0f) - state.hoverMotionRate) *
                (1.0f - std::exp(-3.0f * deltaTime));
            state.hoverMotionSeconds += deltaTime * state.hoverMotionRate;
        }
        const float identity = state.deterministicPhase;
        const float rate = 0.72f + 0.55f * (0.5f + 0.5f * std::sin(identity * 2.17f));
        const float t = state.hoverMotionSeconds * definition.movementFrequency * kTau * rate;
        // Different phases and incommensurate frequencies prevent a shared
        // pendulum motion, while keeping the authored movement envelope.
        lateral = definition.lateralAmplitude * (0.65f * std::sin(t + identity) +
            0.28f * std::sin(t * 0.417f + identity * 2.31f));
        vertical = definition.verticalAmplitude * (0.60f * std::sin(t * 0.63f + identity * 1.73f) +
            0.32f * std::sin(t * 1.17f + identity * 0.59f));
        forward = definition.lateralAmplitude + definition.verticalAmplitude > 0.0f
            ? 1.25f * std::sin(t * 0.31f + identity * 1.37f) +
                0.55f * std::sin(t * 0.77f + identity * 2.13f) : 0.0f;
    }
    if (definition.movementEnabled && state.state == EnemyBehaviorState::kEvading &&
        !definition.choreographedAttackPass && !individualHover) {
        const float evadeProgress = actor.behaviorDefinition.evadeDurationSeconds > 0.0f
            ? Saturate(state.stateElapsedSeconds /
                actor.behaviorDefinition.evadeDurationSeconds)
            : 1.0f;
        const float side = (actor.actorId & 1u) != 0 ? 1.0f : -1.0f;
        lateral += side * std::sin(evadeProgress * 3.14159265f) *
            (std::max)(0.8f, definition.lateralAmplitude * 0.42f);
    }
    if(individualHover && actor.desc.actorAssetId=="short_scout" && state.state==EnemyBehaviorState::kEvading) {
        const float t=Saturate(state.stateElapsedSeconds/(std::max)(.10f,definition.evadeDurationSeconds));
        const float envelope=std::sin(t*3.14159265f);
        lateral+=(actor.actorId%2?1.0f:-1.0f)*1.30f*envelope*envelope;
    }
    const float lateralOffset=holdLateral?state.behaviorLateralOffset:lateral*entryBlend;
    const float lateralVelocity = deltaTime > 0.000001f
        ? (lateralOffset - state.behaviorLateralOffset) / deltaTime : 0.0f;
    const float verticalVelocity = deltaTime > 0.000001f
        ? (vertical * entryBlend - state.behaviorVerticalOffset) / deltaTime : 0.0f;
    state.behaviorForwardOffset = forward * entryBlend;
    state.behaviorLateralOffset = lateralOffset;
    state.behaviorVerticalOffset = vertical * entryBlend;
    const float previousBank = state.presentationBankRadians;
    state.presentationYawRadians = lateral * 0.025f;
    state.presentationPitchRadians = -forward * 0.035f;
    state.presentationBankRadians = (std::clamp)(
        -std::cos(phase) * definition.maximumBankRadians,
        -definition.maximumBankRadians,
        definition.maximumBankRadians);
    if (individualHover) {
        const float response = 1.0f - std::exp(-3.5f * deltaTime);
        const float desiredBank = (std::clamp)(-lateralVelocity * 0.055f, -0.10f, 0.10f);
        state.presentationBankRadians = previousBank + (desiredBank - previousBank) * response;
        state.presentationYawRadians = (std::clamp)(lateralVelocity * 0.045f, -0.10f, 0.10f);
        state.presentationPitchRadians = (std::clamp)(verticalVelocity * 0.05f, -0.065f, 0.065f);
    }
    if(tacticalAirframe) {
        const float response=1-std::exp(-6.0f*deltaTime);
        const float limit=definition.archetype==EnemyBehaviorArchetype::kSniper?.12f:.52f;
        const float desired=(std::clamp)(-lateralVelocity*.11f,-limit,limit);
        state.presentationBankRadians=previousBank+(desired-previousBank)*response;
        state.presentationYawRadians=(std::clamp)(lateralVelocity*.035f,-.18f,.18f);
        state.presentationPitchRadians=(std::clamp)(verticalVelocity*.04f,-.11f,.11f);
    }
    if (definition.choreographedAttackPass) {
        state.presentationYawRadians = 0.0f;
        state.presentationPitchRadians = 0.0f;
        state.presentationBankRadians = 0.0f;
        if (state.state == EnemyBehaviorState::kRetreating) {
            const float side = state.authoredLateralOffset < -0.1f ? -1.0f : 1.0f;
            const float bank = SmoothStep(state.stateElapsedSeconds / 0.35f);
            state.presentationBankRadians = -side * bank * 0.55f;
            state.presentationYawRadians = side * bank * 0.24f;
        }
    }
    actor.desc.distanceOffset = state.authoredForwardOffset +
        state.integratedForwardOffset + state.behaviorForwardOffset;
    actor.desc.lateralOffset = state.authoredLateralOffset +
        state.behaviorLateralOffset + state.safetyLateralOffset;
    actor.desc.verticalOffset = state.authoredVerticalOffset +
        state.behaviorVerticalOffset;
    state.engagementBandForwardDistance = RailEnemyEngagementSign(actor.desc.actorAssetId)*
        (actor.desc.spawnDistance + actor.desc.distanceOffset - playerDistance);
    state.engagementBandAttackAllowed =
        !definition.maintainForwardEngagementBand ||
        (state.engagementBandForwardDistance >=
                definition.engagementBandMinimumForwardDistance &&
         state.engagementBandForwardDistance <=
                definition.engagementBandMaximumForwardDistance &&
         !state.engagementBandExitRequested);
    return bandCorrection;
}

void EnemyBehaviorSystem::QueueEvent(
    CourseEnemyActor& actor,
    EnemyBehaviorEventKind kind) {
    constexpr size_t kMaximumPendingEvents = 512;
    if (pendingEvents_.size() >= kMaximumPendingEvents) {
        pendingEvents_.erase(pendingEvents_.begin());
    }
    pendingEvents_.push_back({
        kind,
        actor.actorId,
        actor.behaviorState.attackIntentSequence,
        actor.behaviorState.state,
        actor.desc.waveId,
        actor.desc.sourcePlacementGuid});
}

bool TryParseEnemyBehaviorArchetype(
    const std::string& text,
    EnemyBehaviorArchetype& archetype) noexcept {
    const std::string value = Lower(text);
    if (value == "assault") archetype = EnemyBehaviorArchetype::kAssault;
    else if (value == "flanker") archetype = EnemyBehaviorArchetype::kFlanker;
    else if (value == "sniper") archetype = EnemyBehaviorArchetype::kSniper;
    else if (value == "interceptor") archetype = EnemyBehaviorArchetype::kInterceptor;
    else if (value == "turret") archetype = EnemyBehaviorArchetype::kTurret;
    else if (value == "support") archetype = EnemyBehaviorArchetype::kSupport;
    else if (value == "boss") archetype = EnemyBehaviorArchetype::kBoss;
    else return false;
    return true;
}

const char* ToString(EnemyBehaviorArchetype archetype) noexcept {
    switch (archetype) {
    case EnemyBehaviorArchetype::kAssault: return "Assault";
    case EnemyBehaviorArchetype::kFlanker: return "Flanker";
    case EnemyBehaviorArchetype::kSniper: return "Sniper";
    case EnemyBehaviorArchetype::kInterceptor: return "Interceptor";
    case EnemyBehaviorArchetype::kTurret: return "Turret";
    case EnemyBehaviorArchetype::kSupport: return "Support";
    case EnemyBehaviorArchetype::kBoss: return "Boss";
    }
    return "Unknown";
}

const char* ToString(EnemyBehaviorState state) noexcept {
    switch (state) {
    case EnemyBehaviorState::kDormant: return "Dormant";
    case EnemyBehaviorState::kEntering: return "Entering";
    case EnemyBehaviorState::kPositioning: return "Positioning";
    case EnemyBehaviorState::kAiming: return "Aiming";
    case EnemyBehaviorState::kRequestingAttack: return "RequestingAttack";
    case EnemyBehaviorState::kEvading: return "Evading";
    case EnemyBehaviorState::kRepositioning: return "Repositioning";
    case EnemyBehaviorState::kRetreating: return "Retreating";
    case EnemyBehaviorState::kDisabled: return "Disabled";
    }
    return "Unknown";
}

const char* ToString(EnemyBehaviorEventKind kind) noexcept {
    switch (kind) {
    case EnemyBehaviorEventKind::kStateChanged: return "StateChanged";
    case EnemyBehaviorEventKind::kAttackRequested: return "AttackRequested";
    case EnemyBehaviorEventKind::kAttackCommitted: return "AttackCommitted";
    case EnemyBehaviorEventKind::kDisabled: return "Disabled";
    }
    return "Unknown";
}
