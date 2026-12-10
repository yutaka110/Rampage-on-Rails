#pragma once

#include "RailCombatImpactMarks.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace RailCartDamage {
enum class Stage : uint8_t { kClean, kLight, kHeavy, kCritical };

inline Stage StageForHealth(float fraction) {
    if(!std::isfinite(fraction) || fraction<=0 || fraction>.60f)return Stage::kClean;
    if(fraction<=.15f)return Stage::kCritical;
    return fraction<=.30f?Stage::kHeavy:Stage::kLight;
}

inline float Smooth(float t) {
    const float x=(std::clamp)(t,0.0f,1.0f);
    return x*x*(3.0f-2.0f*x);
}

inline float AimVisibility(ge3::Vector2 center,float radius,ge3::Vector2 reticle,float hudScale) {
    const float clearance=std::hypot(center.x-reticle.x,center.y-reticle.y)-radius;
    return Smooth((clearance-32.0f*hudScale)/(26.0f*hudScale));
}

struct Smoke final {
    ge3::Vector3 origin{}, velocity{}, tint{};
    float age=0, lifetime=.5f, size=.36f, opacity=.5f;
    uint32_t seed=0;

    ge3::Vector3 Position() const {
        return {origin.x+velocity.x*age,origin.y+velocity.y*age,origin.z+velocity.z*age};
    }
    float Radius() const { return size*(.56f+1.05f*age/lifetime); }
    float Opacity() const {
        return opacity*Smooth(age/.070f)*(1.0f-Smooth((age/lifetime-.37f)/.63f));
    }
};

struct Spark final {
    ge3::Vector3 origin{}, velocity{};
    float age=0, lifetime=.20f;

    ge3::Vector3 Position(float t) const {
        return {origin.x+velocity.x*t,origin.y+velocity.y*t-3.8f*t*t,origin.z+velocity.z*t};
    }
};

// Emission positions retain the cart's pose at birth, so the low trail stays in world space.
class Presentation final {
public:
    void Reset() { *this={}; }
    const auto& Puffs() const { return smoke_; }
    const auto& Sparks() const { return sparks_; }
    bool Visible() const { return !smoke_.empty() || !sparks_.empty(); }

    void Update(float deltaTime,float healthFraction,const ge3::Matrix4x4& world,float speed,bool active) {
        if(!active || !std::isfinite(healthFraction) || healthFraction<=0) {Reset();return;}
        if(!std::isfinite(deltaTime) || deltaTime<=0)return;
        const float dt=(std::min)(deltaTime,.10f);
        for(auto& puff:smoke_)puff.age+=dt;
        for(auto& spark:sparks_)spark.age+=dt;
        std::erase_if(smoke_,[](const auto& puff){return puff.age>=puff.lifetime;});
        std::erase_if(sparks_,[](const auto& spark){return spark.age>=spark.lifetime;});

        const auto stage=StageForHealth(healthFraction);
        if(stage!=stage_) {
            smokeDelay_=0;
            sparkDelay_=0;
            stage_=stage;
        }
        if(stage==Stage::kClean)return;

        const float carriedSpeed=(std::clamp)(speed,0.0f,68.0f)*.64f;
        smokeDelay_-=dt;
        if(smokeDelay_<=0) {
            const float side=(smokeSerial_&1u)==0?-1.0f:1.0f;
            const auto origin=RailCombatImpact::Transform({1.78f*side,.70f,-3.48f},world,1);
            const auto velocity=RailCombatImpact::Transform({side*.54f,.44f,carriedSpeed-1.24f},world,0);
            if(stage==Stage::kLight) {
                smoke_.push_back({origin,velocity,{.38f,.37f,.36f},0,.52f,.52f,.48f,smokeSerial_});
                smokeDelay_+=.78f;
            } else if(stage==Stage::kHeavy) {
                smoke_.push_back({origin,velocity,{.22f,.215f,.21f},0,.74f,.76f,.60f,smokeSerial_});
                smokeDelay_+=.19f;
            } else {
                smoke_.push_back({origin,velocity,{.090f,.087f,.082f},0,.80f,.91f,.70f,smokeSerial_});
                smokeDelay_+=.125f;
            }
            ++smokeSerial_;
        }
        if(stage!=Stage::kCritical)return;
        sparkDelay_-=dt;
        if(sparkDelay_<=0) {
            const float side=(sparkSerial_++&1u)==0?-1.0f:1.0f;
            const auto origin=RailCombatImpact::Transform({1.78f*side,.64f,-3.52f},world,1);
            for(std::int32_t i=0;i<3;++i) {
                const auto velocity=RailCombatImpact::Transform({side*(1.45f+.73f*i),.68f+.43f*i,
                    carriedSpeed-2.45f-.50f*i},world,0);
                sparks_.push_back({origin,velocity,0,.15f+.034f*i});
            }
            sparkDelay_+=.38f;
        }
    }

private:
    Stage stage_=Stage::kClean;
    float smokeDelay_=0,sparkDelay_=0;
    uint32_t smokeSerial_=0,sparkSerial_=0;
    std::vector<Smoke> smoke_;
    std::vector<Spark> sparks_;
};
}
