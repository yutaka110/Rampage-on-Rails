#include "GameSessionSystem.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace {

bool FiniteNonNegative(float value) {
    return std::isfinite(value) && value >= 0.0f;
}

float ClampDistance(float distance, float courseLength) {
    if (!std::isfinite(distance)) return 0.0f;
    if (courseLength <= 0.0f) return (std::max)(0.0f, distance);
    return (std::clamp)(distance, 0.0f, courseLength);
}

void SetError(std::string* errorMessage, std::string message) {
    if (errorMessage != nullptr) *errorMessage = std::move(message);
}

} // namespace

GameSessionDefinition GameSessionDefinition::RailShooterDefaults() {
    return {};
}

bool GameSessionDefinition::Validate(std::string* errorMessage) const {
    if (sessionId.empty()) {
        SetError(errorMessage, "GameSessionDefinition.sessionId must not be empty.");
        return false;
    }
    if (!std::isfinite(maximumPlayerHealth) || maximumPlayerHealth <= 0.0f) {
        SetError(errorMessage, "maximumPlayerHealth must be finite and greater than zero.");
        return false;
    }
    if (!FiniteNonNegative(startingPlayerHealth) ||
        startingPlayerHealth > maximumPlayerHealth) {
        SetError(errorMessage, "startingPlayerHealth must be within [0, maximumPlayerHealth].");
        return false;
    }
    if (!std::isfinite(retryHealthRatio) || retryHealthRatio <= 0.0f ||
        retryHealthRatio > 1.0f) {
        SetError(errorMessage, "retryHealthRatio must be within (0, 1].");
        return false;
    }
    if (!FiniteNonNegative(introDurationSeconds) ||
        !FiniteNonNegative(resultDelaySeconds) ||
        !FiniteNonNegative(timeLimitSeconds) ||
        !FiniteNonNegative(courseEndTolerance)) {
        SetError(errorMessage, "session durations and courseEndTolerance must be finite and non-negative.");
        return false;
    }
    if (startingRetries > 99) {
        SetError(errorMessage, "startingRetries exceeds the supported commercial-session limit of 99.");
        return false;
    }
    if (eventHistoryCapacity < 16 || eventHistoryCapacity > 4096) {
        SetError(errorMessage, "eventHistoryCapacity must be within [16, 4096].");
        return false;
    }
    if (errorMessage != nullptr) errorMessage->clear();
    return true;
}

bool GameSessionSystem::Initialize(
    const GameSessionDefinition& definition,
    float courseLength,
    std::string* errorMessage) {
    BeginOperation();
    if (!definition.Validate(errorMessage)) return false;
    if (!FiniteNonNegative(courseLength)) {
        SetError(errorMessage, "courseLength must be finite and non-negative.");
        return false;
    }

    definition_ = definition;
    state_ = {};
    state_.phase = GameSessionPhase::kReady;
    state_.phaseBeforePause = GameSessionPhase::kPlaying;
    state_.maximumPlayerHealth = definition_.maximumPlayerHealth;
    state_.playerHealth = definition_.startingPlayerHealth;
    state_.courseLength = courseLength;
    state_.retriesRemaining = definition_.startingRetries;
    state_.revision = 1;
    state_.runIndex = 1;
    state_.statusMessage = "Session ready.";
    eventHistory_.clear();
    nextEventSequence_ = 1;
    RefreshDerivedState();
    PushEvent(
        GameSessionEventType::kInitialized,
        GameSessionPhase::kUninitialized,
        GameSessionPhase::kReady,
        GameSessionEndReason::kNone,
        courseLength,
        definition_.sessionId,
        "Game session initialized.");
    if (errorMessage != nullptr) errorMessage->clear();
    return true;
}

bool GameSessionSystem::Start(float startDistance, std::string* errorMessage) {
    BeginOperation();
    if (!IsInitialized()) {
        SetError(errorMessage, "Cannot start an uninitialized game session.");
        return false;
    }
    if (state_.phase != GameSessionPhase::kReady) {
        SetError(errorMessage, "Start is valid only while the session is Ready.");
        return false;
    }

    ResetRunState(startDistance, true);
    const GameSessionPhase next = definition_.introDurationSeconds > 0.0f
        ? GameSessionPhase::kIntro
        : GameSessionPhase::kPlaying;
    Transition(
        next,
        GameSessionEndReason::kNone,
        GameSessionEventType::kStarted,
        next == GameSessionPhase::kIntro ? "Session intro started." : "Gameplay started.");
    if (errorMessage != nullptr) errorMessage->clear();
    return true;
}

