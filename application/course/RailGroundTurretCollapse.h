#pragma once

#include "RailTurretGeometry.h"
#include "utils/math/MathUtils.h"
#include <string>

namespace RailGroundTurretCollapse {
inline constexpr float kHingeRelease=.09f, kSlam=.48f, kLifetime=3.8f;

inline float Smooth(float time,float from,float to) {
    const float u=(std::clamp)((time-from)/(to-from),0.0f,1.0f);
    return u*u*(3-2*u);
}

struct Wreck {
    std::string meshId;
    ge3::Vector3 center{}, headRotation{}, baseRotation{}, contact{};
    float scale=1, side=1, rotor=0, recoil=0;
    bool Active() const { return !meshId.empty(); }
};

struct Pose {
    ge3::Matrix4x4 base{},head{},barrel{};
    ge3::Vector3 strike{};
    float opacity=0;
};

inline ge3::Vector3 Point(ge3::Vector3 p,const ge3::Matrix4x4& m) {
    return {p.x*m.m[0][0]+p.y*m.m[1][0]+p.z*m.m[2][0]+m.m[3][0],
        p.x*m.m[0][1]+p.y*m.m[1][1]+p.z*m.m[2][1]+m.m[3][1],
        p.x*m.m[0][2]+p.y*m.m[1][2]+p.z*m.m[2][2]+m.m[3][2]};
}

inline Pose Evaluate(const Wreck& wreck,float age) {
    const float t=(std::clamp)((age-kHingeRelease)/(kSlam-kHingeRelease),0.0f,1.0f);
    const float fall=t*t;
    const float after=(std::max)(0.0f,age-kSlam);
    const float bounce=.12f*std::sin(after*28)*std::exp(-after*12);
    const auto& rotation=wreck.headRotation;
    const float yaw=rotation.y;
    const float slide=.27f*fall*wreck.scale;
    const ge3::Vector3 headCenter{wreck.center.x-std::sin(yaw)*slide,
        wreck.center.y+wreck.scale*(-.38f*fall+bounce),wreck.center.z-std::cos(yaw)*slide};
    const ge3::Vector3 size{wreck.scale,wreck.scale,wreck.scale};
    const auto geometry=RailTurret::ForMesh(wreck.meshId);
    Pose pose;
    pose.base=ge3::MakeAffineMatrix(size,wreck.baseRotation,wreck.center);
    pose.head=ge3::MakeAffineMatrix(size,ge3::Vector3{std::lerp(rotation.x,-.98f,fall)+bounce,yaw,
        rotation.z+wreck.side*.24f*fall},headCenter);
    pose.barrel=ge3::Multiply(ge3::MakeAffineMatrix(ge3::Vector3{1,1,1},
        ge3::Vector3{-.11f*fall,0,wreck.rotor*(1-Smooth(age,kHingeRelease,kSlam))},
        ge3::Vector3{0,RailTurret::IsSiege(wreck.meshId)?0.0f:geometry.muzzleHeight,
            std::lerp(wreck.recoil,-.18f,fall)}),pose.head);
    pose.strike=Point({wreck.side*.36f,-.60f,-.65f},pose.base);
    pose.opacity=1-Smooth(age,kLifetime-.65f,kLifetime);
    return pose;
}
}
