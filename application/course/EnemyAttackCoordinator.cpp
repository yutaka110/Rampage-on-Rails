#include <cstdint>
#include "EnemyAttackCoordinator.h"

#include "CourseSpawnRuntime.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace {
bool OccupiesToken(const EnemyAttackRuntimeState& state) noexcept {
    return state.tokenReserved &&
        (state.phase == EnemyAttackRuntimePhase::kReserved ||
         state.phase == EnemyAttackRuntimePhase::kTelegraphing ||
         state.phase == EnemyAttackRuntimePhase::kReady ||
         state.phase == EnemyAttackRuntimePhase::kExecuting ||
         state.phase == EnemyAttackRuntimePhase::kRecovery);
}

std::int32_t SectorFor(const CourseEnemyActor& actor) noexcept {
    constexpr float kSectorBoundary = 1.25f;
    if (actor.desc.lateralOffset < -kSectorBoundary) return -1;
    if (actor.desc.lateralOffset > kSectorBoundary) return 1;
    return 0;
}

float ArchetypePriority(EnemyBehaviorArchetype archetype) noexcept {
    switch (archetype) {
    case EnemyBehaviorArchetype::kBoss: return 0.48f;
    case EnemyBehaviorArchetype::kSniper: return 0.28f;
    case EnemyBehaviorArchetype::kInterceptor: return 0.22f;
    case EnemyBehaviorArchetype::kFlanker: return 0.18f;
    case EnemyBehaviorArchetype::kTurret: return 0.14f;
    case EnemyBehaviorArchetype::kAssault: return 0.10f;
    case EnemyBehaviorArchetype::kSupport: return 0.04f;
    }
    return 0.0f;
}

float FirstHoverAttackPriority(const CourseEnemyActor& actor) noexcept {
    // Persistent survivors may repeat indefinitely. Let newly arrived drones
    // take their first turn before those survivors request another volley.
    return actor.HoldsCombatPositionUntilResolved() && actor.fireSequence == 0 ? 1.0f : 0.0f;
}

float ThreatCost(float severity, EnemyBehaviorArchetype archetype) noexcept {
    const float base = 0.55f + (std::clamp)(severity, 0.0f, 1.0f) * 0.65f;
    return archetype == EnemyBehaviorArchetype::kBoss
        ? (std::max)(1.45f, base)
        : base;
}

uint64_t MixSeed(uint32_t actorId, uint64_t intentSequence) noexcept {
    uint64_t value = (static_cast<uint64_t>(actorId) << 32u) ^ intentSequence;
    value ^= value >> 30u;
    value *= 0xbf58476d1ce4e5b9ULL;
    value ^= value >> 27u;
    value *= 0x94d049bb133111ebULL;
    return value ^ (value >> 31u);
}

bool ActorAvailable(const CourseEnemyActor& actor) noexcept {
    return actor.fireEnvironmentReady && actor.desc.hitPoints > 0.0f && !actor.desc.suppressFire &&
        (!(actor.behaviorDefinition.choreographedAttackPass ||
           actor.behaviorDefinition.maintainForwardEngagementBand) ||
         !actor.entranceExitState.initialized ||
         !actor.entranceExitState.attackSuppressed) &&
        (!actor.combatState.initialized || actor.combatState.canFire);
}
} // namespace

void EnemyAttackCoordinator::Reset() {
    frame_ = {};
    nextTokenId_ = 1;
    revision_ = 0;
}

