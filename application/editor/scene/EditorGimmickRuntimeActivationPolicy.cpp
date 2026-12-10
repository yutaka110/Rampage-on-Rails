#include "EditorGimmickRuntimeActivationPolicy.h"

#include <utility>

namespace editor {
namespace {

EditorGimmickRuntimeActivationDecision Route(
    EditorGimmickRuntimeCommandKind command) {
    return {
        EditorGimmickRuntimeActivationDecisionKind::kRoute,
        command, {}};
}

EditorGimmickRuntimeActivationDecision Ignore(
    EditorGimmickRuntimeCommandKind command,
    std::string reason) {
    return {
        EditorGimmickRuntimeActivationDecisionKind::kIgnore,
        command,
        std::move(reason)};
}

EditorGimmickRuntimeActivationDecision Reject(
    std::string reason) {
    return {
        EditorGimmickRuntimeActivationDecisionKind::kReject,
        EditorGimmickRuntimeCommandKind::kActivate,
        std::move(reason)};
}

bool EventMatchesActivationMode(
    EditorGimmickActivationMode mode,
    EditorGimmickRuntimeEventKind eventKind) noexcept {
    switch (eventKind) {
    case EditorGimmickRuntimeEventKind::kAutomatic:
        return mode == EditorGimmickActivationMode::kAutomatic;
    case EditorGimmickRuntimeEventKind::kInteractionPressed:
        return mode == EditorGimmickActivationMode::kInteraction;
    case EditorGimmickRuntimeEventKind::kTriggerEntered:
    case EditorGimmickRuntimeEventKind::kTriggerStayed:
    case EditorGimmickRuntimeEventKind::kTriggerExited:
        return mode == EditorGimmickActivationMode::kTriggered;
    case EditorGimmickRuntimeEventKind::kActivateRequested:
    case EditorGimmickRuntimeEventKind::kDeactivateRequested:
    case EditorGimmickRuntimeEventKind::kToggleRequested:
    case EditorGimmickRuntimeEventKind::kResetRequested:
    case EditorGimmickRuntimeEventKind::kEnableRequested:
    case EditorGimmickRuntimeEventKind::kDisableRequested:
        return true;
    }
    return false;
}

EditorGimmickRuntimeActivationDecision EvaluateActivate(
    const EditorGimmickRuntimeInstance& instance) {
    switch (instance.lifecycle.State()) {
    case EditorGimmickRuntimeState::kReady:
        return Route(EditorGimmickRuntimeCommandKind::kActivate);
    case EditorGimmickRuntimeState::kActive:
        return Ignore(
            EditorGimmickRuntimeCommandKind::kActivate,
            "Gimmick is already active.");
    case EditorGimmickRuntimeState::kCooldown:
        return Ignore(
            EditorGimmickRuntimeCommandKind::kActivate,
            "Gimmick is cooling down.");
    case EditorGimmickRuntimeState::kCompleted:
        return Ignore(
            EditorGimmickRuntimeCommandKind::kActivate,
            "One-shot Gimmick is already completed.");
    case EditorGimmickRuntimeState::kDisabled:
        return Ignore(
            EditorGimmickRuntimeCommandKind::kActivate,
            "Gimmick is disabled.");
    case EditorGimmickRuntimeState::kDormant:
        return Ignore(
            EditorGimmickRuntimeCommandKind::kActivate,
            "Gimmick is dormant.");
    }
    return Reject("Gimmick has an unknown Lifecycle state.");
}

EditorGimmickRuntimeActivationDecision EvaluateDeactivate(
    const EditorGimmickRuntimeInstance& instance) {
    if (instance.lifecycle.State() ==
        EditorGimmickRuntimeState::kActive) {
        return Route(
            EditorGimmickRuntimeCommandKind::kDeactivate);
    }
    return Ignore(
        EditorGimmickRuntimeCommandKind::kDeactivate,
        "Gimmick is not active.");
}

EditorGimmickRuntimeActivationDecision EvaluateToggle(
    const EditorGimmickRuntimeInstance& instance) {
    switch (instance.lifecycle.State()) {
    case EditorGimmickRuntimeState::kReady:
    case EditorGimmickRuntimeState::kActive:
        return Route(EditorGimmickRuntimeCommandKind::kToggle);
    case EditorGimmickRuntimeState::kCooldown:
        return Ignore(
            EditorGimmickRuntimeCommandKind::kToggle,
            "Gimmick is cooling down.");
    case EditorGimmickRuntimeState::kCompleted:
        return Ignore(
            EditorGimmickRuntimeCommandKind::kToggle,
            "One-shot Gimmick is already completed.");
    case EditorGimmickRuntimeState::kDisabled:
        return Ignore(
            EditorGimmickRuntimeCommandKind::kToggle,
            "Gimmick is disabled.");
    case EditorGimmickRuntimeState::kDormant:
        return Ignore(
            EditorGimmickRuntimeCommandKind::kToggle,
            "Gimmick is dormant.");
    }
    return Reject("Gimmick has an unknown Lifecycle state.");
}

} // namespace

EditorGimmickRuntimeActivationDecision
EditorGimmickRuntimeActivationPolicy::Evaluate(
    const EditorGimmickRuntimeInstance& instance,
    EditorGimmickRuntimeEventKind eventKind,
    bool authorized) const {
    if (!authorized) {
        return Reject(
            "Runtime event was rejected by its input owner.");
    }
    if (!EventMatchesActivationMode(
            instance.activationMode,
            eventKind)) {
        return Reject(
            "Runtime event does not match the Gimmick activation "
            "mode.");
    }

    switch (eventKind) {
    case EditorGimmickRuntimeEventKind::kAutomatic:
    case EditorGimmickRuntimeEventKind::kTriggerEntered:
    case EditorGimmickRuntimeEventKind::kActivateRequested:
        return EvaluateActivate(instance);
    case EditorGimmickRuntimeEventKind::kInteractionPressed:
    case EditorGimmickRuntimeEventKind::kToggleRequested:
        return EvaluateToggle(instance);
    case EditorGimmickRuntimeEventKind::kTriggerExited:
    case EditorGimmickRuntimeEventKind::kDeactivateRequested:
        return EvaluateDeactivate(instance);
    case EditorGimmickRuntimeEventKind::kTriggerStayed:
        return Ignore(
            EditorGimmickRuntimeCommandKind::kActivate,
            "Trigger Stay is observational and does not repeat "
            "activation.");
    case EditorGimmickRuntimeEventKind::kResetRequested:
        return Route(EditorGimmickRuntimeCommandKind::kReset);
    case EditorGimmickRuntimeEventKind::kEnableRequested:
        if (instance.lifecycle.Enabled()) {
            return Ignore(
                EditorGimmickRuntimeCommandKind::kEnable,
                "Gimmick is already enabled.");
        }
        return Route(EditorGimmickRuntimeCommandKind::kEnable);
    case EditorGimmickRuntimeEventKind::kDisableRequested:
        if (!instance.lifecycle.Enabled()) {
            return Ignore(
                EditorGimmickRuntimeCommandKind::kDisable,
                "Gimmick is already disabled.");
        }
        return Route(EditorGimmickRuntimeCommandKind::kDisable);
    }
    return Reject("Runtime event kind is unknown.");
}

const char* ToString(
    EditorGimmickRuntimeEventKind kind) noexcept {
    switch (kind) {
    case EditorGimmickRuntimeEventKind::kAutomatic:
        return "AUTOMATIC";
    case EditorGimmickRuntimeEventKind::kInteractionPressed:
        return "INTERACTION_PRESSED";
    case EditorGimmickRuntimeEventKind::kTriggerEntered:
        return "TRIGGER_ENTERED";
    case EditorGimmickRuntimeEventKind::kTriggerStayed:
        return "TRIGGER_STAYED";
    case EditorGimmickRuntimeEventKind::kTriggerExited:
        return "TRIGGER_EXITED";
    case EditorGimmickRuntimeEventKind::kActivateRequested:
        return "ACTIVATE_REQUESTED";
    case EditorGimmickRuntimeEventKind::kDeactivateRequested:
        return "DEACTIVATE_REQUESTED";
    case EditorGimmickRuntimeEventKind::kToggleRequested:
        return "TOGGLE_REQUESTED";
    case EditorGimmickRuntimeEventKind::kResetRequested:
        return "RESET_REQUESTED";
    case EditorGimmickRuntimeEventKind::kEnableRequested:
        return "ENABLE_REQUESTED";
    case EditorGimmickRuntimeEventKind::kDisableRequested:
        return "DISABLE_REQUESTED";
    }
    return "UNKNOWN";
}

const char* ToString(
    EditorGimmickRuntimeActivationDecisionKind kind) noexcept {
    switch (kind) {
    case EditorGimmickRuntimeActivationDecisionKind::kRoute:
        return "ROUTE";
    case EditorGimmickRuntimeActivationDecisionKind::kIgnore:
        return "IGNORE";
    case EditorGimmickRuntimeActivationDecisionKind::kReject:
        return "REJECT";
    }
    return "UNKNOWN";
}

} // namespace editor
