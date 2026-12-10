#pragma once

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
inline constexpr std::string_view BarricadeId="route_break_barricade";
inline constexpr std::string_view SlabId="route_arch_slab";
inline constexpr std::string_view ShelfSlabId="route_shelf_slab";
inline constexpr std::string_view RavineSlabId="crystal_ravine_fall";
inline constexpr float RavineFallLead=67.0f, RavineClearDelay=.58f;
using RailGroundBattery::ArchBatteryWave;
using RailGroundBattery::ShelfBatteryWave;
inline constexpr float ArchPlatformTop=-2.25f;
inline constexpr std::string_view SlabShotPrefix="slab-shot:";
inline constexpr float SlabTrigger=1689.0f;
inline constexpr float BoltLaunch=.12f, BoltImpact=.39f;
inline constexpr float SupportBreak=.64f, SlipSound=.85f, GroundImpact=1.63f;
inline constexpr float LandingDustDelay=.16f, LandingDustSeconds=1.40f;
inline constexpr float BarricadeHealth=72.0f;
inline constexpr float BarricadeDebrisSeconds=.78f;
inline constexpr float BarricadeBeaconHeight=5.16f, BarricadePostOffset=.46f;

inline bool IsBarricade(const CourseObstacleActor& actor) { return actor.desc.id==BarricadeId; }
inline bool IsShelf(const CourseObstacleActor& actor) { return actor.desc.id==ShelfSlabId; }
inline bool IsRavineSlab(const CourseObstacleActor& actor) { return actor.desc.id==RavineSlabId; }
inline bool IsSlab(const CourseObstacleActor& actor) { return actor.desc.id==SlabId || IsShelf(actor) || IsRavineSlab(actor); }
inline bool SlabBlocksCart(const CourseObstacleActor& actor) {
    return actor.age < GroundImpact + (IsRavineSlab(actor) ? RavineClearDelay : 0.0f);
}
inline bool IsRockfallBattery(std::string_view wave) { return wave==ArchBatteryWave || wave==ShelfBatteryWave; }

inline bool CarrierStrikesSlab(const CourseObstacleActor& actor) {
    // The original setpiece uses an empty payload. Later arches wait for a shot.
    return actor.desc.id == SlabId && actor.desc.payload.empty();
}

inline uint64_t SlabTriggerShot(const CourseObstacleActor& actor) {
    const std::string_view payload=actor.desc.payload;
    if(!payload.starts_with(SlabShotPrefix))return 0;
    uint64_t shot=0;
    const auto parsed=std::from_chars(payload.data()+SlabShotPrefix.size(),payload.data()+payload.size(),shot);
    return parsed.ec==std::errc{} && parsed.ptr==payload.data()+payload.size()?shot:0;
}

inline float SlabAdvance(const CourseObstacleActor& actor,float distance,float dt) {
    if(IsRavineSlab(actor))
        return actor.age > 0.0f || distance >= actor.desc.spawnDistance+actor.desc.distanceOffset-RavineFallLead ? dt : 0.0f;
    if(actor.age<=0 && (!CarrierStrikesSlab(actor) || distance<SlabTrigger))return 0;
    // The cart's shot breaks the support immediately. The carrier still uses
    // its authored anticipation, recoil and fall timing.
    if(IsShelf(actor))return 1.55f*dt;
    return SlabTriggerShot(actor)>0?1.50f*dt:dt;
}

inline bool SlabCanBeReleased(const CourseObstacleActor& actor) {
    return !IsRavineSlab(actor) && actor.age<BoltImpact && SlabTriggerShot(actor)==0;
}

inline void ReleaseSlab(CourseObstacleActor& actor,uint64_t shotId) {
    // The slab payload travels with the obstacle through checkpoint capture.
    actor.desc.payload=std::string(SlabShotPrefix)+std::to_string(shotId);
    actor.age=IsShelf(actor)?BoltImpact:SupportBreak-.001f;
}

