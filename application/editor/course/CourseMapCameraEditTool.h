#pragma once

#include "CourseCameraCompositionController.h"
#include "CourseMap3DViewportRenderer.h"

#include <array>
#include <string>

namespace editor {

enum class CourseMapCameraHandle { kEye, kTarget };
enum class CourseMapCameraAxis { kViewPlane, kX, kY, kZ };

struct CourseMapCameraLine {
    ge3::Vector3 start{}, end{};
};
struct CourseMapCameraGeometry {
    bool valid = false;
    ge3::Vector3 eye{}, target{};
    std::array<CourseMapCameraLine, 9> frustum{};
};
struct CourseMapCameraPick {
    bool hit = false;
    CourseMapCameraHandle handle = CourseMapCameraHandle::kEye;
    CourseMapCameraAxis axis = CourseMapCameraAxis::kViewPlane;
};

enum class CourseMapCameraEditMode { kRange, kCreate, kComposition };
enum class CourseMapRangeHandle { kNone, kStart, kEnd };
struct CourseMapRailPick {
    bool hit = false;
    float distance = 0;
    ge3::Vector3 world{};
};

// Range gestures keep their preview outside the document. Release commits one
// sequencer transaction; cancellation never needs to repair authored data.
class CourseMapCameraRangeTool final {
public:
    static constexpr float kMinimumLength = 1.0f;
    static CourseMapRailPick PickRail(const CourseMap3DFrame& frame, const RailPath& path,
        ge3::Vector2 mouse, float preferredDistance = -1.0f);
    static CourseMapRangeHandle PickHandle(const CourseMap3DFrame& frame, const RailPath& path,
        const CourseCinematicCameraShot& shot, ge3::Vector2 mouse);
    static CourseMap3DCamera FocusRange(const RailPath& path, float start, float end,
        CourseMap3DCamera camera, float aspect);
    void SetMode(CourseMapCameraEditMode mode) { Cancel(); mode_ = mode; }
    CourseMapCameraEditMode Mode() const { return mode_; }
    void Cancel() { dragging_ = false; creating_ = false; hover_ = {}; }
    bool Creating() const { return creating_; }
    bool Dragging() const { return dragging_; }
    bool Busy() const { return creating_ || dragging_; }
    float Start() const { return start_; }
    float End() const { return end_; }
    float Anchor() const { return anchor_; }
    const CourseMapRailPick& Hover() const { return hover_; }
    void SetHover(CourseMapRailPick hover) { hover_ = hover; }
    bool ClickCreate(CourseMapRailPick pick, float railLength);
    bool BeginDrag(const CourseMap3DFrame& frame, const CourseCinematicCameraShot& shot,
        CourseMapRangeHandle handle);
    bool Drag(const RailPath& path, ge3::Vector2 mouse);
    void EndDrag() { dragging_ = false; }
    bool Matches(const CourseMap3DFrame& frame, const CourseCinematicCameraShot* shot) const;
    CourseMapRangeHandle Handle() const { return handle_; }
    const std::string& ShotId() const { return shotId_; }
private:
    CourseMapCameraEditMode mode_ = CourseMapCameraEditMode::kRange;
    CourseMapRangeHandle handle_ = CourseMapRangeHandle::kNone;
    bool dragging_ = false, creating_ = false;
    float start_ = 0, end_ = 0, anchor_ = 0;
    float originalStart_ = 0, originalEnd_ = 0;
    std::string shotId_;
    CourseMap3DFrame dragFrame_{};
    CourseMapRailPick hover_{};
};

// Independent of the retained terrain/actor frame. Camera drags must never
// rebuild terrain or select/move course actors, and commit only on Register.
class CourseMapCameraEditTool final {
public:
    static CourseMapCameraGeometry BuildGeometry(const CourseCameraCompositionController& composition);
    static CourseMap3DCamera FocusCamera(const CourseCameraCompositionController& composition,
        CourseMap3DCamera camera, float viewportAspect = 1.0f);
    static float AxisLength(const CourseMap3DFrame& frame, ge3::Vector3 origin);
    static ge3::Vector3 AxisDirection(CourseMapCameraAxis axis);
    static CourseMapCameraPick Pick(const CourseMap3DFrame& frame,
        const CourseMapCameraGeometry& geometry, ge3::Vector2 mouse, CourseMapCameraHandle selected);

    bool Begin(CourseCameraCompositionController& composition, const CourseMap3DFrame& frame,
        CourseMapCameraPick pick, ge3::Vector2 mouse);
    bool Drag(CourseCameraCompositionController& composition, ge3::Vector2 mouse);
    void End() { dragging_ = false; }
    void Cancel(CourseCameraCompositionController& composition);
    bool Dragging() const { return dragging_; }
    CourseMapCameraHandle SelectedHandle() const { return selected_; }
    void SelectHandle(CourseMapCameraHandle handle) { if (!dragging_) selected_ = handle; }
    const std::string& Message() const { return message_; }
    const CourseOverviewMapRect& DragViewport() const { return dragViewport_; }

private:
    bool Intersect(ge3::Vector2 mouse, ge3::Vector3& hit) const;
    CourseMapCameraHandle selected_ = CourseMapCameraHandle::kEye;
    CourseMapCameraAxis axis_ = CourseMapCameraAxis::kViewPlane;
    CourseMap3DCamera dragCamera_{};
    CourseOverviewMapRect dragViewport_{};
    ge3::Vector3 originalEye_{}, originalTarget_{}, origin_{}, normal_{}, pressHit_{};
    bool dragging_ = false;
    std::string message_;
};

} // namespace editor
