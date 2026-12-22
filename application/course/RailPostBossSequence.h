#pragma once

#include <cstdint>
#include "CourseAsset.h"
#include "CourseEventDispatcher.h"
#include "CourseSpawnRuntime.h"
#include "EnemyProjectileShootDownSystem.h"
#include "PlayerHitboxSystem.h"
#include "RailRearPursuitRules.h"
#include "RailRearDamageSmoke.h"
#include "RailBridgeEscape.h"
#include "RailBridgeStructure.h"
#include "RailPursuerCoordination.h"
#include "RailVeilRearBeam.h"
#include "RailVeilModel.h"
#include "RailVeilLightning.h"
#include <array>
#include <algorithm>
#include <cmath>
#include <span>
#include <vector>

// Runtime-relative blockout: a late boss clear must get the same breathing
// room as an early clear. No teleport, fake defeat, or fixed-distance clear.
class RailPostBossSequence final {
public:
    static constexpr const char* kMarker="post-boss-white-bridge";
    static constexpr float kBridgeStart=112, kBridgeLength=4400;
    static constexpr float kAftermathSeconds=2.35f, kMinimumVistaSeconds=.55f, kMinimumBreather=4.35f;
    static constexpr float kNoticeSeconds=1.8f, kTurnSeconds=1.8f;
    static constexpr float kLightningPreviewStartOffset=510.0f;
    static constexpr float kTurnPreviewStartOffset=125.0f;
    static constexpr float kSurvivalGoalSeconds=65, kMinimumDamageExitSeconds=28;
    static constexpr float kDamageGoal=2852;
    static constexpr float kTimeBudgetSeconds=99; // Preserve the original margin past the survival goal.
    enum class Phase { kWaiting, kAftermath, kVista, kBridge, kNotice, kTurning, kCombat, kReturning, kComplete, kEscape };
    static constexpr float kFangHullCounterSeconds=RailPursuerCoordination::kFangHullCounterSeconds;
    using BeamPhase = RailVeilRearBeam::Phase;
    using BeamFrame = RailVeilRearBeam::Frame;
    using BeamEvents = RailVeilRearBeam::Events;
    void Reset(){*this={};}
    static bool Enabled(const CourseAsset& course) {
        return std::any_of(course.events.begin(),course.events.end(),[](const auto& e){return e.id==kMarker;}) &&
            std::any_of(course.waveDefinitions.begin(),course.waveDefinitions.end(),[](const auto& w){
                return w.editorGuid==kMinibossWaveId && w.enabled;
            });
    }
    void StartBeforeWarning(float distance, const TerrainEditLayer* preview) {
        constexpr float kLeadSeconds = 1.0f;
        constexpr float kCruiseSpeed = 27.0f;
        constexpr float kElapsed = kAftermathSeconds - kLeadSeconds;
        Reset();
        BeginAftermath((std::max)(0.0f, distance - kElapsed * kCruiseSpeed), preview);
        age_ = phaseAge_ = kElapsed;
    }

    void StartBeforeLightning(float distance, const TerrainEditLayer* preview) {
        StartBeforeWarning(distance - kLightningPreviewStartOffset, preview);
        Enter(Phase::kCombat);
        coordination_.PrepareLightningPreview();
    }

    void StartBeforeCameraTurn(float distance, const TerrainEditLayer* preview) {
        constexpr float kWarningLeadSeconds = 1.25f;
        StartBeforeWarning(distance - kTurnPreviewStartOffset, preview);
        Enter(Phase::kNotice);
        phaseAge_ = kNoticeSeconds - kWarningLeadSeconds;
        age_ = kMinimumBreather + phaseAge_;
    }

