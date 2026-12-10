#include "CourseGameplayWaveRuntimeBridge.h"
#include "GameplaySettingsValidation.h"
#include "RailMothershipPresentation.h"

#include <algorithm>
#include <cmath>
#include <unordered_set>

namespace {
bool ActorArrivalReady(const CourseRuntimeWaveNode& wave,
    const CourseRuntimeActorRecord& actor, float playerDistance) {
    return wave.waveGuid != RailMothership::kBridgeEscortWave ||
        RailMothership::BridgeEscortLeadSlot(actor.placementGuid) >= 0 ||
        playerDistance >= RailMothership::BridgeEscortArrivalDistance(actor.placementGuid);
}
}

bool CourseGameplayWaveRuntimeSettings::Validate(std::string* errorMessage) const {
    return gameplay::settings::Result(
        maximumStateTransitionsPerFrame > 0 && maximumStateTransitionsPerFrame <= 65536 &&
        std::isfinite(earlyClearRecoverySeconds) && earlyClearRecoverySeconds >= 0.0f &&
        std::isfinite(maximumEarlyAdvanceDistance) && maximumEarlyAdvanceDistance >= 0.0f,
        errorMessage, "Wave transition budget must be 1..65536 and early-clear timing/distance finite and non-negative.");
}

bool CourseGameplayWaveRuntimeBridge::Configure(
    const CourseGameplayWaveRuntimeSettings& settings, std::string* errorMessage) {
    if (!settings.Validate(errorMessage)) return false;
    // 設定の変更で進行中のウェーブをリセットしない。
    settings_ = settings;
    return true;
}

bool CourseGameplayWaveRuntimeBridge::Bind(
    const CourseRuntimeProgramAsset* program,
    CourseSpawnRuntime* spawnRuntime,
    float startDistance,
    std::string* errorMessage) {
    if (program == nullptr || spawnRuntime == nullptr) {
        if (errorMessage != nullptr) {
            *errorMessage = "Gameplay Wave bridge requires a ProgramAsset and SpawnRuntime.";
        }
        return false;
    }
    std::string validationError;
    if (!program->Validate(&validationError)) {
        if (errorMessage != nullptr) *errorMessage = validationError;
        return false;
    }
    RemoveOwnedActors();
    program_ = program;
    runtime_ = spawnRuntime;
    InitializeState(startDistance);
    Update({0.0f, startDistance, {}});
    stats_.message = "Gameplay Wave bridge bound to cooked ProgramAsset.";
    return true;
}

void CourseGameplayWaveRuntimeBridge::Unbind() {
    RemoveOwnedActors();
    program_ = nullptr;
    runtime_ = nullptr;
    wavePhases_.clear();
    actorPhases_.clear();
    waveActiveSeconds_.clear();
    waveDistanceOffsets_.clear();
    clearRecoverySeconds_ = 0.0f;
    signaledEventIds_.clear();
    forcedWaveIndices_.clear();
    events_.clear();
    playerDistance_ = 0.0f;
    stats_ = {};
}

void CourseGameplayWaveRuntimeBridge::Reset(float startDistance, bool skipEarlierWaves) {
    if (!IsBound()) {
        stats_ = {};
        return;
    }
    RemoveOwnedActors();
    InitializeState(startDistance);
    if (skipEarlierWaves) {
        for (std::size_t index = 0; index < program_->waves.size(); ++index) {
            const auto& wave = program_->waves[index];
            if (!wave.enabled || wave.triggerRailDistance >= playerDistance_) continue;
            wavePhases_[index] = CourseGameplayWavePhase::kCompleted;
            for (const uint32_t actorIndex : wave.actorIndices) {
                actorPhases_[actorIndex] = CourseGameplayActorPhase::kRetired;
            }
        }
    }
    Update({0.0f, startDistance, {}});
}

