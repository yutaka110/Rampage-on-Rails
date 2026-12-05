#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace RailVeilLightning {
inline constexpr char Source[]="rear_veil_rail_lightning";
inline constexpr float LockSeconds=.48f;
inline constexpr float LockedWarningSeconds=.82f;
inline constexpr float FirstStrikeSeconds=LockSeconds+LockedWarningSeconds;
inline constexpr float StrikeInterval=.215f;
inline constexpr std::array<float,3> StrikeTimes{
    FirstStrikeSeconds, FirstStrikeSeconds+StrikeInterval, FirstStrikeSeconds+2*StrikeInterval};
inline constexpr std::array<float,3> StrikeLanes{-.46f,.48f,0.0f};
inline constexpr float CoreStart=.045f,CoreEnd=.285f;
inline constexpr float Clearance=StrikeTimes.back()+CoreEnd;
inline constexpr float RecoveryEnd=Clearance+1.005f,VisualEnd=RecoveryEnd+.25f;
inline constexpr float DeckHeight=-.38f,HalfDepth=1.25f;
inline constexpr float CruiseSpeed=36.45f;
inline constexpr float CameraWarningClearance=12.0f;
inline constexpr float CameraWarningHeight=7.8f;
inline constexpr float CameraWarningDownSlope=.28f;
inline constexpr float CameraWarningFovY=.872665f; // 50 degrees.
inline constexpr float CameraFollowLead=26.0f;
inline constexpr float CameraReturnSeconds=.88f, CameraCancelSeconds=.52f;

// A strike blocks the whole rail cross-section. StrikeLanes offset only the bolt art.
struct Footprint {
    float nearDistance, farDistance;

    bool Intersects(float a, float b) const {
        return (std::min)(a,b)<=farDistance && (std::max)(a,b)>=nearDistance;
    }
};

struct Chain {
    std::array<float,StrikeTimes.size()> positions{};
    float age=-1,previousDistance=0,previousSpeed=0;
    float cancelledAt=-1;
    uint8_t fired=0,hits=0,flashNow=0,hitNow=0;

    bool Visible()const{return age>=0 && age<VisualEnd && cancelledAt<0;}
    bool Locked()const{return age>=LockSeconds;}
    bool BeforeFirstStrike()const{return Visible() && !fired;}
    bool Threat()const{return fired && age<Clearance+.16f;}
    bool CounterOpen()const{return fired==7 && hits==0 && age>=Clearance && age<RecoveryEnd;}
    float LocalAge(size_t i)const{return age-StrikeTimes[i];}
    bool ShowsFootprint(size_t i)const{return Visible() && LocalAge(i)<CoreEnd;}
    Footprint Bounds(size_t i)const{return {positions[i]-HalfDepth,positions[i]+HalfDepth};}

    float CameraBlend() const {
        if (cancelledAt >= 0)
            return Ease(cancelledAt / LockSeconds) * (1.0f - Ease((age - cancelledAt) / CameraCancelSeconds));
        return Ease(age / LockSeconds) * (1.0f - Ease((age - Clearance) / CameraReturnSeconds));
    }

    float CameraRailDistance(float playerDistance) const {
        // Ease from the pullback into a slower chase while the strike footprints stay locked.
        constexpr float followFraction = .40f;
        constexpr float followEaseDistance = 4.5f;
        const float travelAfterLock = (std::max)(0.0f, playerDistance - aimSampleDistance_);
        const float easeTravel = (std::min)(travelAfterLock, followEaseDistance);
        const float followTravel = travelAfterLock - easeTravel + easeTravel * easeTravel / (2.0f * followEaseDistance);
        const float warningEye = Bounds(0).farDistance + CameraWarningClearance + followTravel * followFraction;
        const float followingEye = playerDistance + CameraFollowLead;
        // Stay ahead of both the warning and a cart that accelerates past it.
        constexpr float blendRange = 12.0f;
        const float overlap = (std::max)(0.0f, blendRange - std::abs(warningEye - followingEye));
        return (std::max)(warningEye, followingEye) + overlap * overlap / (4.0f * blendRange);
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
            age = (std::min)(cancelledAt + CameraCancelSeconds, age + dt);
            return;
        }
        if(!Visible() || dt<=0)return;
        const float oldAge=age;
        age+=dt;
        if(oldAge<LockSeconds) {
            const float sampleAge=(std::min)(age,LockSeconds);
            const float step=(std::clamp)((sampleAge-oldAge)/dt,0.0f,1.0f);
            Aim(std::lerp(previousDistance,distance,step),std::lerp(previousSpeed,speed,step),sampleAge);
        }
        for(size_t i=0;i<positions.size();++i) {
            const auto mask=uint8_t(1u<<i);
            const float strike=StrikeTimes[i];
            if(!(fired&mask) && age>=strike){fired|=mask;flashNow|=mask;}
            if(hits&mask)continue;
            const float first=(std::max)(oldAge,strike+CoreStart);
            const float last=(std::min)(age,strike+CoreEnd);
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
        const float reference=(std::clamp)(speed,CruiseSpeed,74.0f);
        // The nearest core intersects the forecast unbraked crossing.
        const float crossingAge=StrikeTimes.back()+.125f;
        const float nearest=distance+reference*(crossingAge-sampleAge);
        const float spacing=(std::clamp)(reference*.085f,3.05f,5.4f);
        for(size_t i=0;i<positions.size();++i)positions[i]=nearest+spacing*float(positions.size()-1-i);
    }
};
}
