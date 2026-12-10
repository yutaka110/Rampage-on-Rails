#include "RailAimState.h"

#include <algorithm>
#include <cmath>

namespace {
constexpr float kMinimumClipW = 0.00001f;
constexpr float kMinimumDirectionLengthSquared = 0.000001f;
constexpr float kHitDistanceTolerance = 0.001f;

bool Finite(float value) {
    return std::isfinite(value);
}

bool Finite(const ge3::Vector2& value) {
    return Finite(value.x) && Finite(value.y);
}

bool Finite(const ge3::Vector3& value) {
    return Finite(value.x) && Finite(value.y) && Finite(value.z);
}

bool Finite(const ge3::Matrix4x4& value) {
    for (uint32_t row = 0; row < 4; ++row) {
        for (uint32_t column = 0; column < 4; ++column) {
            if (!Finite(value.m[row][column])) {
                return false;
            }
        }
    }
    return true;
}

ge3::Vector3 TransformCoordinate(const ge3::Vector3& point, const ge3::Matrix4x4& matrix) {
    const auto [x, y, z, w] = ge3::TransformToClipSpace({point.x, point.y, point.z, 1.0f}, matrix);
    if (!Finite(w) || std::abs(w) <= kMinimumClipW) {
        return {NAN, NAN, NAN};
    }
    return {x / w, y / w, z / w};
}

ge3::Vector3 NormalizeDirection(const ge3::Vector3& value) {
    const float lengthSquared =
        value.x * value.x + value.y * value.y + value.z * value.z;
    if (!Finite(lengthSquared) || lengthSquared <= kMinimumDirectionLengthSquared) {
        return {NAN, NAN, NAN};
    }
    const float inverseLength = 1.0f / std::sqrt(lengthSquared);
    return {
        value.x * inverseLength,
        value.y * inverseLength,
        value.z * inverseLength};
}
} // namespace

RailAimScreenProjection ProjectRailAimPointToScreen(
    const ge3::Vector3& point,
    const ge3::Matrix4x4& viewProjection,
    uint32_t viewportWidth,
    uint32_t viewportHeight) {
    const auto [x, y, z, w] =
        ge3::TransformToClipSpace({point.x, point.y, point.z, 1.0f}, viewProjection);
    RailAimScreenProjection result{};
    if (w <= kMinimumClipW) {
        result.behind = true;
        return result;
    }
    const float ndcX = x / w;
    const float ndcY = y / w;
    result.depth = z / w;
    result.screen = {
        (ndcX * 0.5f + 0.5f) * static_cast<float>(viewportWidth),
        (1.0f - (ndcY * 0.5f + 0.5f)) * static_cast<float>(viewportHeight),
    };
    return result;
}

RailAimState BuildRailAimState(const RailAimRayBuildInput& input) {
    RailAimState result{};
    result.pixelPosition = input.pixelPosition;
    result.worldRayOrigin = input.gameplayCameraPosition;
    result.maxDistance = input.maxDistance;

    if (input.viewportWidth == 0 || input.viewportHeight == 0 ||
        !Finite(input.pixelPosition) || !Finite(input.gameplayCameraPosition) ||
        !Finite(input.gameplayViewProjection) || !Finite(input.maxDistance) ||
        input.maxDistance <= 0.0f) {
        return result;
    }

    const float width = static_cast<float>(input.viewportWidth);
    const float height = static_cast<float>(input.viewportHeight);
    const ge3::Vector2 clampedPixel{
        (std::clamp)(input.pixelPosition.x, 0.0f, width),
        (std::clamp)(input.pixelPosition.y, 0.0f, height)};
    result.pixelPosition = clampedPixel;
    result.normalizedPosition = {
        clampedPixel.x / width * 2.0f - 1.0f,
        1.0f - clampedPixel.y / height * 2.0f};

    const ge3::Matrix4x4 inverseViewProjection = ge3::Inverse(input.gameplayViewProjection);
    if (!Finite(inverseViewProjection)) {
        return result;
    }

    result.worldNearPoint = TransformCoordinate(
        {result.normalizedPosition.x, result.normalizedPosition.y, 0.0f},
        inverseViewProjection);
    result.worldFarPoint = TransformCoordinate(
        {result.normalizedPosition.x, result.normalizedPosition.y, 1.0f},
        inverseViewProjection);
    if (!Finite(result.worldNearPoint) || !Finite(result.worldFarPoint)) {
        return result;
    }

    result.worldRayDirection = NormalizeDirection(ge3::Vector3{
        result.worldFarPoint.x - result.worldRayOrigin.x,
        result.worldFarPoint.y - result.worldRayOrigin.y,
        result.worldFarPoint.z - result.worldRayOrigin.z});
    if (!Finite(result.worldRayDirection)) {
        return result;
    }

    result.worldAimPoint = {
        result.worldRayOrigin.x + result.worldRayDirection.x * result.maxDistance,
        result.worldRayOrigin.y + result.worldRayDirection.y * result.maxDistance,
        result.worldRayOrigin.z + result.worldRayDirection.z * result.maxDistance};
    result.aimDistance = result.maxDistance;
    result.valid = Finite(result.worldAimPoint);
    return result;
}

void ApplyRailAimHit(RailAimState& aim, const RailAimHit& hit) {
    aim.hasWorldHit = false;
    aim.hitKind = RailAimHitKind::None;
    aim.hitActorId = 0;
    aim.hitSourceIndex = UINT32_MAX;
    aim.worldAimNormal = {};
    aim.aimDistance = aim.maxDistance;
    if (aim.valid) {
        aim.worldAimPoint = {
            aim.worldRayOrigin.x + aim.worldRayDirection.x * aim.maxDistance,
            aim.worldRayOrigin.y + aim.worldRayDirection.y * aim.maxDistance,
            aim.worldRayOrigin.z + aim.worldRayDirection.z * aim.maxDistance};
    }

    if (!aim.valid || !hit.hit || hit.kind == RailAimHitKind::None ||
        !Finite(hit.position) || !Finite(hit.normal) || !Finite(hit.distance) ||
        hit.distance < 0.0f || hit.distance > aim.maxDistance + kHitDistanceTolerance) {
        return;
    }

    aim.worldAimPoint = hit.position;
    aim.worldAimNormal = hit.normal;
    aim.aimDistance = (std::clamp)(hit.distance, 0.0f, aim.maxDistance);
    aim.hitKind = hit.kind;
    aim.hitActorId = hit.actorId;
    aim.hitSourceIndex = hit.sourceIndex;
    aim.hasWorldHit = true;
}

const char* ToRailAimHitKindString(RailAimHitKind kind) {
    switch (kind) {
    case RailAimHitKind::None: return "None";
    case RailAimHitKind::Enemy: return "Enemy";
    case RailAimHitKind::Obstacle: return "Obstacle";
    case RailAimHitKind::TerrainPlacement: return "Terrain Placement";
    case RailAimHitKind::ProceduralTerrain: return "Procedural Terrain";
    }
    return "Unknown";
}