bool GameSessionSystem::RestartRun(float startDistance, std::string* errorMessage) {
    BeginOperation();
    if (!IsInitialized()) {
        SetError(errorMessage, "Cannot restart an uninitialized game session.");
        return false;
    }

    ++state_.runIndex;
    ResetRunState(startDistance, true);
    const GameSessionPhase next = definition_.introDurationSeconds > 0.0f
        ? GameSessionPhase::kIntro
        : GameSessionPhase::kPlaying;
    Transition(
        next,
        GameSessionEndReason::kNone,
        GameSessionEventType::kRunRestarted,
        "Game session run restarted.");
    if (errorMessage != nullptr) errorMessage->clear();
    return true;
}

bool GameSessionSystem::Retry(std::string* errorMessage) {
    BeginOperation();
    const bool defeatResult =
        state_.outcome == GameSessionOutcome::kDefeat &&
        (state_.phase == GameSessionPhase::kDefeat || state_.phase == GameSessionPhase::kResult);
    if (!defeatResult) {
        SetError(errorMessage, "Retry is valid only after defeat.");
        return false;
    }
    if (!definition_.allowCheckpointRetry || (!definition_.unlimitedCheckpointRetries && state_.retriesRemaining == 0)) {
        SetError(errorMessage, "No retry is available for this session.");
        return false;
    }

    const GameSessionPhase before = state_.phase;
    if(!definition_.unlimitedCheckpointRetries) --state_.retriesRemaining;
    ++state_.attemptIndex;
    state_.phase = definition_.introDurationSeconds > 0.0f
        ? GameSessionPhase::kIntro
        : GameSessionPhase::kPlaying;
    state_.phaseBeforePause = GameSessionPhase::kPlaying;
    state_.outcome = GameSessionOutcome::kNone;
    state_.endReason = GameSessionEndReason::kNone;
    state_.playerHealth = definition_.maximumPlayerHealth * definition_.retryHealthRatio;
    state_.courseDistance = state_.checkpointDistance;
    if (definition_.restoreCheckpointScoreOnRetry) state_.score = state_.checkpointScore;
    state_.combo = 0;
    state_.attemptElapsedSeconds = 0.0f;
    state_.phaseElapsedSeconds = 0.0f;
    state_.objectiveFailed = false;
    state_.statusMessage = "Retry started from checkpoint.";
    ++state_.revision;
    RefreshDerivedState();
    PushEvent(
        GameSessionEventType::kRetryStarted,
        before,
        state_.phase,
        GameSessionEndReason::kNone,
        state_.checkpointDistance,
        state_.checkpointId,
        state_.statusMessage);
    if (errorMessage != nullptr) errorMessage->clear();
    return true;
}

bool GameSessionSystem::Pause() {
    BeginOperation();
    if (!definition_.allowPause ||
        (state_.phase != GameSessionPhase::kPlaying && state_.phase != GameSessionPhase::kIntro)) {
        return false;
    }
    state_.phaseBeforePause = state_.phase;
    state_.pausedPhaseElapsedSeconds = state_.phaseElapsedSeconds;
    Transition(
        GameSessionPhase::kPaused,
        GameSessionEndReason::kNone,
        GameSessionEventType::kPaused,
        "Session paused.");
    return true;
}

bool GameSessionSystem::Resume() {
    BeginOperation();
    if (state_.phase != GameSessionPhase::kPaused) return false;
    const GameSessionPhase resumed = state_.phaseBeforePause == GameSessionPhase::kIntro
        ? GameSessionPhase::kIntro
        : GameSessionPhase::kPlaying;
    Transition(
        resumed,
        GameSessionEndReason::kNone,
        GameSessionEventType::kResumed,
        "Session resumed.");
    state_.phaseElapsedSeconds = state_.pausedPhaseElapsedSeconds;
    state_.pausedPhaseElapsedSeconds = 0.0f;
    return true;
}

class GameSessionSystem::PhaseState {
public:
    virtual ~PhaseState() = default;
    // Transitions publish their own revision and derived state.
    virtual bool Update(GameSessionSystem& session, const GameSessionFrameInput& input, float dt) const = 0;
};

