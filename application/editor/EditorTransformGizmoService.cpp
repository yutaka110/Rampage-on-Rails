#include <cstdint>
#include "EditorTransformGizmoService.h"

#include "EditorTransactionStack.h"
#include "EditorViewportCoordinateService.h"
#include "EditorViewportInteractionService.h"
#include "EditorViewportSelectionBridge.h"

namespace editor {

void EditorTransformGizmoService::Update(const EditorTransformGizmoInput& input) {
    state_.selectionConnected = input.selection != nullptr;
    state_.viewportBoundaryConnected = input.viewportInteraction != nullptr;
    state_.viewportProjectionConnected =
        input.viewportCoordinates != nullptr && input.viewportCoordinates->ViewportAvailable();
    state_.selectionRequestConnected = input.selectionBridge != nullptr;
    state_.transactionConnected = input.transactions != nullptr;
    state_.mode = input.requestedMode;
    state_.activeAxis = input.activeAxis;
    state_.space = input.space;
    state_.pivotMode = input.pivotMode;
    state_.snapEnabled = input.snapEnabled;
    state_.authoringEnabled = input.authoringEnabled;
    state_.undoDepth =
        input.transactions != nullptr ? static_cast<uint32_t>(input.transactions->UndoDepth()) : 0;
    state_.redoDepth =
        input.transactions != nullptr ? static_cast<uint32_t>(input.transactions->RedoDepth()) : 0;
    state_.targetAvailable = false;
    state_.canManipulate = false;
    state_.target = EditorObjectHandle{};
    state_.targetCount = 0;
    state_.multiSelection = false;

    const EditorObjectHandle* primary =
        input.selection != nullptr ? input.selection->Primary() : nullptr;
    if (primary != nullptr && SupportsTransformGizmo(*primary)) {
        state_.target = *primary;
        state_.targetAvailable = true;
    }
    if (input.selection != nullptr) {
        for (const EditorObjectHandle& handle : input.selection->Handles()) {
            if (SupportsTransformGizmo(handle)) ++state_.targetCount;
        }
        state_.multiSelection = state_.targetCount > 1;
    }

    const bool requestReady =
        input.selectionBridge == nullptr ||
        input.selectionBridge->State().lastRequestMode == EditorSelectionRequestMode::kReplace;
    state_.canManipulate =
        input.authoringEnabled &&
        state_.targetAvailable &&
        requestReady &&
        input.transactions != nullptr &&
        input.viewportInteraction != nullptr &&
        input.viewportCoordinates != nullptr &&
        input.viewportCoordinates->ViewportAvailable() &&
        input.viewportInteraction->CanMutateAuthoring();

    Touch();
}

const char* EditorTransformGizmoService::TargetLabel() const {
    if (!state_.selectionConnected) {
        return "SelectionUnavailable";
    }
    return state_.targetAvailable ? "TargetReady" : "NoTransformTarget";
}

const char* EditorTransformGizmoService::ModeLabel() const {
    return ToString(state_.mode);
}

const char* EditorTransformGizmoService::AxisLabel() const {
    return ToString(state_.activeAxis);
}

const char* EditorTransformGizmoService::ManipulationLabel() const {
    if (!state_.viewportBoundaryConnected) {
        return "ViewportBoundaryMissing";
    }
    if (!state_.viewportProjectionConnected) {
        return "ViewportProjectionMissing";
    }
    if (!state_.selectionRequestConnected) {
        return "SelectionRequestMissing";
    }
    if (!state_.transactionConnected) {
        return "TransactionMissing";
    }
    return state_.canManipulate ? "GizmoReady" : "GizmoBlocked";
}

bool EditorTransformGizmoService::SupportsTransformGizmo(const EditorObjectHandle& handle) {
    return handle.domain == EditorDomainId::kCourseTerrainPlacement ||
        handle.domain == EditorDomainId::kCourseRockCluster ||
        handle.domain == EditorDomainId::kSceneEntity;
}

void EditorTransformGizmoService::Touch() {
    ++state_.revision;
}

EditorTransformGizmoMode EditorTransformGizmoModeFromIndex(std::int32_t mode) {
    switch (mode) {
    case 1:
        return EditorTransformGizmoMode::kScale;
    case 2:
        return EditorTransformGizmoMode::kRotate;
    case 0:
    default:
        return EditorTransformGizmoMode::kTranslate;
    }
}

EditorTransformGizmoAxis EditorTransformGizmoAxisFromIndex(std::int32_t axis) {
    switch (axis) {
    case 0:
        return EditorTransformGizmoAxis::kX;
    case 1:
        return EditorTransformGizmoAxis::kY;
    case 2:
        return EditorTransformGizmoAxis::kZ;
    case 3:
        return EditorTransformGizmoAxis::kXy;
    case 4:
        return EditorTransformGizmoAxis::kYz;
    case 5:
        return EditorTransformGizmoAxis::kZx;
    case 6:
        return EditorTransformGizmoAxis::kUniform;
    default:
        return EditorTransformGizmoAxis::kNone;
    }
}

EditorTransformGizmoSpace EditorTransformGizmoSpaceFromIndex(std::int32_t space) {
    return space == 0 ? EditorTransformGizmoSpace::kWorld : EditorTransformGizmoSpace::kLocal;
}

EditorTransformGizmoPivotMode EditorTransformGizmoPivotModeFromIndex(std::int32_t mode) {
    switch (mode) {
    case 1: return EditorTransformGizmoPivotMode::kMedian;
    case 2: return EditorTransformGizmoPivotMode::kIndividual;
    default: return EditorTransformGizmoPivotMode::kActive;
    }
}

std::int32_t ToCourseGizmoMode(EditorTransformGizmoMode mode) {
    switch (mode) {
    case EditorTransformGizmoMode::kTranslate:
        return 0;
    case EditorTransformGizmoMode::kScale:
        return 1;
    case EditorTransformGizmoMode::kRotate:
        return 2;
    }
    return 0;
}

const char* ToString(EditorTransformGizmoMode mode) {
    switch (mode) {
    case EditorTransformGizmoMode::kTranslate:
        return "Translate";
    case EditorTransformGizmoMode::kScale:
        return "Scale";
    case EditorTransformGizmoMode::kRotate:
        return "Rotate";
    }
    return "Unknown";
}

const char* ToString(EditorTransformGizmoAxis axis) {
    switch (axis) {
    case EditorTransformGizmoAxis::kNone:
        return "AxisNone";
    case EditorTransformGizmoAxis::kX:
        return "AxisX";
    case EditorTransformGizmoAxis::kY:
        return "AxisY";
    case EditorTransformGizmoAxis::kZ:
        return "AxisZ";
    case EditorTransformGizmoAxis::kXy:
        return "PlaneXY";
    case EditorTransformGizmoAxis::kYz:
        return "PlaneYZ";
    case EditorTransformGizmoAxis::kZx:
        return "PlaneZX";
    case EditorTransformGizmoAxis::kUniform:
        return "Uniform";
    }
    return "AxisUnknown";
}

const char* ToString(EditorTransformGizmoSpace space) {
    return space == EditorTransformGizmoSpace::kWorld ? "World" : "Local";
}

const char* ToString(EditorTransformGizmoPivotMode mode) {
    switch (mode) {
    case EditorTransformGizmoPivotMode::kActive: return "Active";
    case EditorTransformGizmoPivotMode::kMedian: return "Median";
    case EditorTransformGizmoPivotMode::kIndividual: return "Individual";
    }
    return "Unknown";
}

} // namespace editor