inline void OpenBarricade(CourseObstacleActor& actor) {
    actor.desc.hitPoints=0;
    actor.desc.lifetime=BarricadeDebrisSeconds;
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
    constexpr float revolutionSeconds = 1.0f;
    const float cycles = age / revolutionSeconds + (side > 0.0f ? .5f : 0.0f);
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
    const float drop=Ramp(age,SupportBreak,GroundImpact);
    const float slide=IsRavineSlab(actor)?9.4f*Ease(age,GroundImpact+.17f,GroundImpact+RavineClearDelay):0.0f;
    return {{actor.desc.lateralOffset+slide,
        std::lerp(actor.desc.verticalOffset,actor.desc.halfExtents.y,drop*drop),
        actor.desc.spawnDistance+actor.desc.distanceOffset},0};
}

inline ge3::Vector3 Strike(const CourseObstacleActor& actor) {
    return {actor.desc.lateralOffset,actor.desc.verticalOffset-1.4f,
        actor.desc.spawnDistance+actor.desc.distanceOffset-actor.desc.halfExtents.z};
}

inline constexpr float ArchDistance=1755.0f;

inline float HeavyCharge(float distance,float age) {
    if(age>BoltLaunch)return 0;
    return .87f*Ease(distance,1660,SlabTrigger)+.13f*Ramp(age,0,BoltLaunch);
}

inline ge3::Vector3 HeavyGunRotation(const RailMothership::Frame& carrier,ge3::Vector3 target) {
    return RailMothership::WeaponLookRotation(RailMothership::WeaponLocalDirection(carrier,1,target));
}

inline ge3::Vector3 HeavyPassRotation(const RailMothership::Frame& carrier,const RailPath& path,ge3::Vector3 cartRail,
    ge3::Vector3 target,float age) {
    const auto archRotation=RailMothership::Scale(HeavyGunRotation(carrier,target),Ease(cartRail.z,1638,1666));
    const auto cartRotation=RailMothership::WeaponCartRotation(carrier,path,1,cartRail);
    return RailMothership::Mix(archRotation,cartRotation,Ease(age,BoltImpact+.16f,2.14f));
}

inline ge3::Vector3 HeavyGunLocal(ge3::Vector3 rotation,ge3::Vector3 point) {
    constexpr float scale=RailMothership::PartRadius[1];
    const auto gun=ge3::MakeAffineMatrix(ge3::Vector3{scale,scale,scale},rotation,RailMothership::WeaponMount(1));
    return {point.x*gun.m[0][0]+point.y*gun.m[1][0]+point.z*gun.m[2][0]+gun.m[3][0],
        point.x*gun.m[0][1]+point.y*gun.m[1][1]+point.z*gun.m[2][1]+gun.m[3][1],
        point.x*gun.m[0][2]+point.y*gun.m[1][2]+point.z*gun.m[2][2]+gun.m[3][2]};
}

inline ge3::Vector3 HeavyMuzzle(const RailMothership::Frame& carrier,ge3::Vector3 rotation,float recoil=0) {
    return carrier.World(HeavyGunLocal(rotation,
        RailTurret::MuzzleLocalAtPhase("carrier_heavy_turret",0,0,recoil)));
}

inline constexpr float FractureStart=.40f, FractureEnd=SupportBreak;

inline ge3::Vector3 LandingContact(const CourseObstacleActor& actor) {
    const auto slab=Stone(actor,GroundImpact);
    return {slab.rail.x,0,slab.rail.z};
}

inline SlabPose VisibleStone(const CourseObstacleActor& actor,float age) {
    return Stone(actor,age);
}

inline float ChipRelease(unsigned index) {return SupportBreak+.11f*float(index);}
inline constexpr float ChipFlight=.90f;
inline ge3::Vector3 CrossingChip(const CourseObstacleActor& actor,unsigned index,float age) {
    const float release=ChipRelease(index);
    const float t=Ramp(age,release,release+ChipFlight);
    const auto origin=VisibleStone(actor,release).rail;
    const float side=index%2==0?-1.0f:1.0f;
    return {origin.x+side*(4.7f+index*1.45f+.8f*t),
        std::lerp(origin.y-4.0f,.14f,t*t),
        origin.z-2.4f-.42f*index-.52f*t};
}
}
