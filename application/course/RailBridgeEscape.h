#pragma once
#include "CourseSpawnRuntime.h"
#include "RailBoostLaunch.h"
#include "RailVehicleRideArc.h"
#include "CourseAsset.h"
#include <array>
#include <cmath>

// A confirmed lock impact, not the release button, opens the escape route.
// Real time owns readability; scaled world time still owns lasers and travel.
class RailBridgeEscape final {
public:
    enum class Phase { kDormant, kWarning, kTurn, kAim, kRelease, kBoost, kFlight, kLanding, kClear };
    static constexpr const char* kTargetId="bridge_escape_release";
    static constexpr float kFireSeconds=1.70f, kCollapseSeconds=2.55f, kReleaseSeconds=1.05f;
    static constexpr float kImpactSeconds=kFireSeconds+.14f;
    static constexpr float kLandingSeconds=1.2f;
    static constexpr float kLaunchSpeed=78.0f;
    static constexpr float kDepartureRunout=160.0f;
    void Begin(float distance,ge3::Vector3 source,float bridgeOrigin=0,float entrySpeed=36) {
        *this={};phase_=Phase::kWarning;anchor_=distance;source_=source;
        const float stoppingRoom=(std::max)(90.0f,entrySpeed*entrySpeed/84.0f+50);
        arc_.start=bridgeOrigin+std::ceil((distance+stoppingRoom-bridgeOrigin)/20)*20;
    }
    void Tick(float dt,float distance,CourseSpawnRuntime& runtime) {
        if(!Active() || !std::isfinite(dt) || dt<=0)return;
        dt=(std::min)(dt,.1f);age_+=dt;phaseAge_+=dt;distance_=distance;
        // Tick transitions travel forward through the sequence. A large
        // distance step can pass launch and landing in the same tick.
        while(const PhaseState* state=StateFor(phase_)) {
            const Phase before=phase_;
            state->Update(*this,runtime);
            if(phase_==before)break;
        }
    }
    void ObserveRelease(uint32_t target){if(Aiming() && target==target_){inFlight_=true;phaseAge_=0;}}
    bool AcceptLockHit(uint32_t target,bool destroyed) {
        const PhaseState* state=StateFor(phase_);
        return state && state->AcceptLockHit(*this,target,destroyed);
    }
    bool TakeRetry(){const bool value=retryPending_;retryPending_=false;return value;}
    bool TakeLanding(){const bool value=landed_;landed_=false;return value;}
    bool Active()const{return phase_!=Phase::kDormant;}
    bool Aiming()const{return phase_==Phase::kAim;}
    bool InFlight()const{return inFlight_;}
    bool OwnsControls()const{return Active() && !Aiming() && phase_!=Phase::kClear;}
    bool Complete()const{return phase_==Phase::kClear;}
    bool GapOpen()const{return Active() && age_>=kImpactSeconds;}
    bool CheckpointPending()const{return Aiming() && !checkpoint_;}
    void MarkCheckpoint(bool value){checkpoint_=value;}
    Phase Current()const{return phase_;}
    float Age()const{return age_;}
    float PhaseAge()const{return phaseAge_;}
    float Anchor()const{return anchor_;}
    uint32_t Target()const{return target_;}
    ge3::Vector3 Source()const{return source_;}
    const RailVehicleRideArc& Arc()const{return arc_;}
    ge3::Vector3 TargetRail()const{return {-6.6f,6.5f,arc_.start+25};}
    float Deploy()const{return phase_==Phase::kRelease?Smooth((phaseAge_-.14f)/(kReleaseSeconds-.14f)):phase_>=Phase::kBoost?1.0f:0;}
    float TimeScale()const {
        if(Aiming())return inFlight_?.55f:.22f;
        if(phase_==Phase::kRelease) {
            constexpr float kImpactSeconds=.08f;
            if(phaseAge_<kImpactSeconds)return std::lerp(releaseTimeScale_,.12f,Smooth(phaseAge_/kImpactSeconds));
            return std::lerp(.12f,1.0f,Smooth((phaseAge_-kImpactSeconds)/.78f));
        }
        if(phase_==Phase::kFlight) {
            const float slowIn=Smooth((distance_-arc_.Launch())/24);
            const float slowOut=Smooth((arc_.Landing()-distance_)/32);
            return 1.0f-.35f*slowIn*slowOut;
        }
        return 1.0f;
    }
    float RequestedSpeed()const {
        if(phase_<=Phase::kRelease)return ApproachSpeed();
        if(phase_<=Phase::kFlight)return std::lerp(launchEntryRequest_,kLaunchSpeed,Smooth(LaunchAge()/.48f));
        return std::lerp(kLaunchSpeed,52.0f,LandingBlend());
    }
    RailBoostLaunch LaunchPresentation()const{return RailBoostLaunch(LaunchAge());}
    float LandingBlend()const {
        if(Complete())return 1.0f;
        return phase_==Phase::kLanding?Smooth(phaseAge_/kLandingSeconds):0.0f;
    }
    float RearWeight()const {
        return phase_==Phase::kWarning?1.0f:0.0f;
    }
    float ImpactCutFlash()const {
        if(!Active())return 0.0f;
        const float t=age_-kImpactSeconds;
        return .85f*(1.0f-Smooth(std::abs(t)/(t<0?.045f:.09f)));
    }
    CourseCameraViewDefinition View(bool shooterAvailable=true)const {
        auto v=CourseCameraViewDefinition::Preset(CourseCameraViewMode::kCustom);v.hideVehicle=false;
        const float rear=RearWeight()*(shooterAvailable?1.0f:1.0f-Smooth(age_/.72f));
        v.positionOffset={0,std::lerp(10.2f,7.8f,rear),std::lerp(-22.0f,17.0f,rear)};
        v.yaw=rear*3.14159265f;v.pitch=-.08f;v.fovY=std::lerp(.88f,.94f,rear);
        if(phase_==Phase::kTurn) {
            const float sinceImpact=age_-kImpactSeconds;
            const float bridgeShot=1.0f-Smooth((sinceImpact-.94f)/1.31f);
            // See the joint from above and off the beam axis, then return to the cart.
            const float joint=arc_.Launch()+50;
            v.positionOffset={15.0f*bridgeShot,std::lerp(10.2f,14.0f,bridgeShot),
                std::lerp(-22.0f,joint-distance_-39.0f,bridgeShot)};
            v.yaw=std::atan2(-15.0f,39.0f)*bridgeShot;
            v.pitch=std::lerp(-.08f,-.39f,bridgeShot);
            v.fovY=std::lerp(.88f,.76f,bridgeShot);
        }
        if(phase_==Phase::kBoost || phase_==Phase::kFlight || phase_==Phase::kLanding) {
            const float side=Smooth(LaunchAge()/.75f)*Smooth((distance_-arc_.start+28)/65);
            v.positionOffset={-14*side,10.2f-2.4f*side+arc_.Height(distance_),-22+4*side};
            v.yaw=.52f*side;
            v.fovY=.88f+.25f*side;
        }
        return v;
    }
private:
    class PhaseState {
    public:
        virtual ~PhaseState() = default;
        virtual void Update(RailBridgeEscape& escape,CourseSpawnRuntime& runtime) const = 0;
        virtual bool AcceptLockHit(RailBridgeEscape&,uint32_t,bool) const {return false;}
    };

