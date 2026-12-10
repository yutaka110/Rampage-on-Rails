#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "CourseRailEditorController.h"
#include "../EditorSelection.h"
#include "../EditorTransformGizmoService.h"
#include "../EditorViewportCoordinateService.h"
#include "../EditorViewportOverlay.h"

namespace editor {

enum class CourseRailGizmoHandle {
    kNone,
    kX,
    kY,
    kZ,
    kXy,
    kYz,
    kZx,
};

struct CourseRailTransformGizmoSettings final {
    EditorTransformGizmoSpace space = EditorTransformGizmoSpace::kWorld;
    bool snapEnabled = false;
    float gridSize = 1.0f;
    float handleLengthScale = 0.65f;

    bool Validate(std::string* errorMessage = nullptr) const;
};

struct CourseRailTransformGizmoInput final {
    const EditorSelection* selection = nullptr;
    const EditorViewportCoordinateService* coordinates = nullptr;
    bool enabled = false;
    bool canMutate = false;
    float displayX = 0.0f;
    float displayY = 0.0f;
    bool primaryPressed = false;
    bool primaryDown = false;
    bool primaryReleased = false;
    bool primaryCancelled = false;
    bool cancelPressed = false;
};

struct CourseRailTransformGizmoState final {
    bool visible = false;
    bool dragging = false;
    bool previewValid = false;
    bool canMutate = false;
    uint32_t selectedPointCount = 0;
    CourseRailGizmoHandle hovered = CourseRailGizmoHandle::kNone;
    CourseRailGizmoHandle active = CourseRailGizmoHandle::kNone;
    ge3::Vector3 pivot{};
    std::string message;
    uint64_t editRevision = 0;
};

class CourseRailTransformGizmo final {
public:
    void Bind(CourseRailEditorController* controller);
    bool SetSettings(CourseRailTransformGizmoSettings settings, std::string* errorMessage = nullptr);
    void Tick(const CourseRailTransformGizmoInput& input);
    void BuildViewportOverlay(EditorViewportOverlayService& overlay) const;
    void Cancel(std::string message = {});

    const CourseRailTransformGizmoSettings& Settings() const noexcept { return settings_; }
    const CourseRailTransformGizmoState& State() const noexcept { return state_; }
    bool WantsPointer() const noexcept {
        return state_.dragging || state_.hovered != CourseRailGizmoHandle::kNone;
    }
    const CourseRailAuthoringModel* PreviewModel() const noexcept {
        return previewModel_.has_value() ? &*previewModel_ : nullptr;
    }

private:
    struct Basis final {
        ge3::Vector3 x{1.0f, 0.0f, 0.0f};
        ge3::Vector3 y{0.0f, 1.0f, 0.0f};
        ge3::Vector3 z{0.0f, 0.0f, 1.0f};
    };

    std::vector<std::string> SelectedPointGuids(const EditorSelection* selection) const;
    bool RefreshFrame(const CourseRailTransformGizmoInput& input);
    CourseRailGizmoHandle PickHandle(float displayX, float displayY) const;
    bool BeginDrag(CourseRailGizmoHandle handle, float displayX, float displayY);
    void UpdateDrag(float displayX, float displayY);
    void CommitDrag();
    Basis ResolveBasis(const CourseRailAuthoringModel& model, uint32_t pointIndex) const;
    ge3::Vector3 Axis(CourseRailGizmoHandle handle) const;
    bool PlaneAxes(CourseRailGizmoHandle handle, ge3::Vector3& a, ge3::Vector3& b) const;
    bool RayPlane(
        float displayX, float displayY,
        const ge3::Vector3& planePoint, const ge3::Vector3& planeNormal,
        ge3::Vector3& intersection) const;
    bool RayAxisParameter(
        float displayX, float displayY,
        const ge3::Vector3& origin, const ge3::Vector3& axis,
        float& parameter) const;
    ge3::Vector3 SnapDelta(ge3::Vector3 delta, CourseRailGizmoHandle handle) const;
    void RefreshPreview();

    CourseRailEditorController* controller_ = nullptr;
    uint32_t bindingGeneration_ = 0;
    CourseRailTransformGizmoSettings settings_{};
    CourseRailTransformGizmoState state_{};
    const EditorViewportCoordinateService* coordinates_ = nullptr;
    std::vector<std::string> selectedGuids_;
    Basis basis_{};
    float handleLength_ = 5.0f;
    CourseAsset previewCourse_{};
    std::optional<CourseRailAuthoringModel> previewModel_;
    std::vector<ge3::Vector3> originalPositions_;
    ge3::Vector3 dragStartWorld_{};
    ge3::Vector3 dragOriginPivot_{};
    float dragStartAxisParameter_ = 0.0f;
    uint64_t dragExpectedRevision_ = 0;
};

const char* ToString(CourseRailGizmoHandle handle);

} // namespace editor