bool EnemyAttackCoordinatorSettings::Validate(std::string* errorMessage) const {
    // Zero capacity intentionally holds queued attacks without disabling arbitration.
    const bool valid = maximumConcurrentAttackers <= 4096 &&
        maximumAttackersPerWave <= 4096 && maximumAttackersPerSector <= 4096 &&
        std::isfinite(maximumThreatBudget) && maximumThreatBudget >= 0.0f &&
        std::isfinite(maximumReservationSeconds) && maximumReservationSeconds > 0.0f &&
        std::isfinite(tokenRecoverySeconds) && tokenRecoverySeconds >= 0.0f &&
        std::isfinite(waitingPriorityPerSecond) && waitingPriorityPerSecond >= 0.0f;
    if (errorMessage != nullptr) *errorMessage = valid ? "" :
        "Enemy attack settings require bounded attacker counts and finite nonnegative budgets/durations (positive reservation timeout).";
    return valid;
}

bool EnemyAttackCoordinator::Configure(
    const EnemyAttackCoordinatorSettings& settings, std::string* errorMessage) {
    if (!settings.Validate(errorMessage)) return false;
    // Existing reservations finish normally; the next admission uses the new budget.
    settings_ = settings;
    return true;
}

void EnemyAttackCoordinator::RebuildFromRuntime(CourseSpawnRuntime& runtime) {
    runtime.RebuildEnemyAttacks(*this);
}

void EnemyAttackCoordinator::RebuildFromRuntimeActors(std::span<CourseEnemyActor> actors,
        CourseSpawnRuntime& runtime) {
    frame_ = {};
    nextTokenId_ = 1;
    for (CourseEnemyActor& actor : actors) {
        EnemyAttackRuntimeState& state = actor.attackState;
        state.committedThisFrame = false;
        if (!actor.behaviorDefinition.commercialBehavior) {
            state = {};
            continue;
        }
        if (state.tokenReserved && state.tokenId != 0) {
            nextTokenId_ = (std::max)(nextTokenId_, state.tokenId + 1);
        } else if (state.phase == EnemyAttackRuntimePhase::kReserved ||
                   state.phase == EnemyAttackRuntimePhase::kTelegraphing ||
                   state.phase == EnemyAttackRuntimePhase::kReady ||
                   state.phase == EnemyAttackRuntimePhase::kExecuting) {
            state.phase = actor.behaviorState.attackIntentActive
                ? EnemyAttackRuntimePhase::kQueued
                : EnemyAttackRuntimePhase::kIdle;
            state.tokenId = 0;
            state.tokenReserved = false;
            state.telegraphPresented = false;
        }
        state.revision = ++revision_;
    }
    frame_.revision = revision_;
}

void EnemyAttackCoordinator::InitializeActor(CourseEnemyActor& actor) {
    actor.attackState = {};
    actor.attackState.bulletPatternId = actor.desc.bulletPatternId;
    actor.attackState.deterministicSeed = MixSeed(actor.actorId, 0);
    actor.attackState.revision = ++revision_;
}

void EnemyAttackCoordinator::Update(CourseSpawnRuntime& runtime,
    const EnemyBehaviorFrame& behaviorFrame,
    float deltaTime) {
    runtime.UpdateEnemyAttacks(*this, behaviorFrame, deltaTime);
}