    void Notify(std::span<const EnemyCombatEvent> events) {
        for(const auto& e:events)if(e.kind==EnemyCombatEventKind::kDefeated)
            for(size_t i=0;i<ids_.size();++i)if(ids_[i]!=0 && ids_[i]==e.actorId)defeated_[i]=true;
    }
    void Update(float dt,float distance,bool bossDefeated,CourseSpawnRuntime& runtime,
            CourseEventDispatcher& dispatcher,const TerrainEditLayer* preview=nullptr,float realDt=-1,float entrySpeed=36,const RailPursuerPerception* perception=nullptr) {
        if(!std::isfinite(dt) || dt<=0 || !std::isfinite(distance))return;
        dt=(std::min)(dt,.25f);
        const PhaseTick tick{dt, distance, bossDefeated, runtime, preview, realDt, entrySpeed, perception};
        UpdatePhase(Phase::kWaiting,tick);
        if(phase_==Phase::kWaiting)return;

        age_+=dt;phaseAge_+=dt;
        // Preserve the original evaluation slots. Bridge admission waits
        // one tick after entering from Vista. Combat and Escape can both
        // execute in the frame that hands control to Escape.
        UpdatePhase(Phase::kAftermath,tick);
        if(phase_==Phase::kVista)UpdatePhase(Phase::kVista,tick);
        else UpdatePhase(Phase::kBridge,tick);
        UpdatePhase(Phase::kNotice,tick);
        UpdatePhase(Phase::kTurning,tick);
        if(phase_==Phase::kTurning || phase_==Phase::kCombat) {
            // Spawn outside the moving view. The nearer pursuer enters on
            // the side the camera is turning toward, then its wingman enters
            // from the opposite side as the view settles.
            struct Entrance { float time, gap, lateral, height; };
            constexpr std::array<Entrance,2> kEntrances{{
                {.78f,46.0f,17.0f,8.0f}, {1.24f,76.0f,-29.0f,15.0f},
            }};
            for(size_t i=0;i<ids_.size();++i) {
                const auto& entrance=kEntrances[i];
                if(ids_[i]!=0 || (phase_==Phase::kTurning && phaseAge_<entrance.time))continue;
                const size_t before=runtime.Enemies().size();
                if(dispatcher.SpawnAuthoredEnemy(i==0?"rear_fang":"rear_veil","post-boss-rear-pair",
                        distance-entrance.gap,entrance.lateral,entrance.height,runtime) &&
                        runtime.Enemies().size()>before) {ids_[i]=runtime.Enemies().back().actorId;initialHull_[i]=runtime.Enemies().back().desc.hitPoints;}
            }
        }
        for(const auto& actor:runtime.Enemies())for(size_t i=0;i<ids_.size();++i)
            if(ids_[i] && actor.actorId==ids_[i] && actor.desc.hitPoints<=0)defeated_[i]=true;
        for(const auto& actor:runtime.Enemies())for(size_t i=0;i<ids_.size();++i)if(ids_[i] && actor.actorId==ids_[i]) {
            const float remaining=(std::max)(0.0f,actor.desc.hitPoints);
            damageTaken_[i]=(std::max)(damageTaken_[i],initialHull_[i]-remaining);
            if(remaining>0 && initialHull_[i]>0)
                hullSmoke_[i].Observe(actor.age,remaining/initialHull_[i]);
            if(i==1)veilSource_=actor.weaponMount.ready?actor.weaponMount.muzzleRail[0]:ge3::Vector3{actor.desc.lateralOffset,actor.desc.verticalOffset,actor.desc.spawnDistance+actor.desc.distanceOffset};
        }
        UpdatePhase(Phase::kCombat,tick);
        UpdatePhase(Phase::kEscape,tick);
        ApplyAttackGates(runtime);
    }
    void AdvancePanelBoost(float dt) {
        if(phase_!=Phase::kCombat) panelBoostRemaining_=0;
        else panelBoostRemaining_=(std::max)(0.0f,panelBoostRemaining_-dt);
        if(panelBoostRemaining_==0) panelBoostStacks_=0;
    }
    bool OnPanelBreaks(std::span<const DamageResult> hits) {
        if(phase_!=Phase::kCombat) return false;
        bool broke=false;
        for(const auto& hit:hits) {
            if(!hit.rearPanelBroken) continue;
            panelBoostStacks_=(std::min)(3u,panelBoostStacks_+1);
            panelBoostRemaining_=(std::min)(2.25f,(std::max)(1.25f,panelBoostRemaining_+.45f));
            broke=true;
        }
        return broke;
    }
    float PanelBoostMultiplier() const {
        return panelBoostStacks_==0?1.0f:1.85f+.075f*float(panelBoostStacks_-1);
    }
    float PanelBoostRemaining() const { return panelBoostRemaining_; }
    void ApplyAttackGates(CourseSpawnRuntime& runtime) const {
        if(ids_[0])runtime.SetEnemyEncounterPacing(ids_[0],true,phase_==Phase::kCombat && coordination_.FangCanFire());
        // Veil's encounter beam replaces its ordinary projectile attack.
        if(ids_[1])runtime.SetEnemyEncounterPacing(ids_[1],true,false);
    }
    const RailPursuerCoordination& Coordination()const{return coordination_;}
    const RailPursuerCoordination::Crossfire& FangCrossfire()const{return coordination_.FangCrossfire();}
    void AdvanceFangCrossfire(float dt,CourseSpawnRuntime& runtime,float playerDistance,float playerSpeed,bool canLaunch) {
        if(dt<=0 || phase_!=Phase::kCombat || !coordination_.CrossfireRoundDue())return;
        const auto& actors=runtime.Enemies();
        const auto fang=std::find_if(actors.begin(),actors.end(),[&](const auto& actor) {
            return actor.actorId==ids_[0] && actor.desc.hitPoints>0 && actor.weaponMount.ready;
        });
        const auto& attack=FangCrossfire();
        if(fang==actors.end()) {
            coordination_.StopCrossfire();
            return;
        }
        if(!canLaunch && !(attack.aimVolley && attack.rounds>0)) {
            coordination_.DeferCrossfireRound(dt);
            return;
        }
        const auto& muzzles=fang->weaponMount.muzzleRail;
        const std::uint32_t barrel=attack.rounds%2;
        const auto& muzzle=muzzles[barrel];
        const auto& style=fang->desc.projectileDefinition;
        const float relativeSpeed=attack.aimVolley ? (std::max)(10.0f,(playerDistance-muzzle.z)/1.12f) :
            RailPursuerCoordination::kCrossfireRelativeSpeed;
        const float flight=(std::max)(.10f,(playerDistance-muzzle.z)/relativeSpeed);
        const float alignTime=flight*(attack.aimVolley ? .94f : .48f);
        CourseBulletActor round;
        round.initialized=true;round.ownerActorId=ids_[0];
        round.definitionId=attack.aimVolley ? kFangAimVolleyRound : "enemy_fang_chase";
        round.sourceRole=attack.aimVolley ? kFangAimVolleyRoles[attack.rounds/RailPursuerCoordination::kAimSalvoRounds] :
            kFangCrossfireRole;
        round.spawnDistance=muzzle.z;round.lateralOffset=round.previousLateralOffset=muzzle.x;
        round.verticalOffset=round.previousVerticalOffset=muzzle.y;
        round.forwardSpeed=playerSpeed+relativeSpeed;
        const float lane=attack.lane;
        round.lateralSpeed=(lane-muzzle.x)/alignTime;
        round.verticalSpeed=(attack.height-muzzle.y)/alignTime;
        round.maximumSpeed=std::hypot(round.forwardSpeed,round.lateralSpeed,round.verticalSpeed);
        round.radius=attack.aimVolley ? style.radius : .29f;
        round.lifetime=flight+(attack.aimVolley ? .50f : .21f);
        round.damage=style.damage;
        round.color=style.color;
        round.trailEffectId=style.trailEffectId;round.impactEffectId=style.impactEffectId;
        round.defenseResponses=style.defenseResponses;
        round.shootDownHitPoints=round.shootDownMaximumHitPoints=style.shootDownHitPoints;
        round.shootDownRadiusScale=style.shootDownRadiusScale;
        round.shootDownEnabled=round.shootDownHitPoints>0;
        round.lockedTargetDistance=muzzle.z+round.forwardSpeed*alignTime;
        round.lockedTargetLateralOffset=lane;round.lockedTargetVerticalOffset=attack.height;
        if(runtime.SpawnProjectile(std::move(round)))
            coordination_.CrossfireRoundEmitted(attack.aimVolley?RailPursuerCoordination::kAimVolleyRoundCount:3u);
        else coordination_.StopCrossfire();
    }
    // Legacy capture counter: completed attack pairs, no alternating cycle.
    std::uint32_t CompletedCycles() const { return coordination_.AttackCount()/2; }
    uint32_t FangFollowupTarget() const {
        return FangInterceptCounterOpen()?ids_[0]:0;
    }
    bool FangInterceptCounterOpen() const {
        return FangInterceptCounterRemaining()>0.0f;
    }
    float FangInterceptCounterRemaining() const {
        return phase_==Phase::kCombat && !defeated_[0]?fangInterceptCounterRemaining_:0.0f;
    }
    const CourseBulletActor* FangInterceptLead(const CourseSpawnRuntime& runtime,float distance) const {
        if(phase_!=Phase::kCombat || !ids_[0])return nullptr;
        const CourseBulletActor* lead=nullptr;
        float nearest=92.0f;
        for(const auto& round:runtime.Bullets()) {
            if(round.ownerActorId!=ids_[0] || !IsFangChaseRound(round.definitionId) ||
                !round.active || round.hitConsumed || round.age>=round.lifetime)continue;
            const float gap=distance-round.spawnDistance-round.distanceOffset;
            if(gap<=0 || gap>=nearest)continue;
            nearest=gap;
            lead=&round;
        }
        return lead;
    }
    const EnemyProjectileShootDownResult* OnFangIntercepts(std::span<const EnemyProjectileShootDownResult> hits,
            const CourseSpawnRuntime& runtime) {
        if(phase_!=Phase::kCombat || defeated_[0] || !ids_[0])return nullptr;
        const auto volley=coordination_.AircraftState(0).grants;
        if(fangInterceptVolley_!=volley) {
            fangInterceptVolley_=volley;
            fangInterceptedRounds_=0;
        }
        const auto& projectiles=runtime.Bullets();
        const EnemyProjectileShootDownResult* lastIntercept=nullptr;
        for(const auto& hit:hits) {
            // Collision has already pruned the shot-down rounds. Fang's
            // authored bursts and scripted volleys share the same owner.
            if(hit.accepted && hit.destroyed && hit.ownerActorId==ids_[0]) {
                ++fangInterceptedRounds_;
                lastIntercept=&hit;
            }
        }
        if(!lastIntercept)return nullptr;
        const auto& crossfire=FangCrossfire();
        const bool crossfireVolley=crossfire.phase==RailPursuerCoordination::CrossfirePhase::kVolley;
        if(crossfireVolley && crossfire.rounds<coordination_.CrossfireRoundLimit())return nullptr;
        if(std::any_of(projectiles.begin(),projectiles.end(),[&](const auto& round) {
            return round.ownerActorId==ids_[0] && IsFangChaseRound(round.definitionId) &&
                !round.hitConsumed && (round.active || round.launchDelayRemaining>0);
        }))return nullptr;
        for(const auto& actor:runtime.Enemies()) {
            if(actor.actorId!=ids_[0] || actor.desc.hitPoints<=0)continue;
            const auto count=crossfireVolley ?
                (crossfire.aimVolley ? RailPursuerCoordination::kAimVolleyRoundCount : coordination_.CrossfireRoundLimit()) :
                std::uint32_t(actor.desc.bulletCount);
            if(fangInterceptedRounds_!=count)return nullptr;
            fangInterceptCounterRemaining_=kFangHullCounterSeconds;
            return lastIntercept;
        }
        return nullptr;
    }
    bool VeilSensorExposed() const {return phase_==Phase::kCombat && !defeated_[1] &&
        !veilLightning_.BeforeFirstStrike() && coordination_.VeilPreparing();}
    bool VeilInterrupted() const {return phase_==Phase::kCombat && coordination_.VeilInterrupted();}
    const RailVeilLightning::Chain& VeilLightning()const{return veilLightning_;}
    uint32_t VeilLightningFollowupTarget()const{
        return phase_==Phase::kCombat && !defeated_[1] && veilLightning_.CounterOpen()?ids_[1]:0;
    }
    const BeamFrame& VeilBeam() const { return veilBeam_; }
    std::uint32_t VeilBeamShots() const { return veilBeamShots_; }
    BeamEvents AdvanceVeilBeam(float dt,const CourseSpawnRuntime& runtime,const RailPath& rail,
        const PlayerHitboxRuntimeState& player,const RailVeilAttackFrame& attack,bool lineClear=true) {
        if(dt<=0 || phase_!=Phase::kCombat || veilBeam_.phase==BeamPhase::kInactive)return {};
        BeamEvents events{};
        const auto advanceBeam=[&](float step,float frameStart) {
            const bool inFlight=veilBeam_.front<veilBeam_.end;
            events.hit=veilBeam_.Advance(step,player,frameStart);
            events.evaded=inFlight && veilBeam_.front>=veilBeam_.end && !veilBeam_.contacted &&
                player.initialized && !player.motionHistoryResetThisFrame;
        };
        if(veilBeam_.phase==BeamPhase::kFlash) {
            advanceBeam(dt,0.0f);
            if(veilBeam_.Fade()==0)veilBeam_={};
            return events;
        }
        if(!coordination_.VeilCanFire()) {veilBeam_={};return {};}
        if(veilBeam_.firstChargeFrame) {
            veilBeam_.firstChargeFrame=false;
            return {};
        }
        const float remaining=veilBeam_.secondsToFire;
        veilBeam_.secondsToFire=(std::max)(0.0f,remaining-dt);
        if(veilBeam_.phase==BeamPhase::kTracking && veilBeam_.secondsToFire<=RailVeilRearBeam::kLockSeconds+.0001f) {
            veilBeam_.phase=BeamPhase::kLocked;events.locked=true;
        }
        if(veilBeam_.secondsToFire>.0001f)return events;
        const auto actor=std::find_if(runtime.Enemies().begin(),runtime.Enemies().end(),
            [&](const auto& enemy){return enemy.actorId==ids_[1] && enemy.desc.hitPoints>0 && enemy.weaponMount.ready;});
        if(actor==runtime.Enemies().end()) {coordination_.CancelVeil();veilBeam_={};return {};}
        const float chargeStep=(std::min)(remaining,dt);
        if(!lineClear) {
            veilBeam_.launchWait+=dt-chargeStep;
            if(veilBeam_.launchWait>=RailPursuerCoordination::kLaunchClearanceWaitSeconds) {
                coordination_.CancelVeil();veilBeam_={};
            }
            return events;
        }
        const auto source=VeilMuzzleRail(*actor,rail,attack);
        if(source.z>=veilBeam_.end) {coordination_.CancelVeil();veilBeam_={};return {};}
        veilBeam_.Launch(source);
        ++veilBeamShots_;events.fired=true;
        coordination_.NotifyVeilFired();
        advanceBeam(dt-chargeStep,chargeStep/dt);
        return events;
    }
    static ge3::Vector3 VeilMuzzleRail(const CourseEnemyActor& actor,const RailPath& rail,
        const RailVeilAttackFrame& attack) {
        const float base=actor.desc.spawnDistance+actor.desc.distanceOffset;
        const auto sample=rail.Evaluate(base);
        const auto muzzle=RailVeilModel::MuzzleWorld(actor.weaponMount.dronePose,attack);
        const ge3::Vector3 offset{muzzle.x-sample.position.x,muzzle.y-sample.position.y,muzzle.z-sample.position.z};
        const auto project=[&](ge3::Vector3 axis){return offset.x*axis.x+offset.y*axis.y+offset.z*axis.z;};
        return {project(sample.right),project(sample.up),base+project(sample.tangent)};
    }
    bool InPursuitHandoff() const {
        return phase_==Phase::kCombat && coordination_.AircraftState(0).flight==RailPursuerCoordination::Flight::kRecover &&
            coordination_.VeilPreparing() && !defeated_[0] && !defeated_[1];
    }
    const RailBridgeEscape& Escape()const{return escape_;}
    bool AcceptEscapeLockHit(uint32_t target, bool destroyed) {
        return escape_.AcceptLockHit(target, destroyed);
    }
    void ObserveEscapeLockRelease(uint32_t target) { escape_.ObserveRelease(target); }
    bool ConsumeEscapeRetry() { return escape_.TakeRetry(); }
    bool ConsumeEscapeLanding() { return escape_.TakeLanding(); }
    bool EscapeActive()const{return phase_==Phase::kEscape;}
    float DamageDealt()const{return damageTaken_[0]+damageTaken_[1];}
    float SurvivalSeconds()const{return combatSeconds_;}
    bool BreakthroughEarned()const {
        return combatSeconds_>=kSurvivalGoalSeconds ||
            (combatSeconds_>=kMinimumDamageExitSeconds && DamageDealt()>=kDamageGoal) ||
            (defeated_[0] && defeated_[1]);
    }
    float HullFraction(size_t i)const {
        return initialHull_[i]>0 ? 1-damageTaken_[i]/initialHull_[i] : 1.0f;
    }
    const RailRearDamageSmoke::State& HullSmoke(size_t i)const{return hullSmoke_[i];}
    float CameraWeight() const {
        if(EscapeActive())return escape_.RearWeight();
        if(phase_==Phase::kTurning)return Smooth(phaseAge_/kTurnSeconds);
        if(phase_==Phase::kCombat)return 1;
        if(phase_==Phase::kReturning)return 1-Smooth((phaseAge_-.9f)/kTurnSeconds);
        return 0;
    }
    float ViewWeight() const {
        if(EscapeActive())return 1;
        if(phase_==Phase::kVista)return Smooth(phaseAge_/.24f)*(1-Smooth((phaseAge_-.25f)/.28f));
        return CameraWeight();
    }
    CourseCameraViewDefinition View(const RailPath& path, float distance) const {
        if(EscapeActive())return escape_.View();
        if(phase_!=Phase::kVista) {
            auto view=RearView();
            const float blend = veilLightning_.CameraBlend();
            if (phase_==Phase::kCombat && blend > 0.0f) {
                const auto cart = path.Evaluate(distance);
                const auto warning = path.EvaluateExtended(veilLightning_.CameraRailDistance(distance));
                const auto local = [&cart](ge3::Vector3 v) {
                    const auto dot = [v](ge3::Vector3 axis) { return v.x * axis.x + v.y * axis.y + v.z * axis.z; };
                    return ge3::Vector3{dot(cart.right), dot(cart.up), dot(cart.tangent)};
                };
                const ge3::Vector3 delta{warning.position.x - cart.position.x, warning.position.y - cart.position.y,
                    warning.position.z - cart.position.z};
                const auto eye = local(RailMothership::Add(delta,
                    RailMothership::Scale(warning.up, RailVeilLightning::kCameraWarningHeight)));
                view.positionOffset = RailMothership::Mix(view.positionOffset, eye, blend);
                const auto look = local(RailMothership::Add(RailMothership::Scale(warning.tangent, -1.0f),
                    RailMothership::Scale(warning.up, -RailVeilLightning::kCameraWarningDownSlope)));
                const float yaw = std::atan2(look.x, look.z);
                view.yaw += std::remainder(yaw - view.yaw, 6.2831853f) * blend;
                view.pitch = std::lerp(view.pitch, std::atan2(look.y, std::hypot(look.x, look.z)), blend);
                view.fovY = std::lerp(view.fovY, RailVeilLightning::kCameraWarningFovY, blend);
            }
            return view;
        }
        auto view=CourseCameraViewDefinition::Preset(CourseCameraViewMode::kCustom);
        view.positionOffset={-20,15,-28};view.yaw=.09f;view.pitch=-.065f;
        view.fovY=1.012291f;view.hideVehicle=false;
        return view;
    }
    const TerrainEditLayer& TerrainPreview(const TerrainEditLayer& fallback)const {
        return Started()?terrainPreview_:fallback;
    }
    static CourseCameraViewDefinition RearView() {
        auto view=CourseCameraViewDefinition::Preset(CourseCameraViewMode::kRear);
        view.positionOffset={0,7.8f,17};view.pitch=-.08f;
        view.fovY=1.012291f;view.hideVehicle=false;
        return view;
    }
    bool Started()const{return phase_!=Phase::kWaiting;}
    bool Complete()const{return phase_==Phase::kComplete;}
    const char* PendingCheckpointId()const {
        if(phase_==Phase::kBridge && !checkpointCaptured_)return "WHITE BRIDGE";
        if(phase_==Phase::kNotice && !pursuitCheckpointCaptured_)return "REAR PURSUIT";
        if(EscapeActive() && escape_.CheckpointPending())return "BRIDGE ESCAPE";
        return nullptr;
    }
    bool CheckpointPending()const{return PendingCheckpointId()!=nullptr;}
    void MarkCheckpointCaptured(bool captured){
        if(EscapeActive())escape_.MarkCheckpoint(captured);
        else if(phase_==Phase::kNotice)pursuitCheckpointCaptured_=captured;
        else if(phase_==Phase::kBridge)checkpointCaptured_=captured;
    }
    static constexpr const char* kMinibossCheckpointId="CARRIER APPROACH";
    static constexpr const char* kMinibossWaveId="short-mothership";
    static constexpr float kMinibossApproachDistance=65;