void CourseGameplayWaveRuntimeBridge::Update(
    const CourseGameplayWaveFrameInput& input) {
    events_.clear();
    stats_.spawnedThisFrame = 0;
    stats_.completedThisFrame = 0;
    if (!IsBound()) {
        stats_ = {};
        stats_.message = "Gameplay Wave bridge is not bound.";
        return;
    }
    for (const std::string& eventId : input.signaledEventIds) SignalEvent(eventId);
    playerDistance_ = (std::clamp)(input.playerDistance, 0.0f, program_->railLength);
    ReconcileDefeatedActors();
    UpdateActiveWaves((std::max)(0.0f, input.deltaTime));
    UpdateEarlyClearAdvance(input);
    UpdatePrewarmAndActivation(input.allowActivation, input.allowBridgeEscortActivation);
    // Zero-member and event-completed forced chains are allowed, but bounded
    // so malformed content can never stall a gameplay frame.
    for (uint32_t iteration = 0;
         iteration < settings_.maximumStateTransitionsPerFrame;
         ++iteration) {
        const uint32_t beforeCompleted = stats_.completedThisFrame;
        const std::size_t beforeForced = forcedWaveIndices_.size();
        UpdateActiveWaves(0.0f);
        UpdatePrewarmAndActivation(input.allowActivation, input.allowBridgeEscortActivation);
        if (beforeCompleted == stats_.completedThisFrame &&
            beforeForced == forcedWaveIndices_.size()) {
            break;
        }
    }
    RefreshStats();
}

bool CourseGameplayWaveRuntimeBridge::NotifyEnemyDefeated(
    std::string_view placementGuid) {
    if (!IsBound()) return false;
    const CourseRuntimeActorRecord* record = program_->FindActor(placementGuid);
    if (record == nullptr) return false;
    const std::size_t actorIndex = static_cast<std::size_t>(record - program_->actors.data());
    if (actorPhases_[actorIndex] == CourseGameplayActorPhase::kDefeated ||
        actorPhases_[actorIndex] == CourseGameplayActorPhase::kRetired) {
        return false;
    }
    actorPhases_[actorIndex] = CourseGameplayActorPhase::kDefeated;
    for (const CourseEnemyActor& actor : runtime_->Enemies()) {
        if (actor.desc.sourcePlacementGuid == placementGuid) {
            runtime_->DefeatEnemy(actor.actorId);
        }
    }
    runtime_->PruneDestroyedActors();
    PushEvent(CourseGameplayWaveEventType::kActorDefeated,
        std::string(placementGuid), "Cooked Wave Actor was defeated.");
    return true;
}

void CourseGameplayWaveRuntimeBridge::SignalEvent(std::string eventId) {
    if (!eventId.empty()) signaledEventIds_.insert(std::move(eventId));
}

CourseGameplayWaveCheckpoint
CourseGameplayWaveRuntimeBridge::CaptureCheckpoint() const {
    CourseGameplayWaveCheckpoint checkpoint{};
    if (!IsBound()) return checkpoint;
    checkpoint.programFingerprint = program_->sourceFingerprint;
    checkpoint.playerDistance = playerDistance_;
    checkpoint.wavePhases = wavePhases_;
    checkpoint.waveActiveSeconds = waveActiveSeconds_;
    checkpoint.waveDistanceOffsets = waveDistanceOffsets_;
    checkpoint.clearRecoverySeconds = clearRecoverySeconds_;
    checkpoint.signaledEventIds.assign(
        signaledEventIds_.begin(), signaledEventIds_.end());
    std::sort(checkpoint.signaledEventIds.begin(), checkpoint.signaledEventIds.end());
    for (std::size_t index = 0; index < actorPhases_.size(); ++index) {
        if (actorPhases_[index] == CourseGameplayActorPhase::kDefeated ||
            actorPhases_[index] == CourseGameplayActorPhase::kRetired) {
            checkpoint.defeatedPlacementGuids.push_back(
                program_->actors[index].placementGuid);
        }
    }
    return checkpoint;
}

