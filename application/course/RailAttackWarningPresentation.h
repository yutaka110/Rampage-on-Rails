#pragma once

#include <cstdint>

#include "EnemyAttackLaneTelegraphRenderer.h"
#include "PlayerHitboxSystem.h"
#include "RailEnemyEnergyPalette.h"
#include "RailGatlingAttack.h"
#include "RailGroundBatteryAttack.h"
#include "RailHeavyAttack.h"
#include "RailGroundBatteryCharge.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <unordered_map>

enum class RailWarningWeapon : unsigned char { kOrdinary, kRapid, kHeavy };
inline RailWarningWeapon RailWarningWeaponFor(const CourseEnemyActor& actor) {
    if(actor.desc.actorAssetId=="short_mothership_rapid") return RailWarningWeapon::kRapid;
    if(actor.desc.actorAssetId=="short_mothership_heavy") return RailWarningWeapon::kHeavy;
    return RailWarningWeapon::kOrdinary;
}

struct RailWarningSource {
    uint32_t actorId=0;
    uint64_t intent=0;
    RailWarningWeapon weapon=RailWarningWeapon::kOrdinary;
    bool groundBattery=false;
    std::array<ge3::Vector3,2> muzzles{};
    size_t muzzleCount=0;
    float charge=0,radius=0.6f,flash=0;
    float visibleAge=0,onset=0;
    bool primary=false,fired=false,imminent=false;
    bool firstHeavyCharge=false;
    float shellRadius=0,secondsToFire=0;
    std::array<ge3::Vector3,2> shellDirections{};
};
struct RailWarningSprite {
    ge3::Vector3 center{},horizontal{},vertical{};
    ge3::Vector4 color{};
    float atlas=16;
};
struct RailIncomingWarning {
    uint64_t projectileId=0;
    ge3::Vector3 world{};
    float timeToApproach=0,missDistance=0,radius=0;
    bool active=false,critical=false,shootable=false;
};

// Sizes are in reference pixels at 720p, independent of enemy distance.
struct RailOrdinaryWarningStyle {
    float rayRadius=0,rayLength=0,coreRadius=0,opacity=0;
};
struct RailBatteryWarningStyle {
    float extent=0,coreRadius=0,stroke=0,opacity=0;
    std::int32_t litStages=0;
};
struct RailBatteryWarningStroke {
    ge3::Vector2 start{},end{};
    float width=0;
    ge3::Vector4 ink{};
};

