#pragma once

#include <cstdint>

#include "WeaponFeedbackSystem.h"
#include "TwinShieldDronePose.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <span>
#include <utility>
#include <vector>

namespace rail_primary_kill_detail {
inline ge3::Vector3 Add(ge3::Vector3 a,ge3::Vector3 b) { return {a.x+b.x,a.y+b.y,a.z+b.z}; }
inline ge3::Vector3 Scale(ge3::Vector3 a,float s) { return {a.x*s,a.y*s,a.z*s}; }
inline bool Finite(ge3::Vector3 p) { return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z); }
inline ge3::Vector3 Unit(ge3::Vector3 p,ge3::Vector3 fallback) {
    const float length=std::sqrt(p.x*p.x+p.y*p.y+p.z*p.z);
    return length>0.0001f&&std::isfinite(length)?Scale(p,1/length):fallback;
}
inline float Ramp(float age,float begin,float end) {
    const float t=(std::clamp)((age-begin)/(end-begin),0.0f,1.0f);
    return t*t*(3-2*t);
}
}

enum class RailPrimaryKillStrokeKind { kStrike,kCross,kSpark };
struct RailPrimaryKillStroke final {
    ge3::Vector3 start{},end{};
    float width=0,opacity=0;
    RailPrimaryKillStrokeKind kind=RailPrimaryKillStrokeKind::kStrike;
};
struct RailPrimaryKillCloud final {
    ge3::Vector3 center{};
    float radius=0,aspect=1,rotation=0,opacity=0,phase=0;
    uint32_t variant=0;
};
struct RailPrimaryKillFrame final {
    std::array<RailPrimaryKillStroke,14> strokes{};
    std::array<RailPrimaryKillCloud,6> fire{};
    std::array<RailPrimaryKillCloud,5> smoke{};
    size_t count=0;
    size_t fireCount=0,smokeCount=0;
    ge3::Vector3 center{};
    float flash=0;
};
struct RailPrimaryContact final {
    static constexpr float kLifetime=.18f;
    uint64_t shotId=0;
    ge3::Vector3 position{},normal{},incoming{};
    float age=0;
    bool plated=false,weakPoint=false;
    uint32_t actorId=0,streak=0;

    static bool Matches(const WeaponFeedbackEvent& event) {
        return event.hitKind==RailAimHitKind::kEnemy && event.damageType==WeaponDamageType::kEnergy &&
            !event.lockOnContact && !event.shieldHit && !event.destroyed &&
            (event.audioCueId=="weapon_impact_armor" || (event.appliedDamage>0 &&
                (event.feedbackKind==HitFeedbackKind::kNormalHit || event.feedbackKind==HitFeedbackKind::kWeakPointHit)));
    }
};
struct RailPrimaryKill final {
    static constexpr float kLifetime=0.72f;
    uint64_t shotId=0;
    uint32_t actorId=0;
    ge3::Vector3 position{},normal{},incoming{};
    float size=1,age=0;
    TwinShieldDronePose dronePose{};
    bool hasDronePose=false;

    static bool Matches(const WeaponFeedbackEvent& event) {
        return event.shotId && event.targetActorId && event.destroyed && !event.lockOnContact &&
            !event.shieldHit && !event.blocked && event.hitKind==RailAimHitKind::kEnemy &&
            event.damageType==WeaponDamageType::kEnergy && event.feedbackKind==HitFeedbackKind::kDestroyed &&
            std::isfinite(event.appliedDamage) && event.appliedDamage>0;
    }

