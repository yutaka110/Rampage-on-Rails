#pragma once

#include <cstdint>

#include "../../Resources/CombatMarkConfig.hlsli"
#include "RailCartImpactEnergy.h"
#include "RailRearCartImpact.h"
#include "RailLocalCartImpact.h"
#include "RailCavernLightning.h"
#include "RailSceneryImpact.h"
#include "utils/math/MathUtils.h"
#include <algorithm>
#include <cmath>
#include <span>
#include <string>
#include <vector>

// Geometry keeps the heat mark in the struck object's space. Spall and smoke
// retain the emission pose in world space once the shot has broken the surface.
namespace RailCombatImpact {
inline constexpr size_t kDrawCapacity=GE3_COMBAT_MARK_DRAW_CAPACITY;
inline constexpr uint32_t kCartOwnerId=0;
inline constexpr float kArcLifetimeSeconds=.18f;
inline constexpr float kBlueArcDelaySeconds=.018f;
enum class Arc { kNone, kBlue, kGreen };
enum class Kind { kHull, kPlate, kCart, kHeavy, kKill, kGatlingCart, kVeilLightningCart, kVeilBeamCart, kWingCart, kBatteryCart, kSand, kRock, kCrystal, kCavernLightningCart };
inline bool WorldSurface(Kind kind) {return kind==Kind::kSand || kind==Kind::kRock || kind==Kind::kCrystal;}
inline constexpr float kWorldLifetimeSeconds=2.8f;
inline constexpr float kCrystalLifetimeSeconds=.68f;
inline Kind TerrainSurface(ge3::Vector3 normal) {return normal.y>=.72f?Kind::kSand:Kind::kRock;}

inline bool LocalCart(Kind kind) {return kind==Kind::kCart || kind==Kind::kBatteryCart;}

inline RailRearCartImpact::Type RearCartType(Kind kind) {
    if(kind==Kind::kVeilLightningCart)return RailRearCartImpact::Type::kLightning;
    if(kind==Kind::kVeilBeamCart)return RailRearCartImpact::Type::kBeam;
    return RailRearCartImpact::Type::kNone;
}

inline bool TransientCart(Kind kind) {
    return LocalCart(kind) || kind==Kind::kGatlingCart || kind==Kind::kWingCart || kind==Kind::kCavernLightningCart ||
        RearCartType(kind)!=RailRearCartImpact::Type::kNone;
}

inline ge3::Vector3 Transform(ge3::Vector3 p,const ge3::Matrix4x4& m,float w) {
    return {p.x*m.m[0][0]+p.y*m.m[1][0]+p.z*m.m[2][0]+w*m.m[3][0],
        p.x*m.m[0][1]+p.y*m.m[1][1]+p.z*m.m[2][1]+w*m.m[3][1],
        p.x*m.m[0][2]+p.y*m.m[1][2]+p.z*m.m[2][2]+w*m.m[3][2]};
}

struct Mark {
    uint32_t owner=0;
    uint64_t seed=0;
    ge3::Vector3 localPoint{},localNormal{},origin{},normal{},tint{};
    Kind kind=Kind::kHull;
    float age=0,radius=1;
    bool smokeEmitted=false;
    bool needsSurfaceBinding=false;
    ge3::Vector3 incoming{};
    std::string receiverMesh;
    Arc arc=Arc::kNone;
    bool surfaceProjected=false;
};

struct DustPuff final {
    ge3::Vector3 center{};
    float radius=0, opacity=0, rotation=0;
};

struct PrimaryDustBurst final {
    uint64_t shot=0;
    ge3::Vector3 point{}, normal{}, tangent{};
    float age=0;
    bool sand=false;

    float Lifetime() const { return sand?.30f:.24f; }
    std::int32_t PuffCount() const { return sand?3:2; }

