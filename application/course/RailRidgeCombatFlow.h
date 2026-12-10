#pragma once

#include <cstdint>
#include "CourseSpawnRuntime.h"
#include "RailGroundBatteryAttack.h"
#include "EnemyEncounterReadabilityDirector.h"
#include "RailWorldRaycast.h"
#include <array>
#include <cmath>
#include <span>

// The first ridge crest is at ~2513m on this authored course. All opponents
// keep their combat ownership; the vista only suspends new attack commitment.
class RailRidgeCombatFlow final {
public:
    static constexpr float kBegin=1950, kCrestBegin=2480, kCrestEnd=2540;
    static constexpr float kDiveBegin=2560, kLastEntry=2680, kEnd=2820;
    enum class Phase { kClimb, kCrest, kLeft, kRight, kComplete };
    void Reset() { *this={}; }
    static bool Active(float distance) { return distance>=kBegin && distance<kEnd; }
    static CourseEventMarker Arrival(std::int32_t index,float distance) {
        CourseEventMarker event;
        event.distance=distance;event.type="enemy_wave";
        event.id=index==0?"ridge_dive_left":"ridge_dive_right";
        event.editorGuid=index==0?"ridge-dive-left":"ridge-dive-right";
        event.payload="route:support";
        return event;
    }
    void Notify(std::span<const EnemyCombatEvent> events) {
        for(const auto& event:events)if(event.kind==EnemyCombatEventKind::kDefeated)
            for(size_t i=0;i<ids_.size();++i)if(ids_[i] && event.actorId==ids_[i])defeated_[i]=true;
    }
    void Update(float dt,float distance,const CourseSpawnRuntime& runtime,
            const EnemyEncounterReadabilityFrame& readable,const RailWorldRaycastInput* visibility=nullptr,
            bool climbBattleResolved=true) {
        arrival_=-1;
        if(!Active(distance)) {
            hold_=false;primaryBusy_=false;
            if(distance>=kEnd)phase_=Phase::kComplete;
            return;
        }
        primaryBusy_=!climbBattleResolved;
        std::uint32_t auxiliary=0;
        for(const auto& actor:runtime.Enemies()) {
            if(actor.desc.waveId=="ridge-dive-left")ids_[0]=actor.actorId;
            if(actor.desc.waveId=="ridge-dive-right")ids_[1]=actor.actorId;
            if(!Living(actor))continue;
            primaryBusy_|=!actor.desc.sourcePlacementGuid.empty() || actor.desc.waveId=="short-bridge-lookout";
            auxiliary+=actor.desc.sourcePlacementGuid.empty();
        }
        dt=std::isfinite(dt)?(std::clamp)(dt,0.0f,0.25f):0;
        if(!entered_ && dt>0) {
            entered_=true;
            if(distance>kCrestEnd)crestSeconds_=1.2f; // late checkpoint, not a second reveal
        }
        if(distance>=kCrestBegin)crestSeconds_+=dt;
        hold_=distance>=kCrestBegin && (distance<kCrestEnd || crestSeconds_<1.2f);
        if(dt==0)return;
        if(phase_==Phase::kClimb && distance>=kCrestBegin)phase_=Phase::kCrest;
        if(phase_==Phase::kCrest && distance>=kLastEntry)phase_=Phase::kComplete;
        if(phase_==Phase::kCrest && !hold_ && distance>=kDiveBegin && !primaryBusy_ &&
                readable.truth.safeToResolveSession && auxiliary==0) {
            phase_=Phase::kLeft;arrival_=0;stageSeconds_=seenSeconds_=0;
        } else if(phase_==Phase::kLeft || phase_==Phase::kRight) {
            stageSeconds_+=dt;
            const size_t index=phase_==Phase::kLeft?0:1;
            if(IsVisible(ids_[index],readable,visibility))seenSeconds_+=dt;
            if(phase_==Phase::kLeft && stageSeconds_>=1.25f && (seenSeconds_>=.8f || defeated_[0]) &&
                    !primaryBusy_ && auxiliary<2 && distance<2780) {
                phase_=Phase::kRight;arrival_=1;stageSeconds_=seenSeconds_=0;
            } else if(phase_==Phase::kRight && (seenSeconds_>=1.0f || defeated_[1])) {
                phase_=Phase::kComplete;
            }
        }
    }
    bool SuppressReinforcements(float distance) const {
        if(!Active(distance))return false;
        return primaryBusy_ || (distance>=kCrestBegin && phase_!=Phase::kComplete) || hold_;
    }
    void ApplyAttackGates(CourseSpawnRuntime& runtime,float distance) const {
        if(!Active(distance))return;
        // Give the roadside gun its opening shot even if escort aircraft
        // from the bridge are still on screen. They resume after its launch.
        bool ridgeOpening=false;
        for(const auto& actor:runtime.Enemies()) {
            const float gap=actor.desc.spawnDistance+actor.desc.distanceOffset-distance;
            if(RailGroundBattery::IsRidgeBattery(actor.desc.waveId,actor.desc.spawnDistance) &&
                Living(actor) && actor.fireSequence==0 &&
                gap>=RailGroundBattery::kMinimumFireDistance && gap<210.0f)ridgeOpening=true;
        }
        for(const auto& actor:runtime.Enemies()) {
            const float at=actor.desc.spawnDistance+actor.desc.distanceOffset;
            const bool climbBattery=RailGroundBattery::IsBattery(actor.desc.actorAssetId) && at>2100 && at<2350;
            const bool ridgeBattery=RailGroundBattery::IsRidgeBattery(actor.desc.waveId,actor.desc.spawnDistance);
            if(Living(actor) && (hold_ || (primaryBusy_ && climbBattery && !ridgeOpening) ||
                (ridgeOpening && !ridgeBattery)))
                runtime.SetEnemyEncounterPacing(actor.actorId,true,false);
        }
    }
    bool HoldAttacks() const { return hold_; }
    bool PrimaryBusy() const { return primaryBusy_; }
    std::int32_t ArrivalThisFrame() const { return arrival_; }
    float CrestSeconds() const { return crestSeconds_; }
    Phase CurrentPhase() const { return phase_; }
    const char* Label(float distance) const {
        return distance<kCrestBegin?"RIDGE CLIMB":distance<kDiveBegin?"RIDGE CREST":"CANYON DIVE";
    }
private:
    static bool Living(const CourseEnemyActor& actor) {
        return !actor.stationaryDormant && actor.desc.hitPoints>0 && !actor.entranceExitState.exitComplete &&
            actor.combatState.phase!=EnemyCombatPhase::kDying && actor.combatState.phase!=EnemyCombatPhase::kRetired;
    }
    static bool IsVisible(uint32_t id,const EnemyEncounterReadabilityFrame& frame,
            const RailWorldRaycastInput* visibility) {
        for(const auto& proxy:frame.actors)if(proxy.actorId==id && proxy.onScreen && proxy.screenReadable && proxy.targetable) {
            if(!visibility || !visibility->aim)return true;
            auto aim=*visibility->aim;
            const auto delta=RailMothership::Add(proxy.worldPosition,RailMothership::Scale(aim.worldRayOrigin,-1));
            const float distance=std::sqrt(delta.x*delta.x+delta.y*delta.y+delta.z*delta.z);
            if(distance<=.001f)return false;
            aim.valid=true;aim.worldRayDirection=RailMothership::Scale(delta,1/distance);
            aim.maxDistance=distance+4;aim.aimDistance=distance;aim.worldAimPoint=proxy.worldPosition;
            auto query=*visibility;query.aim=&aim;
            const auto hit=RailWorldRaycast::Query(query);
            return hit.hit && hit.kind==RailAimHitKind::kEnemy && hit.actorId==id;
        }
        return false;
    }
    std::array<uint32_t,2> ids_{};
    std::array<bool,2> defeated_{};
    Phase phase_=Phase::kClimb;
    float crestSeconds_=0,stageSeconds_=0,seenSeconds_=0;
    std::int32_t arrival_=-1;
    bool entered_=false,hold_=false,primaryBusy_=false;
};
