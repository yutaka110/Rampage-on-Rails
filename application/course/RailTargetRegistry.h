#pragma once

#include <vector>

#include "RailLockOnTypes.h"

class CourseSpawnRuntime;
class RailPath;
class RailVisualOcclusion;

struct RailTargetRegistryFrameInput {
    const CourseSpawnRuntime* spawnRuntime = nullptr;
    const RailPath* railPath = nullptr;
    float playerDistance = 0.0f;
    RailLockSettings settings{};
    ge3::Vector3 cameraPosition{};
    // 有効時は、レール上の前後差をカメラの向きに沿った距離へ切り替える。
    bool viewRelativeTargeting = false;
    ge3::Vector3 viewForward{0, 0, 1};
    const RailVisualOcclusion* visualOcclusion = nullptr;
};

// 各フレームのロック点と遮蔽情報を、照準補助とロック判定に提供する。
class RailTargetRegistry {
public:
    void Build(const RailTargetRegistryFrameInput& input);

    const std::vector<RailLockAnchor>& Anchors() const { return anchors_; }

private:
    std::vector<RailLockAnchor> anchors_;
};