// Presentation only. Every charging source must belong to a lane admitted by
// the authoritative warning system. No timers, aim solutions or damage change.
class RailAttackWarningPresentation final {
public:
    static constexpr size_t kMaxSources=3;
    void Reset(){sources_.clear();flashes_.clear();dissolving_.clear();primary_=0;clock_=0;}
    void CancelActor(uint32_t id){
        const auto source=std::find_if(sources_.begin(),sources_.end(),[&](const auto& s){return s.actorId==id;});
        if(source!=sources_.end() && source->shellRadius>0) {
            if(dissolving_.size()==kMaxSources)dissolving_.erase(dissolving_.begin());
            dissolving_.push_back({*source,clock_});
        }
        std::erase_if(sources_,[&](const auto& s){return s.actorId==id;});flashes_.erase(id);
    }
    const auto& Sources() const{return sources_;}
    bool HasDissolvingCharges()const{return !dissolving_.empty();}
    template<class Emit>
    void VisitMuzzleCharges(const CourseSpawnRuntime& runtime,Emit emit)const {
        const auto visit=[&](const RailWarningSource& source,float opacity,bool dissolving) {
            if(source.fired || source.shellRadius<=0)return;
            const auto& bullets=runtime.Bullets();
            const bool fired=std::any_of(bullets.begin(),bullets.end(),[&](const auto& bullet) {
                return bullet.ownerActorId==source.actorId && bullet.attackIntentSequence==source.intent &&
                    (RailGroundBattery::IsProjectile(bullet.definitionId) || RailHeavy::IsProjectile(bullet.definitionId) ||
                        RailGatling::IsProjectile(bullet.definitionId)) &&
                    (bullet.active || bullet.hitConsumed);
            });
            if(fired)return;
            for(size_t barrel=0;barrel<source.muzzleCount;++barrel)emit(source,barrel,opacity,dissolving);
        };
        for(const auto& source:sources_)visit(source,1.0f,false);
        for(const auto& dissolve:dissolving_) {
            const float opacity=1-RailGroundBatteryCharge::Smooth(clock_-dissolve.started,0,RailGroundBatteryCharge::kDissolveSeconds);
            if(opacity>0)visit(dissolve.source,opacity,true);
        }
    }
    bool Presented(uint32_t id,uint64_t intent)const {
        return std::any_of(sources_.begin(),sources_.end(),[&](const auto& s){return s.actorId==id && s.intent==intent && !s.fired;});
    }
    void Update(const EnemyAttackTelegraphFrame& warnings,const EnemyAttackLaneTelegraphRenderFrame& lanes,
            const CourseSpawnRuntime& runtime,const RailPath& rail,float time) {
        if(!std::isfinite(time))time=clock_;
        if(time<clock_)Reset();
        const float dt=(std::max)(0.0f,time-clock_);
        std::array<RailWarningSource,kMaxSources> previous{};
        const size_t previousCount=(std::min)(sources_.size(),kMaxSources);
        std::copy_n(sources_.begin(),previousCount,previous.begin());
        clock_=time;sources_.clear();
        std::erase_if(dissolving_,[&](const auto& entry){return time-entry.started>=RailGroundBatteryCharge::kDissolveSeconds;});
        for(const auto& cue:warnings.cues) {
            if(sources_.size()>=kMaxSources || !cue.onScreen || cue.occluded)continue;
            const auto actor=std::find_if(runtime.Enemies().begin(),runtime.Enemies().end(),[&](const auto& a){return a.actorId==cue.actorId;});
            if(actor==runtime.Enemies().end() || actor->desc.hitPoints<=0)continue;
            const bool fired=cue.phase==EnemyAttackTelegraphPhase::kFired;
            const bool admitted=std::any_of(lanes.lanes.begin(),lanes.lanes.end(),[&](const auto& l){return l.actorId==cue.actorId && l.attackIntentSequence==cue.attackIntentSequence && l.attackTokenId==cue.attackTokenId;});
            if(!fired && !admitted)continue;
            RailWarningSource source;source.actorId=cue.actorId;source.intent=cue.attackIntentSequence;
            source.weapon=RailWarningWeaponFor(*actor);source.fired=fired;
            source.groundBattery=RailGroundBattery::IsPredictive(actor->desc.actorAssetId);
            // The committed shell drives the gun's white flash at its actual
            // launch position. Avoid drawing a second flash at the warning socket.
            if(fired && source.groundBattery)continue;
            source.firstHeavyCharge=source.weapon==RailWarningWeapon::kHeavy && !fired && actor->fireSequence==0;
            source.imminent=cue.phase==EnemyAttackTelegraphPhase::kImminent;
            source.charge=(std::clamp)(cue.urgency,0.0f,1.0f);
            if(!fired) {
                const auto prior=std::find_if(previous.begin(),previous.begin()+previousCount,[&](const auto& p){
                    return p.actorId==source.actorId && p.intent==source.intent && !p.fired;});
                source.visibleAge=prior==previous.begin()+previousCount?0:prior->visibleAge+dt;
                // A single 240ms acquisition swell, tied to this attack intent.
                // It remains frozen during pause and never becomes a strobe.
                source.onset=(std::clamp)(1-source.visibleAge/.24f,0.0f,1.0f);
            }
            source.radius=source.weapon==RailWarningWeapon::kHeavy?1.15f:source.weapon==RailWarningWeapon::kRapid?0.72f:0.55f;
            if(source.weapon!=RailWarningWeapon::kOrdinary || source.groundBattery) {
                // Turret meshes do not populate the drone weaponMount cache.
                // Use the execution resolver: rapid lights two launch barrels,
                // while the single heavy round lights its actual barrel only.
                const std::int32_t barrels=(std::clamp)(actor->desc.bulletCount,1,2);
                for(std::int32_t barrel=0;barrel<barrels;++barrel)
                    source.muzzles[source.muzzleCount++]=ResolveEnemyProjectileWorldPosition(rail,
                        ResolveEnemyProjectileMuzzleRailPosition(*actor,barrel));
            } else if(actor->weaponMount.ready) {
                for(const auto& muzzle:actor->weaponMount.muzzleRail) {
                    const auto world=ResolveEnemyProjectileWorldPosition(rail,muzzle);
                    if(source.muzzleCount && Distance(world,source.muzzles[0])<0.1f)continue;
                    source.muzzles[source.muzzleCount++]=world;
                }
            } else {source.muzzles[0]=cue.worldPosition;source.muzzleCount=1;}
            if(source.groundBattery || source.weapon!=RailWarningWeapon::kOrdinary) {
                const auto& definition=actor->desc.projectileDefinition;
                source.shellRadius=(std::max)(.05f,definition.radius*definition.shootDownRadiusScale);
                source.secondsToFire=cue.timeToFire;
                for(size_t barrel=0;barrel<source.muzzleCount;++barrel) {
                    auto aim=ResolveTurretAimDirection(*actor);
                    float distance=actor->desc.spawnDistance+actor->desc.distanceOffset;
                    if(barrel<cue.projectileLaunches.size()) {
                        const auto& launch=cue.projectileLaunches[barrel];
                        aim={launch.lateralSpeed,launch.verticalSpeed,launch.forwardSpeed};
                        distance=launch.spawnDistance+launch.distanceOffset;
                    }
                    const auto sample=rail.Evaluate(distance);
                    source.shellDirections[barrel]=Add(Add(Mul(sample.right,aim.x),Mul(sample.up,aim.y)),Mul(sample.tangent,aim.z));
                }
            }
            if(fired) {
                auto& flash=flashes_[cue.actorId];
                if(flash.sequence!=cue.fireSequence){flash.sequence=cue.fireSequence;flash.started=time;flash.muzzles=source.muzzles;flash.count=source.muzzleCount;}
                const float age=(std::max)(0.0f,time-flash.started);
                source.flash=(std::max)(0.0f,1-age/0.12f);
                source.charge=0; // Keep the flash attached to the recoiling live barrel.
                if(source.flash<=0)continue;
            }
            sources_.push_back(source);
        }
        const auto retained=std::find_if(sources_.begin(),sources_.end(),[&](const auto& s){return s.actorId==primary_ && !s.fired;});
        if(retained==sources_.end()) {
            const auto next=std::find_if(sources_.begin(),sources_.end(),[](const auto& s){return !s.fired;});
            primary_=next==sources_.end()?0:next->actorId;
        }
        for(auto& source:sources_)source.primary=source.actorId==primary_;
        std::erase_if(flashes_,[&](const auto& entry){return time-entry.second.started>1;});
    }

