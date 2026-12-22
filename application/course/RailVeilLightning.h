#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace RailVeilLightning {
inline constexpr char kSource[]="rear_veil_rail_lightning";
inline constexpr float kLockSeconds=.48f;
inline constexpr float kLockedWarningSeconds=.82f;
inline constexpr float kFirstStrikeSeconds=kLockSeconds+kLockedWarningSeconds;
inline constexpr float kStrikeInterval=.215f;
inline constexpr std::array<float,3> kStrikeTimes{
    kFirstStrikeSeconds, kFirstStrikeSeconds+kStrikeInterval, kFirstStrikeSeconds+2*kStrikeInterval};
inline constexpr std::array<float,3> kStrikeLanes{-.46f,.48f,0.0f};
inline constexpr float kCoreStart=.045f,kCoreEnd=.285f;
inline constexpr float kClearance=kStrikeTimes.back()+kCoreEnd;
inline constexpr float kRecoveryEnd=kClearance+1.005f,kVisualEnd=kRecoveryEnd+.25f;
inline constexpr float kDeckHeight=-.38f,kHalfDepth=1.25f;
inline constexpr float kCruiseSpeed=36.45f;
inline constexpr float kCameraWarningClearance=12.0f;
inline constexpr float kCameraWarningHeight=7.8f;
inline constexpr float kCameraWarningDownSlope=.28f;
inline constexpr float kCameraWarningFovY=.872665f; // 50 degrees.
inline constexpr float kCameraFollowLead=26.0f;
inline constexpr float kCameraReturnSeconds=.88f, kCameraCancelSeconds=.52f;

// A strike blocks the whole rail cross-section. StrikeLanes offset only the bolt art.
struct Footprint {
    float nearDistance, farDistance;

    bool Intersects(float a, float b) const {
        return (std::min)(a,b)<=farDistance && (std::max)(a,b)>=nearDistance;
    }
};

struct Chain {
    std::array<float,kStrikeTimes.size()> positions{};
    float age=-1,previousDistance=0,previousSpeed=0;
    float cancelledAt=-1;
    uint8_t fired=0,hits=0,flashNow=0,hitNow=0;

    bool Visible()const{return age>=0 && age<kVisualEnd && cancelledAt<0;}
    bool Locked()const{return age>=kLockSeconds;}
    bool BeforeFirstStrike()const{return Visible() && !fired;}
    bool Threat()const{return fired && age<kClearance+.16f;}
    bool Cleared()const{return cancelledAt<0 && fired==7 && hits==0 && age>=kClearance;}
    bool CounterOpen()const{return Cleared() && age<kRecoveryEnd;}
    float LocalAge(size_t i)const{return age-kStrikeTimes[i];}
    bool ShowsFootprint(size_t i)const{return Visible() && LocalAge(i)<kCoreEnd;}
    Footprint Bounds(size_t i)const{return {positions[i]-kHalfDepth,positions[i]+kHalfDepth};}

    float CameraBlend() const {
        if (cancelledAt >= 0)
            return Ease(cancelledAt / kLockSeconds) * (1.0f - Ease((age - cancelledAt) / kCameraCancelSeconds));
        return Ease(age / kLockSeconds) * (1.0f - Ease((age - kClearance) / kCameraReturnSeconds));
    }

    float CameraRailDistance(float playerDistance) const {
        // Ease from the pullback into a slower chase while the strike footprints stay locked.
        constexpr float kFollowFraction = .40f;
        constexpr float kFollowEaseDistance = 4.5f;
        const float travelAfterLock = (std::max)(0.0f, playerDistance - aimSampleDistance_);
        const float easeTravel = (std::min)(travelAfterLock, kFollowEaseDistance);
        const float followTravel = travelAfterLock - easeTravel + easeTravel * easeTravel / (2.0f * kFollowEaseDistance);
        const float warningEye = Bounds(0).farDistance + kCameraWarningClearance + followTravel * kFollowFraction;
        const float followingEye = playerDistance + kCameraFollowLead;
        // Stay ahead of both the warning and a cart that accelerates past it.
        constexpr float kBlendRange = 12.0f;
        const float overlap = (std::max)(0.0f, kBlendRange - std::abs(warningEye - followingEye));
        return (std::max)(warningEye, followingEye) + overlap * overlap / (4.0f * kBlendRange);
    }

    void Begin(float distance,float speed) {
        *this={};age=0;previousDistance=distance;previousSpeed=speed;
        Aim(distance,speed,0);
    }

    void Cancel() {
        if (!Visible()) return;
        cancelledAt=age;
        fired=hits=flashNow=hitNow=0;
    }

    void Advance(float dt,float distance,float speed) {
        flashNow=hitNow=0;
        if (cancelledAt >= 0 && dt > 0.0f) {
            age = (std::min)(cancelledAt + kCameraCancelSeconds, age + dt);
            return;
        }
        if(!Visible() || dt<=0)return;
        const float oldAge=age;
        age+=dt;
        if(oldAge<kLockSeconds) {
            const float sampleAge=(std::min)(age,kLockSeconds);
            const float step=(std::clamp)((sampleAge-oldAge)/dt,0.0f,1.0f);
            Aim(std::lerp(previousDistance,distance,step),std::lerp(previousSpeed,speed,step),sampleAge);
        }
        for(size_t i=0;i<positions.size();++i) {
            const auto mask=uint8_t(1u<<i);
            const float strike=kStrikeTimes[i];
            if(!(fired&mask) && age>=strike){fired|=mask;flashNow|=mask;}
            if(hits&mask)continue;
            const float first=(std::max)(oldAge,strike+kCoreStart);
            const float last=(std::min)(age,strike+kCoreEnd);
            if(first>last)continue;
            const float a=std::lerp(previousDistance,distance,(first-oldAge)/dt);
            const float b=std::lerp(previousDistance,distance,(last-oldAge)/dt);
            if(Bounds(i).Intersects(a,b)) {
                hits|=mask;hitNow|=mask;
            }
        }
        previousDistance=distance;
        previousSpeed=speed;
    }

private:
    float aimSampleDistance_=0.0f;

    static float Ease(float time) {
        const float t = (std::clamp)(time, 0.0f, 1.0f);
        return t * t * (3.0f - 2.0f * t);
    }

    void Aim(float distance,float speed,float sampleAge) {
        aimSampleDistance_=distance;
        const float reference=(std::clamp)(speed,kCruiseSpeed,74.0f);
        // The nearest core intersects the forecast unbraked crossing.
        const float crossingAge=kStrikeTimes.back()+.125f;
        const float nearest=distance+reference*(crossingAge-sampleAge);
        const float spacing=(std::clamp)(reference*.085f,3.05f,5.4f);
        for(size_t i=0;i<positions.size();++i)positions[i]=nearest+spacing*float(positions.size()-1-i);
    }
};
}