    Phase CurrentPhase()const{return phase_;}
    float Anchor()const{return anchor_;}
    float Age()const{return age_;}
    float PhaseAge()const{return phaseAge_;}
    const std::array<uint32_t,2>& ActorIds()const{return ids_;}
    bool VeilDefeated() const {return defeated_[1];}
    std::span<const CourseTerrainPlacement> Scenery()const{return scenery_;}
    const char* Label()const {
        switch(phase_) {
        case Phase::kAftermath:return "CARRIER WITHDRAWAL";
        case Phase::kVista:return "WHITE BRIDGE VISTA";
        case Phase::kBridge:return "WHITE BRIDGE";
        case Phase::kNotice:return "PURSUERS APPROACHING";
        case Phase::kTurning:case Phase::kCombat:return "REAR INTERCEPT";
        case Phase::kEscape:return "BRIDGE ESCAPE";
        case Phase::kReturning:case Phase::kComplete:return "PURSUERS EVADED";
        default:return "CARRIER ASSAULT";
        }
    }
private:
    struct PhaseTick {
        float deltaTime;
        float distance;
        bool bossDefeated;
        CourseSpawnRuntime& runtime;
        const TerrainEditLayer* preview;
        float realDeltaTime;
        float entrySpeed;
        const RailPursuerPerception* perception;
    };