    static RailOrdinaryWarningStyle OrdinaryStyle(const RailWarningSource& source) {
        const float c=(std::clamp)(source.charge,0.0f,1.0f);
        const float smooth=c*c*(3-2*c);
        if(source.groundBattery)
            return {22-9*smooth+7*source.onset,source.imminent?7.0f:11.0f,
                source.imminent?6.0f:3.6f,source.primary?1.0f:.85f};
        // One inward motion follows the authoritative countdown. The compact
        // diamond is reserved for Imminent, so a looping sparkle cannot imply
        // that an enemy has fired or restarted its preparation.
        return {32-19*smooth+18*source.onset,source.imminent?9.0f:14.0f+6*source.onset,
            source.imminent?7.0f:4.0f,source.primary?1.0f:.85f};
    }

    static float OrdinaryWorldRadius(float physicalRadius,float worldPerPixel) {
        return worldPerPixel>0?(std::clamp)(physicalRadius,worldPerPixel*10,worldPerPixel*17):physicalRadius;
    }

    static RailBatteryWarningStyle BatteryStyle(const RailWarningSource& source) {
        const float c=(std::clamp)(source.charge,0.0f,1.0f),smooth=c*c*(3-2*c);
        const float opacity=source.primary?1.0f:.85f;
        if(source.weapon==RailWarningWeapon::kHeavy)
            return {38-20*smooth+16*source.onset,source.imminent?11.0f:6.0f+3*c,source.imminent?6.0f:4.8f,opacity,0};
        // Three charging stages, not a projectile count. The real rapid
        // battery fires a pair; its paired bars remain on both sides.
        return {26-11*smooth+14*source.onset,source.imminent?5.5f:4.0f,source.imminent?4.3f:3.3f,opacity,
            source.imminent?3:(std::min)(3,1+std::int32_t(c*3))};
    }