const GameSessionSystem::PhaseState& GameSessionSystem::StateFor(GameSessionPhase phase) noexcept {
    class IdleState final : public PhaseState {
        bool Update(GameSessionSystem&, const GameSessionFrameInput&, float) const override { return false; }
    };
    class IntroState final : public PhaseState {
        bool Update(GameSessionSystem& session, const GameSessionFrameInput& input, float dt) const override {
            session.AdvanceSessionClocks(dt);
            session.UpdateCourseProgress(input);
            if (session.state_.phaseElapsedSeconds >= session.definition_.introDurationSeconds) {
                session.Transition(GameSessionPhase::kPlaying, GameSessionEndReason::kNone,
                    GameSessionEventType::kIntroCompleted, "Session intro completed.");
                return true;
            }
            return false;
        }
    };
    class PlayingState final : public PhaseState {
        bool Update(GameSessionSystem& session, const GameSessionFrameInput& input, float dt) const override {
            session.AdvanceSessionClocks(dt);
            session.UpdateCourseProgress(input);
            session.state_.gameplayElapsedSeconds += dt;
            session.state_.attemptElapsedSeconds += dt;
            const auto defeat = session.DefeatReason(input);
            const bool victory = session.VictoryConditionsSatisfied();
            if (defeat != GameSessionEndReason::kNone && (session.definition_.defeatTakesPriority || !victory)) {
                session.ConfirmOutcome(GameSessionOutcome::kDefeat, defeat);
                return true;
            }
            if (victory) {
                session.ConfirmOutcome(GameSessionOutcome::kVictory, GameSessionEndReason::kCourseCompleted);
                return true;
            }
            return false;
        }
    };
    class AwaitingResultState final : public PhaseState {
        bool Update(GameSessionSystem& session, const GameSessionFrameInput&, float dt) const override {
            session.AdvanceSessionClocks(dt);
            if (session.state_.phaseElapsedSeconds >= session.definition_.resultDelaySeconds) {
                session.Transition(GameSessionPhase::kResult, session.state_.endReason,
                    GameSessionEventType::kResultEntered, session.state_.outcome == GameSessionOutcome::kVictory
                        ? "Victory result ready." : "Defeat result ready.");
                return true;
            }
            return false;
        }
    };
    static const IdleState sIdle;
    static const IntroState sIntro;
    static const PlayingState sPlaying;
    static const AwaitingResultState sAwaitingResult;
    switch (phase) {
    case GameSessionPhase::kIntro: return sIntro;
    case GameSessionPhase::kPlaying: return sPlaying;
    case GameSessionPhase::kVictory:
    case GameSessionPhase::kDefeat: return sAwaitingResult;
    case GameSessionPhase::kUninitialized:
    case GameSessionPhase::kReady:
    case GameSessionPhase::kPaused:
    case GameSessionPhase::kResult: return sIdle;
    }
    return sIdle;
}

void GameSessionSystem::AdvanceSessionClocks(float deltaTime) noexcept {
    state_.sessionElapsedSeconds += deltaTime;
    state_.phaseElapsedSeconds += deltaTime;
}

void GameSessionSystem::UpdateCourseProgress(const GameSessionFrameInput& input) {
    state_.courseDistance = ClampDistance(input.courseDistance, state_.courseLength);
    state_.completedMandatoryWaves = input.completedMandatoryWaves;
    state_.totalMandatoryWaves = input.totalMandatoryWaves;
    state_.completedMandatoryObjectives = input.completedMandatoryObjectives;
    state_.totalMandatoryObjectives = input.totalMandatoryObjectives;
    state_.combatClearConfirmed = input.combatClearConfirmed;
    state_.objectiveFailed = state_.objectiveFailed || input.objectiveFailed;
    state_.mandatoryWavesSatisfied = !definition_.requireAllMandatoryWaves ||
        state_.totalMandatoryWaves == 0 || state_.completedMandatoryWaves >= state_.totalMandatoryWaves;
    state_.mandatoryObjectivesSatisfied = !definition_.requireAllMandatoryObjectives ||
        state_.totalMandatoryObjectives == 0 || state_.completedMandatoryObjectives >= state_.totalMandatoryObjectives;
    state_.courseEndReached = state_.courseLength > 0.0f && state_.courseDistance >=
        (std::max)(0.0f, state_.courseLength - definition_.courseEndTolerance);
}

void GameSessionSystem::Update(const GameSessionFrameInput& input) {
    BeginOperation();
    if (!IsInitialized()) return;

    ++state_.frameIndex;
    const float dt = std::isfinite(input.deltaTime) ? (std::max)(0.0f, input.deltaTime) : 0.0f;
    const PhaseState& state = StateFor(state_.phase);
    if (!state.Update(*this, input, dt)) {
        ++state_.revision;
        RefreshDerivedState();
    }
}

