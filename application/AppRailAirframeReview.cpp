#include <cstdint>
#include "AppRailAirframeReview.h"

#include <algorithm>

#include "course/CourseMeshRenderQueue.h"
#include "course/CourseSpawnRuntime.h"
#include "course/RailSceneryImpact.h"
#include "editor/EditorViewportCoordinateService.h"

namespace app {

std::optional<RailAirframeReviewAim> EvaluateRailAirframeReviewAim(
    std::uint32_t reviewMode,
    float reviewAge,
    const std::vector<CourseMeshRenderItem>& meshItems,
    const std::vector<CourseEnemyActor>& enemies,
    const ge3::Matrix4x4& viewProjection,
    uint32_t viewportWidth,
    uint32_t viewportHeight) {
    const char* wave = reviewMode == 2 ? "airframe-review-sniper" : "airframe-review-interceptor";
    for (const auto& item : meshItems) {
        if (!item.visible || !item.transformData || item.sourceActorId == 0) {
            continue;
        }
        const auto actor = std::find_if(enemies.begin(), enemies.end(), [&](const auto& candidate) {
            return candidate.actorId == item.sourceActorId;
        });
        if (actor == enemies.end() || actor->desc.waveId != wave || actor->desc.hitPoints <= 0.0f) {
            continue;
        }

        const ge3::Vector3 localPoint = reviewMode == 4 ? ge3::Vector3{1.70f, 0.1404f, -0.68f} : ge3::Vector3{};
        const ge3::Vector3 worldPoint = RailSceneryImpact::TransformPoint(localPoint, item.transformData->world, 1);
        editor::EditorViewportCoordinateService coordinates;
        coordinates.Update({
            {0.0f, 0.0f, static_cast<float>(viewportWidth), static_cast<float>(viewportHeight)},
            viewportWidth,
            viewportHeight,
            viewProjection,
        });
        const auto projected = coordinates.ProjectWorld(worldPoint);

        // メッシュ順で最初の対象を使う。画面内にあり、指定の時間帯に入ったときだけ発射する。
        return RailAirframeReviewAim{
            {projected.render.x, projected.render.y},
            projected.onscreen && projected.inDepth && reviewAge > 3.0f && reviewAge < 3.21f,
        };
    }
    return std::nullopt;
}

} // namespace app
