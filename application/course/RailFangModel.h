#pragma once
#include "RailRearPursuitRules.h"
#include <array>

namespace RailFangModel {
inline constexpr const char* kDirectory="Resources/enemies/ElitePursuers";
enum class Node : size_t { kBody, kLeftWing, kRightWing, kLeftBarrel, kRightBarrel, kLeftEngine, kRightEngine, kSensor, kCount };
struct Part {const char* id;const char* file;ge3::Vector3 pivot;};
inline constexpr std::array<Part,8> kParts{{
    {"fang_body","FangBody.obj",{0,0,0}}, {"fang_wing_left","FangWingLeft.obj",{-.58f,-.04f,.185f}}, {"fang_wing_right","FangWingRight.obj",{.58f,-.04f,.185f}}, {"fang_barrel_left","FangBarrelLeft.obj",{-.73f,-.18f,-.30f}}, {"fang_barrel_right","FangBarrelRight.obj",{.73f,-.18f,-.30f}}, {"fang_engine_left","FangEngineLeft.obj",{-.54f,-.36f,1.19f}}, {"fang_engine_right","FangEngineRight.obj",{.54f,-.36f,1.19f}}, {"fang_sensor","FangSensor.obj",{0,.015f,-2.18f}},
}};
inline ge3::Vector3 ExhaustSocket(size_t side) {
    auto socket=kParts[size_t(Node::kLeftEngine)+side].pivot;
    socket.z+=1.02f;
    return socket;
}
struct Motion {ge3::Vector3 rotation{},translation{};};
struct Pose {
    std::array<Motion,kParts.size()> nodes{};
    float bodyKick=0;
};
inline Pose FiringPose(float recoil) {
    Pose p;p.bodyKick=recoil;
    p.nodes[size_t(Node::kLeftBarrel)].translation.z=recoil;
    p.nodes[size_t(Node::kRightBarrel)].translation.z=recoil;return p;
}
struct PartPose {ge3::Matrix4x4 local=ge3::MakeIdentity4x4();bool visible=true;};
inline PartPose EvaluatePart(size_t index,const Pose& pose={},bool cannonDamaged=false) {
    PartPose p;if(index>=kParts.size()){p.visible=false;return p;}
    p.visible=!(cannonDamaged && index==size_t(Node::kRightBarrel));
    const auto pivot=kParts[index].pivot,offset=pose.nodes[index].translation;
    p.local=ge3::MakeAffineMatrix({1,1,1},pose.nodes[index].rotation,{pivot.x+offset.x,pivot.y+offset.y,pivot.z+offset.z});
    if(index!=size_t(Node::kLeftBarrel) && index!=size_t(Node::kRightBarrel))
        p.local=ge3::Multiply(p.local,ge3::MakeAffineMatrix(ge3::Vector3{1,1,1},ge3::Vector3{pose.bodyKick*.06f,0,0},ge3::Vector3{0,0,pose.bodyKick*.10f}));
    return p;
}
inline const char* Mesh(size_t index,bool exposed,bool damaged) {
    if(index==0)return damaged?"fang_body_damaged":exposed?"fang_body_exposed":"fang_body";
    return index<kParts.size()?kParts[index].id:"";
}
}
