#pragma once

#include <array>
#include <cstdint>
#include <string>

#include "RailVehiclePresentationBridge.h"
#include "RailVehicleTrackContactPoseSolver.h"
#include "RailVehicleCollisionFeedbackBridge.h"
#include "utils/math/MathUtils.h"

enum class RailVehicleWheelSlot : uint8_t {
    kRearLeft,
    kRearRight,
    kFrontLeft,
    kFrontRight,
};

struct RailVehicleWheelContactPresentationSettings final {
    bool enabled = true;
    float wheelRadius = 0.62f;
    float wheelWidth = 0.42f;
    std::string wheelMeshId = "course_rail.wheel_proxy";
    ge3::Vector4 color{0.055f, 0.065f, 0.075f, 1.0f};

    bool Validate(std::string* errorMessage = nullptr) const;
};

struct RailVehicleWheelContactVisual final {
    RailVehicleWheelSlot slot = RailVehicleWheelSlot::kRearLeft;
    bool visible = false;
    bool supported = false;
    std::string meshId;
    ge3::Vector3 railContact{};
    ge3::Vector3 axleCenter{};
    ge3::Matrix4x4 worldMatrix = ge3::MakeIdentity4x4();
    ge3::Vector4 color{1.0f, 1.0f, 1.0f, 1.0f};
    float suspensionOffset = 0.0f;
};

struct RailVehicleWheelContactPresentationFrame final {
    bool valid = false;
    std::array<RailVehicleWheelContactVisual, 4> wheels{};
    uint8_t visibleWheelCount = 0;
    uint64_t sourceTrackContactRevision = 0;
    uint64_t sourceVehiclePresentationRevision = 0;
    uint64_t revision = 0;
};

struct RailVehicleWheelContactPresentationInput final {
    const RailVehicleTrackContactPoseFrame* contacts = nullptr;
    const RailVehiclePresentationFrame* vehiclePresentation = nullptr;
    const RailVehicleCollisionFeedbackFrame* collisionFeedback = nullptr;
    RailVehicleWheelContactPresentationSettings settings{};
};

// Converts authoritative four-point rail contact data into render-only wheel
// transforms. It never feeds wheel animation back into vehicle movement.
class RailVehicleWheelContactPresentationBridge final {
public:
    void Reset();
    void Update(const RailVehicleWheelContactPresentationInput& input);

    const RailVehicleWheelContactPresentationFrame& Frame() const noexcept {
        return frame_;
    }

private:
    RailVehicleWheelContactPresentationFrame frame_{};
    uint64_t revision_ = 0;
};
