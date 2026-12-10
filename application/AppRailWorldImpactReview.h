#pragma once

#include <cstdint>
#include <vector>

#include "utils/math/MathUtils.h"

class RailPath;
struct CourseMeshRenderItem;

namespace app {

struct RailWorldImpactReviewAim {
    ge3::Vector2 cursorPosition{};
    bool onscreen = false;
    bool inDepth = false;
    bool firePrimary = false;
};

// レビュー時間を進め始めるレール上の距離を返す。
float RailWorldImpactReviewStartDistance(std::uint32_t reviewMode);

// モードごとの衝突確認地点を投影し、照準と通常弾の入力を決める。
RailWorldImpactReviewAim EvaluateRailWorldImpactReviewAim(
    std::uint32_t reviewMode,
    float reviewAge,
    const RailPath& railPath,
    const std::vector<CourseMeshRenderItem>& meshItems,
    const ge3::Matrix4x4& viewProjection,
    uint32_t viewportWidth,
    uint32_t viewportHeight);

} // namespace app
