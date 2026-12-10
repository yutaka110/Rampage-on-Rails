#include "GameSessionRetryCoordinator.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace {

void SetError(std::string* errorMessage, const std::string& message) {
    if (errorMessage != nullptr) *errorMessage = message;
}

} // namespace

bool GameSessionRetryCoordinator::Bind(
    GameSessionRetryCoordinatorBinding binding,
    std::string* errorMessage) {
    if (binding.session == nullptr || binding.courseRuntime == nullptr ||
        binding.waveRuntime == nullptr || binding.spawnRuntime == nullptr ||
        binding.collisionSystem == nullptr || binding.sectionCheckpoints == nullptr ||
        binding.course == nullptr || binding.playerMovement == nullptr ||
        binding.playerDodge == nullptr || binding.railVehicle == nullptr ||
        binding.railPath == nullptr || binding.grazeScore == nullptr ||
        binding.mountedEvasion == nullptr ||
        !binding.session->IsInitialized()) {
        SetError(errorMessage, "Retry coordinator requires every runtime boundary and an initialized session.");
        return false;
    }
    binding_ = binding;
    checkpoint_ = {};
    lastResult_ = {};
    checkpointRevision_ = 0;
    if (errorMessage != nullptr) errorMessage->clear();
    return true;
}

void GameSessionRetryCoordinator::Unbind() {
    binding_ = {};
    checkpoint_ = {};
    lastResult_ = {};
    checkpointRevision_ = 0;
}

bool GameSessionRetryCoordinator::CaptureCheckpoint(
    float courseDistance,
    std::string checkpointId,
    std::string* errorMessage) {
    if (!IsBound()) {
        SetError(errorMessage, "Retry coordinator is not bound.");
        return false;
    }
    if (!binding_.session->RegisterCheckpoint(courseDistance, checkpointId)) {
        SetError(errorMessage, "Session rejected a stale or duplicate checkpoint.");
        return false;
    }

    GameSessionRetryCheckpoint captured{};
    captured.valid = true;
    captured.runIndex = binding_.session->State().runIndex;
    captured.courseDistance = binding_.session->State().checkpointDistance;
    captured.checkpointId = binding_.session->State().checkpointId;
    captured.spawn = binding_.spawnRuntime->CaptureCheckpoint();
    captured.hasWaveCheckpoint = binding_.waveRuntime->IsBound();
    if (captured.hasWaveCheckpoint) {
        captured.wave = binding_.waveRuntime->CaptureCheckpoint();
        captured.wave.playerDistance = captured.courseDistance;
    }
    captured.revision = ++checkpointRevision_;
    captured.playerMovement = binding_.playerMovement->State();
    captured.playerDodge = binding_.playerDodge->State();
    captured.hasPlayerRuntime = true;
    captured.railVehicle = binding_.railVehicle->State();
    captured.hasRailVehicleRuntime = true;
    captured.grazeScore = binding_.grazeScore->State();
    captured.nearMiss = binding_.collisionSystem->PlayerNearMiss().State();
    captured.hasGrazeScoreRuntime = true;
    captured.mountedEvasion = binding_.mountedEvasion->State();
    captured.hasMountedEvasionRuntime = true;
    if (binding_.vehicleDamageCoordinator != nullptr) {
        captured.vehicleDamage = binding_.vehicleDamageCoordinator->State();
        captured.hasVehicleDamageRuntime = true;
    }
    if (binding_.encounterPacing != nullptr) {
        captured.encounterPacing =
            binding_.encounterPacing->CaptureCheckpoint();
        captured.hasEncounterPacingRuntime = true;
    }
    if (binding_.encounterScore != nullptr) {
        captured.encounterScore = binding_.encounterScore->State();
        captured.hasEncounterScoreRuntime = true;
    }
    checkpoint_ = std::move(captured);
    if (errorMessage != nullptr) errorMessage->clear();
    return true;
}