float GameSessionSystem::ApplyPlayerDamage(float amount, std::string_view sourceId) {
    BeginOperation();
    if (state_.phase != GameSessionPhase::kPlaying ||
        !std::isfinite(amount) || amount <= 0.0f || state_.playerHealth <= 0.0f) {
        return 0.0f;
    }
    const float applied = (std::min)(state_.playerHealth, amount);
    state_.playerHealth -= applied;
    state_.statusMessage = "Player damaged.";
    ++state_.revision;
    RefreshDerivedState();
    PushEvent(
        GameSessionEventType::kPlayerDamaged,
        state_.phase,
        state_.phase,
        GameSessionEndReason::kNone,
        applied,
        std::string(sourceId),
        state_.statusMessage);
    return applied;
}

float GameSessionSystem::RestorePlayerHealth(float amount, std::string_view sourceId) {
    BeginOperation();
    if ((state_.phase != GameSessionPhase::kPlaying &&
         state_.phase != GameSessionPhase::kIntro) ||
        !std::isfinite(amount) || amount <= 0.0f) {
        return 0.0f;
    }
    const float restored =
        (std::min)(state_.maximumPlayerHealth - state_.playerHealth, amount);
    if (restored <= 0.0f) return 0.0f;
    state_.playerHealth += restored;
    state_.statusMessage = "Player health restored.";
    ++state_.revision;
    RefreshDerivedState();
    PushEvent(
        GameSessionEventType::kPlayerRecovered,
        state_.phase,
        state_.phase,
        GameSessionEndReason::kNone,
        restored,
        std::string(sourceId),
        state_.statusMessage);
    return restored;
}

void GameSessionSystem::AddScore(uint64_t amount, std::string_view sourceId) {
    BeginOperation();
    if (amount == 0 || state_.phase != GameSessionPhase::kPlaying) return;
    const uint64_t available = (std::numeric_limits<uint64_t>::max)() - state_.score;
    const uint64_t applied = (std::min)(amount, available);
    state_.score += applied;
    state_.statusMessage = "Score updated.";
    ++state_.revision;
    PushEvent(
        GameSessionEventType::kScoreChanged,
        state_.phase,
        state_.phase,
        GameSessionEndReason::kNone,
        static_cast<float>((std::min<uint64_t>)(applied, 16777216ULL)),
        std::string(sourceId),
        state_.statusMessage);
}

void GameSessionSystem::SetCombo(uint32_t combo, std::string_view sourceId) {
    BeginOperation();
    if (state_.phase != GameSessionPhase::kPlaying || state_.combo == combo) return;
    state_.combo = combo;
    state_.maximumCombo = (std::max)(state_.maximumCombo, combo);
    state_.statusMessage = "Combo updated.";
    ++state_.revision;
    PushEvent(
        GameSessionEventType::kComboChanged,
        state_.phase,
        state_.phase,
        GameSessionEndReason::kNone,
        static_cast<float>(combo),
        std::string(sourceId),
        state_.statusMessage);
}

bool GameSessionSystem::SetCourseLength(float courseLength) {
    if(!IsInitialized() || !std::isfinite(courseLength) || courseLength<=0 ||
        courseLength<state_.courseDistance || courseLength<state_.checkpointDistance)return false;
    state_.courseLength=courseLength;
    state_.courseEndReached=state_.courseDistance>=courseLength-definition_.courseEndTolerance;
    ++state_.revision;return true;
}

bool GameSessionSystem::RegisterCheckpoint(float courseDistance, std::string checkpointId) {
    BeginOperation();
    if (!IsInitialized() || !std::isfinite(courseDistance)) return false;
    const float clamped = ClampDistance(courseDistance, state_.courseLength);
    if (clamped + 0.0001f < state_.checkpointDistance) return false;
    if (std::abs(clamped - state_.checkpointDistance) <= 0.0001f &&
        checkpointId == state_.checkpointId) {
        return false;
    }
    state_.checkpointDistance = clamped;
    state_.checkpointScore = state_.score;
    state_.checkpointId = std::move(checkpointId);
    state_.statusMessage = "Checkpoint reached.";
    ++state_.revision;
    PushEvent(
        GameSessionEventType::kCheckpointReached,
        state_.phase,
        state_.phase,
        GameSessionEndReason::kNone,
        clamped,
        state_.checkpointId,
        state_.statusMessage);
    return true;
}

