#include <cstdint>
#include "RailLockVolley.h"
#include "CourseSpawnRuntime.h"
#include "CourseCollisionSystem.h"
#include "../terrain/RailPath.h"
#include "RailHeavyAttack.h"
#include "EnemyEnergyShieldActor.h"
#include <algorithm>
#include <cmath>

namespace {
constexpr float kLaserFadeDurationSeconds = 0.14f;
constexpr float kDestroyedContactBurstDurationSeconds = 0.14f;
constexpr float kContactShockStartSeconds = 0.018f;
constexpr float kDestroyedShockDurationSeconds = 0.24f;
constexpr float kDestroyedRuptureStartSeconds = 0.055f;
constexpr float kMinimumLaserTravelDurationSeconds = 0.01f;
constexpr float kMinimumVisibleLaserOpacity = 0.001f;

ge3::Vector3 Add(ge3::Vector3 a,ge3::Vector3 b){return {a.x+b.x,a.y+b.y,a.z+b.z};}
ge3::Vector3 Scale(ge3::Vector3 v,float s){return {v.x*s,v.y*s,v.z*s};}
float Length(ge3::Vector3 v){return std::sqrt(v.x*v.x+v.y*v.y+v.z*v.z);}
ge3::Vector3 Point(const RailPath& rail,float d,float x,float y){
    const auto s=rail.Evaluate(d); return Add(s.position,Add(Scale(s.right,x),Scale(s.up,y)));
}
}
// 着弾後の経過時間と撃破の有無から、閃光や衝撃波の表示を求める。
RailLockImpactFrame RailLockContact::Presentation() const {
    RailLockImpactFrame frame;
    if(!std::isfinite(age) || !std::isfinite(size) || age<0 || age>=Duration() || size<=0) return frame;
    const auto smooth=[](float t,float a,float b) {
        const float u=(std::clamp)((t-a)/(b-a),0.0f,1.0f);return u*u*(3-2*u);
    };
    const float scale=size*(destroyed?1.35f:0.85f);
    frame.burstPhase=(std::min)(1.0f,age/(destroyed?0.18f:0.13f));
    frame.burstRadius=scale*(0.46f+0.54f*(1-std::exp(-age*72)));
    frame.burstOpacity=1-smooth(frame.burstPhase,0.20f,1.0f);
    frame.haloOpacity=1-smooth(age,0.0f,0.065f);
    frame.shockExtent=scale*1.65f;
    if(age>=kContactShockStartSeconds) {
        frame.shockPhase=(std::min)(1.0f,(age-kContactShockStartSeconds)/(destroyed?0.22f:0.15f));
        frame.shockOpacity=smooth(frame.shockPhase,0,0.12f)*(1-smooth(frame.shockPhase,0.30f,1));
    }
    frame.fragments=destroyed?12u:7u;
    // 命中時は貫通の閃光を出し、撃破時は光を長めに残して破片を追加する。
    frame.pierceExtent=size*(destroyed?2.65f:1.85f)*(0.82f+0.18f*smooth(age,0,0.018f));
    frame.pierceOpacity=(1-smooth(age,destroyed?0.040f:0.018f,destroyed?0.145f:0.090f))*(destroyed?1.0f:0.72f);
    frame.jetOpacity=smooth(age,0.008f,0.022f)*(1-smooth(age,destroyed?0.065f:0.035f,destroyed?0.16f:0.095f));
    if(enemyHull) {
        // 機体への着弾は、短い貫通光に続けて破裂の波を広げる。
        frame.pierceExtent*=1.16f;
        frame.pierceOpacity=1-smooth(age,destroyed?.041f:.028f,destroyed?.137f:.106f);
        frame.shockExtent*=1.14f;
        frame.fragments=9;
    }
    if(destroyed) {
        // 撃破の閃光を内部の破裂へ切り替え、その後は飛び散る金属片を見せる。
        frame.burstPhase=(std::min)(1.0f,age/kDestroyedContactBurstDurationSeconds);
        frame.burstRadius=size*(0.36f+0.72f*(1-std::exp(-age*85)));
        frame.burstOpacity=1-smooth(age,0.040f,0.16f);
        frame.haloOpacity=1-smooth(age,0.012f,0.065f);
        frame.shockExtent=size*2.60f;
        frame.shockPhase=0.08f+0.92f*(std::clamp)(age/kDestroyedShockDurationSeconds,0.0f,1.0f);
        frame.shockOpacity=(0.65f+0.35f*smooth(age,0,0.018f))*(1-smooth(age,0.085f,kDestroyedShockDurationSeconds));
        frame.rupturePhase=(std::clamp)((age-kDestroyedRuptureStartSeconds)/0.18f,0.0f,1.0f);
        frame.ruptureRadius=size*(0.30f+0.82f*(1-std::exp(-frame.rupturePhase*4)));
        frame.ruptureOpacity=smooth(age,kDestroyedRuptureStartSeconds,0.085f)*(1-smooth(age,0.11f,0.235f));
    }
    return frame;
}
// 残骸の姿勢や着弾後の移動に合わせて、演出の中心を求める。
ge3::Vector3 RailLockContact::CenterAt(float time) const {
    if(destroyed && hasWreckPose) {
        const auto body=EvaluateTwinShieldDroneDestructionBody(wreckPose,time);
        return {body.m[3][0]-1.02f*body.m[2][0],body.m[3][1]-1.02f*body.m[2][1],body.m[3][2]-1.02f*body.m[2][2]};
    }
    return Add(position,Add(Scale(drift,time),Scale(normal,size*0.24f)));
}
// 偵察機への着弾に専用の爆発・照明・カメラ効果を作る。
RailLockScoutBlast RailLockContact::ScoutBlast() const {
    if(!scoutImpact || !std::isfinite(age) || age<0 || age>=Duration())return {};
    const auto smooth=TwinShieldDestructionSmooth;
    RailLockScoutBlast blast;
    blast.origin=position;
    blast.phase=(std::min)(age/RailLockScoutBlast::kLifetime,1.0f);
    blast.expansion=1-std::exp(-age*14.5f);
    blast.opacity=1-smooth(age,.135f,(std::min)(Duration(),RailLockScoutBlast::kLifetime));
    blast.flash=1-smooth(age,.025f,.092f);
    blast.lighting=(.40f+.60f*smooth(age,0,.085f))*(1-smooth(age,.105f,(std::min)(Duration(),.29f)));
    const float recovery=1-(std::clamp)(age/RailLockScoutBlast::kCameraDuration,0.0f,1.0f);
    blast.camera=recovery*recovery;
    if(destroyed) {
        blast.fire=smooth(age,.135f,.245f)*(1-smooth(age,.34f,.65f));
        blast.smoke=smooth(age,.19f,.32f)*(1-smooth(age,.64f,kDestroyedLifetime));
    }
    return blast;
}
// 破壊した機体や背面パネルから飛び散る破片の状態を求める。
RailLockDebrisFrame RailLockContact::Debris() const {
    RailLockDebrisFrame frame;
    if(!destroyed || !std::isfinite(age) || !std::isfinite(size) || size<=0 || age<0 || age>=Duration()) return frame;
    if (rearPanelIndex >= 0) {
        const auto tangent = ge3::Normalize(std::abs(normal.y) < .95f ? ge3::Vector3{normal.z, 0, -normal.x} :
            ge3::Vector3{0, -normal.z, normal.y});
        const ge3::Vector3 up{normal.y*tangent.z-normal.z*tangent.y, normal.z*tangent.x-normal.x*tangent.z,
            normal.x*tangent.y-normal.y*tangent.x};
        for (std::uint32_t i = 0; i < 10; ++i) {
            const float t = age - .005f * float(i % 5);
            const float life = .27f + .035f * float(i % 5);
            if (t < 0 || t >= life) continue;
            const float angle = 2.399963f * float(i) + .37f * float(shotId % 17);
            const auto radial = Add(Scale(tangent, std::cos(angle)), Scale(up, std::sin(angle)));
            const auto velocity = Add(Scale(drift, .84f), Add(Scale(radial, 7.4f + 1.25f * float(i % 5)),
                Scale(normal, 2.0f + .65f * float(i % 3))));
            const auto origin = Add(position, Scale(normal, .10f));
            const auto point = [&](float time) {
                return Add(origin, Add(Scale(velocity, time), {0, -6.7f*time*time, 0}));
            };
            auto& chip = frame.fragments[frame.count++];
            chip.position = point(t);
            chip.tail = point((std::max)(0.0f, t - .023f));
            chip.radius = i < 4 ? .132f + .024f * float(i) : .062f + .014f * float(i % 3);
            chip.rotation = angle + t * (i % 2 ? 13.0f : -17.0f);
            chip.opacity = 1 - TwinShieldDestructionSmooth(t, life * .62f, life);
            chip.heat = 1 - TwinShieldDestructionSmooth(t, .015f, life * .70f);
        }
        return frame;
    }
    const auto anchor=hasWreckPose?BuildTwinShieldDroneWorldMatrix(wreckPose):ge3::MakeIdentity4x4();
    const auto right=ge3::Normalize(ge3::Vector3{anchor.m[0][0],anchor.m[0][1],anchor.m[0][2]});
    const auto up=ge3::Normalize(ge3::Vector3{anchor.m[1][0],anchor.m[1][1],anchor.m[1][2]});
    const float side=hasWreckPose?TwinShieldDestructionSide(wreckPose):(shotId%2?1.0f:-1.0f);
    const float detach=hasWreckPose?TwinShieldDroneDetachAge(wreckPose,side):0.24f;
    for(uint32_t i=0;i<frame.fragments.size();++i) {
        const bool armor=i>=4;
        const float born=armor?detach+0.003f*float(i-4):kDestroyedRuptureStartSeconds+0.012f*float(i);
        const float t=age-born,life=armor?0.42f+0.020f*float(i%4):0.25f+0.015f*float(i);
        if(t<0 || t>=life) continue;
        const float seed=float((shotId+i*17)%97)*0.731f;
        const float wing=armor?((i-4)%4==3?-side:side):(i%2?-1.0f:1.0f);
        ge3::Vector3 origin=CenterAt(born);
        ge3::Vector3 inherited=drift;
        if(armor && hasWreckPose) {
            auto release=wreckPose;release.destructionAge=born;
            const auto breakup=EvaluateTwinShieldDroneBreakup(release);
            const auto& shield=wing<0?breakup.leftWorld:breakup.rightWorld;
            origin={shield.m[3][0]-wing*0.06f*shield.m[0][0]-0.96f*shield.m[2][0],
                shield.m[3][1]-wing*0.06f*shield.m[0][1]-0.96f*shield.m[2][1],
                shield.m[3][2]-wing*0.06f*shield.m[0][2]-0.96f*shield.m[2][2]};
            inherited=EvaluateTwinShieldDroneDestructionFlight(wreckPose,born).velocity;
        }
        const auto velocity=Add(Scale(inherited,0.65f),Scale(Add(Scale(right,wing*(3.8f+1.3f*std::sin(seed))),
            Add(Scale(up,0.8f+2.2f*std::sin(seed*1.7f)),Scale(normal,1.5f+0.7f*std::cos(seed)))),size));
        const auto point=[&](float time) {
            return Add(origin,Add(Scale(velocity,(1-std::exp(-time*2.8f))/2.8f),{0,-4.9f*time*time,0}));
        };
        const float phase=t/life;
        auto& chip=frame.fragments[frame.count++];
        chip.position=point(t);chip.tail=point((std::max)(0.0f,t-(armor?0.042f:0.024f)));
        chip.radius=size*(armor?0.055f+0.012f*float(i%3):0.028f);
        chip.rotation=seed+t*(i%2?9.0f:-11.0f);
        chip.opacity=1-TwinShieldDestructionSmooth(phase,0.45f,1);
        chip.heat=1-TwinShieldDestructionSmooth(t,0.050f,armor?0.37f:0.19f);
    }
    return frame;
}
// 発射待ち時間を除いた飛行の進行率を求め、解決後はその時点の値を保つ。
float RailLockLaser::Progress() const {
    const float clock=resolved?endedAge:age;
    return (std::clamp)((clock-delay)/(std::max)(kMinimumLaserTravelDurationSeconds,duration),0.0f,1.0f);
}
// 発射前は透明にし、解決後はレーザーの残光を徐々に消す。
float RailLockLaser::Opacity() const {
    if(!launched) return 0;
    return resolved ? (std::max)(0.0f,1.0f-(age-endedAge)/kLaserFadeDurationSeconds) : 1.0f;
}
// 各対象に向かうレーザーを、発射順に応じて左右へ広げた曲線として求める。
ge3::Vector3 RailLockLaser::Curve(float progress) const {
    const float t=(std::clamp)(progress,0.0f,1.0f);
    const float u=t*(0.65f+0.35f*t),v=1-u;
    const auto delta=Add(end,Scale(start,-1));
    const float length=Length(delta);
    const auto direction=length>0.001f?Scale(delta,1/length):ge3::Vector3{0,0,1};
    const auto right=direction.x*direction.x+direction.z*direction.z>0.00001f ?
        ge3::Normalize(ge3::Vector3{direction.z,0,-direction.x}):ge3::Vector3{1,0,0};
    const float side=(index&1u)?-1.0f:1.0f;
    const float spread=(std::min)(length*0.12f,1.1f+0.4f*float(index%4));
    const ge3::Vector3 fan=Add(Scale(right,side*spread),ge3::Vector3{0,0.8f+0.3f*float(index%3),0});
    const auto a=Add(start,Add(Scale(delta,0.22f),fan));
    const auto b=Add(start,Add(Scale(delta,0.72f),Scale(fan,0.55f)));
    return Add(Add(Scale(start,v*v*v),Scale(a,3*v*v*u)),Add(Scale(b,3*v*u*u),Scale(end,u*u*u)));
}
// 飛行中のレーザー、着弾結果、重複発射の確認履歴を初期化する。
void RailLockVolley::Reset(){lasers_.clear();contacts_.clear();batches_.clear();hits_.clear();completed_.clear();shotHistory_.clear();seenShots_.clear();nextId_=1;}
// 敗北後は、残ったレーザーと着弾演出の表示だけを進める。
void RailLockVolley::UpdateDefeatPresentation(float dt) {
    hits_.clear();completed_.clear();batches_.clear();
    if(!std::isfinite(dt) || dt<=0) return;
    for(auto& contact:contacts_) contact.age+=dt;
    std::erase_if(contacts_,[](const auto& c){return c.age>=c.Duration();});
    for(auto& laser:lasers_) {
        laser.age+=dt;
        if(laser.resolved) continue;
        // 登録済みのレーザーは、ダメージを発生させずに飛行演出を終える。
        if(laser.age<laser.delay) continue;
        laser.launched=true;laser.position=laser.Curve(laser.Progress());
        if(laser.Progress()>=1) {laser.resolved=true;laser.endedAge=laser.age;}
    }
    std::erase_if(lasers_,[](const auto& s){return s.resolved && s.age-s.endedAge>=kLaserFadeDurationSeconds;});
}
// 飛行中のレーザーや着弾演出など、描画対象が残っているかを調べる。
bool RailLockVolley::Visible() const {
    return !contacts_.empty() || std::any_of(lasers_.begin(),lasers_.end(),[](const auto& s){return s.Opacity()>kMinimumVisibleLaserOpacity;});
}
// 対象の生存や部位の状態を再確認し、現在のワールド座標を求める。
bool RailLockVolley::TargetPosition(const RailLockTargetHandle& target,const RailPath& rail,
        const CourseSpawnRuntime& runtime,ge3::Vector3& position) {
    // 大型弾は個別の弾IDを使い、飛行中で迎撃可能な弾だけを追う。
    if(target.kind==RailLockTargetKind::kProjectile) {
        const auto found=std::find_if(runtime.Bullets().begin(),runtime.Bullets().end(),
            [&](const auto& bullet){return bullet.projectileId==target.projectileId;});
        const auto* p=found==runtime.Bullets().end()?nullptr:&*found;
        if(!p || p->ownerActorId!=target.actorId || !p->active || p->hitConsumed || p->launchDelayRemaining>0 ||
            p->age>=p->lifetime || !p->shootDownEnabled || p->shootDownHitPoints<=0 || !RailHeavy::IsProjectile(p->definitionId))return false;
        position=Point(rail,p->spawnDistance+p->distanceOffset,p->lateralOffset,p->verticalOffset);return true;
    }
    if(target.kind==RailLockTargetKind::kEnemy || target.kind==RailLockTargetKind::kRearPanel ||
        target.kind==RailLockTargetKind::kVeilSensor)
        for(const auto& e:runtime.Enemies()) {
        if(e.actorId!=target.actorId) continue;
        if(e.desc.hitPoints<=0 || (e.combatState.initialized && !e.combatState.canReceiveDamage)) return false;
        if(target.kind==RailLockTargetKind::kVeilSensor) {
            if(e.desc.actorAssetId!="rear_veil" || !e.weaponMount.ready || !e.veilSensorExposed ||
                e.veilSensorHitPoints<=0 || target.generationId!=e.actorId)return false;
            position=VeilSensorWorldCenter(e.weaponMount.dronePose);
            return true;
        }
        // 背面パネルの世代を照合し、更新された部位に古いロックが当たるのを防ぐ。
        if(target.kind==RailLockTargetKind::kRearPanel) {
            const auto index=target.panelIndex;
            if(!e.weaponMount.ready || !e.rearArmor.HasPanel(index) ||
                e.rearArmor.generation[index]!=target.generationId) return false;
            auto face = kRearPanelAnchors[index];
            face.z -= e.desc.actorAssetId=="rear_veil" ? .23f : .32f;
            position=RearSubsystemWorldCenter(e.weaponMount.dronePose,face);
            return true;
        }
        if(e.desc.meshId=="twin_shield_hull" && e.weaponMount.ready) {
            const auto m=BuildTwinShieldDroneWorldMatrix(e.weaponMount.dronePose);
            position={m.m[3][0]-0.77f*m.m[2][0],m.m[3][1]-0.77f*m.m[2][1],m.m[3][2]-0.77f*m.m[2][2]};
        } else position=Point(rail,e.desc.spawnDistance+e.desc.distanceOffset,e.desc.lateralOffset,e.desc.verticalOffset);
        return true;
    }
    if(target.kind==RailLockTargetKind::kObstacle) for(const auto& o:runtime.Obstacles()) {
        if(o.actorId!=target.actorId) continue;
        if(!o.desc.breakable || o.desc.hitPoints<=0) return false;
        position=Point(rail,o.desc.spawnDistance+o.desc.distanceOffset,o.desc.lateralOffset,o.desc.verticalOffset);return true;
    }
    return false;
}
// 確定ロックと発射承認済みの弾を組み合わせ、射程内の対象への飛行を登録する。
size_t RailLockVolley::Enqueue(std::span<const RailLockToken> tokens,std::span<const WeaponShot> weapons,
        ge3::Vector3 muzzle,const RailPath& rail,const CourseSpawnRuntime& runtime,const RailLockSettings& settings) {
    if(tokens.empty() || weapons.empty() || rail.Length()<=0 || !settings.Validate() ||
        !std::isfinite(muzzle.x) || !std::isfinite(muzzle.y) || !std::isfinite(muzzle.z)) return 0;
    Batch batch; batch.id=nextId_++;batch.tokens=static_cast<uint32_t>(tokens.size());batch.maxLocks=settings.maxLocks;
    const size_t count=(std::min)(tokens.size(),weapons.size());
    const size_t limit=(std::min)(kCapacity,static_cast<size_t>(settings.lockVfxMaxConcurrentShots));
    // 飛行中と直近の発射履歴のIDを照合し、同じ弾の重複登録を防ぐ。
    for(size_t i=0;i<count && lasers_.size()<limit;++i) {
        if(seenShots_.contains(weapons[i].shotId))continue;
        if(std::any_of(lasers_.begin(),lasers_.end(),[&](const auto& s){return s.weapon.shotId==weapons[i].shotId;})) continue;
        if(!std::isfinite(weapons[i].range) || !std::isfinite(weapons[i].damage) || weapons[i].damage<0) continue;
        ge3::Vector3 end;
        if(!TargetPosition(tokens[i].target,rail,runtime,end)) continue;
        const float distance=Length(Add(end,Scale(muzzle,-1)));
        if(!std::isfinite(distance) || distance>weapons[i].range || weapons[i].shotId==0) continue;
        RailLockLaser laser;laser.target=tokens[i].target;laser.weapon=weapons[i];
        laser.start=laser.position=muzzle;laser.end=end;laser.index=static_cast<uint32_t>(i);laser.volley=batch.id;
        // 発射順に時間差を付け、対象までの距離から飛行時間を決める。
        laser.delay=(std::max)(0.0f,settings.lockVfxReleaseShotInterval)*float(i);
        laser.duration=(std::clamp)(distance/(std::max)(1.0f,settings.lockVfxTravelDistanceDivisor),
            settings.lockVfxTravelDurationMin,settings.lockVfxTravelDurationMax);
        lasers_.push_back(laser);++batch.pending;
        seenShots_.insert(weapons[i].shotId);shotHistory_.push_back(weapons[i].shotId);
        if(shotHistory_.size()>4096){seenShots_.erase(shotHistory_.front());shotHistory_.pop_front();}
    }
    if(batch.pending) batches_.push_back(batch);
    return batch.pending;
}
// レーザーの飛行を進め、着弾時にダメージを処理して一斉射撃の結果を集計する。
void RailLockVolley::Update(float dt,ge3::Vector3 muzzle,const RailPath& rail,CourseSpawnRuntime& runtime,
        CourseCollisionSystem& collision,const CourseAsset* course,
        const TerrainGenerationSettings* terrainSettings,const TerrainEditLayer* terrainPreview) {
    hits_.clear();completed_.clear();
    if(!std::isfinite(dt) || dt<=0) return;
    for(auto& contact:contacts_) contact.age+=dt;
    std::erase_if(contacts_,[](const auto& c){return c.age>=c.Duration();});
    for(auto& laser:lasers_) {
        laser.age+=dt;
        if(laser.resolved) continue;
        // 対象が移動するので、飛行中も終点を取り直す。
        ge3::Vector3 target;
        const bool valid=TargetPosition(laser.target,rail,runtime,target);
        if(valid) {
            laser.end=ResolveEnemyShieldLockEndpoint(laser.target,muzzle,target,runtime);
            if(laser.target.kind==RailLockTargetKind::kEnemy && Length(Add(laser.end,Scale(target,-1)))<.001f) {
                const auto towardMuzzle=Add(muzzle,Scale(target,-1));
                const float distance=Length(towardMuzzle);
                if(distance>.001f)for(const auto& enemy:runtime.Enemies()) {
                    if(enemy.actorId!=laser.target.actorId)continue;
                    // 機体の手前側でレーザーを止め、着弾の見た目が機体の内側に埋まるのを防ぐ。
                    if(enemy.desc.meshId!="twin_shield_hull")
                        laser.end=Add(target,Scale(towardMuzzle,(std::min)(enemy.desc.radius,distance*.60f)/distance));
                    break;
                }
            }
        }
        // 発射待ちを終えた時点の銃口を始点とし、進行率が1になるまで飛行を続ける。
        if(laser.age<laser.delay && valid) continue;
        if(!laser.launched && valid) {laser.start=laser.position=muzzle;laser.launched=true;}
        if(laser.launched) laser.position=laser.Curve(laser.Progress());
        if(valid && laser.Progress()<1) continue;
        // 到達または対象の消失で飛行を終え、有効な対象にだけ着弾を処理する。
        laser.resolved=true;laser.endedAge=laser.age;
        if(valid && laser.target.kind==RailLockTargetKind::kProjectile) {
            const auto result=collision.ApplyProjectileLockHit(runtime,rail,laser.target.projectileId,laser.weapon,
                laser.start,course,terrainSettings,terrainPreview);
            laser.hit=result.accepted && result.appliedDamage>0;
            if(laser.hit) {
                laser.end=laser.position=result.worldHitPoint;
                RailLockContact contact;contact.shotId=laser.weapon.shotId;contact.actorId=result.ownerActorId;
                contact.position=result.worldHitPoint;contact.normal=result.worldHitNormal;contact.size=.8f;
                contact.destroyed=result.destroyed;
                if(contacts_.size()>=kContactCapacity)contacts_.erase(contacts_.begin());contacts_.push_back(contact);
            }
        } else if(valid) {
            // シールドの表裏は、銃口から着弾点への直線で判定する。
            // 表示曲線の前回位置を使うと、移動するシールドに対して背面扱いになる場合がある。
            auto origin=muzzle;
            auto delta=Add(laser.end,Scale(origin,-1));
            float distance=Length(delta);
            if(distance<0.001f){origin=laser.start;delta=Add(laser.end,Scale(origin,-1));distance=Length(delta);}
            if(distance>0.001f) {
                WeaponHitRequest request;request.shotId=laser.weapon.shotId;request.targetActorId=laser.target.actorId;
                request.hitKind=laser.target.kind==RailLockTargetKind::kObstacle?RailAimHitKind::kObstacle:RailAimHitKind::kEnemy;
                if(laser.target.kind==RailLockTargetKind::kRearPanel)
                    request.sourceIndex=kRearPanelSourceBase+laser.target.panelIndex;
                const bool sensor=laser.target.kind==RailLockTargetKind::kVeilSensor;
                if(sensor)request.sourceIndex=kVeilSensorHitSource;
                request.damageType=laser.weapon.damageType;request.rayOrigin=origin;
                request.rayDirection=Scale(delta,1/distance);request.hitPoint=laser.end;
                request.hitNormal=Scale(request.rayDirection,-1);request.hitDistance=distance;request.baseDamage=laser.weapon.damage;
                request.lockOnContact=true;
                request.counterTargetActorId=laser.weapon.counterTargetActorId;
                RailLockContact contact;contact.shotId=request.shotId;contact.actorId=request.targetActorId;
                contact.position=request.hitPoint;contact.normal=request.hitNormal;
                contact.enemyHull=laser.target.kind==RailLockTargetKind::kEnemy || sensor;
                contact.incoming=Add(laser.end,Scale(laser.Curve(.94f),-1));
                // 撃破で武器マウントが無効になる前に、着弾演出に使う姿勢と速度を控える。
                for(const auto& actor:runtime.Enemies()) if(actor.actorId==contact.actorId) {
                    contact.scoutImpact=contact.enemyHull && actor.desc.actorAssetId=="short_scout";
                    if(actor.desc.meshId=="twin_shield_hull" && actor.weaponMount.ready) {
                        const auto& pose=actor.weaponMount.dronePose;
                        contact.size=(std::clamp)((pose.scale.x+pose.scale.y+pose.scale.z)/3,0.5f,4.0f);
                        if(pose.hasFlightVelocity) contact.drift=pose.flightVelocity;
                    }
                    break;
                }
                const auto damage=collision.ApplyWeaponHit(runtime,course,request);
                if(damage.destroyed && damage.hitKind==RailAimHitKind::kEnemy)
                    for(auto& batch:batches_) if(batch.id==laser.volley) {++batch.defeats;break;}
                laser.hit=damage.damageApplied;
                if(laser.hit) {
                    hits_.push_back(damage);
                    if(sensor)contact.size=.72f;
                    contact.destroyed=damage.destroyed || damage.rearPanelBroken;
                    if(damage.rearPanelBroken) contact.rearPanelIndex=static_cast<int8_t>(laser.target.panelIndex);
                    if(damage.destroyed) for(const auto& actor:runtime.Enemies()) {
                        if(actor.actorId!=contact.actorId || !actor.hasDefeatedPose) continue;
                        contact.wreckPose=actor.defeatedPose;
                        // 撃破演出側と同じ移動速度を使って、残骸の動きをそろえる。
                        contact.wreckPose.destructionAge=0;contact.wreckPose.destructionSeed=actor.actorId;
                        contact.wreckPose.destructionDrift=contact.wreckPose.hasFlightVelocity?contact.wreckPose.flightVelocity:
                            Scale(rail.Evaluate(actor.desc.spawnDistance+actor.desc.distanceOffset).tangent,
                                (std::clamp)(actor.behaviorState.engagementBandVelocity,-30.0f,45.0f));
                        contact.hasWreckPose=contact.wreckPose.visible;
                        break;
                    }
                    if(contacts_.size()>=kContactCapacity) contacts_.erase(contacts_.begin());
                    contacts_.push_back(contact);
                }
            }
        }
        for(auto& batch:batches_) if(batch.id==laser.volley) {
            if(batch.pending) --batch.pending;
            if(laser.hit) ++batch.hits;
            break;
        }
    }
    // 未処理の弾がなくなった一斉射撃だけを、完了結果として公開する。
    for(const auto& batch:batches_) if(batch.pending==0) completed_.push_back({batch.tokens,batch.hits,batch.maxLocks,batch.defeats});
    std::erase_if(batches_,[](const auto& b){return b.pending==0;});
    std::erase_if(lasers_,[](const auto& s){return s.resolved && s.age-s.endedAge>=kLaserFadeDurationSeconds;});
}
