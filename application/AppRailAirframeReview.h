#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "utils/math/MathUtils.h"

struct CourseEnemyActor;
struct CourseMeshRenderItem;

namespace app {

struct RailAirframeReviewAim {
    ge3::Vector2 cursorPosition{};
    bool firePrimary = false;
};

// 機体レビューのモード2以上で、対象メッシュから照準位置と通常弾の入力を求める。
// 対象が見つからなければ、呼び出し側の入力をそのまま使う。
std::optional<RailAirframeReviewAim> EvaluateRailAirframeReviewAim(
    std::uint32_t reviewMode,
    float reviewAge,
    const std::vector<CourseMeshRenderItem>& meshItems,
    const std::vector<CourseEnemyActor>& enemies,
    const ge3::Matrix4x4& viewProjection,
    uint32_t viewportWidth,
    uint32_t viewportHeight);

} // namespace app