void EnemyAttackCoordinator::UpdateActors(std::span<CourseEnemyActor> actors,
        CourseSpawnRuntime& runtime,
        const EnemyBehaviorFrame& behaviorFrame,
        float deltaTime) {
    const float dt = (std::max)(0.0f, deltaTime);
    frame_ = {};

    std::unordered_map<uint32_t, const EnemyAttackIntent*> intents;
    intents.reserve(behaviorFrame.attackIntents.size());
    for (const EnemyAttackIntent& intent : behaviorFrame.attackIntents) {
        intents[intent.actorId] = &intent;
    }

    for (CourseEnemyActor& actor : actors) {
        EnemyAttackRuntimeState& state = actor.attackState;
        state.committedThisFrame = false;
        if (!actor.behaviorDefinition.commercialBehavior) continue;

        if (state.phase == EnemyAttackRuntimePhase::kRecovery) {
            state.recoveryRemaining = (std::max)(0.0f, state.recoveryRemaining - dt);
            if (state.recoveryRemaining <= 0.0f) ReleaseToken(actor);
        }

        const auto intentIt = intents.find(actor.actorId);
        const EnemyAttackIntent* intent = intentIt != intents.end()
            ? intentIt->second
            : nullptr;
        if (!ActorAvailable(actor)) {
            CancelActor(actor, EnemyAttackCancelReason::kActorUnavailable);
            continue;
        }
        if (intent == nullptr) {
            if (state.phase != EnemyAttackRuntimePhase::kIdle &&
                state.phase != EnemyAttackRuntimePhase::kRecovery &&
                state.phase != EnemyAttackRuntimePhase::kCancelled) {
                CancelActor(actor, EnemyAttackCancelReason::kIntentSuperseded);
            }
            continue;
        }
        if (state.intentSequence != intent->sequence) {
            if (state.tokenReserved) ReleaseToken(actor);
            QueueIntent(actor, *intent);
        } else if (state.phase == EnemyAttackRuntimePhase::kCancelled) {
            QueueIntent(actor, *intent);
        } else if (state.phase == EnemyAttackRuntimePhase::kQueued) {
            state.queuedSeconds += dt;
            state.priority = intent->severity +
                ArchetypePriority(intent->archetype) +
                FirstHoverAttackPriority(actor) +
                state.queuedSeconds * settings_.waitingPriorityPerSecond;
            state.revision = ++revision_;
        } else if (OccupiesToken(state) &&
                   state.phase != EnemyAttackRuntimePhase::kRecovery) {
            state.reservedSeconds += dt;
            if (state.reservedSeconds > settings_.maximumReservationSeconds) {
                CancelActor(actor, EnemyAttackCancelReason::kReservationExpired);
                QueueIntent(actor, *intent);
                continue;
            }
            if (state.telegraphPresented) {
                state.phase = actor.behaviorState.attackTimeRemaining <= 0.0f
                    ? EnemyAttackRuntimePhase::kReady
                    : EnemyAttackRuntimePhase::kTelegraphing;
            } else {
                state.phase = EnemyAttackRuntimePhase::kReserved;
            }
            state.revision = ++revision_;
        }
    }

    uint32_t occupiedCount = 0;
    float occupiedThreat = 0.0f;
    std::unordered_map<std::string, uint32_t> waveCounts;
    uint32_t sectorCounts[3]{};
    std::vector<CourseEnemyActor*> candidates;
    for (CourseEnemyActor& actor : actors) {
        EnemyAttackRuntimeState& state = actor.attackState;
        if (OccupiesToken(state)) {
            ++occupiedCount;
            occupiedThreat += state.threatCost;
            ++waveCounts[actor.desc.waveId];
            ++sectorCounts[SectorFor(actor) + 1];
        } else if (state.phase == EnemyAttackRuntimePhase::kQueued) {
            candidates.push_back(&actor);
        }
    }
    std::stable_sort(candidates.begin(), candidates.end(),
        [](const CourseEnemyActor* left, const CourseEnemyActor* right) {
            if (left->attackState.priority != right->attackState.priority) {
                return left->attackState.priority > right->attackState.priority;
            }
            if (left->attackState.queuedSeconds != right->attackState.queuedSeconds) {
                return left->attackState.queuedSeconds > right->attackState.queuedSeconds;
            }
            return left->actorId < right->actorId;
        });

    if (settings_.enabled) {
        for (CourseEnemyActor* actor : candidates) {
            EnemyAttackRuntimeState& state = actor->attackState;
            if(actor->targetingState.waitingForReachableLaunch && actor->targetingState.solutionLocked &&
                actor->targetingState.attackIntentSequence==state.intentSequence &&
                !actor->targetingState.forwardInterceptReachable) continue;
            const std::int32_t sectorIndex = SectorFor(*actor) + 1;
            const bool countBlocked =
                occupiedCount >= settings_.maximumConcurrentAttackers;
            const bool waveBlocked = settings_.maximumAttackersPerWave > 0 &&
                waveCounts[actor->desc.waveId] >= settings_.maximumAttackersPerWave;
            const bool sectorBlocked = settings_.maximumAttackersPerSector > 0 &&
                sectorCounts[sectorIndex] >= settings_.maximumAttackersPerSector;
            const bool threatBlocked = occupiedCount > 0 &&
                occupiedThreat + state.threatCost > settings_.maximumThreatBudget;
            if (countBlocked || waveBlocked || sectorBlocked || threatBlocked) {
                ++frame_.budgetBlockedThisFrame;
                continue;
            }
            GrantToken(*actor);
            ++occupiedCount;
            occupiedThreat += state.threatCost;
            ++waveCounts[actor->desc.waveId];
            ++sectorCounts[sectorIndex];
        }
    } else {
        for (CourseEnemyActor* actor : candidates) {
            if(actor->targetingState.waitingForReachableLaunch && actor->targetingState.solutionLocked &&
                actor->targetingState.attackIntentSequence==actor->attackState.intentSequence &&
                !actor->targetingState.forwardInterceptReachable) continue;
            GrantToken(*actor);
        }
    }

    for (const CourseEnemyActor& actor : runtime.Enemies()) {
        const EnemyAttackRuntimeState& state = actor.attackState;
        if (state.phase == EnemyAttackRuntimePhase::kQueued) ++frame_.queuedAttacks;
        if (OccupiesToken(state)) ++frame_.reservedAttacks;
        if (state.phase == EnemyAttackRuntimePhase::kReady) ++frame_.readyAttacks;
        if (OccupiesToken(state)) frame_.occupiedThreatBudget += state.threatCost;
    }
    frame_.revision = revision_;
}

