#pragma once

#include "utils/math/Vector.h"

namespace editor {

bool IntersectEditorGizmoRayPlane(
    const ge3::Vector3& rayOrigin, const ge3::Vector3& rayDirection,
    const ge3::Vector3& planePoint, const ge3::Vector3& planeNormal,
    ge3::Vector3* intersection, float* rayParameter = nullptr) noexcept;

bool ClosestEditorGizmoRayAxisParameter(
    const ge3::Vector3& rayOrigin, const ge3::Vector3& rayDirection,
    const ge3::Vector3& axisOrigin, const ge3::Vector3& axisDirection,
    float* axisParameter) noexcept;

ge3::Vector3 ProjectEditorGizmoWorldDeltaToBasis(
    const ge3::Vector3& worldDelta,
    const ge3::Vector3& axisX, const ge3::Vector3& axisY, const ge3::Vector3& axisZ) noexcept;

float EditorGizmoSignedAngle(
    const ge3::Vector3& before, const ge3::Vector3& after, const ge3::Vector3& normal) noexcept;

float SnapEditorGizmoValue(float value, float interval) noexcept;

} // namespace editor
