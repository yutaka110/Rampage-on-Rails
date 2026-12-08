#pragma once
#include <cstdint>
#include <string_view>

namespace RailHeavy {
inline bool IsWeapon(std::string_view id){return id=="short_mothership_heavy";}
inline bool IsProjectile(std::string_view id){return id=="enemy_mothership_heavy";}
inline constexpr int InterceptLocks=2;
inline constexpr float LockStackSeconds=.22f;
inline constexpr float FollowUpSpeedScale=.70f;
inline constexpr float PostPracticeSpeedScale=.97f;
// Keep the previous launch speed available if the slower shell cannot cross the cart's path.
inline constexpr float InterceptSpeedCeiling=24.0f;
inline float ProjectileSpeedScale(std::string_view actorId,std::string_view projectileId,uint64_t firedVolleys) {
    // The first volley has its own focus slow-motion. Later rounds give time to acquire two locks at full game speed.
    return firedVolleys>0 && IsWeapon(actorId) && IsProjectile(projectileId) ? FollowUpSpeedScale : 1.0f;
}
}