bool CourseGameplayWaveRuntimeBridge::RestoreCheckpoint(
    const CourseGameplayWaveCheckpoint& checkpoint,
    std::string* errorMessage) {
    if (!IsBound() || checkpoint.programFingerprint != program_->sourceFingerprint ||
        checkpoint.wavePhases.size() != program_->waves.size() ||
        checkpoint.waveActiveSeconds.size() != program_->waves.size()) {
        if (errorMessage != nullptr) {
            *errorMessage = "Gameplay Wave checkpoint does not match the bound ProgramAsset.";
        }
        return false;
    }
    if ((!checkpoint.waveDistanceOffsets.empty() &&
         checkpoint.waveDistanceOffsets.size() != program_->waves.size()) ||
        !std::isfinite(checkpoint.clearRecoverySeconds) || checkpoint.clearRecoverySeconds < 0.0f ||
        std::any_of(checkpoint.waveDistanceOffsets.begin(), checkpoint.waveDistanceOffsets.end(),
            [this](float offset) { return !std::isfinite(offset) || std::abs(offset) > program_->railLength; })) {
        if (errorMessage) *errorMessage = "Invalid early-clear Wave checkpoint.";
        return false;
    }
    RemoveOwnedActors();
    wavePhases_ = checkpoint.wavePhases;
    waveActiveSeconds_ = checkpoint.waveActiveSeconds;
    waveDistanceOffsets_ = checkpoint.waveDistanceOffsets.empty()
        ? std::vector<float>(program_->waves.size(), 0.0f) : checkpoint.waveDistanceOffsets;
    clearRecoverySeconds_ = checkpoint.clearRecoverySeconds;
    actorPhases_.assign(program_->actors.size(), CourseGameplayActorPhase::kDormant);
    signaledEventIds_.clear();
    signaledEventIds_.insert(
        checkpoint.signaledEventIds.begin(), checkpoint.signaledEventIds.end());
    forcedWaveIndices_.clear();
    events_.clear();
    playerDistance_ = (std::clamp)(checkpoint.playerDistance, 0.0f, program_->railLength);
    const std::unordered_set<std::string> defeated(
        checkpoint.defeatedPlacementGuids.begin(),
        checkpoint.defeatedPlacementGuids.end());
    for (std::size_t index = 0; index < program_->actors.size(); ++index) {
        const CourseRuntimeActorRecord& actor = program_->actors[index];
        if (defeated.contains(actor.placementGuid)) {
            actorPhases_[index] = CourseGameplayActorPhase::kDefeated;
            continue;
        }
        const CourseGameplayWavePhase wavePhase = wavePhases_[actor.waveIndex];
        if (wavePhase == CourseGameplayWavePhase::kActive &&
            ActorArrivalReady(program_->waves[actor.waveIndex], actor, playerDistance_)) {
            SpawnActor(static_cast<uint32_t>(index));
        } else if (wavePhase == CourseGameplayWavePhase::kActive ||
                   wavePhase == CourseGameplayWavePhase::kPrewarming ||
                   wavePhase == CourseGameplayWavePhase::kBlocked) {
            actorPhases_[index] = CourseGameplayActorPhase::kPrewarmed;
        } else if (wavePhase == CourseGameplayWavePhase::kCompleted) {
            CourseEnemyActor candidate{};
            candidate.desc = actor.actor;
            candidate.behaviorDefinition = actor.actor.behaviorDefinition;
            if (candidate.HoldsCombatPositionUntilResolved()) {
                SpawnActor(static_cast<uint32_t>(index));
            } else {
                actorPhases_[index] = CourseGameplayActorPhase::kRetired;
            }
        }
    }
    RefreshStats();
    stats_.message = "Gameplay Wave checkpoint restored.";
    return true;
}

void CourseGameplayWaveRuntimeBridge::InitializeState(float startDistance) {
    wavePhases_.clear();
    wavePhases_.reserve(program_->waves.size());
    for (const CourseRuntimeWaveNode& wave : program_->waves) {
        wavePhases_.push_back(wave.enabled
            ? CourseGameplayWavePhase::kPending
            : CourseGameplayWavePhase::kDisabled);
    }
    actorPhases_.assign(program_->actors.size(), CourseGameplayActorPhase::kDormant);
    waveActiveSeconds_.assign(program_->waves.size(), 0.0f);
    waveDistanceOffsets_.assign(program_->waves.size(), 0.0f);
    clearRecoverySeconds_ = 0.0f;
    signaledEventIds_.clear();
    forcedWaveIndices_.clear();
    events_.clear();
    playerDistance_ = (std::clamp)(startDistance, 0.0f, program_->railLength);
    stats_ = {};
    stats_.bound = true;
    stats_.programFingerprint = program_->sourceFingerprint;
    RefreshStats();
}

