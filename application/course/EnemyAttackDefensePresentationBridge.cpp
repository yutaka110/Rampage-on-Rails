#include "EnemyAttackDefensePresentationBridge.h"

#include "CourseSpawnRuntime.h"

#include <algorithm>
#include <unordered_set>

namespace {

EnemyAttackDefenseResponse ResponsesForActor(
    const CourseSpawnRuntime& runtime,
    uint32_t actorId) noexcept {
    for (const CourseEnemyActor& actor : runtime.Enemies()) {
        if (actor.actorId == actorId) {
            return actor.desc.projectileDefinition.defenseResponses;
        }
    }
    return EnemyAttackDefenseResponse::kNone;
}

EnemyAttackDefensePromptAction SelectPose(
    EnemyAttackDefenseResponse responses,
    float threatDirectionX) noexcept {
    if (HasDefenseResponse(responses, EnemyAttackDefenseResponse::kDuck)) {
        return EnemyAttackDefensePromptAction::kDuck;
    }
    const bool left = HasDefenseResponse(
        responses, EnemyAttackDefenseResponse::kLeanLeft);
    const bool right = HasDefenseResponse(
        responses, EnemyAttackDefenseResponse::kLeanRight);
    if (left && right) {
        return threatDirectionX >= 0.0f
            ? EnemyAttackDefensePromptAction::kLeanLeft
            : EnemyAttackDefensePromptAction::kLeanRight;
    }
    if (left) return EnemyAttackDefensePromptAction::kLeanLeft;
    if (right) return EnemyAttackDefensePromptAction::kLeanRight;
    return EnemyAttackDefensePromptAction::kNone;
}

EnemyAttackDefensePromptAction SelectAction(
    EnemyAttackDefenseResponse responses,
    EnemyAttackTelegraphPhase phase,
    float threatDirectionX,
    bool projectileInFlight) noexcept {
    if (projectileInFlight || phase == EnemyAttackTelegraphPhase::kFired) {
        if (HasDefenseResponse(responses, EnemyAttackDefenseResponse::kShootDown)) {
            return EnemyAttackDefensePromptAction::kShootDown;
        }
        return SelectPose(responses, threatDirectionX);
    }
    if (phase == EnemyAttackTelegraphPhase::kWarming ||
        phase == EnemyAttackTelegraphPhase::kTracking) {
        if (HasDefenseResponse(responses, EnemyAttackDefenseResponse::kInterrupt)) {
            return EnemyAttackDefensePromptAction::kInterrupt;
        }
        if (HasDefenseResponse(responses, EnemyAttackDefenseResponse::kShootDown)) {
            return EnemyAttackDefensePromptAction::kShootDown;
        }
    }
    EnemyAttackDefensePromptAction pose = SelectPose(
        responses, threatDirectionX);
    if (pose != EnemyAttackDefensePromptAction::kNone) return pose;
    if (HasDefenseResponse(responses, EnemyAttackDefenseResponse::kShootDown)) {
        return EnemyAttackDefensePromptAction::kShootDown;
    }
    return EnemyAttackDefensePromptAction::kNone;
}

ge3::Vector4 ColorFor(EnemyAttackDefensePromptAction action) noexcept {
    switch (action) {
    case EnemyAttackDefensePromptAction::kInterrupt:
        return {1.0f, 0.72f, 0.16f, 1.0f};
    case EnemyAttackDefensePromptAction::kShootDown:
        return {0.30f, 0.95f, 1.0f, 1.0f};
    case EnemyAttackDefensePromptAction::kLeanLeft:
    case EnemyAttackDefensePromptAction::kLeanRight:
        return {1.0f, 0.20f, 0.76f, 1.0f};
    case EnemyAttackDefensePromptAction::kDuck:
        return {0.46f, 0.68f, 1.0f, 1.0f};
    default:
        return {0.72f, 0.78f, 0.82f, 1.0f};
    }
}

bool ActionSatisfied(
    EnemyAttackDefensePromptAction action,
    const RailVehicleMountedDefenseFrame* defense) noexcept {
    if (defense == nullptr || !defense->state.active) return false;
    switch (action) {
    case EnemyAttackDefensePromptAction::kLeanLeft:
        return defense->state.action == RailVehicleMountedDefenseAction::kLeanLeft;
    case EnemyAttackDefensePromptAction::kLeanRight:
        return defense->state.action == RailVehicleMountedDefenseAction::kLeanRight;
    case EnemyAttackDefensePromptAction::kDuck:
        return defense->state.action == RailVehicleMountedDefenseAction::kDuck;
    default:
        return false;
    }
}

EnemyAttackDefenseDecisionPhase ResolveDecisionPhase(
    EnemyAttackTelegraphPhase phase,
    bool projectileInFlight) noexcept {
    if (projectileInFlight || phase == EnemyAttackTelegraphPhase::kFired) {
        return EnemyAttackDefenseDecisionPhase::kProjectileInFlight;
    }
    if (phase == EnemyAttackTelegraphPhase::kImminent) {
        return EnemyAttackDefenseDecisionPhase::kFinalCommit;
    }
    return EnemyAttackDefenseDecisionPhase::kEarlyWarning;
}

EnemyAttackDefenseDecisionAvailability AvailabilityFor(
    EnemyAttackDefenseDecisionStrategy strategy,
    EnemyAttackDefenseDecisionPhase phase) noexcept {
    switch (strategy) {
    case EnemyAttackDefenseDecisionStrategy::kPreventLaunch:
        return phase == EnemyAttackDefenseDecisionPhase::kProjectileInFlight
            ? EnemyAttackDefenseDecisionAvailability::kClosed
            : EnemyAttackDefenseDecisionAvailability::kAvailableNow;
    case EnemyAttackDefenseDecisionStrategy::kDestroyProjectile:
        return phase == EnemyAttackDefenseDecisionPhase::kProjectileInFlight
            ? EnemyAttackDefenseDecisionAvailability::kAvailableNow
            : EnemyAttackDefenseDecisionAvailability::kAfterLaunch;
    case EnemyAttackDefenseDecisionStrategy::kEvadeImpact:
        if (phase == EnemyAttackDefenseDecisionPhase::kEarlyWarning) {
            return EnemyAttackDefenseDecisionAvailability::kAtImpact;
        }
        return EnemyAttackDefenseDecisionAvailability::kAvailableNow;
    }
    return EnemyAttackDefenseDecisionAvailability::kClosed;
}

void BuildDecisionOptions(
    EnemyAttackDefensePresentationCue& cue,
    const RailVehicleMountedDefenseFrame* defense) noexcept {
    cue.decisionOptionCount = 0;
    cue.availableNowCount = 0;
    cue.decisionOptions = {};

    const auto add = [&](EnemyAttackDefensePromptAction action,
                         EnemyAttackDefenseDecisionStrategy strategy) {
        if (action == EnemyAttackDefensePromptAction::kNone ||
            cue.decisionOptionCount >= cue.decisionOptions.size()) {
            return;
        }
        EnemyAttackDefenseDecisionOption& option =
            cue.decisionOptions[cue.decisionOptionCount++];
        option.action = action;
        option.strategy = strategy;
        option.availability = AvailabilityFor(strategy, cue.decisionPhase);
        option.recommended = action == cue.primaryAction;
        option.actionSatisfied = ActionSatisfied(action, defense);
        if (option.availability ==
            EnemyAttackDefenseDecisionAvailability::kAvailableNow) {
            ++cue.availableNowCount;
        }
    };

    if (HasDefenseResponse(
            cue.availableResponses, EnemyAttackDefenseResponse::kInterrupt)) {
        add(EnemyAttackDefensePromptAction::kInterrupt,
            EnemyAttackDefenseDecisionStrategy::kPreventLaunch);
    }
    if (HasDefenseResponse(
            cue.availableResponses, EnemyAttackDefenseResponse::kShootDown)) {
        add(EnemyAttackDefensePromptAction::kShootDown,
            EnemyAttackDefenseDecisionStrategy::kDestroyProjectile);
    }
    add(SelectPose(cue.availableResponses, cue.directionFromCenter.x),
        EnemyAttackDefenseDecisionStrategy::kEvadeImpact);

    cue.hasMeaningfulChoice = cue.decisionOptionCount >= 2;
    cue.actionSatisfied = ActionSatisfied(cue.primaryAction, defense);
}

} // namespace