GameSessionRetryResult GameSessionRetryCoordinator::Retry(
    std::string* errorMessage) {
    lastResult_ = {};
    if (!IsBound()) {
        lastResult_.status = GameSessionRetryStatus::kNotBound;
        lastResult_.message = "Retry coordinator is not bound.";
        SetError(errorMessage, lastResult_.message);
        return lastResult_;
    }
    if (!checkpoint_.valid) {
        lastResult_.status = GameSessionRetryStatus::kNoCheckpoint;
        lastResult_.message = "No retry checkpoint has been captured.";
        SetError(errorMessage, lastResult_.message);
        return lastResult_;
    }
    if (checkpoint_.runIndex != binding_.session->State().runIndex) {
        lastResult_.status = GameSessionRetryStatus::kStaleRun;
        lastResult_.message = "Retry checkpoint belongs to a stale run.";
        SetError(errorMessage, lastResult_.message);
        return lastResult_;
    }
    std::string validationError;
    if (!ValidateWaveCheckpoint(&validationError)) {
        lastResult_.status = GameSessionRetryStatus::kWaveMismatch;
        lastResult_.message = validationError;
        SetError(errorMessage, lastResult_.message);
        return lastResult_;
    }
    if (!CourseSpawnRuntime::ValidateCheckpoint(checkpoint_.spawn, false, &validationError)) {
        lastResult_.status = GameSessionRetryStatus::kSpawnRuntimeMismatch;
        lastResult_.message = validationError;
        SetError(errorMessage, lastResult_.message);
        return lastResult_;
    }
    if (!binding_.session->Retry(&validationError)) {
        lastResult_.status = GameSessionRetryStatus::kSessionRejected;
        lastResult_.message = validationError;
        SetError(errorMessage, lastResult_.message);
        return lastResult_;
    }

    if (checkpoint_.hasPlayerRuntime &&
        (!binding_.playerMovement->RestoreState(
             checkpoint_.playerMovement,
             &validationError) ||
         !binding_.playerDodge->RestoreState(
             checkpoint_.playerDodge,
             &validationError))) {
        lastResult_.status = GameSessionRetryStatus::kPlayerRuntimeMismatch;
        lastResult_.message = validationError;
        SetError(errorMessage, lastResult_.message);
        return lastResult_;
    }

    binding_.courseRuntime->Reset(checkpoint_.courseDistance);
    if (checkpoint_.hasRailVehicleRuntime &&
        !binding_.railVehicle->RestoreState(
            checkpoint_.railVehicle,
            binding_.railPath,
            &validationError)) {
        lastResult_.status = GameSessionRetryStatus::kVehicleRuntimeMismatch;
        lastResult_.message = validationError;
        SetError(errorMessage, lastResult_.message);
        return lastResult_;
    }
    if (checkpoint_.hasGrazeScoreRuntime &&
        !binding_.grazeScore->RestoreState(
            checkpoint_.grazeScore,
            &validationError)) {
        lastResult_.status = GameSessionRetryStatus::kGrazeRuntimeMismatch;
        lastResult_.message = validationError;
        SetError(errorMessage, lastResult_.message);
        return lastResult_;
    }
    if (checkpoint_.hasMountedEvasionRuntime &&
        !binding_.mountedEvasion->RestoreState(
            checkpoint_.mountedEvasion,
            &validationError)) {
        lastResult_.status =
            GameSessionRetryStatus::kMountedEvasionRuntimeMismatch;
        lastResult_.message = validationError;
        SetError(errorMessage, lastResult_.message);
        return lastResult_;
    }
    if (checkpoint_.hasVehicleDamageRuntime &&
        (binding_.vehicleDamageCoordinator == nullptr ||
         !binding_.vehicleDamageCoordinator->RestoreState(
             checkpoint_.vehicleDamage,
             &validationError))) {
        lastResult_.status =
            GameSessionRetryStatus::kVehicleDamageRuntimeMismatch;
        lastResult_.message = validationError.empty()
            ? "Vehicle damage coordinator is unavailable."
            : validationError;
        SetError(errorMessage, lastResult_.message);
        return lastResult_;
    }
    if (!binding_.spawnRuntime->RestoreCheckpoint(checkpoint_.spawn, false, &validationError)) {
        lastResult_.status = GameSessionRetryStatus::kSpawnRuntimeMismatch;
        lastResult_.message = validationError;
        SetError(errorMessage, lastResult_.message);
        return lastResult_;
    }
    if (checkpoint_.hasEncounterPacingRuntime &&
        (binding_.encounterPacing == nullptr ||
         !binding_.encounterPacing->RestoreCheckpoint(
             checkpoint_.encounterPacing,
             *binding_.course,
             &validationError))) {
        lastResult_.status =
            GameSessionRetryStatus::kEncounterPacingRuntimeMismatch;
        lastResult_.message = validationError.empty()
            ? "Encounter pacing director is unavailable."
            : validationError;
        SetError(errorMessage, lastResult_.message);
        return lastResult_;
    }
    if (checkpoint_.hasEncounterScoreRuntime &&
        (binding_.encounterScore == nullptr ||
         !binding_.encounterScore->RestoreState(
             checkpoint_.encounterScore,
             &validationError))) {
        lastResult_.status =
            GameSessionRetryStatus::kEncounterScoreRuntimeMismatch;
        lastResult_.message = validationError.empty()
            ? "Encounter performance score system is unavailable."
            : validationError;
        SetError(errorMessage, lastResult_.message);
        return lastResult_;
    }
    if (checkpoint_.hasWaveCheckpoint &&
        !binding_.waveRuntime->RestoreCheckpoint(checkpoint_.wave, &validationError)) {
        // All compatibility checks were completed before Session::Retry. This
        // path indicates internal corruption and therefore fails closed.
        lastResult_.status = GameSessionRetryStatus::kWaveMismatch;
        lastResult_.message = validationError;
        SetError(errorMessage, lastResult_.message);
        return lastResult_;
    }
    binding_.collisionSystem->Reset();
    if (checkpoint_.hasGrazeScoreRuntime &&
        !binding_.collisionSystem->RestorePlayerNearMiss(
            checkpoint_.nearMiss,
            &validationError)) {
        lastResult_.status = GameSessionRetryStatus::kGrazeRuntimeMismatch;
        lastResult_.message = validationError;
        SetError(errorMessage, lastResult_.message);
        return lastResult_;
    }
    binding_.collisionSystem->SynchronizePlayerHitPoints(
        binding_.session->State().playerHealth,
        binding_.session->State().maximumPlayerHealth);
    binding_.sectionCheckpoints->Reset(binding_.course, checkpoint_.courseDistance);

    lastResult_.status = GameSessionRetryStatus::kSucceeded;
    lastResult_.succeeded = true;
    lastResult_.restoredDistance = checkpoint_.courseDistance;
    lastResult_.restoredEnemies = static_cast<uint32_t>(
        binding_.spawnRuntime->ActiveEnemyCount());
    lastResult_.restoredObstacles = static_cast<uint32_t>(
        binding_.spawnRuntime->ActiveObstacleCount());
    lastResult_.restoredWaves = checkpoint_.hasWaveCheckpoint
        ? binding_.waveRuntime->Stats().activeWaves
        : 0;
    lastResult_.message =
        "Session, Course, Spawn, Wave and player runtimes restored from checkpoint.";
    if (errorMessage != nullptr) errorMessage->clear();
    return lastResult_;
}