    ge3::Vector3 CoreAt(float time) const {
        using namespace rail_primary_kill_detail;
        if(!hasDronePose) return Add(position,Scale(normal,(std::max)(0.10f,size*0.06f)));
        const auto body=EvaluateTwinShieldDroneDestructionBody(dronePose,time);
        return {body.m[3][0]-0.94f*body.m[2][0],body.m[3][1]-0.94f*body.m[2][1],
            body.m[3][2]-0.94f*body.m[2][2]};
    }
    RailPrimaryKillFrame Evaluate(ge3::Vector3 cameraRight,ge3::Vector3 cameraUp) const {
        using namespace rail_primary_kill_detail;
        RailPrimaryKillFrame frame;
        if(age<0 || !std::isfinite(age) || age>=kLifetime) return frame;
        auto right=Unit(cameraRight,{1,0,0}),up=Unit(cameraUp,{0,1,0});
        frame.center=CoreAt(age);
        if(hasDronePose) {
            const auto body=EvaluateTwinShieldDroneDestructionBody(dronePose,age);
            // Use the actual sensor plane rather than the collision sphere's
            // front. The strike follows the recoil and its brief local hold.
            right=Unit({body.m[0][0],body.m[0][1],body.m[0][2]},right);
            up=Unit({body.m[1][0],body.m[1][1],body.m[1][2]},up);
        }
        frame.flash=1-Ramp(age,0.012f,0.052f);
        const float sign=shotId%2?1.0f:-1.0f;
        const float tilt=sign*0.68f+0.12f*(incoming.x*right.x+incoming.y*right.y+incoming.z*right.z);
        const auto axis=Add(Scale(right,std::cos(tilt)),Scale(up,std::sin(tilt)));
        const auto stroke=[&](ge3::Vector3 center,ge3::Vector3 direction,float halfLength,float width,float opacity,RailPrimaryKillStrokeKind kind) {
            if(opacity<=0.001f || frame.count>=frame.strokes.size()) return;
            frame.strokes[frame.count++]={Add(center,Scale(direction,-halfLength)),
                Add(center,Scale(direction,halfLength)),width,opacity,kind};
        };
        // One short glint supports the internal burst; it no longer crosses
        // the entire shield silhouette or draws a persistent X over the hull.
        stroke(frame.center,axis,size*(0.65f+0.35f*Ramp(age,0,0.018f)),
            size*0.055f,(1-Ramp(age,0.020f,0.075f))*0.38f,RailPrimaryKillStrokeKind::kStrike);
        // Ejected material keeps its emission frame in world space. Recoil
        // moves the sensor, but cannot pull already released fire/smoke back.
        auto emitRight=right,emitUp=up;
        if(hasDronePose) {
            const auto body=EvaluateTwinShieldDroneDestructionBody(dronePose,0.025f);
            emitRight=Unit({body.m[0][0],body.m[0][1],body.m[0][2]},right);
            emitUp=Unit({body.m[1][0],body.m[1][1],body.m[1][2]},up);
        }
        for(uint32_t i=0;i<6;++i) {
            const float born=i==0?0.0f:0.004f+0.005f*float(i),life=0.15f+0.008f*float(i%3);
            const float elapsed=age-born;
            if(elapsed<0 || elapsed>=life) continue;
            const float phase=elapsed/life,angle=float(i)*2.399963f+float(shotId%23)*0.41f;
            const auto radial=Add(Scale(emitRight,std::cos(angle)),Scale(emitUp,std::sin(angle)));
            const float travel=i==0?0.0f:size*(0.06f+2.4f*elapsed);
            const auto center=Add(CoreAt((std::min)(age,born+0.012f)),
                Add(Scale(radial,travel),Scale(normal,size*(0.08f+elapsed*0.6f))));
            const float radius=size*(i==0?0.18f:0.12f)+size*(i==0?0.80f:0.55f)*(1-std::exp(-elapsed*45));
            frame.fire[frame.fireCount++]={center,radius,0.85f+0.11f*float(i%3),angle,
                (1-Ramp(phase,0.28f,1.0f))*(i==0?0.90f:0.60f),phase,uint32_t((shotId+i*3)%16)};
        }
        for(uint32_t i=0;i<5;++i) {
            const float born=0.065f+0.012f*float(i),life=0.49f+0.025f*float(i%3),elapsed=age-born;
            if(elapsed<=0 || elapsed>=life) continue;
            const float angle=float(i)*2.399963f+float(shotId%19),phase=elapsed/life;
            const auto radial=Add(Scale(emitRight,std::cos(angle)),Scale(emitUp,std::sin(angle)));
            const auto center=Add(CoreAt(0.025f),Add(Scale(radial,size*(0.12f+0.65f*elapsed)),
                Add(Scale(normal,size*0.14f),ge3::Vector3{0,size*elapsed*0.85f,0})));
            frame.smoke[frame.smokeCount++]={center,size*(0.24f+0.70f*(1-std::exp(-elapsed*5))),
                1.05f+0.12f*float(i%2),angle+elapsed*0.45f,
                Ramp(elapsed,0,0.050f)*(1-Ramp(phase,0.18f,1.0f))*0.46f,phase,uint32_t((shotId+i)%64)};
        }
        for(std::int32_t i=0;i<12;++i) {
            const float elapsed=age-(0.045f+0.002f*i),life=0.19f+0.018f*(i%4);
            if(elapsed<0 || elapsed>=life) continue;
            // Two narrow fracture fans follow the main strike instead of an
            // evenly spaced firework circle. Larger chips linger in the tail.
            const float angle=tilt+(i%2?3.14159265f:0.0f)+0.30f*std::sin(float(shotId%97)+i*2.399963f);
            const auto radial=Add(Scale(emitRight,std::cos(angle)),Scale(emitUp,std::sin(angle)));
            const auto velocity=Scale(Add(Scale(radial,11.0f+float(i%3)*3),Scale(normal,2)),size);
            const float drag=std::exp(-elapsed*5),travel=(1-drag)/5;
            const auto head=Add(CoreAt(0.045f+0.002f*i),Add(Scale(velocity,travel),ge3::Vector3{0,-4.9f*elapsed*elapsed,0}));
            const auto direction=Unit(Add(Scale(velocity,drag),ge3::Vector3{0,-9.8f*elapsed,0}),radial);
            const float fade=1-elapsed/life;
            stroke(head,direction,size*(0.07f+0.15f*fade),size*(i%4==0?0.05f:0.028f),fade*fade,RailPrimaryKillStrokeKind::kSpark);
        }
        return frame;
    }
};

