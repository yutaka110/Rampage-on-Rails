#pragma once

#include <cstdint>
#include "RailLockOnTypes.h"
#include <algorithm>
#include <cmath>
#include <span>

// Observes real lock tokens and accepted interception events. It never awards
// locks, destroys a projectile, or changes the combat damage rules.
class RailHeavyInterceptPresentation final {
public:
    enum class Step { kHidden, kAim, kHold, kRelease, kInFlight, kCounter, kHit, kMiss };
    static constexpr float kImpactScale=.10f, kImpactHoldSeconds=.035f, kImpactEndSeconds=.11f;
    void Reset(){*this={};}
    void ResetAttempt(){const bool intercepted=intercepted_;Reset();intercepted_=intercepted;}
    bool HasIntercepted()const{return intercepted_;}
    Step Current()const{return step_;}
    bool Visible()const{return step_!=Step::kHidden;}
    bool Defending()const{return step_>=Step::kAim && step_<=Step::kInFlight;}
    std::uint32_t Locks()const{return locks_;}
    uint64_t Projectile()const{return projectile_;}
    uint32_t Owner()const{return owner_;}
    float Age()const{return age_;}
    float SuccessAge()const{return successAge_;}
    ge3::Vector3 SuccessPoint()const{return successPoint_;}
    float Flash()const{return successPulse_?(std::clamp)(1-successAge_/.22f,0.0f,1.0f):0;}
    float SuccessOpacity()const{return successPulse_?(std::clamp)((.6f-successAge_)/.18f,0.0f,1.0f):0;}
    float TimeScale()const {
        if(successPulse_)return kImpactScale+(1-kImpactScale)*(std::clamp)((successAge_-kImpactHoldSeconds)/(kImpactEndSeconds-kImpactHoldSeconds),0.0f,1.0f);
        return 1;
    }
    void Begin(uint64_t projectile,uint32_t owner) {
        if(Defending() || !projectile || !owner || projectile==projectile_)return;
        projectile_=projectile;owner_=owner;locks_=0;age_=0;step_=Step::kAim;
    }
    void Advance(float realDt,bool live,bool ownerAlive,float counterRemaining,bool counterHit) {
        if(!std::isfinite(realDt) || realDt<=0)return; // pause/focus cannot age a prompt
        const float dt=(std::min)(realDt,.1f);
        age_+=dt;
        if(successPulse_) {successAge_+=dt;if(successAge_>.6f)successPulse_=false;}
        if(Defending() && (!live || !ownerAlive)) {step_=ownerAlive?Step::kMiss:Step::kHidden;age_=0;}
        if(step_==Step::kCounter) {
            if(!ownerAlive || counterHit){step_=counterHit?Step::kHit:Step::kHidden;age_=0;}
            else if(counterRemaining<=0 && successAge_>.1f)step_=Step::kHidden;
        }
        if((step_==Step::kHit && age_>1.2f) || (step_==Step::kMiss && age_>1.8f))step_=Step::kHidden;
    }
    bool ObserveInput(std::span<const RailLockToken> tokens,std::span<const RailLockToken> release,bool held) {
        if(!Defending())return false;
        const auto count=[this](std::span<const RailLockToken> list) {
            return std::uint32_t(std::count_if(list.begin(),list.end(),[this](const auto& t){
                return t.target.kind==RailLockTargetKind::kProjectile && t.target.projectileId==projectile_;
            }));
        };
        const auto previous=step_;
        // Preserve the firing state while actual lasers travel. Partial release
        // stays targetable, so another lock can finish the still-living shell.
        if(count(release)>=2){locks_=2;step_=Step::kInFlight;}
        else if(step_!=Step::kInFlight) {
            locks_=(std::min)(2u,count(tokens));
            step_=locks_>=2?Step::kRelease:held?Step::kHold:Step::kAim;
        }
        return step_==Step::kRelease && previous!=Step::kRelease;
    }
    bool Intercept(uint64_t projectile,uint32_t owner,ge3::Vector3 point={}) {
        if(!Defending() || projectile!=projectile_ || owner!=owner_)return false;
        intercepted_=true;step_=Step::kCounter;successAge_=0;age_=0;
        successPulse_=true;successPoint_=point;return true;
    }
private:
    Step step_=Step::kHidden;
    bool intercepted_=false;
    uint64_t projectile_=0;
    uint32_t owner_=0;
    std::uint32_t locks_=0;
    float age_=0,successAge_=0;
    bool successPulse_=false;
    ge3::Vector3 successPoint_{};
};

// Teach the common control on the early LOCK formation, before the boss adds
// interception. Visibility never blocks play or changes input/combat clocks.
class RailLockIntroPresentation final {
public:
    void Reset(){*this={};}
    bool Visible()const{return visible_;}
    bool Completed()const{return completed_;}
    std::uint32_t Locks()const{return locks_;}
    void Update(float dt,bool earlySection,bool targetVisible,std::uint32_t locks,bool fired) {
        if(!std::isfinite(dt) || dt<=0)return;
        locks_=locks;
        if(!earlySection){visible_=false;return;}
        if(fired && visible_) {completed_=true;successAge_=0;}
        else if(completed_)successAge_+=dt;
        visible_=completed_?successAge_<1.2f:targetVisible;
    }
private:
    bool visible_=false,completed_=false;
    std::uint32_t locks_=0;
    float successAge_=0;
};
