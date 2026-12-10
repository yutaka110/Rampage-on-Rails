#pragma once

#include "EditorAssetRegistry.h"

#include <string>
#include <vector>

namespace editor {

enum class EditorAssetMutationKind {
    kDuplicate,
    kRename,
    kMove,
    kDelete,
    kRepairReferences,
};

enum class EditorAssetMutationRisk {
    kAllowed,
    kWarning,
    kBlocked,
};

struct EditorAssetMutationSafetyIssue {
    EditorAssetMutationRisk risk = EditorAssetMutationRisk::kAllowed;
    std::string message;
};

struct EditorAssetMutationSafetyReport {
    EditorAssetMutationKind kind = EditorAssetMutationKind::kRename;
    EditorAssetMutationRisk risk = EditorAssetMutationRisk::kAllowed;
    EditorAssetRecord target;
    std::size_t dependentCount = 0;
    std::vector<std::string> dependents;
    std::vector<EditorAssetMutationSafetyIssue> issues;

    bool Blocked() const { return risk == EditorAssetMutationRisk::kBlocked; }
    bool HasWarnings() const { return risk == EditorAssetMutationRisk::kWarning; }
};

const char* ToString(EditorAssetMutationKind kind);
const char* ToString(EditorAssetMutationRisk risk);

EditorAssetMutationSafetyReport EvaluateEditorAssetMutationSafety(
    const EditorAssetRegistry& registry,
    const EditorAssetRecord& target,
    EditorAssetMutationKind kind);

std::string FormatEditorAssetMutationSafetyReport(
    const EditorAssetMutationSafetyReport& report);

} // namespace editor
