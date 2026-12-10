#include "EnemyEncounterPacingDirector.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "CourseAsset.h"
#include "CourseGameplayWaveRuntimeBridge.h"
#include "CourseSpawnRuntime.h"
#include "EnemyEncounterReadabilityDirector.h"

namespace {
bool IsLivingActor(const CourseEnemyActor& actor) noexcept {
    if(actor.stationaryDormant) return false;
    if (actor.entranceExitState.exitComplete ||
        actor.entranceExitState.phase == EnemyEntranceExitPhase::kExited) {
        return false;
    }
    if (actor.combatState.initialized) {
        return actor.combatState.currentHitPoints > 0.0f &&
            actor.combatState.phase != EnemyCombatPhase::kDying &&
            actor.combatState.phase != EnemyCombatPhase::kRetired;
    }
    return actor.desc.hitPoints > 0.0f;
}

bool MatchesWave(
    const CourseEnemyActor& actor,
    const EnemyEncounterBeatDefinition& definition) noexcept {
    return actor.desc.waveId == definition.waveGuid;
}
} // namespace

void EnemyEncounterPacingDirector::Reset(CourseSpawnRuntime* runtime) {
    RestoreCoordinator(runtime);
    if (runtime != nullptr) {
        runtime->ResetEnemyEncounterPacing();
    }
    frame_ = {};
    activeDefinition_ = nullptr;
    completedBeatGuids_.clear();
    formationExitRequested_ = false;
    resolveStallReported_ = false;
    revision_ = 0;
}