void EnemyAttackDefensePresentationBridge::Reset() {
    tracked_.clear();
    frame_ = {};
    revision_ = 0;
}

void EnemyAttackDefensePresentationBridge::Update(
    const EnemyAttackDefensePresentationInput& input) {
    EnemyAttackDefensePresentationFrame next{};
    next.revision = ++revision_;
    if (!input.settings.enabled || !input.gameplayActive ||
        input.telegraph == nullptr || input.runtime == nullptr) {
        tracked_.clear();
        frame_ = std::move(next);
        return;
    }
    next.sourceTelegraphRevision = input.telegraph->revision;
    if (input.projectiles != nullptr) {
        next.sourceProjectileRevision = input.projectiles->revision;
    }

    std::unordered_set<uint32_t> liveProjectileOwners;
    if (input.projectiles != nullptr) {
        for (const EnemyProjectilePresentation& projectile :
             input.projectiles->projectiles) {
            if (projectile.threat) {
                liveProjectileOwners.insert(projectile.ownerActorId);
            }
        }
    }

    std::unordered_set<uint32_t> touched;
    for (const EnemyAttackTelegraphCue& source : input.telegraph->cues) {
        const EnemyAttackDefenseResponse responses = ResponsesForActor(
            *input.runtime, source.actorId);
        const bool projectileInFlight =
            liveProjectileOwners.contains(source.actorId);
        const EnemyAttackDefensePromptAction action = SelectAction(
            responses, source.phase, source.directionFromCenter.x,
            projectileInFlight);
        if (action == EnemyAttackDefensePromptAction::kNone) continue;

        EnemyAttackDefensePresentationCue cue{};
        cue.actorId = source.actorId;
        cue.attackIntentSequence = source.attackIntentSequence;
        cue.primaryAction = action;
        cue.availableResponses = responses;
        cue.phase = source.phase;
        cue.decisionPhase = ResolveDecisionPhase(
            source.phase, projectileInFlight);
        cue.screenPosition = source.screenPosition;
        cue.directionFromCenter = source.directionFromCenter;
        cue.color = ColorFor(action);
        cue.timeToFire = source.timeToFire;
        cue.urgency = source.urgency;
        cue.priority = source.priority + (projectileInFlight ? 0.35f : 0.0f);
        cue.pulse = source.pulse;
        cue.onScreen = source.onScreen;
        cue.projectileInFlight = projectileInFlight;
        BuildDecisionOptions(cue, input.mountedDefense);
        tracked_[source.actorId] = {
            cue, input.settings.projectilePromptHoldSeconds};
        touched.insert(source.actorId);
    }

    for (auto it = tracked_.begin(); it != tracked_.end();) {
        TrackedCue& tracked = it->second;
        const bool projectileInFlight = liveProjectileOwners.contains(it->first);
        const bool departingOwner = std::any_of(
            input.runtime->Enemies().begin(), input.runtime->Enemies().end(),
            [&](const CourseEnemyActor& actor) {
                return actor.actorId == it->first &&
                    (actor.behaviorState.engagementBandExitRequested ||
                     actor.entranceExitState.exitRequested);
            });
        const bool validWarningOwner = std::any_of(
            input.runtime->Enemies().begin(), input.runtime->Enemies().end(),
            [&](const CourseEnemyActor& actor) {
                return actor.actorId == it->first &&
                    (!actor.behaviorDefinition.commercialBehavior ||
                     (actor.fireEnvironmentReady && actor.behaviorState.attackIntentActive &&
                      actor.attackState.tokenReserved));
            });
        if ((departingOwner || !validWarningOwner || !touched.contains(it->first)) && !projectileInFlight) {
            // Do not retain a canceled enemy warning for the anti-flicker
            // grace period. An actual shot in flight remains a valid threat.
            it = tracked_.erase(it);
            continue;
        }
        if (!touched.contains(it->first) && projectileInFlight) {
            tracked.cue.projectileInFlight = true;
            tracked.cue.phase = EnemyAttackTelegraphPhase::kFired;
            tracked.cue.timeToFire = 0.0f;
            tracked.cue.urgency = 1.0f;
            tracked.cue.priority = (std::max)(tracked.cue.priority, 1.25f);
            tracked.cue.primaryAction = SelectAction(
                tracked.cue.availableResponses,
                EnemyAttackTelegraphPhase::kFired,
                tracked.cue.directionFromCenter.x,
                true);
            tracked.cue.decisionPhase =
                EnemyAttackDefenseDecisionPhase::kProjectileInFlight;
            tracked.cue.color = ColorFor(tracked.cue.primaryAction);
            BuildDecisionOptions(tracked.cue, input.mountedDefense);
            ++next.projectilePrompts;
        }
        if (tracked.cue.primaryAction != EnemyAttackDefensePromptAction::kNone) {
            ++next.candidates;
            next.cues.push_back(tracked.cue);
        }
        ++it;
    }

    std::sort(next.cues.begin(), next.cues.end(),
        [](const auto& a, const auto& b) {
            if (a.actionSatisfied != b.actionSatisfied) {
                return !a.actionSatisfied;
            }
            if (a.priority != b.priority) return a.priority > b.priority;
            return a.actorId < b.actorId;
        });
    const size_t budget = (std::max)(
        static_cast<size_t>(1), input.settings.maximumVisiblePrompts);
    if (next.cues.size() > budget) {
        next.droppedByBudget = static_cast<uint32_t>(next.cues.size() - budget);
        next.cues.resize(budget);
    }
    frame_ = std::move(next);
}

