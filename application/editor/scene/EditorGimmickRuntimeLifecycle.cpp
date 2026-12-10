#include "EditorGimmickRuntimeLifecycle.h"

#include <algorithm>
#include <cmath>

namespace editor {
namespace {

constexpr float kLifecycleEpsilon = 0.00001f;

bool ValidCooldown(float value) noexcept {
    return std::isfinite(value) && value >= 0.0f;
}

} // namespace

bool EditorGimmickRuntimeLifecycle::Configure(
    EditorGimmickActivationMode activationMode,
    bool oneShot,
    float cooldownSeconds,
    bool enabled) noexcept {
    if (!ValidCooldown(cooldownSeconds)) return false;
    activationMode_ = activationMode;
    oneShot_ = oneShot;
    cooldownSeconds_ = cooldownSeconds;
    cooldownRemaining_ = 0.0f;
    activationCount_ = 0;
    enabledStateBeforeDisable_ =
        EditorGimmickRuntimeState::kReady;
    state_ = enabled
        ? EditorGimmickRuntimeState::kReady
        : EditorGimmickRuntimeState::kDisabled;
    ++revision_;
    return true;
}

bool EditorGimmickRuntimeLifecycle::Reconcile(
    EditorGimmickActivationMode activationMode,
    bool oneShot,
    float cooldownSeconds) noexcept {
    if (!ValidCooldown(cooldownSeconds)) return false;
    const bool changed =
        activationMode_ != activationMode ||
        oneShot_ != oneShot ||
        cooldownSeconds_ != cooldownSeconds;
    activationMode_ = activationMode;
    oneShot_ = oneShot;
    cooldownSeconds_ = cooldownSeconds;
    cooldownRemaining_ =
        (std::clamp)(
            cooldownRemaining_,
            0.0f,
            cooldownSeconds_);
    if (!oneShot_ &&
        state_ == EditorGimmickRuntimeState::kCompleted) {
        state_ = EditorGimmickRuntimeState::kReady;
    }
    if (state_ == EditorGimmickRuntimeState::kCooldown &&
        cooldownRemaining_ <= kLifecycleEpsilon) {
        state_ = EditorGimmickRuntimeState::kReady;
    }
    if (changed) ++revision_;
    return true;
}

bool EditorGimmickRuntimeLifecycle::Activate() noexcept {
    if (state_ != EditorGimmickRuntimeState::kReady) {
        return false;
    }
    ++activationCount_;
    Transition(EditorGimmickRuntimeState::kActive);
    return true;
}

bool EditorGimmickRuntimeLifecycle::FinishActivation() noexcept {
    if (state_ != EditorGimmickRuntimeState::kActive) {
        return false;
    }
    if (oneShot_) {
        cooldownRemaining_ = 0.0f;
        Transition(EditorGimmickRuntimeState::kCompleted);
    } else if (cooldownSeconds_ > kLifecycleEpsilon) {
        cooldownRemaining_ = cooldownSeconds_;
        Transition(EditorGimmickRuntimeState::kCooldown);
    } else {
        cooldownRemaining_ = 0.0f;
        Transition(EditorGimmickRuntimeState::kReady);
    }
    return true;
}

bool EditorGimmickRuntimeLifecycle::Deactivate() noexcept {
    if (state_ != EditorGimmickRuntimeState::kActive) {
        return false;
    }
    return FinishActivation();
}

bool EditorGimmickRuntimeLifecycle::Reset() noexcept {
    const bool changed =
        state_ != EditorGimmickRuntimeState::kReady ||
        cooldownRemaining_ != 0.0f ||
        activationCount_ != 0;
    state_ = EditorGimmickRuntimeState::kReady;
    enabledStateBeforeDisable_ =
        EditorGimmickRuntimeState::kReady;
    cooldownRemaining_ = 0.0f;
    activationCount_ = 0;
    if (changed) ++revision_;
    return changed;
}

bool EditorGimmickRuntimeLifecycle::SetEnabled(
    bool enabled) noexcept {
    if (!enabled) {
        if (state_ == EditorGimmickRuntimeState::kDisabled) {
            return false;
        }
        enabledStateBeforeDisable_ = state_;
        Transition(EditorGimmickRuntimeState::kDisabled);
        return true;
    }
    if (state_ != EditorGimmickRuntimeState::kDisabled) {
        return false;
    }
    EditorGimmickRuntimeState restored =
        enabledStateBeforeDisable_;
    if (restored == EditorGimmickRuntimeState::kDisabled ||
        restored == EditorGimmickRuntimeState::kDormant) {
        restored = EditorGimmickRuntimeState::kReady;
    }
    Transition(restored);
    return true;
}

void EditorGimmickRuntimeLifecycle::Update(
    float deltaTime) noexcept {
    if (!std::isfinite(deltaTime) || deltaTime <= 0.0f ||
        state_ != EditorGimmickRuntimeState::kCooldown) {
        return;
    }
    cooldownRemaining_ =
        (std::max)(0.0f, cooldownRemaining_ - deltaTime);
    if (cooldownRemaining_ <= kLifecycleEpsilon) {
        cooldownRemaining_ = 0.0f;
        Transition(EditorGimmickRuntimeState::kReady);
    }
}

void EditorGimmickRuntimeLifecycle::Transition(
    EditorGimmickRuntimeState state) noexcept {
    if (state_ == state) return;
    state_ = state;
    ++revision_;
}

const char* ToString(
    EditorGimmickRuntimeState state) noexcept {
    switch (state) {
    case EditorGimmickRuntimeState::kDormant:
        return "DORMANT";
    case EditorGimmickRuntimeState::kReady:
        return "READY";
    case EditorGimmickRuntimeState::kActive:
        return "ACTIVE";
    case EditorGimmickRuntimeState::kCooldown:
        return "COOLDOWN";
    case EditorGimmickRuntimeState::kCompleted:
        return "COMPLETED";
    case EditorGimmickRuntimeState::kDisabled:
        return "DISABLED";
    }
    return "UNKNOWN";
}

} // namespace editor
