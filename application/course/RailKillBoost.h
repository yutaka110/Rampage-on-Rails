#pragma once
#include "EnemyCombatSystem.h"
#include "RailBoostLaunch.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <unordered_set>

// A flyby can protect enemies without taking the player's controls. Reward
// activation follows player control, independently of enemy-fire/camera cues.
struct RailKillBoostControlInput final {
    bool gameplayActive=false,playerInputEnabled=false,vehicleMounted=false;
    bool startupBlocked=true,previewOwnsRail=false;
    bool AllowsActivation()const {
        return gameplayActive && playerInputEnabled && vehicleMounted && !startupBlocked && !previewOwnsRail;
    }
};

// Run-owned reward state, copied with the speed director for both checkpoint
// retry and future travel. Rendering never increments charge or starts a boost.
class RailKillBoost final {
public:
    static constexpr std::uint32_t kRequiredKills=6;
    static constexpr float kSpinSeconds=RailBoostLaunch::kSpinSeconds,kHoldSeconds=1.65f,kReleaseSeconds=.70f;
    static constexpr float kAccelerationSeconds=.20f;
    static constexpr float kLaunchFraction=.95f;
    static constexpr float kTurnEndSeconds=RailBoostLaunch::kTurnEndSeconds,kAngularRampSeconds=RailBoostLaunch::kAngularRampSeconds;
    static constexpr float kMaximumLift=RailBoostLaunch::kMaximumLift,kLandingCompression=RailBoostLaunch::kLandingCompression;
    static constexpr float kIgnitionLeadSeconds=RailBoostLaunch::kIgnitionLeadSeconds,kKillConfirmationSeconds=.16f;
    static constexpr float kTotalSeconds=kSpinSeconds+kHoldSeconds+kReleaseSeconds;
    static constexpr float kMaximumMultiplier=1.40f;
    static constexpr float kKillExtensionSeconds=.35f;
    static constexpr float kMaximumSeconds=kTotalSeconds+.70f;
    static constexpr float kMaximumHoldRemaining=kMaximumSeconds-kReleaseSeconds;
    void Reset(){*this=RailKillBoost{};}
    bool ObserveDefeat(const EnemyCombatEvent& event) {
        if(event.kind!=EnemyCombatEventKind::kDefeated || !event.actorId || !event.shotId ||
            event.feedbackKind!=HitFeedbackKind::kDestroyed || !std::isfinite(event.appliedDamage) || event.appliedDamage<=0 ||
            !std::isfinite(event.remainingHitPoints) || event.remainingHitPoints>0 || event.actorAssetId.empty() ||
            event.actorAssetId.starts_with("short_mothership") || event.waveId.starts_with("ready") ||
            event.waveId.starts_with("startup") || !counted_.insert(event.actorId).second)return false;
        ++totalKills_;
        if(Active()) {
            const float before=TimedBlend();
            const float previousExpiry=expiresAt_;
            const bool wasReleasing=age_>ReleaseStartAge();
            expiresAt_=(std::min)(expiresAt_+kKillExtensionSeconds,kMaximumSeconds);
            if(expiresAt_>previousExpiry+.00001f) {
                if(wasReleasing) { recoveryAge_=age_;recoveryBlend_=before; }
                lastExtensionAge_=age_;++extensions_;
            }
        } else charge_=(std::min)(kRequiredKills,charge_+1);
        return true;
    }
    // Called after each accepted defeat, before presentation is submitted.
    // Starting at age zero makes the point light audible/visible this frame;
    // authoritative movement advances on the next simulation step.
    bool ActivatePending(bool gameplayActive=true,bool activationAllowed=true) {
        if(!gameplayActive || !activationAllowed || braking_ || Active() || charge_<kRequiredKills)return false;
        charge_-=kRequiredKills;age_=0;expiresAt_=kTotalSeconds;recoveryAge_=-1;lastExtensionAge_=-1;
        launchAge_=0;resumeAge_=-1;
        ++serial_;started_=true;allowed_=true;return true;
    }
    void Update(float deltaTime,bool gameplayActive=true,bool activationAllowed=true,bool brakeHeld=false) {
        if(!gameplayActive || !std::isfinite(deltaTime) || deltaTime<=0)return;
        started_=false;resumed_=false;allowed_=activationAllowed;
        if(!allowed_)return; // retain a full charge and any interrupted effect
        resumed_=Active() && braking_ && !brakeHeld;
        braking_=brakeHeld;
        if(resumed_)resumeAge_=age_;
        float remaining=(std::min)(deltaTime,.25f);
        while(remaining>.000001f) {
            const float dt=(std::min)(remaining,1.0f/120.0f);
            ActivatePending(true,allowed_);
            if(Active()) {
                // Complete the original turn even if the speed timer is held.
                launchAge_=(std::min)(kSpinSeconds,launchAge_+dt);
                if(!braking_) {
                    age_+=dt;
                    if(age_>=expiresAt_-.00001f)age_=-1;
                }
            }
            remaining-=dt;
        }
    }
    std::uint32_t Charge()const{return charge_;}
    uint64_t TotalKills()const{return totalKills_;}
    uint64_t Serial()const{return serial_;}
    uint64_t Extensions()const{return extensions_;}
    bool Active()const{return age_>=0;}
    bool ActivationAllowed()const{return allowed_;}
    bool StartedThisFrame()const{return started_;}
    bool PausedByBrake()const{return Active() && braking_;}
    bool ResumedThisFrame()const{return Active() && resumed_;}
    bool Resuming()const{return allowed_ && Active() && !braking_ && resumeAge_>=0 &&
        age_-resumeAge_<=kAccelerationSeconds+.05f;}
    bool Spinning()const{return LaunchPresentation().Spinning();}
    bool Accelerating()const{return allowed_ && Active() && !braking_ && (Resuming() || age_<=kAccelerationSeconds+.05f ||
        (recoveryAge_>=0 && age_-recoveryAge_<=kAccelerationSeconds+.05f));}
    float Age()const{return age_;}
    float ReleaseStartAge()const{return expiresAt_-kReleaseSeconds;}
    float Remaining()const{return Active()?(std::max)(0.0f,expiresAt_-age_):0;}
    float HoldRemaining()const{return Active()?(std::max)(0.0f,ReleaseStartAge()-age_):0;}
    float ExtensionPulse()const{return Active() && allowed_ && !braking_ && lastExtensionAge_>=0?
        1-Smooth((age_-lastExtensionAge_)/.35f):0;}
    float Blend()const {
        if(!Active() || !allowed_ || braking_)return 0;
        const float resume=resumeAge_<0?1:Smooth((age_-resumeAge_)/kAccelerationSeconds);
        return TimedBlend()*resume;
    }
    float SpeedMultiplier()const{return 1+(kMaximumMultiplier-1)*Blend();}
    RailBoostLaunch LaunchPresentation()const{return RailBoostLaunch(allowed_ && Active()?launchAge_:-1.0f);}
    float SpinDegrees()const{return LaunchPresentation().SpinDegrees();}
    float Lift()const{return LaunchPresentation().Lift();}
    float SurgePulse()const{return ThrustPresentation().SurgePulse();}
    float ThrustPulse()const{return ThrustPresentation().ThrustPulse();}
    float BodyCompression()const{return LaunchPresentation().BodyCompression();}
    float BodyPitchDegrees()const{return LaunchPresentation().BodyPitchDegrees();}
    float OccupantPitchDegrees()const{return LaunchPresentation().OccupantPitchDegrees();}
    float IgnitionPulse()const{return ThrustPresentation().IgnitionPulse();}
private:
    RailBoostLaunch ThrustPresentation()const {
        if(!Active() || !allowed_ || braking_)return RailBoostLaunch();
        return RailBoostLaunch(resumeAge_>=0?age_-resumeAge_:launchAge_);
    }
    float TimedBlend()const {
        if(age_<kAccelerationSeconds)return kLaunchFraction*Smooth(age_/kAccelerationSeconds);
        if(age_<kSpinSeconds)return kLaunchFraction+(1-kLaunchFraction)*Smooth((age_-kAccelerationSeconds)/(kSpinSeconds-kAccelerationSeconds));
        const float release=age_>ReleaseStartAge()?Smooth((expiresAt_-age_)/kReleaseSeconds):1;
        const float recovery=recoveryAge_<0?1:recoveryBlend_+(1-recoveryBlend_)*Smooth((age_-recoveryAge_)/kAccelerationSeconds);
        return (std::min)(release,recovery);
    }
    static float Smooth(float t){t=(std::clamp)(t,0.0f,1.0f);return t*t*(3-2*t);}
    std::unordered_set<uint32_t> counted_;
    std::uint32_t charge_=0;
    uint64_t totalKills_=0,serial_=0;
    uint64_t extensions_=0;
    float age_=-1;
    float launchAge_=0,resumeAge_=-1;
    float expiresAt_=kTotalSeconds,recoveryAge_=-1,recoveryBlend_=1,lastExtensionAge_=-1;
    bool started_=false,allowed_=true,braking_=false,resumed_=false;
};