bool EnemyAttackCoordinator::MarkTelegraphPresented(CourseSpawnRuntime& runtime,
    uint32_t actorId,
    uint64_t intentSequence) {
    return runtime.MarkEnemyCoordinatorTelegraph(*this, actorId, intentSequence);
}

bool EnemyAttackCoordinator::MarkTelegraphPresentedActors(std::span<CourseEnemyActor> actors,
        CourseSpawnRuntime& runtime,
        uint32_t actorId,
        uint64_t intentSequence) {
    for (CourseEnemyActor& actor : actors) {
        EnemyAttackRuntimeState& state = actor.attackState;
        if (actor.actorId != actorId || !state.tokenReserved ||
            state.intentSequence != intentSequence ||
            !actor.targetingState.forwardInterceptReachable ||
            !CanEnemyProjectileVolleyReachTarget(actor)) {
            continue;
        }
        state.telegraphPresented = true;
        state.phase = actor.behaviorState.attackTimeRemaining <= 0.0f
            ? EnemyAttackRuntimePhase::kReady
            : EnemyAttackRuntimePhase::kTelegraphing;
        state.revision = ++revision_;
        return true;
    }
    return false;
}

bool EnemyAttackCoordinator::CanExecute(
    const CourseEnemyActor& actor) const noexcept {
    const EnemyAttackRuntimeState& state = actor.attackState;
    return state.phase == EnemyAttackRuntimePhase::kReady &&
        state.tokenReserved && state.tokenId != 0 && state.telegraphPresented &&
        actor.behaviorState.attackIntentActive &&
        actor.behaviorState.attackIntentSequence == state.intentSequence &&
        actor.behaviorState.telegraphPresented &&
        actor.targetingState.solutionLocked &&
        actor.targetingState.attackIntentSequence == state.intentSequence &&
        actor.targetingState.attackTokenId == state.tokenId &&
        actor.targetingState.forwardInterceptReachable &&
        CanEnemyProjectileVolleyReachTarget(actor) &&
        actor.behaviorState.attackTimeRemaining <= 0.0f;
}

