#include "WeaponAttachment.h"

#include <cmath>

namespace {

bool IsFinite(const ge3::Matrix4x4& matrix) {
    for (const auto& row : matrix.m) {
        for (const float value : row) {
            if (!std::isfinite(value)) {
                return false;
            }
        }
    }
    return true;
}

ge3::Vector3 ExtractWorldPosition(const ge3::Matrix4x4& matrix) {
    return {matrix.m[3][0], matrix.m[3][1], matrix.m[3][2]};
}

float BasisLength(float x, float y, float z) {
    return std::sqrt(x * x + y * y + z * z);
}

ge3::Vector3 ExtractWorldScale(const ge3::Matrix4x4& matrix) {
    return {
        BasisLength(matrix.m[0][0], matrix.m[0][1], matrix.m[0][2]),
        BasisLength(matrix.m[1][0], matrix.m[1][1], matrix.m[1][2]),
        BasisLength(matrix.m[2][0], matrix.m[2][1], matrix.m[2][2]),
    };
}

} // namespace

void WeaponAttachment::Update(
    const WeaponAttachmentSettings& settings,
    const Skeleton* skeleton,
    const ge3::Matrix4x4& ownerWorldMatrix,
    uint32_t modelIndex,
    bool modelAvailable) {
    telemetry_ = {};
    telemetry_.modelIndex = modelIndex;
    if (!settings.enabled) {
        telemetry_.status = WeaponAttachmentStatus::kDisabled;
        return;
    }
    if (skeleton == nullptr) {
        telemetry_.status = WeaponAttachmentStatus::kMissingSkeleton;
        return;
    }

    if (socketBinding_.jointName != settings.jointName) {
        SetBoneSocketJoint(socketBinding_, settings.jointName);
    }
    socketBinding_.enabled = true;
    socketBinding_.scaleMode = settings.scaleMode;
    socketBinding_.localOffset = settings.socketOffset;
    socketBinding_.localOffset.rotate = ge3::Normalize(
        socketBinding_.localOffset.rotate);

    const BoneSocketPose socketPose = EvaluateBoneSocket(
        socketBinding_,
        *skeleton,
        ownerWorldMatrix);
    telemetry_.socketStatus = socketPose.status;
    telemetry_.sourceJointScale = socketPose.sourceJointScale;
    telemetry_.jointScaleRemoved = socketPose.jointScaleRemoved;
    if (!socketPose.IsValid()) {
        telemetry_.status = WeaponAttachmentStatus::kSocketUnavailable;
        return;
    }
    if (!IsFinite(socketPose.worldMatrix)) {
        telemetry_.status = WeaponAttachmentStatus::kInvalidWorldTransform;
        return;
    }
    if (!modelAvailable || modelIndex == UINT32_MAX) {
        telemetry_.status = WeaponAttachmentStatus::kModelUnavailable;
        return;
    }

    telemetry_.worldMatrix = socketPose.worldMatrix;
    telemetry_.worldPosition = ExtractWorldPosition(socketPose.worldMatrix);
    telemetry_.worldScale = ExtractWorldScale(socketPose.worldMatrix);
    telemetry_.status = WeaponAttachmentStatus::kActive;
}

void WeaponAttachment::Reset() noexcept {
    socketBinding_ = {};
    telemetry_ = {};
}

const char* WeaponAttachmentStatusName(
    WeaponAttachmentStatus status) noexcept {
    switch (status) {
    case WeaponAttachmentStatus::kDisabled:
        return "disabled";
    case WeaponAttachmentStatus::kMissingSkeleton:
        return "missing_skeleton";
    case WeaponAttachmentStatus::kSocketUnavailable:
        return "socket_unavailable";
    case WeaponAttachmentStatus::kInvalidWorldTransform:
        return "invalid_world_transform";
    case WeaponAttachmentStatus::kModelUnavailable:
        return "model_unavailable";
    case WeaponAttachmentStatus::kActive:
        return "active";
    }
    return "unknown";
}
