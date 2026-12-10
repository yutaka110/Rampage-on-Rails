#pragma once

#include <cstdint>

#include <algorithm>
#include <array>
#include <cmath>
#include <string_view>
#include "../terrain/RailPath.h"

// Blockout dimensions are in the same world units as the cart and terrain.
// Rendering, launch sockets and the reveal camera share this one contract.
namespace RailMothership {
inline constexpr std::array<std::string_view,2> kPartActorIds={"short_mothership_rapid","short_mothership_heavy"};
inline constexpr std::array<float,2> kPartLateral={-20.0f,20.0f};
inline constexpr std::array<float,2> kPartRadius={3.4f,3.8f};
inline constexpr float kPartHeight=18.0f;
inline constexpr float kPartMuzzleHeight=.32f;
inline constexpr ge3::Vector3 kReactorMount{0,-11.0f,-70.0f};
inline constexpr ge3::Vector3 WeaponMount(std::int32_t part) { return {kPartLateral[part],kReactorMount.y,kReactorMount.z}; }
// Measured from the cart; leave room for the rear camera inside the 92m gun ray.
inline constexpr float kPartForwardDistance=50.0f;
inline constexpr float kBattleStart=3350.0f;
inline std::int32_t PartIndex(std::string_view actor) {
    for(std::int32_t i=0;i<2;++i) if(actor==kPartActorIds[i]) return i;
    return -1;
}
inline bool IsCombatActor(std::string_view actor) {
    return actor=="short_mothership_core" || PartIndex(actor)>=0;
}
inline float Smooth(float value, float begin, float end) {
    const float t = (std::clamp)((value-begin)/(end-begin), 0.0f, 1.0f);
    return t*t*(3.0f-2.0f*t);
}
inline float GatlingPreviewAngle(float distance) {
    return 12.56637061436f*Smooth(distance,3260.0f,3304.0f);
}
inline float GatlingPreviewTraverse(float distance) {
    return Smooth(distance,3227.0f,3260.0f);
}
inline float RidgeVistaLift(float distance) {
    return 110.0f*Smooth(distance,2320,2440)*(1.0f-Smooth(distance,2680,2820));
}
inline ge3::Vector3 Add(ge3::Vector3 a, ge3::Vector3 b) { return {a.x+b.x,a.y+b.y,a.z+b.z}; }
inline ge3::Vector3 Scale(ge3::Vector3 a, float s) { return {a.x*s,a.y*s,a.z*s}; }
inline ge3::Vector3 Mix(ge3::Vector3 a, ge3::Vector3 b, float t) {
    return Add(Scale(a,1.0f-t),Scale(b,t));
}
inline constexpr float kHeight = 76.0f;
inline constexpr float kBayHeight = -9.5f;
inline constexpr float kBayLateral = 43.0f;
inline constexpr float kFlightDuration = 3.1f;
inline constexpr float kLaunchStagger = 0.22f;
inline constexpr float kFlybyDuration = 3.2f;
inline constexpr float kDeploymentBegin = 5.2f;
inline constexpr float kIntroductionDuration = 8.0f;
inline constexpr float kFlybyRearOffset = -130.0f;
inline constexpr float kEscortForwardOffset = 155.0f;
inline constexpr std::string_view kBridgeEscortWave="short-exit-guard";
inline constexpr std::string_view kBridgeLookoutWave="short-bridge-lookout";
inline constexpr float kBridgeLookoutPeelDistance=1890.0f;
inline constexpr float kBridgeEscortPeelDistance=2010.0f;
inline constexpr float kBridgeEscortLaunchStagger=.39f;
inline constexpr std::string_view kBridgeEscortPlacementPrefix="short-exit-guard-member-";
inline std::int32_t BridgeEscortSlot(std::string_view placement) {
    if (!placement.starts_with(kBridgeEscortPlacementPrefix) ||
        placement.size() != kBridgeEscortPlacementPrefix.size()+1 ||
        placement.back() < '0' || placement.back() > '7') return -1;
    return placement.back()-'0';
}
inline std::int32_t BridgeEscortLeadSlot(std::string_view placement) {
    const std::int32_t slot=BridgeEscortSlot(placement);
    return slot<3 ? slot : -1;
}
inline std::int32_t BridgeEscortReinforcementGroup(std::int32_t slot) {
    return slot<3 ? -1 : slot<6 ? 0 : 1;
}
inline float BridgeEscortArrivalDistance(std::string_view placement) {
    return BridgeEscortReinforcementGroup(BridgeEscortSlot(placement))==1 ? 2345.0f : 2225.0f;
}

struct Frame {
    bool visible = false;
    bool introductionActive = false;
    bool battleActive = false, battleDefeated = false;
    float battleHealth = 1.0f, battleCharge = 0.0f, battleDestruction = 0.0f;
    bool partsBattle = false, battleRepelled = false;
    std::array<float,2> partHealth{};
    std::array<float,2> partCharge{};
    std::uint32_t remainingParts = 0;
    float railDistance = 0.0f;
    float cameraWeight = 0.0f;
    float heroWeight = 0.0f;
    float launchGlow = 0.0f;
    float railVertical = kHeight;
    float deploymentDelay = 0.0f;
    ge3::Vector3 center{}, right{}, up{}, forward{}, cameraSubject{};
    ge3::Vector3 World(ge3::Vector3 local) const {
        return Add(center,Add(Scale(right,local.x),
            Add(Scale(up,local.y),Scale(forward,local.z))));
    }
    ge3::Vector3 Bay(uint32_t slot) const {
        return World({(slot&1u) ? kBayLateral : -kBayLateral,kBayHeight,0.0f});
    }
};

inline Frame ArchFiringFrame(const RailPath& rail,float archDistance) {
    Frame result;
    result.visible=true;
    result.railDistance=archDistance+133.0f;
    result.railVertical=50.0f;
    const auto sample=rail.EvaluateExtended(result.railDistance);
    result.right=sample.right;result.up=sample.up;result.forward=sample.tangent;
    result.center=Add(sample.position,Add(Scale(sample.right,21.0f),Scale(sample.up,result.railVertical)));
    return result;
}

inline void ApplyArchFlight(Frame& frame,const RailPath& rail,float distance,float archDistance) {
    const auto ease=[](float u) {
        const float t=(std::clamp)(u,0.0f,1.0f);
        return t*t*t*(10.0f+t*(-15.0f+6.0f*t));
    };
    const float approach=ease((distance-(archDistance-295.0f))/188.0f);
    const float leave=ease((distance-(archDistance+20.0f))/215.0f);
    const float weight=approach*(1-leave);
    if(weight<=0)return;
    const auto firing=ArchFiringFrame(rail,archDistance);
    const auto unit=[](ge3::Vector3 v,ge3::Vector3 fallback) {
        const float length=std::hypot(v.x,v.y,v.z);
        return length>.0001f?Scale(v,1/length):fallback;
    };
    const auto cross=[](ge3::Vector3 a,ge3::Vector3 b) {
        return ge3::Vector3{a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};
    };
    frame.center=Mix(frame.center,firing.center,weight);
    frame.railDistance=std::lerp(frame.railDistance,firing.railDistance,weight);
    frame.railVertical=std::lerp(frame.railVertical,firing.railVertical,weight);
    frame.forward=unit(Mix(frame.forward,firing.forward,weight),firing.forward);
    frame.right=unit(cross(Mix(frame.up,firing.up,weight),frame.forward),firing.right);
    frame.up=cross(frame.forward,frame.right);
}

inline void ApplyOpeningCombatClearance(Frame& frame,float distance,float elapsed) {
    const float clear=Smooth(elapsed,1.8f,4.5f)*(1-Smooth(distance,1250,1410));
    const ge3::Vector3 offset=Add(Scale(frame.right,-46.0f*clear),
        Add(Scale(frame.up,68.0f*clear),Scale(frame.forward,82.0f*clear)));
    frame.center=Add(frame.center,offset);
    frame.railVertical+=68.0f*clear;
    frame.railDistance+=82.0f*clear;
}

inline ge3::Vector3 WeaponLocalDirection(const Frame& carrier,std::int32_t part,ge3::Vector3 target) {
    const auto mount=carrier.World(WeaponMount(part));
    const ge3::Vector3 delta{target.x-mount.x,target.y-mount.y,target.z-mount.z};
    const auto dot=[&](ge3::Vector3 axis){return delta.x*axis.x+delta.y*axis.y+delta.z*axis.z;};
    return {dot(carrier.right),dot(carrier.up),dot(carrier.forward)};
}

inline ge3::Vector3 WeaponLookRotation(ge3::Vector3 localDirection) {
    return {std::atan2(localDirection.y,std::hypot(localDirection.x,localDirection.z)),
        std::atan2(-localDirection.x,-localDirection.z),0};
}

inline ge3::Vector3 WeaponCartRotation(const Frame& carrier,const RailPath& rail,std::int32_t part,ge3::Vector3 cartRail) {
    const auto cart=rail.Evaluate(cartRail.z);
    const auto world=Add(cart.position,Add(Scale(cart.right,cartRail.x),Scale(cart.up,cartRail.y)));
    auto local=WeaponLocalDirection(carrier,part,world);
    local.y-=kPartMuzzleHeight*kPartRadius[part];
    // Match the live turret's rail-relative aim before the battle takes over.
    const ge3::Vector3 liveDirection{cartRail.x-kPartLateral[part],
        cartRail.y-kPartHeight-kPartMuzzleHeight*kPartRadius[part],-kPartForwardDistance};
    const auto rotation=WeaponLookRotation(Mix(local,liveDirection,Smooth(cartRail.z,3290,3340)));
    return {(std::clamp)(rotation.x,-.52f,.20f),(std::clamp)(rotation.y,-.55f,.55f),0};
}

class Reveal final {
public:
    void Reset() { *this = {}; }
    const Frame& Update(float dt, float distance, float outdoorEnd,
            const RailPath& rail, bool enabled, bool preserveCourseView=false,float firingArchDistance=-1) {
        if (!enabled || rail.Length() <= 0.0f) { Reset(); return frame_; }
        if (distance+25.0f < previousDistance_) Reset();
        previousDistance_ = distance;
        dt = std::isfinite(dt) ? (std::clamp)(dt,0.0f,0.25f) : 0.0f;
        // The exit crossing owns this one-shot introduction, including when
        // an older group is still alive. The host protects combat during it.
        if (!begun_ && dt>0.0f && distance>=outdoorEnd) {
            begun_ = true;
            // A late checkpoint resumes the escort/boss, never the exit flyby
            // or its camera lock and temporary invulnerability.
            if(distance>outdoorEnd+240.0f) elapsed_=kIntroductionDuration;
        }
        if (begun_) elapsed_ += dt;
        frame_ = {};
        frame_.visible = begun_;
        frame_.introductionActive=begun_ && elapsed_<kIntroductionDuration;
        const float t=(std::clamp)(elapsed_/kFlybyDuration,0.0f,1.0f);
        // Fast rear approach, horizontal overtake, then zero relative velocity
        // at the existing forward escort position (C1 at the handoff).
        const float progress=t*(1.25f+t*(0.5f-0.75f*t));
        const float forward=kFlybyRearOffset+(kEscortForwardOffset-kFlybyRearOffset)*progress;
        frame_.railDistance = distance+forward;
        const auto sample = rail.EvaluateExtended(frame_.railDistance);
        frame_.right=sample.right; frame_.up=sample.up; frame_.forward=sample.tangent;
        const float flightAltitude=rail.EvaluateExtended(outdoorEnd).position.y+kHeight+RidgeVistaLift(distance);
        // Constant WORLD altitude: no downward slide or terrain-following bob
        // may turn this pass into a ship falling from the sky.
        frame_.railVertical=(flightAltitude-sample.position.y)/(std::max)(sample.up.y,0.1f);
        frame_.center=Add(sample.position,Scale(sample.up,frame_.railVertical));
        if(preserveCourseView)ApplyOpeningCombatClearance(frame_,distance,elapsed_);
        if(firingArchDistance>0)ApplyArchFlight(frame_,rail,distance,firingArchDistance);
        frame_.deploymentDelay=(std::max)(0.0f,kDeploymentBegin-elapsed_);
        frame_.launchGlow=0.35f+0.65f*Smooth(elapsed_,kFlybyDuration-0.5f,kFlybyDuration+0.3f);
        // Take attention immediately at the exit, hold the ship's reveal,
        // then return while its first drones descend toward the combat lane.
        const float desired=begun_ ? Smooth(elapsed_,0.0f,0.65f)*
            (1.0f-Smooth(elapsed_,kDeploymentBegin,kIntroductionDuration-0.5f))*0.96f : 0.0f;
        weight_ += (desired-weight_)*(1.0f-std::exp(-dt*4.5f));
        frame_.cameraWeight=weight_;
        frame_.heroWeight=begun_ ? Smooth(elapsed_,0.8f,2.3f)*
            (1.0f-Smooth(elapsed_,kDeploymentBegin,kIntroductionDuration-0.5f)) : 0.0f;
        const auto ahead=rail.EvaluateExtended(distance+65.0f);
        const auto player=rail.EvaluateExtended(distance);
        // Do not swivel behind the cart or look straight up as the ship passes.
        const auto subject=Add(frame_.World({0,kBayHeight*(1.0f-frame_.heroWeight),0}),
            Scale(player.tangent,(std::max)(0.0f,80.0f-forward)));
        frame_.cameraSubject=Mix(subject,Add(ahead.position,Scale(ahead.up,12.0f)),
            Smooth(elapsed_,kDeploymentBegin,kIntroductionDuration-0.5f));
        // The six-beat course owns the vista. Keep deployment timing and the
        // escort flight, without steering away from the rail and its landmarks.
        if(preserveCourseView) {
            frame_.cameraWeight=0;frame_.heroWeight=0;
            // The firing route owns the ship pose when the arch is present.
            if(firingArchDistance<=0) {
                const float climb=110.0f*Smooth(distance,1530,1640)*(1.0f-Smooth(distance,1830,1990));
                frame_.railVertical+=climb;
                frame_.center=Add(frame_.center,Scale(frame_.up,climb));
            }
        }
        return frame_;
    }
    const Frame& Current() const { return frame_; }
private:
    Frame frame_{};
    float elapsed_=0.0f, weight_=0.0f, previousDistance_=0.0f;
    bool begun_=false;
};

// Saved as part of the actor checkpoint so a retry cannot repeat its launch.
struct Deployment {
    bool initialized=false, finished=false;
    float elapsed=0.0f, delay=0.0f;
    float launchDistance=0.0f, launchLateral=0.0f, launchVertical=0.0f;
    float forward=55.0f, lateral=0.0f, vertical=8.0f;
};
struct Flight {
    float distance=0.0f, lateral=0.0f, vertical=0.0f;
    ge3::Vector3 rotation{};
    bool released=false;
};
inline Flight Evaluate(const Deployment& launch,float playerDistance,bool bridgeEscort=false,bool bridgeLead=false) {
    const float age=(std::max)(0.0f,launch.elapsed-launch.delay);
    const float duration=bridgeEscort?(bridgeLead?.84f:1.38f):kFlightDuration;
    const float t=(std::clamp)(age/duration,0.0f,1.0f);
    // Accelerate away from the bay, then brake into the authored combat slot.
    const float p=t*t*t*(10.0f+t*(-15.0f+6.0f*t));
    const float side=launch.launchLateral<0.0f ? -1.0f : 1.0f;
    Flight flight;
    if(bridgeEscort) {
        const float descent=Smooth(t,0.0f,bridgeLead?.78f:.86f);
        const float turn=std::sin(t*3.14159265f);
        flight.distance=std::lerp(launch.launchDistance,playerDistance+launch.forward,p);
        flight.lateral=std::lerp(launch.launchLateral,launch.lateral,p)-(bridgeLead?4.0f:7.0f)*turn;
        flight.vertical=std::lerp(launch.launchVertical,launch.vertical,descent);
        flight.rotation={-.36f*turn,.24f*turn,.48f*turn};
        flight.released=t>=1.0f;
        return flight;
    }
    flight.distance=launch.launchDistance*(1-p)+(playerDistance+launch.forward)*p;
    flight.lateral=launch.launchLateral*(1-p)+launch.lateral*p+side*5.0f*std::sin(t*3.14159265f);
    flight.vertical=launch.launchVertical*(1-p)+launch.vertical*p;
    flight.rotation={-0.20f*std::sin(t*3.14159265f),
        0.40f*side*std::sin(t*3.14159265f),-0.32f*side*std::sin(t*3.14159265f)};
    flight.released=t>=1.0f;
    return flight;
}
}
