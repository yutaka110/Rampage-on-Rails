#include "EnemyAttackExecutionSystem.h"

#include "CourseSpawnRuntime.h"
#include "EnemyAttackCoordinator.h"
#include "EnemyBehaviorSystem.h"

void EnemyAttackExecutionSystem::Reset() {
    frame_ = {};
    revision_ = 0;
}

void EnemyAttackExecutionSystem::Update(CourseSpawnRuntime& runtime,
    EnemyAttackCoordinator& coordinator,
    EnemyBehaviorSystem& behaviorSystem) {
    runtime.ExecuteEnemyAttacks(*this, coordinator, behaviorSystem);
}

void EnemyAttackExecutionSystem::UpdateActors(std::span<CourseEnemyActor> actors,
        CourseSpawnRuntime& runtime,
        EnemyAttackCoordinator& coordinator,
        EnemyBehaviorSystem& behaviorSystem) {
    frame_ = {};
    for (CourseEnemyActor& actor : actors) {
        if (!actor.behaviorDefinition.commercialBehavior ||
            !coordinator.CanExecute(actor)) {
            continue;
        }
        ++frame_.evaluatedAttacks;
        if (!actor.fireSafetyAllowed) {
            ++frame_.safetyBlockedAttacks;
            continue;
        }
        const uint64_t intentSequence = actor.attackState.intentSequence;
        const uint64_t tokenId = actor.attackState.tokenId;
        if (!coordinator.NotifyExecutionStarted(actor)) continue;
        frame_.events.push_back({
            EnemyAttackExecutionEventKind::kStarted,
            actor.actorId,
            intentSequence,
            tokenId,
            0});

        const uint32_t emitted = runtime.CommitEnemyVolley(actor.actorId, intentSequence, tokenId);
        if (emitted == 0) {
            coordinator.CancelActor(
                actor, EnemyAttackCancelReason::kActorUnavailable);
            frame_.events.push_back({
                EnemyAttackExecutionEventKind::kCancelled,
                actor.actorId,
                intentSequence,
                tokenId,
                0});
            continue;
        }
        if (!coordinator.NotifyExecutionCommitted(actor, emitted) ||
            !behaviorSystem.NotifyAttackCommitted(actor)) {
            coordinator.CancelActor(
                actor, EnemyAttackCancelReason::kIntentSuperseded);
            continue;
        }
        ++frame_.committedVolleys;
        frame_.emittedProjectiles += emitted;
        frame_.events.push_back({
            EnemyAttackExecutionEventKind::kVolleyEmitted,
            actor.actorId,
            intentSequence,
            tokenId,
            emitted});
    }
    frame_.revision = ++revision_;
}

const char* ToString(EnemyAttackExecutionEventKind kind) noexcept {
    switch (kind) {
    case EnemyAttackExecutionEventKind::kStarted: return "Started";
    case EnemyAttackExecutionEventKind::kVolleyEmitted: return "VolleyEmitted";
    case EnemyAttackExecutionEventKind::kCancelled: return "Cancelled";
    }
    return "Unknown";
}