// Receives only accepted feedback matched to primary-shot IDs. No damage,
// critical-hit probability, new collision query or repeated kill is created.
class RailPrimaryKillPresentation final {
public:
    struct PendingHit {
        WeaponFeedbackEvent event;
        float distance=0, duration=0, muzzleGain=0, age=0;
    };
    static constexpr size_t kCapacity=16;
    void Reset() { kills_.clear(); contacts_.clear(); pending_.clear(); history_={}; historyCursor_=newCount_=0; lastSequence_=lastContactSequence_=0; }
    void Update(float dt) {
        newCount_=0;
        if(!std::isfinite(dt) || dt<=0) return;
        for(auto& kill:kills_) kill.age+=dt;
        std::erase_if(kills_,[](const auto& kill){return kill.age>=RailPrimaryKill::kLifetime;});
        for(auto& contact:contacts_)contact.age+=dt;
        std::erase_if(contacts_,[](const auto& contact){return contact.age>=RailPrimaryContact::kLifetime;});
        for(auto& hit:pending_)hit.age+=dt;
    }
    void QueueFeedback(const WeaponFeedbackEvent& event,float distance,float duration,float muzzleGain) {
        if(event.sequence<=lastSequence_)return;
        lastSequence_=event.sequence;
        if(RailPrimaryContact::Matches(event) || RailPrimaryKill::Matches(event) ||
            (event.hitKind==RailAimHitKind::kObstacle && event.appliedDamage>0) ||
            (!event.lockOnContact && event.damageType==WeaponDamageType::kEnergy &&
                (event.hitKind==RailAimHitKind::kProceduralTerrain || event.hitKind==RailAimHitKind::kTerrainPlacement ||
                    event.hitKind==RailAimHitKind::kObstacle)))
            pending_.push_back({event,distance,duration,muzzleGain});
    }
    uint64_t LastObservedSequence() const { return lastSequence_; }
    std::vector<PendingHit> TakeArrivals() {
        std::vector<PendingHit> arrivals;
        for(auto& hit:pending_)
            if(hit.age>=hit.duration)arrivals.push_back(std::move(hit));
        std::erase_if(pending_,[](const auto& hit){return hit.age>=hit.duration;});
        return arrivals;
    }
    const PendingHit* FindPending(uint64_t shotId) const {
        const auto hit=std::find_if(pending_.begin(),pending_.end(),[&](const auto& pending) {
            return pending.event.shotId==shotId;
        });
        return hit==pending_.end()?nullptr:&*hit;
    }
    bool HasPendingContact(uint32_t actorId) const {
        return std::any_of(pending_.begin(),pending_.end(),[actorId](const auto& hit) {
            return hit.event.targetActorId==actorId && RailPrimaryContact::Matches(hit.event);
        });
    }
    void ObserveContact(const WeaponFeedbackEvent& event) {
        if(event.sequence<=lastContactSequence_)return;
        lastContactSequence_=event.sequence;
        PresentContact(event);
    }
    void PresentContact(const WeaponFeedbackEvent& event) {
        using namespace rail_primary_kill_detail;
        if(!RailPrimaryContact::Matches(event) || !Finite(event.worldPosition) ||
            !Finite(event.worldNormal) || !Finite(event.incomingDirection))return;
        const bool plated=event.audioCueId=="weapon_impact_armor";
        const auto prior=std::find_if(contacts_.rbegin(),contacts_.rend(),[&](const auto& hit) {
            return hit.actorId==event.targetActorId && hit.plated==plated && hit.age<=.15f;
        });
        const uint32_t streak=prior==contacts_.rend()?0u:(std::min)(prior->streak+1,4u);
        if(contacts_.size()>=24)contacts_.erase(contacts_.begin());
        contacts_.push_back({event.shotId,event.worldPosition,Unit(event.worldNormal,{0,0,-1}),
            Unit(event.incomingDirection,{0,0,1}),0,plated,event.weakPoint,event.targetActorId,streak});
    }
    bool ObserveFeedback(const WeaponFeedbackEvent& event,float size=1,const TwinShieldDronePose* pose=nullptr) {
        if(event.sequence==0 || event.sequence<=lastSequence_) return false;
        lastSequence_=event.sequence;
        ObserveContact(event);
        return Enqueue(event,size,pose);
    }
    bool Enqueue(const WeaponFeedbackEvent& event,float size=1,const TwinShieldDronePose* pose=nullptr) {
        using namespace rail_primary_kill_detail;
        if(!RailPrimaryKill::Matches(event) ||
            !Finite(event.worldPosition) || !Finite(event.worldNormal) || !Finite(event.incomingDirection) || !std::isfinite(size) ||
            std::find(history_.begin(),history_.end(),event.shotId)!=history_.end()) return false;
        history_[historyCursor_++%history_.size()]=event.shotId;
        if(kills_.size()>=kCapacity) kills_.erase(kills_.begin());
        kills_.push_back({event.shotId,event.targetActorId,event.worldPosition,Unit(event.worldNormal,{0,0,-1}),
            Unit(event.incomingDirection,{0,0,1}),(std::clamp)(size,0.65f,2.4f),0});
        if(pose && pose->visible && pose->primaryDestruction) {
            kills_.back().dronePose=*pose;
            kills_.back().hasDronePose=true;
        }
        ++newCount_;
        return true;
    }
    bool Visible() const { return !kills_.empty() || !contacts_.empty(); }
    bool ContainsActor(uint32_t actorId) const {
        return std::any_of(kills_.begin(),kills_.end(),[actorId](const auto& kill){return kill.actorId==actorId;});
    }
    size_t NewCount() const { return newCount_; }
    std::span<const RailPrimaryKill> Kills() const { return kills_; }
    std::span<const RailPrimaryContact> Contacts() const { return contacts_; }
private:
    std::vector<RailPrimaryKill> kills_;
    std::vector<RailPrimaryContact> contacts_;
    std::vector<PendingHit> pending_;
    std::array<uint64_t,128> history_{};
    size_t historyCursor_=0,newCount_=0;
    uint64_t lastSequence_=0;
    uint64_t lastContactSequence_=0;
};