    static float BatteryWorldRadius(RailWarningWeapon weapon,float physicalRadius,float worldPerPixel) {
        if(worldPerPixel<=0)return physicalRadius;
        const float minimum=weapon==RailWarningWeapon::kHeavy?17.0f:13.0f;
        const float maximum=weapon==RailWarningWeapon::kHeavy?25.0f:20.0f;
        return (std::clamp)(physicalRadius,worldPerPixel*minimum,worldPerPixel*maximum);
    }

    // Local 720p strokes share a single contrast-backed HUD path. Their shape,
    // rather than hue or periodic flashing, identifies each battery.
    static std::vector<RailBatteryWarningStroke> BatteryStrokes(const RailWarningSource& source) {
        std::vector<RailBatteryWarningStroke> strokes;strokes.reserve(14);
        if(source.fired || source.weapon==RailWarningWeapon::kOrdinary)return strokes;
        const auto& palette=RailEnemyEnergy::For(source.weapon==RailWarningWeapon::kHeavy?RailEnemyEnergy::BatteryKind::kHeavy:RailEnemyEnergy::BatteryKind::kGatling);
        const auto style=BatteryStyle(source);
        const auto line=[&](ge3::Vector2 a,ge3::Vector2 b,float width,ge3::Vector4 ink){strokes.push_back({a,b,width,ink});};
        if(source.weapon==RailWarningWeapon::kRapid) {
            for(std::int32_t stage=0;stage<3;++stage) {
                const float y=float(stage-1)*11;
                const bool lit=stage<style.litStages;
                const ge3::Vector4 ink=lit?palette.ink:RailEnemyEnergy::Alpha(palette.ink,.30f);
                for(float side:{-1.0f,1.0f})
                    line({side*(style.extent+10),y-3},{side*style.extent,y+3},style.stroke,ink);
            }
            if(source.imminent)for(float side:{-1.0f,1.0f})
                line({side*4,-8},{side*4,8},3.0f,RailEnemyEnergy::Alpha(palette.hotInk,.18f));
        } else {
            constexpr float kHalfPi=1.570796327f;
            for(std::int32_t wedge=0;wedge<4;++wedge) {
                const float angle=kHalfPi*wedge,dx=std::cos(angle),dy=std::sin(angle);
                const ge3::Vector2 tip{dx*style.extent,dy*style.extent};
                for(float side:{-1.0f,1.0f})
                    line({tip.x+dx*11-dy*side*7,tip.y+dy*11+dx*side*7},tip,style.stroke,palette.ink);
            }
            // A single large hexagonal core denotes the heavy shot. It becomes
            // its hottest tint only in the authoritative Imminent phase.
            for(std::int32_t edge=0;edge<6;++edge) {
                const float a=1.047197551f*edge,b=1.047197551f*(edge+1);
                line({std::cos(a)*style.coreRadius,std::sin(a)*style.coreRadius}, {std::cos(b)*style.coreRadius,std::sin(b)*style.coreRadius},source.imminent?3.8f:2.6f,
                    RailEnemyEnergy::Alpha(palette.hotInk,source.imminent?.24f:.40f));
            }
        }
        return strokes;
    }