const EnemyEncounterPacingFrame& EnemyEncounterPacingDirector::Update(
    const EnemyEncounterPacingInput& input) {
    EnemyEncounterPacingFrame next{};
    next.revision = ++revision_;
    if (input.runtime == nullptr || input.course == nullptr) {
        RestoreCoordinator(input.runtime);
        frame_ = std::move(next);
        return frame_;
    }

    CourseSpawnRuntime& runtime = *input.runtime;
    const auto effectiveTrigger = [&input](const EnemyEncounterBeatDefinition& definition) {
        const float distance = input.waveRuntime
            ? input.waveRuntime->EffectiveTriggerDistance(definition.waveGuid) : -1.0f;
        return distance >= 0.0f ? distance : definition.triggerRailDistance;
    };
    const auto hasPendingConfiguredBeat =
        [this, &input](std::string_view waveGuid) {
            return !waveGuid.empty() && std::any_of(
                input.course->encounterBeats.begin(),
                input.course->encounterBeats.end(),
                [this, waveGuid](
                    const EnemyEncounterBeatDefinition& definition) {
                    return definition.enabled &&
                        definition.waveGuid == waveGuid &&
                        !completedBeatGuids_.contains(definition.editorGuid);
                });
        };
    if (activeDefinition_ == nullptr && input.gameplayActive) {
        const EnemyEncounterBeatDefinition* selected = nullptr;
        for (const EnemyEncounterBeatDefinition& definition :
             input.course->encounterBeats) {
            if (!definition.enabled ||
                completedBeatGuids_.contains(definition.editorGuid) ||
                (input.waveRuntime && input.waveRuntime->Settings().earlyClearAdvanceEnabled &&
                 input.waveRuntime->Program() && input.waveRuntime->Program()->FindWave(definition.waveGuid) &&
                 input.waveRuntime->Phase(definition.waveGuid) != CourseGameplayWavePhase::kActive) ||
                (input.waveRuntime && input.waveRuntime->Phase(definition.waveGuid) == CourseGameplayWavePhase::kCompleted) ||
                input.currentDistance + definition.prewarmDistance + 0.001f <
                    effectiveTrigger(definition)) {
                continue;
            }
            if (selected == nullptr || definition.priority > selected->priority ||
                (definition.priority == selected->priority &&
                 definition.triggerRailDistance < selected->triggerRailDistance)) {
                selected = &definition;
            }
        }
        if (selected != nullptr) BeginBeat(*selected, runtime, next);
    }

    if (activeDefinition_ == nullptr) {
        RestoreCoordinator(&runtime);
        for (const CourseEnemyActor& actor : runtime.Enemies()) {
            const bool holdForAuthoredBeat = input.gameplayActive &&
                hasPendingConfiguredBeat(actor.desc.waveId);
            runtime.SetEnemyEncounterPacing(actor.actorId, holdForAuthoredBeat, !holdForAuthoredBeat);
        }
        frame_ = std::move(next);
        return frame_;
    }

    EnemyEncounterBeatDefinition definition = *activeDefinition_;
    const float shiftedTrigger = effectiveTrigger(definition);
    definition.endRailDistance += shiftedTrigger - definition.triggerRailDistance;
    definition.triggerRailDistance = shiftedTrigger;
    next.active = true;
    next.activeBeatGuid = definition.editorGuid;
    next.encounterId = definition.encounterId;
    next.waveGuid = definition.waveGuid;
    next.displayName = definition.displayName;
    next.phase = frame_.active ? frame_.phase : EnemyEncounterBeatPhase::kEstablish;
    next.phaseElapsedSeconds = frame_.active ? frame_.phaseElapsedSeconds : 0.0f;
    next.totalElapsedSeconds = frame_.active ? frame_.totalElapsedSeconds : 0.0f;
    next.definition = definition;
    next.maximumConcurrentAttackers = definition.maximumConcurrentAttackers;
    next.maximumThreatBudget = definition.maximumThreatBudget;

    if (input.gameplayActive) {
        const float dt = std::isfinite(input.deltaTime)
            ? (std::clamp)(input.deltaTime, 0.0f, 0.25f) : 0.0f;
        next.totalElapsedSeconds += dt;
        bool hasEligibleActor = false;
        for (const CourseEnemyActor& actor : runtime.Enemies()) {
            if (MatchesWave(actor, definition) && IsLivingActor(actor)) {
                hasEligibleActor = true;
                break;
            }
        }
        if (next.phase != EnemyEncounterBeatPhase::kEstablish ||
            hasEligibleActor) {
            next.phaseElapsedSeconds += dt;
        }
    }

    for (const CourseEnemyActor& actor : runtime.Enemies()) {
        if (!MatchesWave(actor, definition) || !IsLivingActor(actor)) {
            const bool holdForAuthoredBeat = input.gameplayActive &&
                IsLivingActor(actor) &&
                hasPendingConfiguredBeat(actor.desc.waveId);
            runtime.SetEnemyEncounterPacing(actor.actorId, holdForAuthoredBeat, !holdForAuthoredBeat);
            continue;
        }
        ++next.eligibleActors;
        bool actorReadable = false;
        if (input.readability != nullptr) {
            const auto found = std::find_if(
                input.readability->actors.begin(),
                input.readability->actors.end(),
                [&actor](const EnemyEncounterActorReadability& value) {
                    return value.actorId == actor.actorId;
                });
            actorReadable = found != input.readability->actors.end() &&
                (found->screenReadable || found->warningReadable);
        }
        if (actorReadable) ++next.readableActors;
    }
    next.readableRatio = next.eligibleActors > 0
        ? static_cast<float>(next.readableActors) /
            static_cast<float>(next.eligibleActors)
        : 0.0f;
    next.attackWindowOpen = next.phase == EnemyEncounterBeatPhase::kAttack;
    next.cameraCompositionRequested =
        next.phase != EnemyEncounterBeatPhase::kComplete &&
        next.phase != EnemyEncounterBeatPhase::kFailed;

    EnemyAttackCoordinatorSettings coordinator = runtime.EnemyAttacks().Settings();
    coordinator.maximumConcurrentAttackers =
        definition.maximumConcurrentAttackers;
    coordinator.maximumAttackersPerWave =
        definition.maximumConcurrentAttackers;
    coordinator.maximumThreatBudget = definition.maximumThreatBudget;
    (void)runtime.ConfigureEnemyAttacks(coordinator);

    const bool readableEnough =
        next.readableRatio + 0.0001f >= definition.requiredReadableRatio;
    const bool triggerReached =
        input.currentDistance + 0.001f >= definition.triggerRailDistance;
    const bool waveAlreadyCleared = input.waveRuntime &&
        input.waveRuntime->Phase(definition.waveGuid) == CourseGameplayWavePhase::kCompleted;
    const bool livingPersistent=std::any_of(runtime.Enemies().begin(),runtime.Enemies().end(),
        [&](const auto& actor) { return MatchesWave(actor,definition) && IsLivingActor(actor) &&
            actor.HoldsCombatPositionUntilResolved(); });
    const bool ongoingPersistentCombat=livingPersistent && !waveAlreadyCleared;
    // A pursuing formation owns combat until defeated, even after the cart
    // leaves its authored scenery interval. Recovery still separates cycles.
    if (input.gameplayActive && ongoingPersistentCombat && next.phase==EnemyEncounterBeatPhase::kExitResolve) {
        EnterPhase(EnemyEncounterBeatPhase::kThreaten,next,"living formation resumes after restored resolve phase");
        formationExitRequested_=false;resolveStallReported_=false;
    }
    if (((input.currentDistance >= definition.endRailDistance && !ongoingPersistentCombat) || waveAlreadyCleared) &&
        (next.phase == EnemyEncounterBeatPhase::kEstablish ||
         next.phase == EnemyEncounterBeatPhase::kThreaten ||
         next.phase == EnemyEncounterBeatPhase::kAttack)) {
        EnterPhase(EnemyEncounterBeatPhase::kRecovery, next,
            "authored encounter distance interval ended");
    }
    switch (next.phase) {
    case EnemyEncounterBeatPhase::kEstablish:
        if (triggerReached && next.eligibleActors > 0 &&
            ((next.phaseElapsedSeconds >= definition.establishMinimumSeconds &&
              readableEnough) ||
             next.phaseElapsedSeconds >= definition.establishMaximumSeconds)) {
            EnterPhase(EnemyEncounterBeatPhase::kThreaten, next,
                readableEnough ? "formation established and readable"
                               : "establish maximum elapsed");
        }
        break;
    case EnemyEncounterBeatPhase::kThreaten:
        if ((next.phaseElapsedSeconds >= definition.threatenMinimumSeconds &&
             readableEnough) ||
            next.phaseElapsedSeconds >= definition.threatenMaximumSeconds) {
            EnterPhase(EnemyEncounterBeatPhase::kAttack, next,
                readableEnough ? "threat exposure satisfied"
                               : "threaten maximum elapsed");
        }
        break;
    case EnemyEncounterBeatPhase::kAttack:
        if (next.phaseElapsedSeconds >= definition.attackMaximumSeconds ||
            (next.eligibleActors == 0 &&
             next.phaseElapsedSeconds >= definition.attackMinimumSeconds)) {
            EnterPhase(EnemyEncounterBeatPhase::kRecovery, next,
                next.eligibleActors == 0 ? "encounter actors defeated"
                                         : "attack window elapsed");
        }
        break;
    case EnemyEncounterBeatPhase::kRecovery:
        if (next.phaseElapsedSeconds >= definition.recoverySeconds) {
            EnterPhase(ongoingPersistentCombat ? EnemyEncounterBeatPhase::kThreaten : EnemyEncounterBeatPhase::kExitResolve, next,
                ongoingPersistentCombat ? "living formation begins its next warning cycle" : "recovery complete");
        }
        break;
    case EnemyEncounterBeatPhase::kExitResolve: {
        if (definition.exitSurvivorsOnResolve && !formationExitRequested_) {
            formationExitRequested_ =
                runtime.RequestEnemyFormationExit(
                    definition.waveGuid);
            if (formationExitRequested_) {
                next.events.push_back({
                    EnemyEncounterPacingEventKind::kFormationExitRequested,
                    definition.editorGuid,
                    definition.encounterId,
                    EnemyEncounterBeatPhase::kExitResolve,
                    EnemyEncounterBeatPhase::kExitResolve,
                    "surviving formation exit requested"});
            }
        }
        const bool truthClear = input.readability != nullptr &&
            input.readability->truth.safeToResolveSession;
        const bool canComplete = next.eligibleActors == 0 &&
            (!definition.requireCombatTruthForCompletion || truthClear);
        if (canComplete) {
            EnterPhase(EnemyEncounterBeatPhase::kComplete, next,
                "actors exited and Combat Truth resolved");
        } else if (next.phaseElapsedSeconds >=
                   definition.resolveTimeoutSeconds) {
            next.resolveStalled = true;
            if (!resolveStallReported_) {
                resolveStallReported_ = true;
                next.events.push_back({
                    EnemyEncounterPacingEventKind::kResolveStalled,
                    definition.editorGuid,
                    definition.encounterId,
                    EnemyEncounterBeatPhase::kExitResolve,
                    EnemyEncounterBeatPhase::kExitResolve,
                    "resolve timeout reached; fail-closed until Combat Truth clears"});
            }
        }
        break;
    }
    case EnemyEncounterBeatPhase::kComplete:
    case EnemyEncounterBeatPhase::kFailed:
    case EnemyEncounterBeatPhase::kDormant:
        break;
    }

    // Publish the final phase gate after transitions so the frame's
    // attackWindowOpen and actor authorization cannot disagree for one tick.
    next.gatedActors = 0;
    for (const CourseEnemyActor& actor : runtime.Enemies()) {
        if (!MatchesWave(actor, definition) || !IsLivingActor(actor)) continue;
        runtime.SetEnemyEncounterPacing(actor.actorId, input.gameplayActive,
            !input.gameplayActive || next.phase == EnemyEncounterBeatPhase::kAttack);
        if (!actor.encounterPacingAttackAllowed) ++next.gatedActors;
    }
    next.attackWindowOpen = next.phase == EnemyEncounterBeatPhase::kAttack;

    if (next.phase == EnemyEncounterBeatPhase::kComplete) {
        completedBeatGuids_.insert(definition.editorGuid);
        next.events.push_back({
            EnemyEncounterPacingEventKind::kBeatCompleted,
            definition.editorGuid,
            definition.encounterId,
            frame_.phase,
            EnemyEncounterBeatPhase::kComplete,
            "encounter Beat completed"});
        for (const CourseEnemyActor& actor : runtime.Enemies()) {
            const bool holdForNextBeat = input.gameplayActive &&
                !MatchesWave(actor, definition) && IsLivingActor(actor) &&
                hasPendingConfiguredBeat(actor.desc.waveId);
            runtime.SetEnemyEncounterPacing(actor.actorId, holdForNextBeat, !holdForNextBeat);
        }
        RestoreCoordinator(&runtime);
        activeDefinition_ = nullptr;
        formationExitRequested_ = false;
        resolveStallReported_ = false;
        next.active = false;
        next.attackWindowOpen = false;
        next.cameraCompositionRequested = false;
    }
    frame_ = std::move(next);
    return frame_;
}

