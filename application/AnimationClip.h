#pragma once

#include <string>
#include <unordered_map>
#include <vector>

#include "utils/math/MathUtils.h"

template <typename TValue>
struct Keyframe {
    float time = 0.0f;
    TValue value{};
};

template <typename TValue>
struct AnimationCurve {
    std::vector<Keyframe<TValue>> keyframes;
};

struct NodeAnimation {
    AnimationCurve<ge3::Vector3> translate;
    AnimationCurve<ge3::Quaternion> rotate;
    AnimationCurve<ge3::Vector3> scale;
};

struct AnimationClip {
    float duration = 0.0f;
    std::unordered_map<std::string, NodeAnimation> nodeAnimations;
};

struct Animator {
    float time = 0.0f;
    float speed = 1.0f;
    bool playing = true;
    bool loop = true;

    void Update(float deltaTime, float duration);
};

AnimationClip LoadAnimationFile(
    const std::string& directoryPath,
    const std::string& filename);

ge3::Vector3 CalculateValue(
    const AnimationCurve<ge3::Vector3>& curve,
    float time,
    const ge3::Vector3& fallback);

ge3::Quaternion CalculateValue(
    const AnimationCurve<ge3::Quaternion>& curve,
    float time,
    const ge3::Quaternion& fallback);

ge3::Matrix4x4 MakeNodeAnimationMatrix(
    const NodeAnimation& nodeAnimation,
    float time);
