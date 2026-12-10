#pragma once

#include <cstdint>
#include <string_view>
#include "RailPulseShotPresentation.h"

// The carrier's rapid battery owns one admitted burst. These
// timings are shared by execution, the rotating barrel and the encounter rule.
namespace RailGatling {
inline constexpr std::int32_t kRounds = 24;
// A pulse can disperse the adjacent round in the same stream. The small
// contact volume compensates for 20 incoming rounds/s versus 12 pulses/s.
inline constexpr float kClashRadius = 3.5f;
inline constexpr float kPulseContactRadius = RailPulseShot::kContactRadius;
inline constexpr float kShotInterval = .05f;
inline constexpr float kMuzzleFlashSeconds = .044f;
inline constexpr float kBurstSeconds = (kRounds - 1) * kShotInterval;
// A fixed point along the incoming stream, separated from the gun itself.
inline constexpr float kGuardSampleSeconds = .60f;
// A newly emitted round can be intercepted individually. Once the stream
// clears the muzzle, a clash can spread to its adjacent round. This makes
// guarding the incoming stream more effective than camping the gun's face.
inline constexpr float kClashArmSeconds = .25f;
inline constexpr char kCavernWeapon[] = "cavern_gatling";
inline constexpr float kCavernShotInterval = .10f;
inline constexpr char kCavernRotorMesh[] = "gatling_turret_rotor";
inline constexpr ge3::Vector3 kCavernRotorMount{0.0f, -.27f, -.52f};
inline constexpr float kCavernRotorScale = .43f;
inline constexpr ge3::Vector3 kCavernMuzzle{0.0f, kCavernRotorMount.y, kCavernRotorMount.z - 2.25f * kCavernRotorScale};
inline bool IsWeapon(std::string_view actorAssetId) { return actorAssetId == "short_mothership_rapid"; }
inline bool UsesScheduledBurst(std::string_view actorAssetId) { return IsWeapon(actorAssetId) || actorAssetId == kCavernWeapon; }
inline bool IsProjectile(std::string_view definitionId) { return definitionId == "enemy_mothership_rapid"; }
}
