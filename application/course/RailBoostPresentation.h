#pragma once

#include "utils/math/MathUtils.h"
#include "RailManualBoost.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace rail_boost_detail {
inline ge3::Vector3 Add(ge3::Vector3 a, ge3::Vector3 b) { return {a.x+b.x,a.y+b.y,a.z+b.z}; }
inline ge3::Vector3 Mul(ge3::Vector3 a, float s) { return {a.x*s,a.y*s,a.z*s}; }
inline float Dot(ge3::Vector3 a, ge3::Vector3 b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
inline ge3::Vector3 Point(ge3::Vector3 p, const ge3::Matrix4x4& m) {
    return {p.x*m.m[0][0]+p.y*m.m[1][0]+p.z*m.m[2][0]+m.m[3][0],
        p.x*m.m[0][1]+p.y*m.m[1][1]+p.z*m.m[2][1]+m.m[3][1],
        p.x*m.m[0][2]+p.y*m.m[1][2]+p.z*m.m[2][2]+m.m[3][2]};
}
inline float Smooth(float x) { x=(std::clamp)(x,0.0f,1.0f); return x*x*(3-2*x); }
}

// Shared by the physical exhaust housings and the body-attached VFX.
struct RailBoostExhaust final {
    static constexpr float kRootX=2.55f, kRootY=0.02f, kRootZ=0.70f;
    static ge3::Vector3 Root(float side) { return {side*kRootX,kRootY,kRootZ}; }
};

struct RailBoostPresentationInput final {
    float deltaTime=0, distance=0, speed=0, strength=0, ignition=0,nearFlow=0,thrust=0;
    float poweredExhaustStrength=-1.0f; // Negative uses the shared strength for callers without separate throttle feedback.
    bool gameplayActive=false;
    bool manualBoostStarted=false;
    bool manualBoostSustaining=false;
    bool manualBoostHeld=false;
    ge3::Matrix4x4 bodyWorld=ge3::MakeIdentity4x4();
    ge3::Vector3 ground{}, forward{0,0,1}, right{1,0,0}, up{0,1,0};
};
struct RailBoostRibbon final {
    ge3::Vector3 head{}, tail{};
    float width=0, opacity=0;
    bool propulsion=false;
    bool wake=false;
};
struct RailBoostIgnitionFlame final {
    ge3::Vector3 nozzle{}, tip{};
    float width=0;
};
struct RailBoostDust final {
    ge3::Vector3 center{};
    float radius=0, opacity=0;
    uint32_t seed=0;
};
struct RailBoostGroundMark final {
    ge3::Vector3 center{},horizontal{},vertical{};
    float opacity=0;
    uint32_t seed=0;
};
struct RailBoostPresentationFrame final {
    // Enough world streaks to cover their approach at the full 2x speed;
    // premature recycling used to remove them before reaching the near field.
    static constexpr size_t kMaximumWindRibbons=96;
    std::array<RailBoostRibbon,kMaximumWindRibbons+4> ribbons{};
    std::array<RailBoostDust,40> dust{};
    std::array<RailBoostGroundMark,32> groundMarks{};
    size_t ribbonCount=0, dustCount=0;
    size_t groundMarkCount=0;
    float strength=0, animationUvY=0, ignition=0, ignitionShock=0,thrust=0;
    float manualFlash=0, manualFlame=0, manualFlameDissolve=0, manualCore=0, nozzleOpacity=0;
    std::array<RailBoostIgnitionFlame,2> ignitionFlames{};
    std::array<ge3::Vector4,2> lights{}; // world position + local radiance strength
    ge3::Vector3 exhaustRight{1,0,0}, exhaustUp{0,1,0};
    ge3::Vector3 ignitionFlameRight{1,0,0};
};