    DustPuff Puff(std::int32_t index) const {
        const float t=age-.013f*float(index);
        const float progress=t/(Lifetime()-.013f*float(index));
        if(t<0 || progress>=1)return {};
        const auto smooth=[](float x) {
            x=(std::clamp)(x,0.0f,1.0f);
            return x*x*(3.0f-2.0f*x);
        };
        const float drift=1.0f-std::exp(-progress*2.8f);
        const float side=float(index==0?0:index==1?-1:1);
        const auto across=RailSceneryImpact::Cross(normal,tangent);
        const float lift=.075f+progress*(sand?.26f:.38f);
        const float spread=side*(.035f+(sand?.22f:.14f)*drift);
        const float carry=(sand?.27f:.16f)*drift;
        const ge3::Vector3 center{point.x+normal.x*lift+tangent.x*carry+across.x*spread,
            point.y+normal.y*lift+tangent.y*carry+across.y*spread,
            point.z+normal.z*lift+tangent.z*carry+across.z*spread};
        const float fade=smooth((t+.008f)/.035f)*(1.0f-smooth((progress-.23f)/.77f));
        const float radius=(sand?.13f+.32f*drift:.10f+.22f*drift)*(index==0?1.0f:.78f);
        return {center,radius,fade*(sand?.33f:.26f)*(index==0?1.0f:.83f),
            2.399963f*float((shot+uint64_t(index)*7u)%47u)+progress*.42f};
    }
};

inline bool SameWorldPatch(const Mark& older, const Mark& newer) {
    const ge3::Vector3 d{older.origin.x-newer.origin.x, older.origin.y-newer.origin.y, older.origin.z-newer.origin.z};
    const float facing = older.normal.x*newer.normal.x + older.normal.y*newer.normal.y + older.normal.z*newer.normal.z;
    return older.owner==newer.owner && older.kind==newer.kind && facing>.94f &&
        d.x*d.x+d.y*d.y+d.z*d.z<newer.radius*newer.radius*.30f;
}

inline float CartDischargeDuration(const Mark& mark) {
    if (mark.kind==Kind::kCart) return RailLocalCartImpact::kEnemyDuration;
    if (mark.kind==Kind::kBatteryCart) return RailLocalCartImpact::kBatteryDuration;
    if (mark.kind==Kind::kHeavy) return RailCartImpactEnergy::kHeavyDuration;
    if (mark.kind==Kind::kGatlingCart) return RailCartImpactEnergy::kGatlingDuration;
    if (mark.kind==Kind::kVeilLightningCart) return RailRearCartImpact::kLightningDuration;
    if (mark.kind==Kind::kVeilBeamCart) return RailRearCartImpact::kBeamDuration;
    if (mark.kind==Kind::kWingCart) return RailRearCartImpact::kWingDuration;
    if (mark.kind==Kind::kCavernLightningCart) return RailCavernLightning::kImpactSeconds;
    return RailCartImpactEnergy::kDuration;
}

inline const Mark* LatestCartDischarge(std::span<const Mark> marks,bool gatling) {
    const Mark* latest=nullptr;
    for(auto it=marks.rbegin();it!=marks.rend();++it) {
        if(it->owner!=kCartOwnerId || it->kind==Kind::kWingCart || it->kind==Kind::kCavernLightningCart ||
            RearCartType(it->kind)!=RailRearCartImpact::Type::kNone ||
            (it->kind==Kind::kGatlingCart)!=gatling ||
            it->age>=CartDischargeDuration(*it))continue;
        if(gatling || it->kind==Kind::kHeavy)return &*it;
        if(!latest)latest=&*it;
    }
    return latest;
}

class Marks final {
public:
    void Reset() {marks_.clear();primaryDust_.clear();cartSequence_=0;}
    void Advance(float dt,float cartPresentationDt=-1.0f) {
        if(!std::isfinite(dt) || dt<=0)return;
        for(auto& mark:marks_) {
            const bool bossCart=mark.owner==kCartOwnerId &&
                (mark.kind==Kind::kHeavy || (TransientCart(mark.kind) && !LocalCart(mark.kind) &&
                    mark.kind!=Kind::kCavernLightningCart));
            mark.age+=bossCart && cartPresentationDt>=0.0f?cartPresentationDt:dt;
        }
        std::erase_if(marks_,[](const auto& mark){
            if (mark.kind==Kind::kCrystal) return mark.age>=kCrystalLifetimeSeconds;
            return mark.age>=(WorldSurface(mark.kind)?kWorldLifetimeSeconds:TransientCart(mark.kind)?CartDischargeDuration(mark):3.4f);
        });
        for(auto& dust:primaryDust_)dust.age+=dt;
        std::erase_if(primaryDust_,[](const auto& dust){return dust.age>=dust.Lifetime();});
    }
    bool AcceptCart(uint64_t sequence) {
        if(!sequence || sequence==cartSequence_)return false;
        cartSequence_=sequence;
        return true;
    }
    void Add(Mark mark) {
        if(marks_.size()>=18)marks_.erase(marks_.begin());
        marks_.push_back(mark);
    }
    bool AddWorld(Mark mark) {
        const auto finite=[](ge3::Vector3 p){return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z);};
        const float length=std::hypot(mark.normal.x,mark.normal.y,mark.normal.z);
        if(!WorldSurface(mark.kind) || !mark.seed || !finite(mark.origin) || !finite(mark.normal) ||
            !std::isfinite(mark.radius) || mark.radius<=0 || !std::isfinite(length) || length<.001f)return false;
        mark.normal={mark.normal.x/length,mark.normal.y/length,mark.normal.z/length};
        for(auto& old:marks_) {
            if(!WorldSurface(old.kind))continue;
            if(old.seed==mark.seed)return false;
            // Crystal bursts keep their own ejected particles during sustained fire.
            if(mark.kind!=Kind::kCrystal && SameWorldPatch(old,mark)) {
                old=std::move(mark);return true;
            }
        }
        const auto first=std::find_if(marks_.begin(),marks_.end(),[](const auto& m){return WorldSurface(m.kind);});
        const auto count=std::count_if(marks_.begin(),marks_.end(),[](const auto& m){return WorldSurface(m.kind);});
        if(count>=8 || marks_.size()>=18) {
            if(first==marks_.end())return false;
            marks_.erase(first);
        }
        marks_.push_back(std::move(mark));return true;
    }
    bool AddPrimaryDust(uint64_t shot,ge3::Vector3 point,ge3::Vector3 normal,ge3::Vector3 incoming,bool sand) {
        using namespace RailSceneryImpact;
        if(!shot || !std::isfinite(point.x) || !std::isfinite(point.y) || !std::isfinite(point.z))return false;
        normal=Unit(normal);
        if(!std::isfinite(Dot(normal,normal)) || Dot(normal,normal)<.99f)return false;
        for(const auto& burst:primaryDust_) {
            if(burst.shot==shot)return false;
            const auto offset=Sub(point,burst.point);
            if(burst.age<.11f && Dot(offset,offset)<.25f*.25f && Dot(normal,burst.normal)>.94f)return false;
        }
        const float incidence=Dot(incoming,normal);
        auto tangent=Unit({incoming.x-normal.x*incidence,incoming.y-normal.y*incidence,incoming.z-normal.z*incidence});
        if(!std::isfinite(Dot(tangent,tangent)) || Dot(tangent,tangent)<.99f)
            tangent=Unit(Cross(normal,std::abs(normal.y)<.80f?ge3::Vector3{0,1,0}:ge3::Vector3{1,0,0}));
        if(primaryDust_.size()>=8)primaryDust_.erase(primaryDust_.begin());
        primaryDust_.push_back({shot,point,normal,tangent,0,sand});
        return true;
    }
    std::span<Mark> Items() {return marks_;}
    std::span<const Mark> Items() const {return marks_;}
    std::span<const PrimaryDustBurst> PrimaryDust() const {return primaryDust_;}
private:
    std::vector<Mark> marks_;
    std::vector<PrimaryDustBurst> primaryDust_;
    uint64_t cartSequence_=0;
};
}