void CourseGameplayWaveRuntimeBridge::ReconcileDefeatedActors() {
    for (std::size_t index = 0; index < actorPhases_.size(); ++index) {
        if (actorPhases_[index] != CourseGameplayActorPhase::kActive) continue;
        const CourseRuntimeActorRecord& record = program_->actors[index];
        const auto found = std::find_if(
            runtime_->Enemies().begin(), runtime_->Enemies().end(),
            [&](const CourseEnemyActor& actor) {
                return actor.desc.sourcePlacementGuid == record.placementGuid;
            });
        const bool defeated = found != runtime_->Enemies().end() &&
            (found->desc.hitPoints <= 0.0f ||
             (found->combatState.initialized &&
              (found->combatState.phase == EnemyCombatPhase::kDying ||
               found->combatState.phase == EnemyCombatPhase::kRetired)));
        const bool missing = found == runtime_->Enemies().end() &&
            settings_.detectMissingActiveActorsAsDefeated;
        if (!defeated && found != runtime_->Enemies().end() &&
            found->desc.waveId == RailMothership::kBridgeEscortWave &&
            found->carrierDeployment.finished && found->entranceExitState.exitRequested) {
            actorPhases_[index] = CourseGameplayActorPhase::kRetired;
        } else if (defeated || missing) {
            actorPhases_[index] = CourseGameplayActorPhase::kDefeated;
            PushEvent(CourseGameplayWaveEventType::kActorDefeated,
                record.placementGuid,
                defeated ? "Cooked Wave Actor reached zero HP."
                         : "Cooked Wave Actor left the SpawnRuntime.");
        }
    }
}

void CourseGameplayWaveRuntimeBridge::UpdateActiveWaves(float deltaTime) {
    std::vector<std::size_t> completed;
    for (std::size_t index = 0; index < wavePhases_.size(); ++index) {
        if (wavePhases_[index] != CourseGameplayWavePhase::kActive) continue;
        const CourseRuntimeWaveNode& wave = program_->waves[index];
        waveActiveSeconds_[index] += deltaTime;
        if (wave.waveGuid == RailMothership::kBridgeEscortWave) {
            for (const uint32_t actorIndex : wave.actorIndices) {
                if (actorPhases_[actorIndex] == CourseGameplayActorPhase::kPrewarmed &&
                    ActorArrivalReady(wave, program_->actors[actorIndex], playerDistance_)) {
                    SpawnActor(actorIndex);
                }
            }
        }
        bool isComplete = false;
        switch (wave.completionCondition) {
        case CourseWaveCompletionCondition::kAllEnemiesDefeated:
            isComplete = std::all_of(
                wave.actorIndices.begin(), wave.actorIndices.end(),
                [&](uint32_t actorIndex) {
                    return actorPhases_[actorIndex] == CourseGameplayActorPhase::kDefeated ||
                        actorPhases_[actorIndex] == CourseGameplayActorPhase::kRetired;
                });
            break;
        case CourseWaveCompletionCondition::kTimeout:
            isComplete = waveActiveSeconds_[index] >= wave.timeoutSeconds;
            break;
        case CourseWaveCompletionCondition::kReachRailDistance: {
            float completionDistance = wave.triggerRailDistance +
                (std::max)(wave.prewarmDistance, 1.0f);
            if (wave.nextWaveIndex >= 0) {
                const float nextDistance =
                    program_->waves[static_cast<std::size_t>(wave.nextWaveIndex)]
                        .triggerRailDistance;
                if (nextDistance > wave.triggerRailDistance) {
                    completionDistance = nextDistance;
                }
            }
            isComplete = playerDistance_ >= completionDistance;
            break;
        }
        case CourseWaveCompletionCondition::kScriptedEvent:
            isComplete = !wave.triggerEventId.empty() &&
                signaledEventIds_.contains(wave.triggerEventId);
            break;
        }
        if (isComplete) completed.push_back(index);
    }
    for (const std::size_t index : completed) CompleteWave(index);
}