bool GameSessionSystem::MarkObjectiveFailed(std::string_view objectiveId) {
    BeginOperation();
    if (state_.phase != GameSessionPhase::kPlaying || state_.objectiveFailed) return false;
    state_.objectiveFailed = true;
    state_.statusMessage = objectiveId.empty()
        ? "Mandatory objective failed."
        : "Mandatory objective failed: " + std::string(objectiveId);
    ++state_.revision;
    RefreshDerivedState();
    return true;
}

bool GameSessionSystem::Abort(std::string_view reason) {
    BeginOperation();
    if (state_.phase != GameSessionPhase::kPlaying &&
        state_.phase != GameSessionPhase::kIntro &&
        state_.phase != GameSessionPhase::kPaused) {
        return false;
    }
    ConfirmOutcome(GameSessionOutcome::kDefeat, GameSessionEndReason::kAborted);
    if (!reason.empty()) state_.statusMessage += " " + std::string(reason);
    return true;
}

void GameSessionSystem::ResetRunState(float startDistance, bool preserveRunIndex) {
    const uint64_t revision = state_.revision;
    const uint64_t runIndex = preserveRunIndex ? state_.runIndex : 1;
    const float courseLength = state_.courseLength;
    state_ = {};
    state_.phase = GameSessionPhase::kReady;
    state_.phaseBeforePause = GameSessionPhase::kPlaying;
    state_.revision = revision;
    state_.runIndex = runIndex;
    state_.attemptIndex = 1;
    state_.retriesRemaining = definition_.startingRetries;
    state_.maximumPlayerHealth = definition_.maximumPlayerHealth;
    state_.playerHealth = definition_.startingPlayerHealth;
    state_.courseLength = courseLength;
    state_.courseDistance = ClampDistance(startDistance, courseLength);
    state_.checkpointDistance = state_.courseDistance;
    state_.checkpointScore = 0;
    state_.statusMessage = "Run state reset.";
    RefreshDerivedState();
}

void GameSessionSystem::BeginOperation() {
    eventsThisFrame_.clear();
}

void GameSessionSystem::RefreshDerivedState() {
    state_.gameplaySimulationEnabled = state_.phase == GameSessionPhase::kPlaying;
    state_.playerInputEnabled = state_.phase == GameSessionPhase::kPlaying;
    state_.canPause = definition_.allowPause &&
        (state_.phase == GameSessionPhase::kPlaying || state_.phase == GameSessionPhase::kIntro);
    state_.canRetry = definition_.allowCheckpointRetry &&
        (definition_.unlimitedCheckpointRetries || state_.retriesRemaining > 0) &&
        state_.outcome == GameSessionOutcome::kDefeat &&
        (state_.phase == GameSessionPhase::kDefeat || state_.phase == GameSessionPhase::kResult);
}

void GameSessionSystem::Transition(
    GameSessionPhase next,
    GameSessionEndReason reason,
    GameSessionEventType eventType,
    std::string message) {
    const GameSessionPhase before = state_.phase;
    state_.phase = next;
    state_.phaseElapsedSeconds = 0.0f;
    if (reason != GameSessionEndReason::kNone) state_.endReason = reason;
    state_.statusMessage = std::move(message);
    ++state_.revision;
    RefreshDerivedState();
    PushEvent(
        eventType,
        before,
        next,
        state_.endReason,
        0.0f,
        definition_.sessionId,
        state_.statusMessage);
}

void GameSessionSystem::ConfirmOutcome(
    GameSessionOutcome outcome,
    GameSessionEndReason reason) {
    state_.outcome = outcome;
    state_.endReason = reason;
    Transition(
        outcome == GameSessionOutcome::kVictory
            ? GameSessionPhase::kVictory
            : GameSessionPhase::kDefeat,
        reason,
        outcome == GameSessionOutcome::kVictory
            ? GameSessionEventType::kVictoryConfirmed
            : GameSessionEventType::kDefeatConfirmed,
        outcome == GameSessionOutcome::kVictory
            ? "Victory confirmed by authoritative session rules."
            : "Defeat confirmed by authoritative session rules.");
}

bool GameSessionSystem::VictoryConditionsSatisfied() const {
    return state_.courseEndReached &&
        state_.mandatoryWavesSatisfied &&
        state_.mandatoryObjectivesSatisfied &&
        state_.combatClearConfirmed &&
        !state_.objectiveFailed;
}

