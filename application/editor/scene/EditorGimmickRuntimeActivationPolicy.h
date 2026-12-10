#pragma once

#include "EditorGimmickRuntimeFactory.h"

#include <cstdint>
#include <string>

namespace editor {

enum class EditorGimmickRuntimeEventKind : uint32_t {
    kAutomatic = 0,
    kInteractionPressed,
    kTriggerEntered,
    kTriggerStayed,
    kTriggerExited,
    kActivateRequested,
    kDeactivateRequested,
    kToggleRequested,
    kResetRequested,
    kEnableRequested,
    kDisableRequested,
};

enum class EditorGimmickRuntimeActivationDecisionKind : uint32_t {
    kRoute = 0,
    kIgnore,
    kReject,
};

struct EditorGimmickRuntimeActivationDecision {
    EditorGimmickRuntimeActivationDecisionKind kind =
        EditorGimmickRuntimeActivationDecisionKind::kReject;
    EditorGimmickRuntimeCommandKind command =
        EditorGimmickRuntimeCommandKind::kActivate;
    std::string reason;

    bool ShouldRoute() const noexcept {
        return kind ==
            EditorGimmickRuntimeActivationDecisionKind::kRoute;
    }
};

class EditorGimmickRuntimeActivationPolicy {
public:
    EditorGimmickRuntimeActivationDecision Evaluate(
        const EditorGimmickRuntimeInstance& instance,
        EditorGimmickRuntimeEventKind eventKind,
        bool authorized = true) const;
};

const char* ToString(
    EditorGimmickRuntimeEventKind kind) noexcept;
const char* ToString(
    EditorGimmickRuntimeActivationDecisionKind kind) noexcept;

} // namespace editor
