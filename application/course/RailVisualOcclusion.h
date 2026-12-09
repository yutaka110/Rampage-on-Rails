#pragma once

#include "utils/math/Vector.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <utility>

namespace rail_visual_occlusion {
// Only the closed interval [2%, 96%] of the sight segment can be occluded.
// On a hit, outT is the first intersection in that interval.
inline bool SegmentIntersectsAabb(
    const Vector3& start,
    const Vector3& end,
    const Vector3& minBounds,
    const Vector3& maxBounds,
    float& outT) {
    constexpr float kParallelAxisEpsilon = 0.00001f;
    const Vector3 direction{end.x - start.x, end.y - start.y, end.z - start.z};
    float tMin = 0.02f;
    float tMax = 0.96f;
    const auto testAxis = [&](float startValue, float dirValue, float minValue, float maxValue) {
        if (std::abs(dirValue) <= kParallelAxisEpsilon) {
            return startValue >= minValue && startValue <= maxValue;
        }
        const float inv = 1.0f / dirValue;
        float t1 = (minValue - startValue) * inv;
        float t2 = (maxValue - startValue) * inv;
        if (t1 > t2) {
            std::swap(t1, t2);
        }
        tMin = (std::max)(tMin, t1);
        tMax = (std::min)(tMax, t2);
        return tMin <= tMax;
    };

    if (!testAxis(start.x, direction.x, minBounds.x, maxBounds.x) ||
        !testAxis(start.y, direction.y, minBounds.y, maxBounds.y) ||
        !testAxis(start.z, direction.z, minBounds.z, maxBounds.z)) {
        return false;
    }
    outT = tMin;
    return true;
}
} // namespace rail_visual_occlusion

// A single gameplay frame's view of the rendered stone and terrain.
class RailVisualOcclusion final {
public:
    // The callback borrows the endpoints for the duration of the query.
    using Query = std::function<bool(const Vector3&, const Vector3&)>;

    explicit RailVisualOcclusion(Query query = {}, Vector3 eye = {})
        : query_(std::move(query)), eye_(eye) {}

    bool Blocked(const Vector3& eye, const Vector3& target) const { return query_ && query_(eye, target); }
    bool FromCamera(const Vector3& target) const { return Blocked(eye_, target); }

private:
    Query query_;
    Vector3 eye_;
};
