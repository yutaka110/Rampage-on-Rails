#pragma once

#include <cstdint>
#include "utils/math/Vector.h"
#include <algorithm>
#include <cmath>

namespace RailCavernLightning {
inline constexpr char kActor[] = "cavern_lightning";
inline constexpr char kMesh[] = "cavern_lightning_hull";
inline constexpr char kProjectile[] = "enemy_cavern_lightning";
inline constexpr char kVisual[] = "visual_cavern_lightning";
inline constexpr std::int32_t kHullMaterialMode = 29;
inline constexpr ge3::Vector3 kMuzzle{0.0f, -.27f, -1.598f};
inline constexpr float kCoreUv = 162.0f;
inline constexpr float kWakeUv = 164.0f;
inline constexpr float kArcUv = 166.0f;
inline constexpr float kImpactUv = 168.0f;
inline constexpr float kPlasmaUv = 170.0f;
inline constexpr float kVortexUv = 172.0f;
inline constexpr float kFlightRimUv = 174.0f;
inline constexpr float kFlightRibbonUv = 176.0f;
inline constexpr float kFlightCrescentUv = 178.0f;
inline constexpr float kFlightBodyUv = 3500.0f;
inline constexpr float kVortexSeconds = .72f;
inline constexpr float kImpactSeconds = .70f;

// Matches the wedge sampled by RailLightningHeadEdge for the dark body and rim.
inline float FlightOutlineRadius(float angle, float phase) {
    const float x = std::cos(angle);
    const float y = std::sin(angle);
    const float planes = (std::max)({1.20f*x - 2.03f*y, 1.20f*x + 1.48f*y,
        -1.39f*x - .98f*y, -1.32f*x + 1.21f*y, -1.48f*x});
    return 1.0f / planes + .027f * std::sin(angle * 3.0f + phase) +
        .015f * std::sin(angle * 9.0f - phase * 1.3f);
}

inline float VortexProgress(float urgency, float attackLead, float warningLead) {
    const float lead = (std::max)({.05f, warningLead, attackLead});
    const float vortexLead = (std::min)(attackLead, kVortexSeconds);
    const float hold = attackLead - vortexLead;
    const float vortexWindow = (std::max)({.05f, warningLead, vortexLead});
    const float remaining = (1.0f - urgency) * lead - hold;
    return (std::clamp)(1.0f - remaining / vortexWindow, 0.0f, 1.0f);
}

inline float FlightHeat(float time, float seed) {
    return .78f + .15f * std::sin(time * 23.0f + seed * .64f) +
        .07f * std::sin(time * 46.0f + seed * 1.31f);
}
}