void EnemyAttackCoordinator::DeferUnreachableAttack(CourseEnemyActor& actor) {
    auto& state=actor.attackState;
    if(!actor.behaviorState.attackIntentActive ||
        state.phase==EnemyAttackRuntimePhase::kRecovery || state.phase==EnemyAttackRuntimePhase::kExecuting) return;
    if(state.tokenReserved) ++frame_.releasedThisFrame;
    state.phase=EnemyAttackRuntimePhase::kQueued;
    state.tokenId=0;
    state.tokenReserved=false;
    state.telegraphPresented=false;
    state.reservedSeconds=0;
    actor.behaviorState.telegraphPresented=false;
    actor.behaviorState.attackTimeRemaining=(std::max)(0.05f,actor.behaviorDefinition.attackLeadSeconds);
    actor.fireTimer=actor.behaviorState.attackTimeRemaining;
    actor.targetingState.waitingForReachableLaunch=true;
    state.revision=++revision_;
}

void EnemyAttackCoordinator::RestartTelegraphForAimChange(CourseEnemyActor& actor) {
    auto& state = actor.attackState;
    if (!state.tokenReserved || state.phase == EnemyAttackRuntimePhase::kExecuting ||
        state.phase == EnemyAttackRuntimePhase::kRecovery) return;
    state.phase = EnemyAttackRuntimePhase::kReserved;
    state.telegraphPresented = false;
    state.reservedSeconds = 0.0f;
    actor.behaviorState.telegraphPresented = false;
    actor.behaviorState.attackTimeRemaining = (std::max)(0.05f, actor.behaviorDefinition.attackLeadSeconds);
    actor.fireTimer = actor.behaviorState.attackTimeRemaining;
    state.revision = ++revision_;
}

bool EnemyAttackCoordinator::NotifyExecutionStarted(CourseEnemyActor& actor) {
    if (!CanExecute(actor)) return false;
    actor.attackState.phase = EnemyAttackRuntimePhase::kExecuting;
    actor.attackState.revision = ++revision_;
    return true;
}

bool EnemyAttackCoordinator::NotifyExecutionCommitted(
    CourseEnemyActor& actor,
    uint32_t emittedProjectiles) {
    EnemyAttackRuntimeState& state = actor.attackState;
    if (state.phase != EnemyAttackRuntimePhase::kExecuting ||
        emittedProjectiles == 0) {
        return false;
    }
    state.emittedProjectiles += emittedProjectiles;
    ++state.emittedVolleys;
    state.committedThisFrame = true;
    state.phase = EnemyAttackRuntimePhase::kRecovery;
    state.recoveryRemaining = (std::max)(
        0.0f, settings_.tokenRecoverySeconds);
    state.revision = ++revision_;
    return true;
}

bool EnemyAttackCoordinator::CancelActor(
    CourseEnemyActor& actor,
    EnemyAttackCancelReason reason) {
    EnemyAttackRuntimeState& state = actor.attackState;
    if (state.phase == EnemyAttackRuntimePhase::kIdle && !state.tokenReserved) {
        return false;
    }
    if (state.tokenReserved) ++frame_.releasedThisFrame;
    state.phase = EnemyAttackRuntimePhase::kCancelled;
    state.cancelReason = reason;
    state.tokenId = 0;
    state.tokenReserved = false;
    state.telegraphPresented = false;
    actor.behaviorState.telegraphPresented = false;
    if (reason == EnemyAttackCancelReason::kReservationExpired &&
        actor.behaviorDefinition.choreographedAttackPass &&
        actor.behaviorState.attackIntentActive) {
        // Re-admission starts a new complete tell, never an overdue .1s cue.
        actor.behaviorState.attackTimeRemaining = actor.behaviorDefinition.attackLeadSeconds;
        actor.fireTimer = actor.behaviorState.attackTimeRemaining;
    }
    state.recoveryRemaining = 0.0f;
    state.revision = ++revision_;
    ++frame_.cancelledThisFrame;
    return true;
}