    class PhaseState {
    public:
        virtual ~PhaseState() = default;
        virtual void Update(RailPostBossSequence& sequence,const PhaseTick& tick) const = 0;
    };

    static const PhaseState* StateFor(Phase phase) noexcept {
        class WaitingState final : public PhaseState {
            void Update(RailPostBossSequence& sequence,const PhaseTick& tick) const override {
                if(!tick.bossDefeated)return;
                sequence.BeginAftermath(tick.distance, tick.preview);
            }
        };
        class TimedState final : public PhaseState {
        public:
            TimedState(float RailPostBossSequence::* clock,float duration,Phase next)
                : clock_(clock),duration_(duration),next_(next) {}
        private:
            void Update(RailPostBossSequence& sequence,const PhaseTick&) const override {
                if(sequence.*clock_>=duration_)sequence.Enter(next_);
            }
            float RailPostBossSequence::* clock_;
            float duration_;
            Phase next_;
        };
        class VistaState final : public PhaseState {
            void Update(RailPostBossSequence& sequence,const PhaseTick& tick) const override {
                if(tick.distance-sequence.anchor_>=kBridgeStart && sequence.phaseAge_>=kMinimumVistaSeconds)
                    sequence.Enter(Phase::kBridge);
            }
        };
        class CombatState final : public PhaseState {
            void Update(RailPostBossSequence& sequence,const PhaseTick& tick) const override {
                tick.runtime.UpdateRearArmor(tick.deltaTime);
                sequence.fangInterceptCounterRemaining_=(std::max)(0.0f,
                    sequence.fangInterceptCounterRemaining_-tick.deltaTime);
                sequence.combatSeconds_+=tick.deltaTime;
                const bool earned=sequence.BreakthroughEarned();
                sequence.UpdatePursuers(tick.deltaTime,tick.distance,tick.entrySpeed,
                    earned,tick.runtime,tick.perception);
                if(earned && sequence.coordination_.SafeToExit() && !sequence.FangInterceptCounterOpen()) {
                    sequence.Enter(Phase::kEscape);
                    sequence.escape_.Begin(tick.distance,sequence.veilSource_,sequence.anchor_+kBridgeStart-10,tick.entrySpeed);
                    sequence.veilBeam_={};
                    tick.runtime.ClearProjectiles();
                }
            }
        };
        class EscapeState final : public PhaseState {
            void Update(RailPostBossSequence& sequence,const PhaseTick& tick) const override {
                sequence.escape_.Tick(tick.realDeltaTime>=0?tick.realDeltaTime:tick.deltaTime,tick.distance,tick.runtime);
                sequence.BuildScenery();
                if(sequence.escape_.Complete()) {
                    tick.runtime.RetireEnemies(sequence.ids_,false);
                    tick.runtime.ClearProjectiles();
                    sequence.Enter(Phase::kComplete);
                }
            }
        };
        static const WaitingState sWaiting;
        static const TimedState sAftermath(&RailPostBossSequence::age_,kAftermathSeconds,Phase::kVista);
        static const VistaState sVista;
        static const TimedState sBridge(&RailPostBossSequence::age_,kMinimumBreather,Phase::kNotice);
        static const TimedState sNotice(&RailPostBossSequence::phaseAge_,kNoticeSeconds,Phase::kTurning);
        static const TimedState sTurning(&RailPostBossSequence::phaseAge_,kTurnSeconds,Phase::kCombat);
        static const CombatState sCombat;
        static const EscapeState sEscape;
        switch(phase) {
        case Phase::kWaiting: return &sWaiting;
        case Phase::kAftermath: return &sAftermath;
        case Phase::kVista: return &sVista;
        case Phase::kBridge: return &sBridge;
        case Phase::kNotice: return &sNotice;
        case Phase::kTurning: return &sTurning;
        case Phase::kCombat: return &sCombat;
        case Phase::kEscape: return &sEscape;
        case Phase::kReturning:
        case Phase::kComplete: return nullptr;
        }
        return nullptr;
    }

