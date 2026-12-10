#include <cstdint>
#include "AppRailWorldImpactReview.h"

#include <algorithm>

#include "course/CourseMeshRenderQueue.h"
#include "course/RailSceneryImpact.h"
#include "editor/EditorViewportCoordinateService.h"
#include "terrain/RailPath.h"

namespace app {

float RailWorldImpactReviewStartDistance(std::uint32_t reviewMode) {
    switch (reviewMode) {
    case 3:
        return 2260.0f;
    case 5:
        return 470.0f;
    case 6:
        return 620.0f;
    default:
        return 2210.0f;
    }
}

RailWorldImpactReviewAim EvaluateRailWorldImpactReviewAim(
    std::uint32_t reviewMode,
    float reviewAge,
    const RailPath& railPath,
    const std::vector<CourseMeshRenderItem>& meshItems,
    const ge3::Matrix4x4& viewProjection,
    uint32_t viewportWidth,
    uint32_t viewportHeight) {
    const float targetDistance = reviewMode == 3 ? 2320.0f : 2275.0f;
    float lateral = -9.0f;
    float vertical = 2.5f;
    if (reviewMode == 1 || reviewMode == 4) {
        lateral = -14.0f;
        vertical = -0.4f;
    } else if (reviewMode == 2) {
        lateral = -32.0f;
        vertical = 8.0f;
    }

    const RailPathSample sample = railPath.Evaluate(targetDistance);
    ge3::Vector3 target{
        (sample.position.x + sample.right.x * lateral) + sample.up.x * vertical,
        (sample.position.y + sample.right.y * lateral) + sample.up.y * vertical,
        (sample.position.z + sample.right.z * lateral) + sample.up.z * vertical,
    };

    // 指定メッシュの変換が取れればその照準点を使い、見つからなければレール基準の地点を使う。
    if (reviewMode == 5 || reviewMode == 6) {
        const char* meshName = reviewMode == 5 ? "blockout-exit-portal" : "blockout-spire-left";
        const auto mesh = std::find_if(meshItems.begin(), meshItems.end(), [&](const CourseMeshRenderItem& item) {
            return item.name == meshName && item.transformData;
        });
        if (mesh != meshItems.end()) {
            const ge3::Vector3 localPoint = reviewMode == 5 ? ge3::Vector3{0.75f, -0.30f, 0.0f} : ge3::Vector3{};
            target = RailSceneryImpact::TransformPoint(localPoint, mesh->transformData->world, 1);
        }
    }

    editor::EditorViewportCoordinateService coordinates;
    coordinates.Update({
        {0.0f, 0.0f, static_cast<float>(viewportWidth), static_cast<float>(viewportHeight)},
        viewportWidth,
        viewportHeight,
        viewProjection,
    });
    const auto projected = coordinates.ProjectWorld(target);
    const float fireEnd = reviewMode == 4 ? 1.70f : 0.60f;
    return {
        {projected.render.x, projected.render.y},
        projected.onscreen,
        projected.inDepth,
        projected.onscreen && projected.inDepth && reviewAge > 0.45f && reviewAge < fireEnd,
    };
}

} // namespace app