// Bounded world-space exhaust, wheel dust and near-ground air streaks. Only
// the two exhaust roots follow the rendered body; emitted particles stay in
// the world. No collision queries, gameplay actors or per-enemy work.
class RailBoostPresentation final {
public:
    static constexpr float kIgnitionShockSeconds=0.12f;
    static constexpr float kManualFlameSeconds=.60f;
    static constexpr float kManualWakeSeconds=.43f;
    void Reset() { *this=RailBoostPresentation{}; }
    bool Visible() const {
        return frame_.ribbonCount>0 || frame_.dustCount>0 || frame_.groundMarkCount>0 || frame_.manualFlame>0;
    }
    const RailBoostPresentationFrame& Frame() const { return frame_; }
    void Update(const RailBoostPresentationInput& in) {
        if (!std::isfinite(in.deltaTime) || in.deltaTime<=0) return;
        if (!in.gameplayActive || !std::isfinite(in.distance) || !std::isfinite(in.speed)) { Reset(); return; }
        const float dt=(std::min)(in.deltaTime,0.1f);
        float travel=initialized_ ? in.distance-previousDistance_ : 0;
        if (travel<0 || travel>24) { Reset(); travel=0; }
        const ge3::Vector3 from=initialized_ ? previousGround_ : in.ground;
        initialized_=true; previousDistance_=in.distance; previousGround_=in.ground;
        const bool manualReleased = manualWasHeld_ && !in.manualBoostHeld && frame_.manualCore > .005f &&
            frame_.ribbonCount >= 2 && frame_.ribbons[0].propulsion && !frame_.ribbons[0].wake;
        if (manualReleased) {
            manualWake_.jets = {frame_.ribbons[0], frame_.ribbons[1]};
            manualWake_.edges = frame_.ignitionFlames;
            manualWake_.edgeRight = frame_.ignitionFlameRight;
            manualWake_.edgeOpacity = manualIgnitionAge_ < kManualFlameSeconds ? frame_.manualFlame : 0.0f;
            manualWake_.edgeDissolve = frame_.manualFlameDissolve;
            // Carry the spent jet along the release tangent at a lower speed than the cart.
            manualWake_.velocity = rail_boost_detail::Mul(in.forward, (std::max)(0.0f, in.speed - 9.0f));
            manualWake_.age = 0.0f;
            manualCoreBlend_ = 0.0f;
            manualIgnitionAge_ = kManualFlameSeconds;
        }
        manualWasHeld_ = in.manualBoostHeld;
        manualWake_.age = (std::min)(kManualWakeSeconds, manualWake_.age + dt);
        const float ignition=std::isfinite(in.ignition) ? (std::clamp)(in.ignition,0.0f,1.0f) : 0;
        const float target=(std::max)(ignition*0.65f,
            std::isfinite(in.strength) ? (std::clamp)(in.strength,0.0f,1.0f) : 0.0f);
        strength_+=(target-strength_)*(1-std::exp(-(target>strength_?18.0f:9.0f)*dt));
        const float poweredTarget = in.poweredExhaustStrength >= 0.0f
            ? (std::max)(ignition * .65f, (std::min)(1.0f, in.poweredExhaustStrength)) : target;
        exhaustStrength_ = manualReleased ? poweredTarget : exhaustStrength_ +
            (poweredTarget - exhaustStrength_) * (1.0f - std::exp(-(poweredTarget > exhaustStrength_ ? 18.0f : 9.0f) * dt));
        const float nearTarget=std::isfinite(in.nearFlow)?(std::clamp)(in.nearFlow,0.0f,1.0f):0;
        nearStrength_+=(nearTarget-nearStrength_)*(1-std::exp(-18.0f*dt));
        clock_+=dt;
        for (auto& p:particles_) if (p.live) {
            p.age+=dt;
            if (p.age>=p.life || rail_boost_detail::Dot(
                rail_boost_detail::Add(p.origin,rail_boost_detail::Mul(in.ground,-1)),in.forward)<-15) p.live=false;
        }
        for(auto& p:ground_)if(p.live) {
            p.age+=dt;
            if(p.age>=p.life || rail_boost_detail::Dot(rail_boost_detail::Add(p.mark.center,
                rail_boost_detail::Mul(in.ground,-1)),in.forward)<-15)p.live=false;
        }
        if(nearStrength_>.05f && travel>0 && in.speed>1) {
            const float total=nearDistance_+travel;
            const std::uint32_t count=(std::min)(6u,std::uint32_t(total/1.1f));
            for(std::uint32_t i=0;i<count;++i)for(float side:{-1.0f,1.0f})SpawnGround(in,side);
            nearDistance_=std::fmod(total,1.1f);
        }else nearDistance_=0;
        if (strength_>0.05f && travel>0 && in.speed>1) {
            const auto emitAlong=[&](float& remainder,float spacing,bool wind) {
                const float total=remainder+travel;
                const std::int32_t count=(std::min)(12,std::int32_t(total/spacing));
                const float first=spacing-remainder;
                for (std::int32_t i=0;i<count;++i) {
                    const float f=(std::clamp)((first+i*spacing)/travel,0.0f,1.0f);
                    const auto ground=rail_boost_detail::Add(from,rail_boost_detail::Mul(
                        rail_boost_detail::Add(in.ground,rail_boost_detail::Mul(from,-1)),f));
                    Spawn(in,ground,wind,(1-f)*dt);
                    if (!wind) Spawn(in,ground,false,(1-f)*dt);
                }
                remainder=std::fmod(total,spacing);
            };
            emitAlong(dustDistance_,1.10f/(0.35f+0.65f*strength_),false);
            emitAlong(windDistance_,0.48f/(0.35f+0.65f*strength_),true);
        } else { dustDistance_=windDistance_=0; }
        const float thrust=std::isfinite(in.thrust)?(std::clamp)(in.thrust,0.0f,1.0f):0;
        frame_={}; frame_.strength=strength_; frame_.ignition=ignition; frame_.thrust=thrust;
        for(const auto& p:ground_)if(p.live && nearStrength_>.006f && frame_.groundMarkCount<frame_.groundMarks.size()) {
            auto mark=p.mark;
            mark.opacity=nearStrength_*.30f*rail_boost_detail::Smooth(p.age/.04f)*
                rail_boost_detail::Smooth((p.life-p.age)/.18f);
            frame_.groundMarks[frame_.groundMarkCount++]=mark;
        }
        // Reuse the real ignition clock. Rendering at a higher rate, pausing,
        // or holding the key cannot retrigger the brief optical response.
        const float ignitionAge=RailManualBoost::kIgnitionSeconds*(1.0f-std::sqrt(ignition));
        const float shock=(std::clamp)(1.0f-ignitionAge/kIgnitionShockSeconds,0.0f,1.0f);
        frame_.ignitionShock=shock*shock;
        frame_.exhaustRight={in.bodyWorld.m[0][0],in.bodyWorld.m[0][1],in.bodyWorld.m[0][2]};
        frame_.exhaustUp={in.bodyWorld.m[1][0],in.bodyWorld.m[1][1],in.bodyWorld.m[1][2]};
        frame_.ignitionFlameRight = frame_.exhaustRight;
        frame_.animationUvY=2*float(uint32_t(clock_*60.0f)%64);
        manualIgnitionAge_ = in.manualBoostStarted ? 0.0f : (std::min)(kManualFlameSeconds, manualIgnitionAge_ + dt);
        const bool igniting = manualIgnitionAge_ < kManualFlameSeconds;
        if (in.manualBoostStarted) {
            manualCoreBlend_ = 1.0f;
        } else if (in.manualBoostSustaining) {
            manualCoreBlend_ = (std::min)(1.0f, manualCoreBlend_ + dt / .16f);
        } else if (!igniting) {
            manualCoreBlend_ = (std::max)(0.0f, manualCoreBlend_ - dt / .22f);
        }
        frame_.manualCore = rail_boost_detail::Smooth(manualCoreBlend_);
        frame_.nozzleOpacity = (std::min)(1.0f, exhaustStrength_ + ignition * .65f);
        if (igniting) {
            using rail_boost_detail::Smooth;
            constexpr float kPeakAge = .12f;
            constexpr float kSettleAge = .20f;
            const float spread = Smooth(manualIgnitionAge_ / kPeakAge);
            const float settle = Smooth((manualIgnitionAge_ - kSettleAge) / (kManualFlameSeconds - kSettleAge));
            const float flare = .28f + .72f * spread;
            frame_.manualFlash = 1.0f - Smooth(manualIgnitionAge_ / .076f);
            frame_.manualFlame = (1.0f - settle) * (.69f + .31f * spread);
            frame_.manualFlameDissolve = settle;
            for (size_t i = 0; i < frame_.ignitionFlames.size(); ++i) {
                const float side = i == 0 ? -1.0f : 1.0f;
                auto root = RailBoostExhaust::Root(side);
                root.z -= .06f;
                const auto tip = ge3::Vector3{root.x, root.y, root.z - (2.65f + 3.68f * flare * (1.0f - .30f * settle))};
                frame_.ignitionFlames[i] = {rail_boost_detail::Point(root, in.bodyWorld),
                    rail_boost_detail::Point(tip, in.bodyWorld), .68f + 2.55f * flare * (1.0f - .68f * settle)};
            }
        }
        if (exhaustStrength_ > .012f || frame_.manualCore > .005f) for (float side:{-1.0f,1.0f}) {
            // Keep this same jet visible through ignition and the speed ramp.
            auto root=RailBoostExhaust::Root(side);
            root.z-=0.025f; // just outside the rear-facing metal lip
            const auto head=rail_boost_detail::Point(root,in.bodyWorld);
            const float core = frame_.manualCore;
            const float length = 2.9f + 2.4f * exhaustStrength_ + .7f * ignition + 2.4f * thrust;
            const float width = (.70f + .40f * exhaustStrength_ + .26f * ignition) * (1.0f - .14f * thrust);
            const float rearLength = std::lerp(length, (std::max)(length, 5.85f), core);
            const float rearWidth = std::lerp(width, .67f + .25f * frame_.manualFlame, core);
            const float opacity = std::lerp(frame_.nozzleOpacity, (std::max)(frame_.nozzleOpacity, .66f), core);
            const auto tail=rail_boost_detail::Point( {root.x + side * (.45f + .22f * exhaustStrength_) * (1.0f - core),
                    root.y - .12f * (1.0f - core), root.z - rearLength}, in.bodyWorld);
            frame_.ribbons[frame_.ribbonCount++]={head,tail,rearWidth,opacity,true};
            // Small unshadowed lights stay outside the hull; their six-unit
            // cutoff bounds the bounce to the cart and passing rail/ground.
            const auto light=rail_boost_detail::Point({root.x+side*0.16f,root.y+0.10f,root.z-0.32f},in.bodyWorld);
            frame_.lights[side<0 ? 0:1]={light.x,light.y,light.z,0.95f*exhaustStrength_+2.0f*ignition+1.2f*thrust};
        }
        if (manualWake_.age < kManualWakeSeconds) {
            using namespace rail_boost_detail;
            const float progress = manualWake_.age / kManualWakeSeconds;
            const float fade = 1.0f - Smooth(progress);
            const float drain = .66f * Smooth(progress);
            const auto carry = Mul(manualWake_.velocity, manualWake_.age);
            for (const auto& jet : manualWake_.jets) {
                const auto downstream = Add(jet.tail, Mul(jet.head, -1.0f));
                const auto head = Add(Add(jet.head, carry), Mul(downstream, drain));
                frame_.ribbons[frame_.ribbonCount++] = {
                    head, Add(jet.tail, carry), jet.width * (1.0f + .24f * progress), jet.opacity * fade, true, true};
            }
            if (!igniting && manualWake_.edgeOpacity > .005f) {
                frame_.manualFlame = manualWake_.edgeOpacity * fade;
                frame_.manualFlameDissolve = std::lerp(manualWake_.edgeDissolve, 1.0f, progress);
                frame_.ignitionFlameRight = manualWake_.edgeRight;
                for (size_t i = 0; i < manualWake_.edges.size(); ++i) {
                    const auto& edge = manualWake_.edges[i];
                    frame_.ignitionFlames[i] = {Add(edge.nozzle, carry), Add(edge.tip, carry), edge.width};
                }
            }
        }
        for (const auto& p:particles_) if (p.live && strength_>0.006f) {
            const float fade=rail_boost_detail::Smooth(p.age/0.06f)*
                rail_boost_detail::Smooth((p.life-p.age)/0.20f);
            const auto pos=rail_boost_detail::Add(p.origin,rail_boost_detail::Mul(p.velocity,p.age));
            const float opacity=fade*p.strength*std::sqrt(strength_);
            if (p.wind && frame_.ribbonCount<frame_.ribbons.size()) {
                frame_.ribbons[frame_.ribbonCount++]={pos,
                    rail_boost_detail::Add(pos,rail_boost_detail::Mul(p.direction,-p.size)),
                    0.022f+0.010f*float(p.seed%3),opacity*0.42f,false};
            } else if (!p.wind && frame_.dustCount<frame_.dust.size()) {
                frame_.dust[frame_.dustCount++]={pos,p.size+p.age*0.85f,opacity*0.14f,p.seed};
            }
        }
    }
private:
    float manualIgnitionAge_ = kManualFlameSeconds;
    float manualCoreBlend_ = 0.0f;
    float exhaustStrength_ = 0.0f;
    bool manualWasHeld_ = false;
    struct ManualExhaustWake {
        std::array<RailBoostRibbon,2> jets{};
        std::array<RailBoostIgnitionFlame,2> edges{};
        ge3::Vector3 edgeRight{1,0,0};
        ge3::Vector3 velocity{};
        float edgeOpacity=0, edgeDissolve=0;
        float age=kManualWakeSeconds;
    } manualWake_;
    struct Particle {
        ge3::Vector3 origin{},velocity{},direction{};
        float age=0,life=0,size=0,strength=0;
        uint32_t seed=0;
        bool live=false,wind=false;
    };
    float Random() { seed_=seed_*1664525u+1013904223u; return float(seed_>>8)*(1.0f/16777216.0f); }
    void Spawn(const RailBoostPresentationInput& in,ge3::Vector3 ground,bool wind,float age) {
        const size_t begin=wind?40:0,end=wind?particles_.size():40;
        size_t slot=begin;
        for (size_t i=begin;i<end;++i) {
            if (!particles_[i].live) {slot=i;break;}
            if (particles_[i].age/particles_[i].life>particles_[slot].age/particles_[slot].life) slot=i;
        }
        const float sign=(serial_++%2)?-1.0f:1.0f;
        const bool close=wind && in.nearFlow>.05f;
        const float ahead=wind?(close?6+Random()*16:14+Random()*22):-2.0f;
        const float lateral=sign*(wind?(close?5.5f+Random()*4.0f:3.8f+Random()*5.5f):1.75f+Random()*0.30f);
        const float height=wind?(close?.25f+Random()*2.7f:.22f+Random()*1.35f):.12f;
        Particle p;
        p.origin=rail_boost_detail::Add(ground,rail_boost_detail::Add(
            rail_boost_detail::Mul(in.forward,ahead),rail_boost_detail::Add(
            rail_boost_detail::Mul(in.right,lateral),rail_boost_detail::Mul(in.up,height))));
        p.velocity=wind?ge3::Vector3{}:rail_boost_detail::Add(rail_boost_detail::Mul(in.right,sign*(1.0f+Random())),
            rail_boost_detail::Add(rail_boost_detail::Mul(in.up,0.4f+Random()*0.4f),
            rail_boost_detail::Mul(in.forward,-in.speed*0.045f)));
        p.direction=in.forward;
        p.age=age; p.life=wind?(std::min)(2.6f,(ahead+14)/(std::max)(1.0f,in.speed)):0.55f+Random()*0.25f;
        p.size=wind?(std::clamp)(in.speed*0.095f,1.5f,10.0f):0.18f+Random()*0.15f;
        p.strength=strength_; p.seed=seed_%128; p.live=true; p.wind=wind;
        particles_[slot]=p;
    }
    void SpawnGround(const RailBoostPresentationInput& in,float side) {
        auto slot=std::find_if(ground_.begin(),ground_.end(),[](const auto& p){return !p.live;});
        if(slot==ground_.end())slot=std::max_element(ground_.begin(),ground_.end(),[](const auto& a,const auto& b){return a.age/a.life<b.age/b.life;});
        const float ahead=5+Random()*15,lateral=side*(3.9f+Random()*3.4f);
        GroundParticle p;p.live=true;p.life=(std::min)(2.6f,(ahead+14)/(std::max)(1.0f,in.speed));
        p.mark.center=rail_boost_detail::Add(in.ground,rail_boost_detail::Add(rail_boost_detail::Mul(in.forward,ahead),
            rail_boost_detail::Add(rail_boost_detail::Mul(in.right,lateral),rail_boost_detail::Mul(in.up,.06f))));
        const float angle=(Random()-.5f)*1.4f,c=std::cos(angle),s=std::sin(angle);
        const auto right=rail_boost_detail::Add(rail_boost_detail::Mul(in.right,c),rail_boost_detail::Mul(in.forward,s));
        const auto along=rail_boost_detail::Add(rail_boost_detail::Mul(in.forward,c),rail_boost_detail::Mul(in.right,-s));
        p.mark.horizontal=rail_boost_detail::Mul(right,.06f+Random()*.10f);
        p.mark.vertical=rail_boost_detail::Mul(along,.10f+Random()*.15f+(std::min)(.3f,in.speed*.003f));
        p.mark.seed=seed_;*slot=p;
    }
    struct GroundParticle {RailBoostGroundMark mark{};float age=0,life=1;bool live=false;};
    std::array<GroundParticle,32> ground_{};
    std::array<Particle,40+RailBoostPresentationFrame::kMaximumWindRibbons> particles_{};
    RailBoostPresentationFrame frame_{};
    ge3::Vector3 previousGround_{};
    float previousDistance_=0, strength_=0,nearStrength_=0,clock_=0,dustDistance_=0,windDistance_=0,nearDistance_=0;
    bool initialized_=false;
    uint32_t seed_=8041,serial_=0;
};
