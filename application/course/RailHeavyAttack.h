#pragma once
#include <cstdint>
#include <string_view>

namespace RailHeavy {
inline bool IsWeapon(std::string_view id){return id=="short_mothership_heavy";}
inline bool IsProjectile(std::string_view id){return id=="enemy_mothership_heavy";}
inline constexpr std::int32_t kInterceptLocks=2;
inline constexpr float kLockStackSeconds=.22f;
inline constexpr float kFollowUpSpeedScale=.70f;
inline constexpr float kPostPracticeSpeedScale=.97f;
// Keep the previous launch speed available if the slower shell cannot cross the cart's path.
inline constexpr float kInterceptSpeedCeiling=24.0f;
inline float ProjectileSpeedScale(std::string_view actorId,std::string_view projectileId,uint64_t firedVolleys) {
    // The first volley has its own focus slow-motion. Later rounds give time to acquire two locks at full game speed.
    return firedVolleys>0 && IsWeapon(actorId) && IsProjectile(projectileId) ? kFollowUpSpeedScale : 1.0f;
}
}