GameSessionEndReason GameSessionSystem::DefeatReason(
    const GameSessionFrameInput& input) const {
    if (input.abortRequested) return GameSessionEndReason::kAborted;
    if (state_.playerHealth <= 0.0f) return GameSessionEndReason::kPlayerDestroyed;
    if (state_.objectiveFailed) return GameSessionEndReason::kObjectiveFailed;
    if (definition_.timeLimitSeconds > 0.0f &&
        (definition_.timeLimitPerAttempt ? state_.attemptElapsedSeconds : state_.gameplayElapsedSeconds)
            >= definition_.timeLimitSeconds) {
        return GameSessionEndReason::kTimeExpired;
    }
    return GameSessionEndReason::kNone;
}

void GameSessionSystem::PushEvent(
    GameSessionEventType type,
    GameSessionPhase before,
    GameSessionPhase after,
    GameSessionEndReason reason,
    float value,
    std::string subjectId,
    std::string message) {
    GameSessionEvent event{};
    event.sequence = nextEventSequence_++;
    event.type = type;
    event.phaseBefore = before;
    event.phaseAfter = after;
    event.reason = reason;
    event.courseDistance = state_.courseDistance;
    event.value = value;
    event.subjectId = std::move(subjectId);
    event.message = std::move(message);
    eventsThisFrame_.push_back(event);
    eventHistory_.push_back(std::move(event));
    const size_t capacity = definition_.eventHistoryCapacity;
    if (eventHistory_.size() > capacity) {
        eventHistory_.erase(
            eventHistory_.begin(),
            eventHistory_.begin() + static_cast<std::ptrdiff_t>(eventHistory_.size() - capacity));
    }
}

const char* ToString(GameSessionPhase phase) {
    switch (phase) {
    case GameSessionPhase::kUninitialized: return "Uninitialized";
    case GameSessionPhase::kReady: return "Ready";
    case GameSessionPhase::kIntro: return "Intro";
    case GameSessionPhase::kPlaying: return "Playing";
    case GameSessionPhase::kPaused: return "Paused";
    case GameSessionPhase::kVictory: return "Victory";
    case GameSessionPhase::kDefeat: return "Defeat";
    case GameSessionPhase::kResult: return "Result";
    }
    return "Unknown";
}

const char* ToString(GameSessionOutcome outcome) {
    switch (outcome) {
    case GameSessionOutcome::kNone: return "None";
    case GameSessionOutcome::kVictory: return "Victory";
    case GameSessionOutcome::kDefeat: return "Defeat";
    }
    return "Unknown";
}

const char* ToString(GameSessionEndReason reason) {
    switch (reason) {
    case GameSessionEndReason::kNone: return "None";
    case GameSessionEndReason::kCourseCompleted: return "CourseCompleted";
    case GameSessionEndReason::kPlayerDestroyed: return "PlayerDestroyed";
    case GameSessionEndReason::kObjectiveFailed: return "ObjectiveFailed";
    case GameSessionEndReason::kTimeExpired: return "TimeExpired";
    case GameSessionEndReason::kAborted: return "Aborted";
    }
    return "Unknown";
}

const char* ToString(GameSessionEventType type) {
    switch (type) {
    case GameSessionEventType::kInitialized: return "Initialized";
    case GameSessionEventType::kStarted: return "Started";
    case GameSessionEventType::kIntroCompleted: return "IntroCompleted";
    case GameSessionEventType::kPaused: return "Paused";
    case GameSessionEventType::kResumed: return "Resumed";
    case GameSessionEventType::kCheckpointReached: return "CheckpointReached";
    case GameSessionEventType::kPlayerDamaged: return "PlayerDamaged";
    case GameSessionEventType::kPlayerRecovered: return "PlayerRecovered";
    case GameSessionEventType::kScoreChanged: return "ScoreChanged";
    case GameSessionEventType::kComboChanged: return "ComboChanged";
    case GameSessionEventType::kVictoryConfirmed: return "VictoryConfirmed";
    case GameSessionEventType::kDefeatConfirmed: return "DefeatConfirmed";
    case GameSessionEventType::kResultEntered: return "ResultEntered";
    case GameSessionEventType::kRetryStarted: return "RetryStarted";
    case GameSessionEventType::kRunRestarted: return "RunRestarted";
    }
    return "Unknown";
}