    void UpdatePhase(Phase slot,const PhaseTick& tick) {
        if(phase_!=slot)return;
        if(const PhaseState* state=StateFor(phase_))state->Update(*this,tick);
    }

    void UpdatePursuers(float dt,float distance,float speed,bool finish,CourseSpawnRuntime& runtime,const RailPursuerPerception* perception) {
        veilLightning_.Advance(dt,distance,speed);
        RailPursuerCoordination::Input input;input.speed=speed;input.finishRequested=finish;
        input.acceleration=perception?perception->acceleration:(hasSpeed_?(speed-lastSpeed_)/dt:0);
        if(perception) {
            input.playerLane=perception->playerLane;input.playerHeight=perception->playerHeight;
            input.fangNearPanel=perception->fangNearPanel;
        }
        lastSpeed_=speed;hasSpeed_=true;
        for(const auto& actor:runtime.Enemies())for(size_t i=0;i<ids_.size();++i)if(ids_[i] && actor.actorId==ids_[i]) {
            auto& a=input.aircraft[i];a.alive=actor.desc.hitPoints>0;
            // Environment readiness includes the encounter permission itself;
            // using it here would make a closed reservation unable to open.
            a.ready=actor.weaponMount.ready && actor.combatState.canBeTargeted && !actor.desc.suppressFire &&
                !(actor.entranceExitState.initialized && actor.entranceExitState.attackSuppressed);
            a.gap=distance-actor.desc.spawnDistance-actor.desc.distanceOffset;
            a.lateral=actor.desc.lateralOffset;a.height=actor.desc.verticalOffset;a.shots=actor.fireSequence;
            if(perception){a.lineClear=perception->lineClear[i];a.readable=perception->readable[i];}
        }
        for(const auto& bullet:runtime.Bullets())if(bullet.ownerActorId==ids_[0] && !bullet.hitConsumed && bullet.age<bullet.lifetime &&
            (bullet.active || bullet.launchDelayRemaining>0))input.fangThreat=true;
        input.veilThreat=veilBeam_.phase==BeamPhase::kFlash || veilLightning_.Threat();
        const auto previousFang=coordination_.AircraftState(0).grants;
        const auto previousVeil=coordination_.AircraftState(1).grants;
        coordination_.Tick(dt,input,FangInterceptCounterRemaining());
        if(!coordination_.AircraftState(1).reserved && veilLightning_.BeforeFirstStrike())
            veilLightning_.Cancel();
        if(veilLightning_.flashNow&1) {
            if(coordination_.VeilCanFire())coordination_.NotifyVeilFired();
            else veilLightning_.Cancel();
        }
        if(coordination_.AircraftState(1).grants!=previousVeil) {
            if(coordination_.AircraftState(1).attacks%2==1) {
                veilLightning_.Begin(distance,speed);
            } else {
                const float height=perception?perception->playerHeight:1.4f;
                veilBeam_.Begin(distance,height);
            }
        }
        if(coordination_.AircraftState(0).grants!=previousFang && coordination_.FangCanFire())
            runtime.InvalidateEnemyAttackWarning(ids_[0]);
        for(size_t i=0;i<ids_.size();++i) {
            const auto& n=coordination_.AircraftState(i);
            runtime.SetRearPursuerFormation(ids_[i],n.formation.x,n.formation.y,n.formation.z,n.bank,
                i==1 && VeilSensorExposed(),i==1 && veilBeam_.Charging() && coordination_.VeilCanFire());
        }
    }
    RailPursuerCoordination coordination_{};
    float lastSpeed_=36.45f;bool hasSpeed_=false;
    float panelBoostRemaining_=0;std::uint32_t panelBoostStacks_=0;
    float fangInterceptCounterRemaining_=0;
    std::uint32_t fangInterceptVolley_=0,fangInterceptedRounds_=0;
    BeamFrame veilBeam_{};std::uint32_t veilBeamShots_=0;
    RailVeilLightning::Chain veilLightning_{};
    static float Smooth(float x){x=(std::clamp)(x,0.0f,1.0f);return x*x*(3-2*x);}
    void Enter(Phase phase){phase_=phase;phaseAge_=0;}
    void BeginAftermath(float anchor, const TerrainEditLayer* preview) {
        anchor_ = anchor;
        Enter(Phase::kAftermath);
        BuildScenery();
        BuildValley(preview);
    }
    void BuildValley(const TerrainEditLayer* preview) {
        terrainPreview_=preview?*preview:TerrainEditLayer{};
        std::vector<TerrainBrushStamp> stamps;
        for(std::int32_t i=0;i<=15;++i)for(std::int32_t side=0;side<3;++side) {
            TerrainBrushStamp p;p.strokeGuid="postboss-prototype-valley";
            p.stampGuid=p.strokeGuid+"-"+std::to_string(i)+"-"+std::to_string(side);
            p.distance=anchor_+280+float(i)*160;p.angle=side==0?0:side==1?3.14159265f:4.71238898f;
            // Keep adjacent rings gentle: a deep, angularly overlapping carve
            // can expose reverse-facing terrain at the bridge's rear camera.
            p.radius=240;p.surfaceRadius=180;p.strength=side==2?12.0f:24.0f;p.hardness=.35f;
            stamps.push_back(std::move(p));
        }
        // A derived preview layer keeps source course edits untouched and is
        // copied atomically with the sequence at checkpoint/retry boundaries.
        terrainPreview_.ApplyStroke(stamps);
    }
    void BuildScenery() {
        scenery_.clear();
        for(std::int32_t i=0;i<=std::int32_t(kBridgeLength/20);++i) {
            CourseTerrainPlacement p;p.id="postboss-white-bridge-"+std::to_string(i);
            p.meshId="course_blockout_bridge";p.distance=anchor_+kBridgeStart+float(i)*20;
            if(escape_.Active() && p.distance-10>=escape_.Arc().Landing()+RailBridgeEscape::kDepartureRunout)break;
            if(escape_.GapOpen() && p.distance+10>escape_.Arc().start && p.distance-10<escape_.Arc().Landing())continue;
            p.cullAheadDistance=1050;p.cullBehindDistance=340;p.renderPriority=14;
            scenery_.push_back(std::move(p));
        }
        RailBridgeStructure::Append(escape_,scenery_);
        // Distant shoulders frame the bridge; the runway's existing wide
        // canyon cross-section provides physical clearance below the deck.
        for(std::int32_t side:{-1,1})for(std::int32_t i=0;i<3;++i) {
            CourseTerrainPlacement p;p.id="postboss-valley-"+std::to_string(side)+"-"+std::to_string(i);
            p.meshId="root_spire_column";p.distance=anchor_+180+float(i)*420;
            p.lateralOffset=float(side)*(160+float(i)*35);p.verticalOffset=-20;
            p.scale={45,90,55};p.cullAheadDistance=1400;p.cullBehindDistance=500;
            scenery_.push_back(std::move(p));
        }
    }
    RailBridgeEscape escape_{};
    std::array<float,2> damageTaken_{};
    std::array<float,2> initialHull_{};
    std::array<RailRearDamageSmoke::State,2> hullSmoke_{};
    float combatSeconds_=0;
    ge3::Vector3 veilSource_{};
    Phase phase_=Phase::kWaiting;
    float anchor_=0,age_=0,phaseAge_=0;
    std::array<uint32_t,2> ids_{};
    std::array<bool,2> defeated_{};
    bool checkpointCaptured_=false,pursuitCheckpointCaptured_=false;
    std::vector<CourseTerrainPlacement> scenery_;
    TerrainEditLayer terrainPreview_;
};