void EnemyAttackCoordinator::QueueIntent(
    CourseEnemyActor& actor,
    const EnemyAttackIntent& intent) {
    EnemyAttackRuntimeState& state = actor.attackState;
    state.phase = EnemyAttackRuntimePhase::kQueued;
    state.cancelReason = EnemyAttackCancelReason::kNone;
    state.bulletPatternId = actor.desc.bulletPatternId;
    state.intentSequence = intent.sequence;
    state.tokenId = 0;
    state.deterministicSeed = MixSeed(actor.actorId, intent.sequence);
    state.queuedSeconds = 0.0f;
    state.reservedSeconds = 0.0f;
    state.recoveryRemaining = 0.0f;
    state.priority = intent.severity + ArchetypePriority(intent.archetype) +
        FirstHoverAttackPriority(actor);
    state.threatCost = ThreatCost(intent.severity, intent.archetype);
    state.tokenReserved = false;
    state.telegraphPresented = false;
    state.committedThisFrame = false;
    state.revision = ++revision_;
}

void EnemyAttackCoordinator::GrantToken(CourseEnemyActor& actor) {
    EnemyAttackRuntimeState& state = actor.attackState;
    state.phase = EnemyAttackRuntimePhase::kReserved;
    state.cancelReason = EnemyAttackCancelReason::kNone;
    state.tokenId = nextTokenId_++;
    if (nextTokenId_ == 0) nextTokenId_ = 1;
    state.tokenReserved = true;
    state.telegraphPresented = false;
    state.reservedSeconds = 0.0f;
    actor.behaviorState.telegraphPresented = false;
    actor.behaviorState.attackTimeRemaining = (std::max)(
        0.05f, actor.behaviorDefinition.attackLeadSeconds);
    actor.fireTimer = actor.behaviorState.attackTimeRemaining;
    state.revision = ++revision_;
    ++frame_.grantedThisFrame;
}

void EnemyAttackCoordinator::ReleaseToken(CourseEnemyActor& actor) {
    EnemyAttackRuntimeState& state = actor.attackState;
    if (state.tokenReserved) ++frame_.releasedThisFrame;
    state.phase = EnemyAttackRuntimePhase::kIdle;
    state.cancelReason = EnemyAttackCancelReason::kNone;
    state.tokenId = 0;
    state.tokenReserved = false;
    state.telegraphPresented = false;
    state.recoveryRemaining = 0.0f;
    state.revision = ++revision_;
}

const char* ToString(EnemyAttackRuntimePhase phase) noexcept {
    switch (phase) {
    case EnemyAttackRuntimePhase::kIdle: return "Idle";
    case EnemyAttackRuntimePhase::kQueued: return "Queued";
    case EnemyAttackRuntimePhase::kReserved: return "Reserved";
    case EnemyAttackRuntimePhase::kTelegraphing: return "Telegraphing";
    case EnemyAttackRuntimePhase::kReady: return "Ready";
    case EnemyAttackRuntimePhase::kExecuting: return "Executing";
    case EnemyAttackRuntimePhase::kRecovery: return "Recovery";
    case EnemyAttackRuntimePhase::kCancelled: return "Cancelled";
    }
    return "Unknown";
}

const char* ToString(EnemyAttackCancelReason reason) noexcept {
    switch (reason) {
    case EnemyAttackCancelReason::kNone: return "None";
    case EnemyAttackCancelReason::kIntentSuperseded: return "IntentSuperseded";
    case EnemyAttackCancelReason::kActorUnavailable: return "ActorUnavailable";
    case EnemyAttackCancelReason::kReservationExpired: return "ReservationExpired";
    case EnemyAttackCancelReason::kRuntimeReset: return "RuntimeReset";
    case EnemyAttackCancelReason::kPlayerInterrupted: return "PlayerInterrupted";
    }
    return "Unknown";
}