float CourseGameplayWaveRuntimeBridge::EffectiveTriggerDistance(std::string_view guid) const {
    const auto* wave = program_ ? program_->FindWave(guid) : nullptr;
    if (!wave) return -1.0f;
    return wave->triggerRailDistance + waveDistanceOffsets_[wave - program_->waves.data()];
}

CourseGameplayWavePhase CourseGameplayWaveRuntimeBridge::Phase(std::string_view guid) const {
    const auto* wave = program_ ? program_->FindWave(guid) : nullptr;
    return wave ? wavePhases_[wave - program_->waves.data()] : CourseGameplayWavePhase::kDisabled;
}

void CourseGameplayWaveRuntimeBridge::UpdateEarlyClearAdvance(const CourseGameplayWaveFrameInput& input) {
    // Combat truth includes surviving intro drones, in-flight rounds and warnings.
    // A zero-delta frame (pause/READY/result) preserves the recovery clock.
    if (!std::isfinite(input.deltaTime) || input.deltaTime <= 0.0f) return;
    if (!settings_.earlyClearAdvanceEnabled ||
        !input.combatClearConfirmed ||
        std::any_of(wavePhases_.begin(), wavePhases_.end(),
            [](auto phase) { return phase == CourseGameplayWavePhase::kActive; }) ||
        std::none_of(wavePhases_.begin(), wavePhases_.end(),
            [](auto phase) { return phase == CourseGameplayWavePhase::kCompleted; })) {
        clearRecoverySeconds_ = 0.0f;
        return;
    }
    clearRecoverySeconds_ += (std::min)(input.deltaTime, 0.25f);
    if (clearRecoverySeconds_ < settings_.earlyClearRecoverySeconds) return;
    // Suppressing distance-based promotion must not suppress the recovery
    // needed to activate the next wave at its normal authored marker.
    if (!input.allowEarlyAdvance) return;
    std::size_t candidate = program_->waves.size();
    for (std::size_t i = 0; i < wavePhases_.size(); ++i) {
        const auto phase = wavePhases_[i];
        if (phase != CourseGameplayWavePhase::kPending && phase != CourseGameplayWavePhase::kPrewarming &&
            phase != CourseGameplayWavePhase::kBlocked) continue;
        const auto& wave = program_->waves[i];
        if (candidate == program_->waves.size() ||
            wave.triggerRailDistance < program_->waves[candidate].triggerRailDistance) candidate = i;
    }
    if (candidate == program_->waves.size()) return;
    const auto& wave = program_->waves[candidate];
    if (wave.completionCondition != CourseWaveCompletionCondition::kAllEnemiesDefeated) return;
    const float authoredDistance = wave.triggerRailDistance;
    if (playerDistance_ >= authoredDistance ||
        playerDistance_ < authoredDistance - settings_.maximumEarlyAdvanceDistance) return;
    // Preserve the formation's authored forward spacing and lateral/height offsets.
    waveDistanceOffsets_[candidate] = playerDistance_ - authoredDistance;
    forcedWaveIndices_.insert(candidate);
}

