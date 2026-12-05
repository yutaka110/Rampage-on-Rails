#pragma once

#include "../terrain/RailPath.h"

#include <array>

namespace RailNeedlesRockfall {
inline constexpr char Mesh[] = "needles_rockfall";
inline constexpr float GroundFootprint = .24f;

inline std::array<RailPathSample, 4> DustAnchors(const RailPath& path, float distance, float lateralOffset) {
    // Follow the foot of the debris fan along the shoulder.
    constexpr std::array<float, 4> along{-.7f, 4.8f, 10.7f, 17.1f};
    constexpr std::array<float, 4> across{-4.2f, -6.7f, -8.1f, -9.5f};
    std::array<RailPathSample, 4> anchors{};
    for (size_t i = 0; i < anchors.size(); ++i) {
        auto& anchor = anchors[i];
        anchor = path.Evaluate(distance + along[i]);
        const float offset = lateralOffset + across[i];
        anchor.position.x += anchor.right.x * offset;
        anchor.position.y += anchor.right.y * offset;
        anchor.position.z += anchor.right.z * offset;
    }
    return anchors;
}
}
