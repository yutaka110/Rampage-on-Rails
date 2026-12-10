#pragma once

#include <cstdint>

#include "utils/math/MathUtils.h"

struct FrameLoopState {
    ge3::Matrix4x4 viewMatrix{};
    ge3::Matrix4x4 projMatrix{};
    ge3::Matrix4x4 viewProjectionMatrix{};
    ge3::Vector3 cameraWorldPosition{};
    float deltaTime = 0.016f;
    uint32_t drawCount = 0;
};