void CourseGameplayWaveRuntimeBridge::UpdatePrewarmAndActivation(bool allowActivation, bool allowBridgeEscortActivation) {
    for (std::size_t index = 0; index < wavePhases_.size(); ++index) {
        CourseGameplayWavePhase& phase = wavePhases_[index];
        if (phase == CourseGameplayWavePhase::kDisabled ||
            phase == CourseGameplayWavePhase::kActive ||
            phase == CourseGameplayWavePhase::kCompleted) {
            continue;
        }
        const CourseRuntimeWaveNode& wave = program_->waves[index];
        const bool forced = forcedWaveIndices_.contains(index);
        if (phase == CourseGameplayWavePhase::kPending &&
            (forced || playerDistance_ >=
                (std::max)(0.0f, wave.triggerRailDistance - wave.prewarmDistance))) {
            PrewarmWave(index);
        }
        const bool scheduledBridgeLaunch = allowBridgeEscortActivation &&
            wave.waveGuid == RailMothership::kBridgeEscortWave && playerDistance_ >= wave.triggerRailDistance;
        if ((allowActivation || scheduledBridgeLaunch) && (forced || playerDistance_ >= wave.triggerRailDistance) &&
            phase != CourseGameplayWavePhase::kActive) {
            if (scheduledBridgeLaunch || CanActivateWave(index)) {
                ActivateWave(index);
                forcedWaveIndices_.erase(index);
            } else {
                phase = CourseGameplayWavePhase::kBlocked;
            }
        }
    }
}

bool CourseGameplayWaveRuntimeBridge::CanActivateWave(std::size_t index) const {
    const CourseRuntimeWaveNode& wave = program_->waves[index];
    if (settings_.earlyClearAdvanceEnabled && wave.executionPolicy == CourseWaveExecutionPolicy::kExclusive) {
        bool previousBattle = false;
        for (std::size_t previous = 0; previous < index; ++previous) {
            if (wavePhases_[previous] == CourseGameplayWavePhase::kDisabled) continue;
            if (wavePhases_[previous] != CourseGameplayWavePhase::kCompleted) return false;
            previousBattle = true;
        }
        if (previousBattle && clearRecoverySeconds_ < settings_.earlyClearRecoverySeconds) return false;
    }
    if (wave.executionPolicy == CourseWaveExecutionPolicy::kParallel) return true;
    if (wave.executionPolicy == CourseWaveExecutionPolicy::kSequential) {
        for (std::size_t previous = index; previous > 0; --previous) {
            if (wavePhases_[previous - 1] == CourseGameplayWavePhase::kDisabled) continue;
            return wavePhases_[previous - 1] == CourseGameplayWavePhase::kCompleted;
        }
        return true;
    }
    return std::none_of(
        wavePhases_.begin(), wavePhases_.end(),
        [](CourseGameplayWavePhase phase) {
            return phase == CourseGameplayWavePhase::kActive;
        });
}

void CourseGameplayWaveRuntimeBridge::PrewarmWave(std::size_t index) {
    if (wavePhases_[index] != CourseGameplayWavePhase::kPending) return;
    wavePhases_[index] = CourseGameplayWavePhase::kPrewarming;
    for (const uint32_t actorIndex : program_->waves[index].actorIndices) {
        if (actorPhases_[actorIndex] == CourseGameplayActorPhase::kDormant) {
            actorPhases_[actorIndex] = CourseGameplayActorPhase::kPrewarmed;
        }
    }
    PushEvent(CourseGameplayWaveEventType::kWavePrewarmed,
        program_->waves[index].waveGuid,
        program_->waves[index].displayName + " entered gameplay prewarm range.");
}

void CourseGameplayWaveRuntimeBridge::ActivateWave(std::size_t index) {
    if (wavePhases_[index] == CourseGameplayWavePhase::kActive ||
        wavePhases_[index] == CourseGameplayWavePhase::kCompleted ||
        wavePhases_[index] == CourseGameplayWavePhase::kDisabled) {
        return;
    }
    wavePhases_[index] = CourseGameplayWavePhase::kActive;
    waveActiveSeconds_[index] = 0.0f;
    if (settings_.earlyClearAdvanceEnabled) {
        waveDistanceOffsets_[index] = playerDistance_ - program_->waves[index].triggerRailDistance;
        clearRecoverySeconds_ = 0.0f;
    }
    for (const uint32_t actorIndex : program_->waves[index].actorIndices) {
        if (actorPhases_[actorIndex] != CourseGameplayActorPhase::kDefeated &&
            actorPhases_[actorIndex] != CourseGameplayActorPhase::kRetired) {
            if (ActorArrivalReady(program_->waves[index], program_->actors[actorIndex], playerDistance_)) {
                SpawnActor(actorIndex);
            } else {
                actorPhases_[actorIndex] = CourseGameplayActorPhase::kPrewarmed;
            }
        }
    }
    PushEvent(CourseGameplayWaveEventType::kWaveActivated,
        program_->waves[index].waveGuid,
        program_->waves[index].displayName + " activated in gameplay.");
}

