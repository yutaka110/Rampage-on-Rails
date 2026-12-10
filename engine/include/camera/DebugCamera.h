#pragma once

#include "camera/VfxCamera.h"
#include "utils/math/MathUtils.h"

namespace ge3::camera {

class DebugCamera {
public:
    void Initialize();
    void Update();

    ge3::Matrix4x4 GetViewMatrix() const { return camera_.GetViewMatrix(); }
    ge3::Matrix4x4 GetProjectionMatrix() const { return camera_.GetProjectionMatrix(); }
    ge3::Matrix4x4 GetViewProjectionMatrix() const { return camera_.GetViewProjectionMatrix(); }
    const ge3::Vector3& GetWorldPosition() const { return camera_.GetPosition(); }
    const ge3::Transform& GetTransform() const { return camera_.GetTransform(); }
    void SetTransform(const ge3::Transform& transform);
    void SetLens(float fovY, float aspectRatio, float nearZ, float farZ);
    void SetInputEnabled(bool enabled) { inputEnabled_ = enabled; }
    void SetMoveSpeed(float speed) { moveSpeed_ = speed; }
    void SetRotateSpeed(float speed) { rotateSpeed_ = speed; }
    void SetSpeedMultipliers(float slowMultiplier, float fastMultiplier);

private:
    VfxCamera camera_{};
    bool inputEnabled_ = true;
    float moveSpeed_ = 0.65f;
    float rotateSpeed_ = 0.02f;
    float slowMoveMultiplier_ = 0.25f;
    float fastMoveMultiplier_ = 6.0f;
};

} // namespace ge3::camera
