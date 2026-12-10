#include "EditorWorldRefreshRevisionGate.h"

namespace editor {

EditorWorldRefreshDecision EditorWorldRefreshRevisionGate::Evaluate(
    const EditorWorldRefreshRevisionKey& key) noexcept {
    ++state_.evaluations;
    EditorWorldRefreshDecision decision{};
    if (!state_.initialized) {
        decision.reasons |= EditorWorldRefreshReason::kInitial;
    } else {
        if (key.providerRegistryRevision !=
            state_.committedKey.providerRegistryRevision) {
            decision.reasons |= EditorWorldRefreshReason::kProviderRegistry;
        }
        if (key.providerSourceRevision !=
            state_.committedKey.providerSourceRevision) {
            decision.reasons |= EditorWorldRefreshReason::kProviderSource;
        }
        if (key.sceneRevision != state_.committedKey.sceneRevision) {
            decision.reasons |= EditorWorldRefreshReason::kScene;
        }
        if (key.courseRevision != state_.committedKey.courseRevision) {
            decision.reasons |= EditorWorldRefreshReason::kCourse;
        }
    }
    if (state_.invalidated) {
        decision.reasons |= EditorWorldRefreshReason::kForced;
    }
    decision.shouldRefresh =
        decision.reasons != EditorWorldRefreshReason::kNone;
    if (decision.shouldRefresh) {
        decision.requestRevision = state_.revision + 1u;
        ++state_.refreshRequests;
    } else {
        ++state_.cacheHits;
    }
    return decision;
}

void EditorWorldRefreshRevisionGate::Commit(
    const EditorWorldRefreshRevisionKey& key,
    const EditorWorldRefreshDecision& decision) noexcept {
    if (!decision.shouldRefresh) return;
    state_.initialized = true;
    state_.invalidated = false;
    state_.committedKey = key;
    state_.lastReasons = decision.reasons;
    state_.revision = decision.requestRevision;
    ++state_.refreshes;
}

void EditorWorldRefreshRevisionGate::RecordFailure() noexcept {
    ++state_.failures;
}

void EditorWorldRefreshRevisionGate::Invalidate() noexcept {
    if (!state_.invalidated) ++state_.invalidations;
    state_.invalidated = true;
}

void EditorWorldRefreshRevisionGate::Reset() noexcept {
    state_ = {};
}

} // namespace editor