bool GameSessionRetryCoordinator::IsBound() const noexcept {
    return binding_.session != nullptr && binding_.courseRuntime != nullptr &&
        binding_.waveRuntime != nullptr && binding_.spawnRuntime != nullptr &&
        binding_.collisionSystem != nullptr && binding_.sectionCheckpoints != nullptr &&
        binding_.course != nullptr && binding_.playerMovement != nullptr &&
        binding_.playerDodge != nullptr && binding_.railVehicle != nullptr &&
        binding_.railPath != nullptr && binding_.grazeScore != nullptr &&
        binding_.mountedEvasion != nullptr;
}

bool GameSessionRetryCoordinator::CanRetry() const noexcept {
    return IsBound() && checkpoint_.valid &&
        checkpoint_.runIndex == binding_.session->State().runIndex &&
        binding_.session->State().canRetry;
}

bool GameSessionRetryCoordinator::ValidateWaveCheckpoint(
    std::string* errorMessage) const {
    if (checkpoint_.hasWaveCheckpoint != binding_.waveRuntime->IsBound()) {
        SetError(errorMessage, "Wave runtime binding changed after checkpoint capture.");
        return false;
    }
    if (!checkpoint_.hasWaveCheckpoint) return true;
    const CourseRuntimeProgramAsset* program = binding_.waveRuntime->Program();
    if (program == nullptr ||
        checkpoint_.wave.programFingerprint != program->sourceFingerprint ||
        checkpoint_.wave.wavePhases.size() != program->waves.size() ||
        checkpoint_.wave.waveActiveSeconds.size() != program->waves.size() ||
        (!checkpoint_.wave.waveDistanceOffsets.empty() &&
         checkpoint_.wave.waveDistanceOffsets.size() != program->waves.size()) ||
        !std::isfinite(checkpoint_.wave.clearRecoverySeconds) || checkpoint_.wave.clearRecoverySeconds < 0.0f ||
        std::any_of(checkpoint_.wave.waveDistanceOffsets.begin(), checkpoint_.wave.waveDistanceOffsets.end(),
            [program](float offset) { return !std::isfinite(offset) || std::abs(offset) > program->railLength; })) {
        SetError(errorMessage, "Wave checkpoint does not match the current cooked ProgramAsset.");
        return false;
    }
    return true;
}

const char* ToString(GameSessionRetryStatus status) {
    switch (status) {
    case GameSessionRetryStatus::kNone: return "None";
    case GameSessionRetryStatus::kSucceeded: return "Succeeded";
    case GameSessionRetryStatus::kNotBound: return "NotBound";
    case GameSessionRetryStatus::kNoCheckpoint: return "NoCheckpoint";
    case GameSessionRetryStatus::kSessionRejected: return "SessionRejected";
    case GameSessionRetryStatus::kStaleRun: return "StaleRun";
    case GameSessionRetryStatus::kWaveMismatch: return "WaveMismatch";
    case GameSessionRetryStatus::kSpawnRuntimeMismatch: return "SpawnRuntimeMismatch";
    case GameSessionRetryStatus::kPlayerRuntimeMismatch: return "PlayerRuntimeMismatch";
    case GameSessionRetryStatus::kVehicleRuntimeMismatch: return "VehicleRuntimeMismatch";
    case GameSessionRetryStatus::kGrazeRuntimeMismatch: return "GrazeRuntimeMismatch";
    case GameSessionRetryStatus::kMountedEvasionRuntimeMismatch:
        return "MountedEvasionRuntimeMismatch";
    case GameSessionRetryStatus::kVehicleDamageRuntimeMismatch:
        return "VehicleDamageRuntimeMismatch";
    case GameSessionRetryStatus::kEncounterPacingRuntimeMismatch:
        return "EncounterPacingRuntimeMismatch";
    case GameSessionRetryStatus::kEncounterScoreRuntimeMismatch:
        return "EncounterScoreRuntimeMismatch";
    }
    return "Unknown";
}
