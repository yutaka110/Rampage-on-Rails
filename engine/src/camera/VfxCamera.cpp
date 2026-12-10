#include "camera/VfxCamera.h"

#include <algorithm>

namespace ge3::camera {

void VfxCamera::Initialize(
    const ge3::Transform& transform,
    float fovY,
    float aspectRatio,
    float nearZ,
    float farZ) {
    transform_ = transform;
    SetLens(fovY, aspectRatio, nearZ, farZ);
}

void VfxCamera::SetTransform(const ge3::Transform& transform) {
    transform_ = transform;
    UpdateMatrices();
}

void VfxCamera::SetLens(float fovY, float aspectRatio, float nearZ, float farZ) {
    fovY_ = (std::max)(0.01f, fovY);
    aspectRatio_ = (std::max)(0.01f, aspectRatio);
    nearZ_ = (std::max)(0.001f, nearZ);
    farZ_ = (std::max)(nearZ_ + 0.001f, farZ);
    UpdateMatrices();
}

void VfxCamera::UpdateMatrices() {
    ge3::Matrix4x4 worldMatrix = ge3::MakeAffineMatrix(
        transform_.scale,
        transform_.rotate,
        transform_.translate);
    viewMatrix_ = ge3::Inverse(worldMatrix);
    projectionMatrix_ = ge3::MakePerspectiveFovMatrix(fovY_, aspectRatio_, nearZ_, farZ_);
    viewProjectionMatrix_ = ge3::Multiply(viewMatrix_, projectionMatrix_);
}

} // namespace ge3::camera