    std::vector<RailWarningSprite> Sprites(ge3::Vector3 right,ge3::Vector3 up,ge3::Vector3 eye={},float pixelWorldScale=0,
        uint32_t customWorldWarningActor=0,uint32_t secondCustomWorldWarningActor=0)const {
        std::vector<RailWarningSprite> sprites;sprites.reserve(160);
        const auto emit=[&](ge3::Vector3 p,ge3::Vector3 h,ge3::Vector3 v,ge3::Vector4 c,float atlas=16.0f){sprites.push_back({p,h,v,c,atlas});};
        constexpr float kPi=3.14159265358979323846f;
        for(const auto& source:sources_)for(size_t barrel=0;barrel<(std::min)(source.muzzleCount,source.muzzles.size());++barrel) {
            if(source.actorId==customWorldWarningActor || source.actorId==secondCustomWorldWarningActor)continue;
            const ge3::Vector3 forward{right.y*up.z-right.z*up.y,right.z*up.x-right.x*up.z,right.x*up.y-right.y*up.x};
            const auto& palette=RailEnemyEnergy::For(source.weapon==RailWarningWeapon::kHeavy?RailEnemyEnergy::BatteryKind::kHeavy:
                source.weapon==RailWarningWeapon::kRapid?RailEnemyEnergy::BatteryKind::kGatling:RailEnemyEnergy::BatteryKind::kNone);
            const auto anchor=source.muzzles[barrel];
            const float depth=(std::max)(0.0f,Dot(Sub(anchor,eye),forward));
            const float r=source.weapon==RailWarningWeapon::kOrdinary
                ?OrdinaryWorldRadius(source.radius,depth*pixelWorldScale)
                :BatteryWorldRadius(source.weapon,source.radius,depth*pixelWorldScale);
            // Lift only the soft sprite surface off the physical barrel. The
            // muzzle/aim anchor itself is unchanged, and terrain still occludes.
            const auto muzzle=Add(anchor,Mul(forward,-.12f));
            if(source.shellRadius>0)continue;
            if(source.fired) {
                const float a=source.flash;
                emit(muzzle,Mul(right,r*(1+1.8f*(1-a))),Mul(up,r*(1+1.8f*(1-a))),RailEnemyEnergy::Alpha(palette.halo,a*.65f));
                emit(muzzle,Mul(right,r*.58f),Mul(up,r*.58f),RailEnemyEnergy::Alpha(palette.hot,a));
                emit(muzzle,Mul(right,r*2.2f),Mul(up,r*.13f),RailEnemyEnergy::Alpha(palette.trail,a),26);
                if(source.weapon==RailWarningWeapon::kHeavy)
                    emit(muzzle,Mul(right,r*.15f),Mul(up,r*1.8f),RailEnemyEnergy::Alpha(palette.hot,a),26);
                else if(source.weapon==RailWarningWeapon::kRapid)for(float side:{-1.0f,1.0f})
                    emit(Add(muzzle,Mul(right,side*r*.32f)),Mul(right,r*.12f),Mul(up,r*.80f),RailEnemyEnergy::Alpha(palette.hot,a),32);
                continue;
            }
            if(source.onset>0) {
                const float size=r*(2.0f+.8f*(1-source.onset));
                emit(muzzle,Mul(right,size),Mul(up,size),RailEnemyEnergy::Alpha(palette.halo,
                    source.onset*(source.primary?.60f:.48f)));
            }
            if(source.weapon==RailWarningWeapon::kOrdinary) {
                const auto style=OrdinaryStyle(source);
                const float c=source.charge,gain=style.opacity;
                emit(muzzle,Mul(right,r*1.65f),Mul(up,r*1.65f),RailEnemyEnergy::Alpha(palette.halo,(.42f+.23f*c)*gain));
                emit(muzzle,Mul(right,r*.92f),Mul(up,r*.92f),RailEnemyEnergy::Alpha(palette.surface,.90f*gain));
                emit(muzzle,Mul(right,r*(source.imminent?.64f:.45f)),Mul(up,r*(source.imminent?.64f:.45f)),
                    RailEnemyEnergy::Alpha(palette.hot,(source.imminent?1.0f:.92f)*gain));
                for(std::int32_t i=0;i<4;++i) {
                    const float angle=kPi*.25f+kPi*.5f*i;
                    const auto direction=Add(Mul(right,std::cos(angle)),Mul(up,std::sin(angle)));
                    const auto tangent=Add(Mul(up,std::cos(angle)),Mul(right,-std::sin(angle)));
                    const auto center=Add(muzzle,Mul(direction,r*style.rayRadius/10));
                    emit(center,Mul(direction,r*style.rayLength/20),Mul(tangent,r*.14f),
                        RailEnemyEnergy::Alpha(palette.trail,gain),32);
                }
                continue;
            }
            const auto style=BatteryStyle(source);
            const float c=source.charge,gain=style.opacity;
            const bool heavy=source.weapon==RailWarningWeapon::kHeavy;
            emit(muzzle,Mul(right,r*(heavy?1.65f:1.25f)),Mul(up,r*(heavy?1.65f:1.25f)),
                RailEnemyEnergy::Alpha(palette.halo,(.44f+.26f*c)*gain));
            emit(muzzle,Mul(right,r*.90f),Mul(up,r*.90f),RailEnemyEnergy::Alpha(palette.surface,.95f*gain));
            if(heavy) {
                emit(muzzle,Mul(right,r*(source.imminent?.66f:.42f+.12f*c)),Mul(up,r*(source.imminent?.66f:.42f+.12f*c)),
                    RailEnemyEnergy::Alpha(palette.hot,(source.imminent?1.0f:.92f)*gain));
                for(std::int32_t i=0;i<8;++i) {
                    const float angle=kPi*.25f*i;
                    const auto direction=Add(Mul(right,std::cos(angle)),Mul(up,std::sin(angle)));
                    const auto tangent=Add(Mul(up,std::cos(angle)),Mul(right,-std::sin(angle)));
                    const auto center=Add(muzzle,Mul(direction,r*style.extent/17));
                    emit(center,Mul(direction,r*.42f),Mul(tangent,r*.18f),RailEnemyEnergy::Alpha(palette.trail,gain),32);
                }
            } else {
                for(float side:{-1.0f,1.0f}) {
                    emit(Add(muzzle,Mul(right,side*r*.28f)),Mul(right,r*.22f),Mul(up,r*(source.imminent?.68f:.48f)),
                        RailEnemyEnergy::Alpha(palette.hot,(source.imminent?1.0f:.92f)*gain),32);
                    for(std::int32_t stage=0;stage<3;++stage) {
                        const auto center=Add(muzzle,Add(Mul(right,side*r*style.extent/13),Mul(up,r*float(stage-1))));
                        const float a=stage<style.litStages?.95f:.16f;
                        emit(center,Mul(right,r*.40f),Mul(up,r*.16f),RailEnemyEnergy::Alpha(palette.trail,a*gain),32);
                    }
                }
            }
        }
        return sprites;
    }

