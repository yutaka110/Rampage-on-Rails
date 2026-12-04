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
    uint8_t fired=0,hits=0,flashNow=0,hitNow=0;

    bool Visible()const{return age>=0 && age<VisualEnd;}
    bool Locked()const{return age>=LockSeconds;}
    bool BeforeFirstStrike()const{return age>=0 && !fired;}
    bool Threat()const{return fired && age<Clearance+.16f;}
    bool CounterOpen()const{return fired==7 && hits==0 && age>=Clearance && age<RecoveryEnd;}
    float LocalAge(size_t i)const{return age-StrikeTimes[i];}
    bool ShowsFootprint(size_t i)const{return Visible() && LocalAge(i)<CoreEnd;}
    Footprint Bounds(size_t i)const{return {positions[i]-HalfDepth,positions[i]+HalfDepth};}

    void Begin(float distance,float speed) {
        *this={};age=0;previousDistance=distance;previousSpeed=speed;
        Aim(distance,speed,0);
    }

    void Advance(float dt,float distance,float speed) {
        flashNow=hitNow=0;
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
    void Aim(float distance,float speed,float sampleAge) {
        const float reference=(std::clamp)(speed,CruiseSpeed,74.0f);
        // The nearest core intersects the forecast unbraked crossing.
        const float crossingAge=StrikeTimes.back()+.125f;
        const float nearest=distance+reference*(crossingAge-sampleAge);
        const float spacing=(std::clamp)(reference*.085f,3.05f,5.4f);
        for(size_t i=0;i<positions.size();++i)positions[i]=nearest+spacing*float(positions.size()-1-i);
    }
};
}
