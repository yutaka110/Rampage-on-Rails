#include "EditorWorldMutation.h"

namespace editor {

std::size_t EditorWorldMutationState::EstimatedBytes() const noexcept {
    return sizeof(EditorWorldMutationState) + providerId.capacity() + 1 +
        document.assetGuid.capacity() + document.type.capacity() + 2 +
        (payload != nullptr ? payload->EstimatedBytes() : 0);
}

EditorWorldObjectCapability CapabilityForEditorWorldMutation(
    EditorWorldMutationKind kind) noexcept {
    switch (kind) {
    case EditorWorldMutationKind::kCreate: return EditorWorldObjectCapability::kCreate;
    case EditorWorldMutationKind::kRename: return EditorWorldObjectCapability::kRename;
    case EditorWorldMutationKind::kReparent: return EditorWorldObjectCapability::kReparent;
    case EditorWorldMutationKind::kDuplicate: return EditorWorldObjectCapability::kDuplicate;
    case EditorWorldMutationKind::kDelete: return EditorWorldObjectCapability::kDelete;
    case EditorWorldMutationKind::kSetVisibility: return EditorWorldObjectCapability::kVisibility;
    case EditorWorldMutationKind::kSetLocked: return EditorWorldObjectCapability::kLock;
    case EditorWorldMutationKind::kSetRuntimeEnabled:
        return EditorWorldObjectCapability::kRuntimeActivation;
    case EditorWorldMutationKind::kAddComponent:
    case EditorWorldMutationKind::kRemoveComponent:
    case EditorWorldMutationKind::kSetComponentEnabled:
    case EditorWorldMutationKind::kSetComponentAssetReference:
    case EditorWorldMutationKind::kSetComponentEntityReference:
    case EditorWorldMutationKind::kSetupPatrol:
    case EditorWorldMutationKind::kSetGimmickDefinition:
    case EditorWorldMutationKind::kSetGimmickParameter:
    case EditorWorldMutationKind::kMutateGimmickEventBinding:
    case EditorWorldMutationKind::kMutateGimmickEventSequence:
        return EditorWorldObjectCapability::kComponents;
    case EditorWorldMutationKind::kSetComponentProperty:
        return EditorWorldObjectCapability::kTransform;
    }
    return EditorWorldObjectCapability::kNone;
}

const char* ToString(EditorWorldMutationKind kind) noexcept {
    switch (kind) {
    case EditorWorldMutationKind::kCreate: return "Create";
    case EditorWorldMutationKind::kRename: return "Rename";
    case EditorWorldMutationKind::kReparent: return "Reparent";
    case EditorWorldMutationKind::kDuplicate: return "Duplicate";
    case EditorWorldMutationKind::kDelete: return "Delete";
    case EditorWorldMutationKind::kSetVisibility: return "Visibility";
    case EditorWorldMutationKind::kSetLocked: return "Lock";
    case EditorWorldMutationKind::kSetRuntimeEnabled: return "Runtime Enabled";
    case EditorWorldMutationKind::kAddComponent: return "Add Component";
    case EditorWorldMutationKind::kRemoveComponent: return "Remove Component";
    case EditorWorldMutationKind::kSetComponentEnabled: return "Set Component Enabled";
    case EditorWorldMutationKind::kSetComponentProperty: return "Set Component Property";
    case EditorWorldMutationKind::kSetComponentAssetReference: return "Set Component Asset Reference";
    case EditorWorldMutationKind::kSetComponentEntityReference: return "Set Component Entity Reference";
    case EditorWorldMutationKind::kSetupPatrol: return "Set Up Patrol";
    case EditorWorldMutationKind::kSetGimmickDefinition: return "Set Gimmick Definition";
    case EditorWorldMutationKind::kSetGimmickParameter: return "Set Gimmick Parameter";
    case EditorWorldMutationKind::kMutateGimmickEventBinding:
        return "Edit Gimmick Event Binding";
    case EditorWorldMutationKind::kMutateGimmickEventSequence:
        return "Edit Gimmick Event Sequence";
    }
    return "World Mutation";
}

} // namespace editor