    static RailIncomingWarning Incoming(const CourseSpawnRuntime& runtime,const RailPath& rail,
            float playerDistance,float lateral,float vertical,float playerSpeed,float playerRadius=1.6f,
            uint64_t separatelyMarked=0) {
        RailIncomingWarning best;float bestTime=2;
        const auto player=ResolveEnemyProjectileWorldPosition(rail,{lateral,vertical,playerDistance});
        constexpr float kStep=.01f;
        // Rail distance is not uniformly parameterized within every cubic.
        // Forecast through the same world transform as actual movement.
        const auto playerNext=ResolveEnemyProjectileWorldPosition(rail,{lateral,vertical,playerDistance+playerSpeed*kStep});
        const auto playerVelocity=Mul(Sub(playerNext,player),1/kStep);
        for(const auto& shot:runtime.Bullets()) {
            if(!shot.active || shot.hitConsumed || (separatelyMarked && shot.projectileId==separatelyMarked))continue;
            const float distance=shot.spawnDistance+shot.distanceOffset;
            const auto position=ResolveEnemyProjectileWorldPosition(rail,{shot.lateralOffset,shot.verticalOffset,distance});
            const auto next=ResolveEnemyProjectileWorldPosition(rail,{shot.lateralOffset+shot.lateralSpeed*kStep,
                shot.verticalOffset+shot.verticalSpeed*kStep,distance+shot.forwardSpeed*kStep});
            const auto velocity=Mul(Sub(next,position),1/kStep);
            const auto delta=Sub(position,player),relative=Sub(velocity,playerVelocity);
            const float speed2=Dot(relative,relative);
            if(speed2<.01f)continue;
            const float time=-Dot(delta,relative)/speed2;
            if(time<0 || time>1.15f || time>=bestTime)continue;
            const float miss=std::sqrt(Dot(Add(delta,Mul(relative,time)),Add(delta,Mul(relative,time))));
            if(miss>playerRadius+shot.radius+.6f)continue;
            bestTime=time;best={shot.projectileId,position,time,miss,shot.radius,true,time<=.40f,
                shot.shootDownEnabled && HasDefenseResponse(shot.defenseResponses,EnemyAttackDefenseResponse::kShootDown)};
        }
        return best;
    }