EnemyEncounterPacingCheckpoint
EnemyEncounterPacingDirector::CaptureCheckpoint() const {
    EnemyEncounterPacingCheckpoint checkpoint{};
    checkpoint.activeBeatGuid = activeDefinition_ != nullptr
        ? activeDefinition_->editorGuid : std::string{};
    checkpoint.phase = frame_.phase;
    checkpoint.phaseElapsedSeconds = frame_.phaseElapsedSeconds;
    checkpoint.totalElapsedSeconds = frame_.totalElapsedSeconds;
    checkpoint.completedBeatGuids.assign(
        completedBeatGuids_.begin(), completedBeatGuids_.end());
    std::sort(checkpoint.completedBeatGuids.begin(),
              checkpoint.completedBeatGuids.end());
    return checkpoint;
}

bool EnemyEncounterPacingDirector::RestoreCheckpoint(
    const EnemyEncounterPacingCheckpoint& checkpoint,
    const CourseAsset& course,
    std::string* errorMessage) {
    activeDefinition_ = nullptr;
    if (!checkpoint.activeBeatGuid.empty()) {
        const auto found = std::find_if(
            course.encounterBeats.begin(), course.encounterBeats.end(),
            [&checkpoint](const EnemyEncounterBeatDefinition& definition) {
                return definition.editorGuid == checkpoint.activeBeatGuid;
            });
        if (found == course.encounterBeats.end()) {
            if (errorMessage != nullptr) {
                *errorMessage = "Encounter Beat checkpoint references a missing GUID.";
            }
            return false;
        }
        activeDefinition_ = &*found;
    }
    completedBeatGuids_.clear();
    completedBeatGuids_.insert(
        checkpoint.completedBeatGuids.begin(),
        checkpoint.completedBeatGuids.end());
    frame_ = {};
    frame_.active = activeDefinition_ != nullptr;
    frame_.phase = checkpoint.phase;
    frame_.phaseElapsedSeconds = (std::max)(
        0.0f, checkpoint.phaseElapsedSeconds);
    frame_.totalElapsedSeconds = (std::max)(
        0.0f, checkpoint.totalElapsedSeconds);
    formationExitRequested_ = false;
    resolveStallReported_ = false;
    if (errorMessage != nullptr) errorMessage->clear();
    return true;
}

