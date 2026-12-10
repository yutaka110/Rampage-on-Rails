#pragma once
#include "CourseSpawnRuntime.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <span>

// Course-specific rhythm, copied with the retry follower state. Combat and
// projectile truth remain authoritative; passing a battery never earns a clear.
class RailGateBridgeFlow final {
public:
    static constexpr float kBridgeStart=1640, kLookoutDistance=1680;
    static constexpr float kReleaseDuration=1.4f, kLookoutEstablishDuration=1.6f;
    enum class Phase { kGate, kRelease, kLookout, kComplete };
    void Reset() { *this={}; }
    void Observe(const CourseSpawnRuntime& runtime) {
        for(const auto& actor:runtime.Enemies()) {
            if(actor.desc.waveId=="short_turret_left") batteries_[0]=actor.actorId;
            if(actor.desc.waveId=="short_turret_right") batteries_[1]=actor.actorId;
            if(actor.desc.waveId=="short-bridge-lookout") lookout_=actor.actorId;
        }
    }
    void Notify(std::span<const EnemyCombatEvent> events) {
        for(const auto& event:events) if(event.kind==EnemyCombatEventKind::kDefeated) {
            for(size_t i=0;i<batteries_.size();++i)
                if(batteries_[i]!=0 && event.actorId==batteries_[i]) defeated_[i]=true;
            if(lookout_!=0 && event.actorId==lookout_) lookoutDefeated_=true;
        }
    }
    void Update(float dt,float distance,const CourseSpawnRuntime& runtime,bool combatClear) {
        Observe(runtime);
        dispatchLookout_=false;
        dt=std::isfinite(dt)?(std::clamp)(dt,0.0f,0.25f):0;
        if(dt==0) return;
        clearPulse_=(std::max)(0.0f,clearPulse_-dt);
        if(phase_==Phase::kGate && distance<1950 && defeated_[0] && defeated_[1] && combatClear) {
            if(!clearAcknowledged_) {clearPulse_=1.2f;clearAcknowledged_=true;}
            if(distance>=kBridgeStart && distance<1850) {phase_=Phase::kRelease;releaseSeconds_=0;}
        }
        if(phase_==Phase::kRelease) {
            // A late in-flight warning/projectile must not consume quiet time.
            if(combatClear) releaseSeconds_+=dt;
            if(releaseSeconds_>=kReleaseDuration && distance>=kLookoutDistance && combatClear) {
                phase_=Phase::kLookout;dispatchLookout_=true;lookoutSeconds_=0;
            }
        } else if(phase_==Phase::kLookout) {
            for(const auto& actor:runtime.Enemies()) if(actor.actorId==lookout_ &&
                actor.terrainIngress.finished && actor.entranceExitState.targetable &&
                actor.screenPresenceAttackAllowed) lookoutSeconds_+=dt;
            if(lookoutSeconds_>=kLookoutEstablishDuration || lookoutDefeated_ ||
                distance>=RailMothership::kBridgeLookoutPeelDistance)
                phase_=Phase::kComplete;
        } else if(phase_==Phase::kGate && distance>=1850) {
            phase_=Phase::kComplete;
        }
    }
    bool BlockNewEnemies(float distance) const {
        return phase_==Phase::kRelease || phase_==Phase::kLookout ||
            (distance>=1480 && distance<1900 && !ClearedBatteries());
    }
    bool ProtectAuthoredCombat(float distance) const {
        return (distance>=1080 && distance<1900 && !ClearedBatteries()) ||
            phase_==Phase::kRelease || phase_==Phase::kLookout;
    }
    bool TakeLookout() const { return dispatchLookout_; }
    bool ClearedBatteries() const { return defeated_[0] && defeated_[1]; }
    float ClearPulse() const { return clearPulse_/1.2f; }
    float ReleaseSeconds() const { return releaseSeconds_; }
    Phase CurrentPhase() const { return phase_; }
private:
    std::array<uint32_t,2> batteries_{};
    std::array<bool,2> defeated_{};
    uint32_t lookout_=0;
    Phase phase_=Phase::kGate;
    float releaseSeconds_=0,lookoutSeconds_=0,clearPulse_=0;
    bool dispatchLookout_=false,lookoutDefeated_=false,clearAcknowledged_=false;
};