    static RailIncomingWarning BrakeIncoming(const CourseSpawnRuntime& runtime,const RailPath& rail,
            const PlayerHitboxRuntimeState& cart,float cartSpeed,bool braking) {
        RailIncomingWarning best;
        float earliest=1.35f;
        for(const auto& shot:runtime.Bullets()) {
            if(!shot.active || shot.hitConsumed || shot.launchDelayRemaining>0 ||
                !RailGroundBattery::IsProjectile(shot.definitionId) ||
                !HasDefenseResponse(shot.defenseResponses,EnemyAttackDefenseResponse::kDuck) ||
                std::abs(shot.lateralSpeed)<.01f || shot.forwardSpeed>=0)continue;
            // The Q dodge makes the shell cross the cart's lateral lane ahead
            // of the cart. Select by that crossing, rather than by projectile proximity.
            const float crossing=(cart.lateralOffset-shot.lateralOffset)/shot.lateralSpeed;
            if(crossing<=0 || crossing>=earliest)continue;
            const float height=shot.verticalOffset+shot.verticalSpeed*crossing-cart.verticalOffset;
            const float distance=shot.spawnDistance+shot.distanceOffset;
            const float gap=distance-cart.distance+(shot.forwardSpeed-cartSpeed)*crossing;
            const float radius=cart.hurtRadius+shot.radius;
            // Give the cue a small buffer for grades and speed changes. Once Q
            // is held, keep tracking an approaching shell as the gap opens.
            const float margin=(std::max)(4.0f,radius+.8f);
            if(std::abs(height)>radius+.6f || gap < -margin || gap > (braking?24.0f:margin))continue;
            earliest=crossing;
            best={shot.projectileId,ResolveEnemyProjectileWorldPosition(rail, {shot.lateralOffset,shot.verticalOffset,distance}),crossing,std::hypot(gap,height),shot.radius,
                true,crossing<=.40f,false};
        }
        return best;
    }
private:
    struct Flash {uint64_t sequence=0;float started=0;std::array<ge3::Vector3,2> muzzles{};size_t count=0;};
    struct DissolvingCharge {RailWarningSource source;float started=0;};
    static ge3::Vector3 Add(ge3::Vector3 a,ge3::Vector3 b){return {a.x+b.x,a.y+b.y,a.z+b.z};}
    static ge3::Vector3 Sub(ge3::Vector3 a,ge3::Vector3 b){return {a.x-b.x,a.y-b.y,a.z-b.z};}
    static ge3::Vector3 Mul(ge3::Vector3 a,float s){return {a.x*s,a.y*s,a.z*s};}
    static float Dot(ge3::Vector3 a,ge3::Vector3 b){return a.x*b.x+a.y*b.y+a.z*b.z;}
    static float Distance(ge3::Vector3 a,ge3::Vector3 b){const auto d=Sub(a,b);return std::sqrt(Dot(d,d));}
    std::vector<RailWarningSource> sources_;
    std::unordered_map<uint32_t,Flash> flashes_;
    std::vector<DissolvingCharge> dissolving_;
    uint32_t primary_=0;
    float clock_=0;
};
