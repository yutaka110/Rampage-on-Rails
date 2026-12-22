#pragma once
#include "PlayerHitboxSystem.h"
#include <algorithm>
#include <cmath>

namespace RailVeilRearBeam {
inline constexpr float kTrackingSeconds = 1.10f;
inline constexpr float kLockSeconds = .70f;
inline constexpr float kChargeSeconds = kTrackingSeconds + kLockSeconds;
inline constexpr float kFadeSeconds = .22f;
inline constexpr float kSpeed = 135.0f;
inline constexpr float kHalfWidth = 2.70f;
inline constexpr float kHalfHeight = 1.60f;

enum class Phase { kInactive, kTracking, kLocked, kFlash };
struct Events { bool locked=false, fired=false, hit=false, evaded=false; };

struct Frame {
    Phase phase = Phase::kInactive;
    ge3::Vector3 source{}; // Lateral offset, height and rail distance of the discharge socket.
    float height = 1.4f;
    float end = 0, front = 0, secondsToFire = 0, flashAge = 0;
    float launchWait = 0;
    float fadeAge = 0;
    bool contacted = false;
    bool firstChargeFrame = false;

    void Begin(float playerDistance, float playerHeight) {
        *this = {};
        phase = Phase::kTracking;
        height = playerHeight;
        // Cruising reaches the advancing front before this mark. A cart
        // that builds speed during the charge can get beyond it first.
        end = playerDistance + 36.45f * kChargeSeconds + 12.0f;
        firstChargeFrame = true;
        secondsToFire = kChargeSeconds;
    }

    bool Charging() const { return phase==Phase::kTracking || phase==Phase::kLocked; }
    float Fade() const { return 1-(std::min)(1.0f,fadeAge/kFadeSeconds); }

    ge3::Vector2 Center(float distance,ge3::Vector3 muzzle) const {
        // The short aperture taper joins the muzzle to the centerline.
        const float u=(std::clamp)((distance-muzzle.z)/14.0f,0.0f,1.0f);
        const float blend=u*u*(3-2*u);
        return {std::lerp(muzzle.x,0.0f,blend),std::lerp(muzzle.y,height,blend)};
    }

    ge3::Vector2 Center(float distance) const { return Center(distance,source); }

    void Launch(ge3::Vector3 muzzle) {
        phase=Phase::kFlash;
        source=muzzle;
        front=muzzle.z;
        secondsToFire=0;
    }

    bool Advance(float dt,const PlayerHitboxRuntimeState& player,float frameStart=0) {
        const float uncapped=front+dt*kSpeed;
        const float lastFront=front;
        const float untilEnd=(std::clamp)((end-lastFront)/kSpeed,0.0f,dt);
        flashAge+=dt;
        front=(std::min)(uncapped,end);
        fadeAge+=dt-untilEnd;
        if(contacted || untilEnd<=0 || !player.initialized || player.motionHistoryResetThisFrame)
            return false;

        // Solve the crossing against the moving cart before clamping the tip.
        // A cart beyond the fixed endpoint has escaped, including during a long frame.
        const float cartStart=std::lerp(player.previousDistance,player.distance,frameStart);
        const float separation=cartStart-lastFront;
        const float closing=(uncapped-lastFront)-(player.distance-cartStart);
        if(separation<0 || closing<=0 || separation>closing)return false;
        const float t=separation/closing;
        const float distance=std::lerp(lastFront,uncapped,t);
        if(distance>end)return false;
        const float motionT=std::lerp(frameStart,1.0f,t);
        const auto center=Center(distance);
        const float x=std::lerp(player.previousLateralOffset,player.lateralOffset,motionT)-center.x;
        const float y=std::lerp(player.previousVerticalOffset,player.verticalOffset,motionT)-center.y;
        const float outsideX=(std::max)(0.0f,std::abs(x)-kHalfWidth);
        const float outsideY=(std::max)(0.0f,std::abs(y)-kHalfHeight);
        contacted=std::hypot(outsideX,outsideY)<=player.hurtRadius;
        return contacted;
    }
};
}