    static const PhaseState* StateFor(Phase phase) noexcept {
        class WarningState final : public PhaseState {
            void Update(RailBridgeEscape& escape,CourseSpawnRuntime&) const override {
                if(escape.age_>=kImpactSeconds)escape.Enter(Phase::kTurn);
            }
        };
        class TurnState final : public PhaseState {
            void Update(RailBridgeEscape& escape,CourseSpawnRuntime& runtime) const override {
                if(escape.age_<kImpactSeconds+kCollapseSeconds)return;
                escape.Enter(Phase::kAim);
                const auto position=escape.TargetRail();
                CourseObstacleActorDesc target;
                target.id=kTargetId;
                target.meshId="bridge_escape_clamp";
                target.spawnDistance=position.z;
                target.lateralOffset=position.x;
                target.verticalOffset=position.y;
                target.hitPoints=30;
                target.halfExtents={2.2f,2.6f,.8f};
                target.lifetime=180;
                target.payload=kTargetId;
                target.color={1,.78f,.28f,1};
                const auto before=runtime.Obstacles().size();
                if(runtime.SpawnObstacle(target) && runtime.Obstacles().size()>before)
                    escape.target_=runtime.Obstacles().back().actorId;
            }
        };
        class AimState final : public PhaseState {
            void Update(RailBridgeEscape& escape,CourseSpawnRuntime&) const override {
                if(escape.phaseAge_>=(escape.inFlight_?4.0f:5.5f))escape.retryPending_=true;
            }
            bool AcceptLockHit(RailBridgeEscape& escape,uint32_t target,bool destroyed) const override {
                if(target!=escape.target_ || !destroyed)return false;
                escape.releaseTimeScale_=escape.TimeScale();
                escape.inFlight_=false;
                escape.retryPending_=false;
                escape.Enter(Phase::kRelease);
                return true;
            }
        };
        class ReleaseState final : public PhaseState {
            void Update(RailBridgeEscape& escape,CourseSpawnRuntime&) const override {
                if(escape.phaseAge_<kReleaseSeconds)return;
                escape.launchEntryRequest_=escape.ApproachSpeed();
                escape.launchStartAge_=escape.age_;
                escape.arc_.enabled=true;
                escape.Enter(Phase::kBoost);
            }
        };
        class BoostState final : public PhaseState {
            void Update(RailBridgeEscape& escape,CourseSpawnRuntime&) const override {
                if(escape.distance_>=escape.arc_.Launch())escape.Enter(Phase::kFlight);
            }
        };
        class FlightState final : public PhaseState {
            void Update(RailBridgeEscape& escape,CourseSpawnRuntime&) const override {
                if(escape.distance_>=escape.arc_.Landing()) {
                    escape.Enter(Phase::kLanding);
                    escape.landed_=true;
                }
            }
        };
        class LandingState final : public PhaseState {
            void Update(RailBridgeEscape& escape,CourseSpawnRuntime&) const override {
                if(escape.phaseAge_>=kLandingSeconds)escape.Enter(Phase::kClear);
            }
        };
        static const WarningState sWarning;
        static const TurnState sTurn;
        static const AimState sAim;
        static const ReleaseState sRelease;
        static const BoostState sBoost;
        static const FlightState sFlight;
        static const LandingState sLanding;
        switch(phase) {
        case Phase::kWarning: return &sWarning;
        case Phase::kTurn: return &sTurn;
        case Phase::kAim: return &sAim;
        case Phase::kRelease: return &sRelease;
        case Phase::kBoost: return &sBoost;
        case Phase::kFlight: return &sFlight;
        case Phase::kLanding: return &sLanding;
        case Phase::kDormant:
        case Phase::kClear: return nullptr;
        }
        return nullptr;
    }

    float ApproachSpeed()const{return distance_>=arc_.start-24?0.0f:12.0f;}
    float LaunchAge()const{return launchStartAge_>=0 && !Complete()?age_-launchStartAge_:-1.0f;}
    static float Smooth(float t){t=(std::clamp)(t,0.0f,1.0f);return t*t*(3-2*t);}
    void Enter(Phase p){phase_=p;phaseAge_=0;}
    Phase phase_=Phase::kDormant;
    RailVehicleRideArc arc_{};
    ge3::Vector3 source_{};
    float anchor_=0,age_=0,phaseAge_=0,distance_=0;
    float releaseTimeScale_=.22f,launchStartAge_=-1,launchEntryRequest_=0;
    uint32_t target_=0;
    bool checkpoint_=false,inFlight_=false,retryPending_=false,landed_=false;
};