void CourseGameplayWaveRuntimeBridge::CompleteWave(std::size_t index) {
    if (wavePhases_[index] != CourseGameplayWavePhase::kActive) return;
    wavePhases_[index] = CourseGameplayWavePhase::kCompleted;
    ++stats_.completedThisFrame;
    if (settings_.retireActorsWhenWaveCompletes) RemoveActorsForWave(index);
    const int32_t next = program_->waves[index].nextWaveIndex;
    if (next >= 0) forcedWaveIndices_.insert(static_cast<std::size_t>(next));
    PushEvent(CourseGameplayWaveEventType::kWaveCompleted,
        program_->waves[index].waveGuid,
        program_->waves[index].displayName + " completed in gameplay.");
}

void CourseGameplayWaveRuntimeBridge::SpawnActor(uint32_t actorIndex) {
    if (actorIndex >= program_->actors.size()) return;
    const CourseRuntimeActorRecord& record = program_->actors[actorIndex];
    if (!RuntimeContains(record.placementGuid)) {
        CourseEnemyActorDesc desc = record.actor;
        desc.spawnDistance = (std::clamp)(desc.spawnDistance + waveDistanceOffsets_[record.waveIndex],
            0.0f, program_->railLength);
        if (desc.waveId == RailMothership::kBridgeEscortWave &&
            RailMothership::BridgeEscortLeadSlot(record.placementGuid) < 0) {
            // Preserve each reinforcement's spacing in front of its own entrance marker.
            const auto& wave = program_->waves[record.waveIndex];
            const float marker = RailMothership::BridgeEscortArrivalDistance(record.placementGuid);
            desc.spawnDistance = (std::min)(program_->railLength,
                (std::max)(playerDistance_, marker) + (record.actor.spawnDistance - wave.triggerRailDistance));
        }
        desc.previewOnly = false;
        desc.suppressFire = false;
        runtime_->SpawnEnemyActor(std::move(desc));
        ++stats_.spawnedThisFrame;
        PushEvent(CourseGameplayWaveEventType::kActorSpawned,
            record.placementGuid, record.actor.actorAssetId + " spawned from cooked Wave.");
    }
    actorPhases_[actorIndex] = CourseGameplayActorPhase::kActive;
}

void CourseGameplayWaveRuntimeBridge::RemoveActorsForWave(std::size_t waveIndex) {
    std::vector<uint32_t> retiredActorIds;
    for (const CourseEnemyActor& actor : runtime_->Enemies()) {
        const CourseRuntimeActorRecord* record = program_->FindActor(actor.desc.sourcePlacementGuid);
        if (record != nullptr && record->waveIndex == waveIndex) retiredActorIds.push_back(actor.actorId);
    }
    runtime_->RetireEnemies(retiredActorIds);
    for (const uint32_t actorIndex : program_->waves[waveIndex].actorIndices) {
        const auto& record = program_->actors[actorIndex];
        const auto retained = std::find_if(runtime_->Enemies().begin(), runtime_->Enemies().end(), [&](const auto& actor) {
            return actor.desc.sourcePlacementGuid == record.placementGuid &&
                actor.HoldsCombatPositionUntilResolved() && actor.desc.hitPoints > 0.0f;
        });
        if (retained != runtime_->Enemies().end()) continue;
        if (actorPhases_[actorIndex] != CourseGameplayActorPhase::kDefeated) {
            actorPhases_[actorIndex] = CourseGameplayActorPhase::kRetired;
        }
    }
}

