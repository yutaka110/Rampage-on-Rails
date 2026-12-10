#pragma once

#include <cstdint>

#include "EditorSelection.h"

namespace editor {

class EditorViewportInteractionService;
class EditorViewportCoordinateService;
class EditorViewportSelectionBridge;
class EditorTransactionStack;

enum class EditorTransformGizmoMode {
    kTranslate,
    kScale,
    kRotate,
};

enum class EditorTransformGizmoAxis {
    kNone = -1,
    kX = 0,
    kY = 1,
    kZ = 2,
    kXy = 3,
    kYz = 4,
    kZx = 5,
    kUniform = 6,
};

enum class EditorTransformGizmoSpace {
    kWorld,
    kLocal,
};

enum class EditorTransformGizmoPivotMode {
    kActive,
    kMedian,
    kIndividual,
};

struct EditorTransformGizmoInput {
    const EditorSelection* selection = nullptr;
    const EditorViewportInteractionService* viewportInteraction = nullptr;
    const EditorViewportCoordinateService* viewportCoordinates = nullptr;
    const EditorViewportSelectionBridge* selectionBridge = nullptr;
    const EditorTransactionStack* transactions = nullptr;
    EditorTransformGizmoMode requestedMode = EditorTransformGizmoMode::kTranslate;
    EditorTransformGizmoAxis activeAxis = EditorTransformGizmoAxis::kNone;
    EditorTransformGizmoSpace space = EditorTransformGizmoSpace::kLocal;
    EditorTransformGizmoPivotMode pivotMode = EditorTransformGizmoPivotMode::kActive;
    bool snapEnabled = false;
    bool authoringEnabled = true;
};

struct EditorTransformGizmoState {
    bool selectionConnected = false;
    bool viewportBoundaryConnected = false;
    bool viewportProjectionConnected = false;
    bool selectionRequestConnected = false;
    bool transactionConnected = false;
    bool targetAvailable = false;
    bool canManipulate = false;
    bool authoringEnabled = true;
    bool snapEnabled = false;
    bool multiSelection = false;
    uint32_t targetCount = 0;
    uint32_t undoDepth = 0;
    uint32_t redoDepth = 0;
    EditorTransformGizmoMode mode = EditorTransformGizmoMode::kTranslate;
    EditorTransformGizmoAxis activeAxis = EditorTransformGizmoAxis::kNone;
    EditorTransformGizmoSpace space = EditorTransformGizmoSpace::kLocal;
    EditorTransformGizmoPivotMode pivotMode = EditorTransformGizmoPivotMode::kActive;
    EditorObjectHandle target{};
    uint32_t revision = 0;
};

class EditorTransformGizmoService {
public:
    void Update(const EditorTransformGizmoInput& input);

    const EditorTransformGizmoState& State() const { return state_; }
    uint32_t Revision() const { return state_.revision; }

    const char* TargetLabel() const;
    const char* ModeLabel() const;
    const char* AxisLabel() const;
    const char* ManipulationLabel() const;

private:
    static bool SupportsTransformGizmo(const EditorObjectHandle& handle);
    void Touch();

    EditorTransformGizmoState state_{};
};

EditorTransformGizmoMode EditorTransformGizmoModeFromIndex(std::int32_t mode);
EditorTransformGizmoAxis EditorTransformGizmoAxisFromIndex(std::int32_t axis);
EditorTransformGizmoSpace EditorTransformGizmoSpaceFromIndex(std::int32_t space);
EditorTransformGizmoPivotMode EditorTransformGizmoPivotModeFromIndex(std::int32_t mode);
std::int32_t ToCourseGizmoMode(EditorTransformGizmoMode mode);
const char* ToString(EditorTransformGizmoMode mode);
const char* ToString(EditorTransformGizmoAxis axis);
const char* ToString(EditorTransformGizmoSpace space);
const char* ToString(EditorTransformGizmoPivotMode mode);

} // namespace editor
