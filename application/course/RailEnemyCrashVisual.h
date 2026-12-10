#pragma once

#include "TwinShieldDronePose.h"
#include <array>

namespace RailEnemyCrash {
inline constexpr float kFlashSeconds = .30f;
inline constexpr float kSparkSeconds = .42f;
inline constexpr float kDustSeconds = 1.48f;
inline constexpr float kLifetime = 2.70f;

struct Puff final {
    ge3::Vector3 position{};
    float radius = 0;
    float opacity = 0;
    float rotation = 0;
};

struct Spark final {
    ge3::Vector3 head{}, tail{};
    float width = 0;
    float opacity = 0;
};

struct Frame final {
    ge3::Vector3 flashPosition{};
    float flashRadius = 0;
    float flash = 0;
    float core = 0;
    std::array<Spark,12> sparks{};
    std::array<Puff,8> dust{};
    std::array<Puff,9> smoke{};
};

// All phases share the first terrain contact's clock and world position.
inline Frame Evaluate(ge3::Vector3 contact, ge3::Vector3 normal, float age, float hullRadius, uint32_t seed) {
    Frame frame;
    if(!std::isfinite(age) || age<0 || age>=kLifetime)return frame;
    const float size=(std::clamp)(hullRadius,.65f,1.55f);
    const auto lift=[&](float height) {
        return ge3::Vector3{contact.x+normal.x*height,contact.y+normal.y*height,contact.z+normal.z*height};
    };
    const float expansion=1-std::exp(-age*18.0f);
    frame.flash=1-TwinShieldDestructionSmooth(age,.035f,kFlashSeconds);
    frame.core=1-TwinShieldDestructionSmooth(age,.025f,.15f);
    frame.flashRadius=size*(.89f+1.02f*expansion);
    // The wreck's lower hull owns the collision point. Lift its fireball
    // above the fuselage so the depth-tested metal doesn't swallow the flash.
    frame.flashPosition=lift(size*(1.33f+.45f*expansion));

    const float seedAngle=float(seed%43u)*2.399963f;
    // Hot fragments fan along the impact slope and arc back toward the surface.
    for(size_t i=0;i<frame.sparks.size() && age<kSparkSeconds;++i) {
        const float angle=seedAngle+2.399963f*float(i);
        const float x=std::cos(angle),z=std::sin(angle);
        const float slope=-(normal.x*x+normal.z*z)/(std::max)(normal.y,.36f);
        const float speed=5.5f+.90f*float((i*7)%11);
        const float rise=2.5f+.63f*float((i*5)%9);
        const auto position=[&](float t) {
            const float travel=size*(.21f+speed*t);
            auto center=lift(size*(.84f+rise*t-10.4f*t*t));
            return ge3::Vector3{center.x+x*travel,center.y+slope*travel,center.z+z*travel};
        };
        const float end=kSparkSeconds-.021f*float(i%5);
        const float opacity=1-TwinShieldDestructionSmooth(age,.072f,end);
        frame.sparks[i]={position(age+.024f),position((std::max)(0.0f,age-.040f)),
            size*(.033f+.009f*float(i%4)),opacity};
    }

    // A shallow skirt travels across the ground while the soot column rises above it.
    for(size_t i=0;i<frame.dust.size();++i) {
        const float t=age-.024f-.012f*float(i%4);
        if(t<=0 || age>=kDustSeconds)continue;
        const float angle=seedAngle+.785398f*float(i);
        const float x=std::cos(angle),z=std::sin(angle);
        const float spread=size*(.20f+2.35f*(1-std::exp(-t*3.5f)))*(.78f+.11f*float(i%4));
        const float alongSlope=-(normal.x*x+normal.z*z)/(std::max)(normal.y,.36f);
        auto center=lift(size*(.18f+.20f*t));
        center.x+=x*spread;
        center.y+=alongSlope*spread;
        center.z+=z*spread;
        const float opacity=.69f*TwinShieldDestructionSmooth(t,0,.085f)*
            (1-TwinShieldDestructionSmooth(age,.35f,kDustSeconds));
        frame.dust[i]={center,size*(.34f+1.00f*(1-std::exp(-t*3.0f))),opacity,angle};
    }
    for(size_t i=0;i<frame.smoke.size();++i) {
        const float t=age-.085f-.108f*float(i);
        constexpr float kPuffSeconds=1.72f;
        if(t<=0 || t>=kPuffSeconds)continue;
        const float angle=seedAngle+2.399963f*float(i);
        const float spread=size*(.11f+.32f*t);
        auto center=lift(size*.40f);
        center.x+=std::cos(angle)*spread+.33f*t*t;
        center.y+=size*(1.52f*t+.37f*t*t);
        center.z+=std::sin(angle)*spread+.24f*t;
        const float opacity=.63f*TwinShieldDestructionSmooth(t,0,.18f)*
            (1-TwinShieldDestructionSmooth(t,.64f,kPuffSeconds));
        frame.smoke[i]={center,size*(.26f+.64f*t),opacity,angle+.42f*t};
    }
    return frame;
}
}