const char* ToString(EnemyAttackDefensePromptAction action) noexcept {
    switch (action) {
    case EnemyAttackDefensePromptAction::kInterrupt: return "INTERRUPT";
    case EnemyAttackDefensePromptAction::kShootDown: return "SHOOT";
    case EnemyAttackDefensePromptAction::kLeanLeft: return "LEAN LEFT";
    case EnemyAttackDefensePromptAction::kLeanRight: return "LEAN RIGHT";
    case EnemyAttackDefensePromptAction::kDuck: return "DUCK";
    default: return "";
    }
}

const char* ToString(EnemyAttackDefenseDecisionPhase phase) noexcept {
    switch (phase) {
    case EnemyAttackDefenseDecisionPhase::kEarlyWarning: return "EARLY WINDOW";
    case EnemyAttackDefenseDecisionPhase::kFinalCommit: return "COMMIT WINDOW";
    case EnemyAttackDefenseDecisionPhase::kProjectileInFlight:
        return "SHOT IN FLIGHT";
    }
    return "";
}

const char* ToString(EnemyAttackDefenseDecisionStrategy strategy) noexcept {
    switch (strategy) {
    case EnemyAttackDefenseDecisionStrategy::kPreventLaunch:
        return "CANCEL ATTACK";
    case EnemyAttackDefenseDecisionStrategy::kDestroyProjectile:
        return "DESTROY SHOT";
    case EnemyAttackDefenseDecisionStrategy::kEvadeImpact:
        return "AVOID IMPACT";
    }
    return "";
}

const char* ToString(
    EnemyAttackDefenseDecisionAvailability availability) noexcept {
    switch (availability) {
    case EnemyAttackDefenseDecisionAvailability::kClosed: return "CLOSED";
    case EnemyAttackDefenseDecisionAvailability::kAvailableNow: return "NOW";
    case EnemyAttackDefenseDecisionAvailability::kAfterLaunch:
        return "AFTER LAUNCH";
    case EnemyAttackDefenseDecisionAvailability::kAtImpact: return "AT IMPACT";
    }
    return "";
}