void CourseGameplayWaveRuntimeBridge::RemoveOwnedActors() {
    if (program_ == nullptr || runtime_ == nullptr) return;
    std::vector<uint32_t> retiredActorIds;
    for (const CourseEnemyActor& actor : runtime_->Enemies()) {
        if (program_->FindActor(actor.desc.sourcePlacementGuid) != nullptr) retiredActorIds.push_back(actor.actorId);
    }
    runtime_->RetireEnemies(retiredActorIds, false);
}

bool CourseGameplayWaveRuntimeBridge::RuntimeContains(
    std::string_view placementGuid) const {
    return std::any_of(runtime_->Enemies().begin(), runtime_->Enemies().end(),
        [&](const CourseEnemyActor& actor) {
            return actor.desc.sourcePlacementGuid == placementGuid;
        });
}

void CourseGameplayWaveRuntimeBridge::RefreshStats() {
    const uint32_t spawned = stats_.spawnedThisFrame;
    const uint32_t completed = stats_.completedThisFrame;
    stats_ = {};
    stats_.bound = IsBound();
    stats_.programFingerprint = program_ != nullptr ? program_->sourceFingerprint : 0;
    stats_.playerDistance = playerDistance_;
    stats_.spawnedThisFrame = spawned;
    stats_.completedThisFrame = completed;
    for (const CourseGameplayWavePhase phase : wavePhases_) {
        switch (phase) {
        case CourseGameplayWavePhase::kPending: ++stats_.pendingWaves; break;
        case CourseGameplayWavePhase::kPrewarming:
        case CourseGameplayWavePhase::kBlocked: ++stats_.prewarmingWaves; break;
        case CourseGameplayWavePhase::kActive: ++stats_.activeWaves; break;
        case CourseGameplayWavePhase::kCompleted: ++stats_.completedWaves; break;
        case CourseGameplayWavePhase::kDisabled: break;
        }
    }
    for (const CourseGameplayActorPhase phase : actorPhases_) {
        if (phase == CourseGameplayActorPhase::kActive) ++stats_.activeActors;
        if (phase == CourseGameplayActorPhase::kDefeated) ++stats_.defeatedActors;
    }
    stats_.message = "Gameplay Wave runtime synchronized from cooked ProgramAsset.";
}

void CourseGameplayWaveRuntimeBridge::PushEvent(
    CourseGameplayWaveEventType type,
    std::string subjectGuid,
    std::string message) {
    events_.push_back({type, std::move(subjectGuid), std::move(message)});
}

const char* ToString(CourseGameplayWavePhase phase) {
    switch (phase) {
    case CourseGameplayWavePhase::kDisabled: return "Disabled";
    case CourseGameplayWavePhase::kPending: return "Pending";
    case CourseGameplayWavePhase::kPrewarming: return "Prewarming";
    case CourseGameplayWavePhase::kBlocked: return "Blocked";
    case CourseGameplayWavePhase::kActive: return "Active";
    case CourseGameplayWavePhase::kCompleted: return "Completed";
    }
    return "Unknown";
}

const char* ToString(CourseGameplayActorPhase phase) {
    switch (phase) {
    case CourseGameplayActorPhase::kDormant: return "Dormant";
    case CourseGameplayActorPhase::kPrewarmed: return "Prewarmed";
    case CourseGameplayActorPhase::kActive: return "Active";
    case CourseGameplayActorPhase::kDefeated: return "Defeated";
    case CourseGameplayActorPhase::kRetired: return "Retired";
    }
    return "Unknown";
}

const char* ToString(CourseGameplayWaveEventType type) {
    switch (type) {
    case CourseGameplayWaveEventType::kWavePrewarmed: return "WavePrewarmed";
    case CourseGameplayWaveEventType::kWaveActivated: return "WaveActivated";
    case CourseGameplayWaveEventType::kWaveCompleted: return "WaveCompleted";
    case CourseGameplayWaveEventType::kActorSpawned: return "ActorSpawned";
    case CourseGameplayWaveEventType::kActorDefeated: return "ActorDefeated";
    }
    return "Unknown";
}