void EnemyEncounterPacingDirector::BeginBeat(
    const EnemyEncounterBeatDefinition& definition,
    CourseSpawnRuntime& runtime,
    EnemyEncounterPacingFrame& next) {
    activeDefinition_ = &definition;
    formationExitRequested_ = false;
    resolveStallReported_ = false;
    if (!hasCoordinatorBaseline_) {
        coordinatorBaseline_ = runtime.EnemyAttacks().Settings();
        hasCoordinatorBaseline_ = true;
    }
    next.active = true;
    next.phase = EnemyEncounterBeatPhase::kEstablish;
    next.events.push_back({
        EnemyEncounterPacingEventKind::kBeatStarted,
        definition.editorGuid,
        definition.encounterId,
        EnemyEncounterBeatPhase::kDormant,
        EnemyEncounterBeatPhase::kEstablish,
        "encounter Beat triggered at authored rail distance"});
}

void EnemyEncounterPacingDirector::EnterPhase(
    EnemyEncounterBeatPhase phase,
    EnemyEncounterPacingFrame& next,
    const char* reason) {
    const EnemyEncounterBeatPhase previous = next.phase;
    next.phase = phase;
    next.phaseElapsedSeconds = 0.0f;
    resolveStallReported_ = false;
    next.attackWindowOpen = phase == EnemyEncounterBeatPhase::kAttack;
    next.events.push_back({
        EnemyEncounterPacingEventKind::kPhaseChanged,
        next.activeBeatGuid,
        next.encounterId,
        previous,
        phase,
        reason != nullptr ? reason : "phase changed"});
}

void EnemyEncounterPacingDirector::RestoreCoordinator(
    CourseSpawnRuntime* runtime) {
    if (runtime != nullptr && hasCoordinatorBaseline_) {
        (void)runtime->ConfigureEnemyAttacks(coordinatorBaseline_);
    }
    hasCoordinatorBaseline_ = false;
}

const char* ToString(EnemyEncounterPacingEventKind kind) noexcept {
    switch (kind) {
    case EnemyEncounterPacingEventKind::kBeatStarted: return "BeatStarted";
    case EnemyEncounterPacingEventKind::kPhaseChanged: return "PhaseChanged";
    case EnemyEncounterPacingEventKind::kFormationExitRequested:
        return "FormationExitRequested";
    case EnemyEncounterPacingEventKind::kBeatCompleted: return "BeatCompleted";
    case EnemyEncounterPacingEventKind::kResolveStalled: return "ResolveStalled";
    }
    return "PhaseChanged";
}
