#pragma once

#include "../terrain/RailPath.h"

#include <array>

namespace RailNeedlesRockfall {
inline constexpr char kMesh[] = "needles_rockfall";
inline constexpr float kGroundFootprint = .24f;

inline std::array<RailPathSample, 4> DustAnchors(const RailPath& path, float distance, float lateralOffset) {
    // Follow the foot of the debris fan along the shoulder.
    constexpr std::array<float, 4> kAlong{-.7f, 4.8f, 10.7f, 17.1f};
    constexpr std::array<float, 4> kAcross{-4.2f, -6.7f, -8.1f, -9.5f};
    std::array<RailPathSample, 4> anchors{};
    for (size_t i = 0; i < anchors.size(); ++i) {
        auto& anchor = anchors[i];
        anchor = path.Evaluate(distance + kAlong[i]);
        const float offset = lateralOffset + kAcross[i];
        anchor.position.x += anchor.right.x * offset;
        anchor.position.y += anchor.right.y * offset;
        anchor.position.z += anchor.right.z * offset;
    }
    return anchors;
}
}
