#pragma once

#include <cstdint>

#include "CourseSpawnRuntime.h"
#include "RailGroundBatteryAttack.h"
#include "RailMothershipPresentation.h"
#include "utils/math/MathUtils.h"
#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <numbers>
#include <string_view>

namespace RailRouteHazards {
inline constexpr std::string_view kBarricadeId="route_break_barricade";
inline constexpr std::string_view kSlabId="route_arch_slab";
inline constexpr std::string_view kShelfSlabId="route_shelf_slab";
inline constexpr std::string_view kRavineSlabId="crystal_ravine_fall";
inline constexpr float kRavineFallLead=67.0f, kRavineClearDelay=.58f;
using RailGroundBattery::kArchBatteryWave;
using RailGroundBattery::kShelfBatteryWave;
inline constexpr float kArchPlatformTop=-2.25f;
inline constexpr std::string_view kSlabShotPrefix="slab-shot:";
inline constexpr float kSlabTrigger=1689.0f;
inline constexpr float kBoltLaunch=.12f, kBoltImpact=.39f;
inline constexpr float kSupportBreak=.64f, kSlipSound=.85f, kGroundImpact=1.63f;
inline constexpr float kLandingDustDelay=.16f, kLandingDustSeconds=1.40f;
inline constexpr float kBarricadeHealth=72.0f;
inline constexpr float kBarricadeDebrisSeconds=.78f;
inline constexpr float kBarricadeBeaconHeight=5.16f, kBarricadePostOffset=.46f;

inline bool IsBarricade(const CourseObstacleActor& actor) { return actor.desc.id==kBarricadeId; }
inline bool IsShelf(const CourseObstacleActor& actor) { return actor.desc.id==kShelfSlabId; }
inline bool IsRavineSlab(const CourseObstacleActor& actor) { return actor.desc.id==kRavineSlabId; }
inline bool IsSlab(const CourseObstacleActor& actor) { return actor.desc.id==kSlabId || IsShelf(actor) || IsRavineSlab(actor); }
inline bool SlabBlocksCart(const CourseObstacleActor& actor) {
    return actor.age < kGroundImpact + (IsRavineSlab(actor) ? kRavineClearDelay : 0.0f);
}
inline bool IsRockfallBattery(std::string_view wave) { return wave==kArchBatteryWave || wave==kShelfBatteryWave; }

inline bool CarrierStrikesSlab(const CourseObstacleActor& actor) {
    // The original setpiece uses an empty payload. Later arches wait for a shot.
    return actor.desc.id == kSlabId && actor.desc.payload.empty();
}

inline uint64_t SlabTriggerShot(const CourseObstacleActor& actor) {
    const std::string_view payload=actor.desc.payload;
    if(!payload.starts_with(kSlabShotPrefix))return 0;
    uint64_t shot=0;
    const auto parsed=std::from_chars(payload.data()+kSlabShotPrefix.size(),payload.data()+payload.size(),shot);
    return parsed.ec==std::errc{} && parsed.ptr==payload.data()+payload.size()?shot:0;
}

inline float SlabAdvance(const CourseObstacleActor& actor,float distance,float dt) {
    if(IsRavineSlab(actor))
        return actor.age > 0.0f || distance >= actor.desc.spawnDistance+actor.desc.distanceOffset-kRavineFallLead ? dt : 0.0f;
    if(actor.age<=0 && (!CarrierStrikesSlab(actor) || distance<kSlabTrigger))return 0;
    // The cart's shot breaks the support immediately. The carrier still uses
    // its authored anticipation, recoil and fall timing.
    if(IsShelf(actor))return 1.55f*dt;
    return SlabTriggerShot(actor)>0?1.50f*dt:dt;
}

inline bool SlabCanBeReleased(const CourseObstacleActor& actor) {
    return !IsRavineSlab(actor) && actor.age<kBoltImpact && SlabTriggerShot(actor)==0;
}

inline void ReleaseSlab(CourseObstacleActor& actor,uint64_t shotId) {
    // The slab payload travels with the obstacle through checkpoint capture.
    actor.desc.payload=std::string(kSlabShotPrefix)+std::to_string(shotId);
    actor.age=IsShelf(actor)?kBoltImpact:kSupportBreak-.001f;
}

inline void OpenBarricade(CourseObstacleActor& actor) {
    actor.desc.hitPoints=0;
    actor.desc.lifetime=kBarricadeDebrisSeconds;
    actor.age=0;
}

inline float Ramp(float time,float start,float end) {
    return (std::clamp)((time-start)/(end-start),0.0f,1.0f);
}

inline float Ease(float time,float start,float end) {
    const float u=Ramp(time,start,end);
    return u*u*(3-2*u);
}

struct BarricadeBeaconSweep {
    ge3::Vector3 direction{}; // Track-local, with -Z toward the approaching cart.
    float panelCenter = 0.0f;
    float panelStrength = 0.0f;
};

inline BarricadeBeaconSweep SampleBarricadeBeacon(float age, float side) {
    constexpr float kRevolutionSeconds = 1.0f;
    const float cycles = age / kRevolutionSeconds + (side > 0.0f ? .5f : 0.0f);
    const float phase = cycles - std::floor(cycles);
    const float angle = phase * (2.0f * std::numbers::pi_v<float>);
    return {{std::cos(angle), 0.0f, -std::sin(angle)},
        side * std::lerp(1.16f, -1.14f, Ramp(phase, .04f, .52f)),
        Ease(phase, .04f, .16f) * (1.0f - Ease(phase, .38f, .52f))};
}

struct SlabPose {
    ge3::Vector3 rail{}; // lateral, vertical, distance
    float roll=0;
};

inline SlabPose Stone(const CourseObstacleActor& actor,float age) {
    const float drop=Ramp(age,kSupportBreak,kGroundImpact);
    const float slide=IsRavineSlab(actor)?9.4f*Ease(age,kGroundImpact+.17f,kGroundImpact+kRavineClearDelay):0.0f;
    return {{actor.desc.lateralOffset+slide,
        std::lerp(actor.desc.verticalOffset,actor.desc.halfExtents.y,drop*drop),
        actor.desc.spawnDistance+actor.desc.distanceOffset},0};
}

inline ge3::Vector3 Strike(const CourseObstacleActor& actor) {
    return {actor.desc.lateralOffset,actor.desc.verticalOffset-1.4f,
        actor.desc.spawnDistance+actor.desc.distanceOffset-actor.desc.halfExtents.z};
}

inline constexpr float kArchDistance=1755.0f;

inline float HeavyCharge(float distance,float age) {
    if(age>kBoltLaunch)return 0;
    return .87f*Ease(distance,1660,kSlabTrigger)+.13f*Ramp(age,0,kBoltLaunch);
}

inline ge3::Vector3 HeavyGunRotation(const RailMothership::Frame& carrier,ge3::Vector3 target) {
    return RailMothership::WeaponLookRotation(RailMothership::WeaponLocalDirection(carrier,1,target));
}

inline ge3::Vector3 HeavyPassRotation(const RailMothership::Frame& carrier,const RailPath& path,ge3::Vector3 cartRail,
    ge3::Vector3 target,float age) {
    const auto archRotation=RailMothership::Scale(HeavyGunRotation(carrier,target),Ease(cartRail.z,1638,1666));
    const auto cartRotation=RailMothership::WeaponCartRotation(carrier,path,1,cartRail);
    return RailMothership::Mix(archRotation,cartRotation,Ease(age,kBoltImpact+.16f,2.14f));
}

inline ge3::Vector3 HeavyGunLocal(ge3::Vector3 rotation,ge3::Vector3 point) {
    constexpr float kScale=RailMothership::kPartRadius[1];
    const auto gun=ge3::MakeAffineMatrix(ge3::Vector3{kScale,kScale,kScale},rotation,RailMothership::WeaponMount(1));
    return {point.x*gun.m[0][0]+point.y*gun.m[1][0]+point.z*gun.m[2][0]+gun.m[3][0],
        point.x*gun.m[0][1]+point.y*gun.m[1][1]+point.z*gun.m[2][1]+gun.m[3][1],
        point.x*gun.m[0][2]+point.y*gun.m[1][2]+point.z*gun.m[2][2]+gun.m[3][2]};
}

inline ge3::Vector3 HeavyMuzzle(const RailMothership::Frame& carrier,ge3::Vector3 rotation,float recoil=0) {
    return carrier.World(HeavyGunLocal(rotation,
        RailTurret::MuzzleLocalAtPhase("carrier_heavy_turret",0,0,recoil)));
}

inline constexpr float kFractureStart=.40f, kFractureEnd=kSupportBreak;

inline ge3::Vector3 LandingContact(const CourseObstacleActor& actor) {
    const auto slab=Stone(actor,kGroundImpact);
    return {slab.rail.x,0,slab.rail.z};
}

inline SlabPose VisibleStone(const CourseObstacleActor& actor,float age) {
    return Stone(actor,age);
}

inline float ChipRelease(std::uint32_t index) {return kSupportBreak+.11f*float(index);}
inline constexpr float kChipFlight=.90f;
inline ge3::Vector3 CrossingChip(const CourseObstacleActor& actor,std::uint32_t index,float age) {
    const float release=ChipRelease(index);
    const float t=Ramp(age,release,release+kChipFlight);
    const auto origin=VisibleStone(actor,release).rail;
    const float side=index%2==0?-1.0f:1.0f;
    return {origin.x+side*(4.7f+index*1.45f+.8f*t),
        std::lerp(origin.y-4.0f,.14f,t*t),
        origin.z-2.4f-.42f*index-.52f*t};
}
}
