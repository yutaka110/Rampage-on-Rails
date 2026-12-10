#pragma once
#include "RailRearPursuitRules.h"
#include <array>

namespace RailVeilModel {
inline constexpr ge3::Vector3 Muzzle{0,.10f,-1.64f};
inline constexpr float BridgeExtension=.80f, BridgeBraceSetback=.13f, BridgeBraceDip=.65f;
}

struct RailVeilAttackFrame final {
    float opening=0,charge=0,recoil=0,wingKick=0,bodyKick=0,flash=0,brace=0;
    float cannonExtension=0;
    TwinShieldDronePose bridgePose{};
    bool bridgeWreck=false;
};

// A visual follower of the existing beam clock. It cannot delay a shot, change
// the locked aim, or grant a different sensor hit window.
class RailVeilModelPresentation final {
public:
    void Reset(){*this={};}
    const RailVeilAttackFrame& Frame()const{return frame_;}
    void UpdateBridge(TwinShieldDronePose pose,ge3::Vector3 impact,float age,float fireSeconds,const ge3::Vector3* storedMuzzle=nullptr) {
        if(!bridgeActive_)entryOpening_=frame_.opening;
        bridgeActive_=true;
        frame_={};
        if(!pose.visible)return;

        const float t=age-fireSeconds;
        const float close=1.0f-TwinShieldDestructionSmooth(age,.0f,.14f);
        const float recover=1.0f-TwinShieldDestructionSmooth(t,.24f,.56f);
        frame_.opening=(entryOpening_*close+TwinShieldDestructionSmooth(age,.13f,.51f))*recover;
        frame_.cannonExtension=RailVeilModel::BridgeExtension*TwinShieldDestructionSmooth(age,.43f,.92f)*recover;
        frame_.charge=TwinShieldDestructionSmooth(age,.49f,fireSeconds-.16f)*(1.0f-TwinShieldDestructionSmooth(t,.0f,.15f));
        frame_.brace=TwinShieldDestructionSmooth(age,.50f,fireSeconds-.18f)*recover;
        if(t>=0) {
            frame_.recoil=.67f*TwinShieldDestructionSmooth(t,.0f,.042f)*(1.0f-TwinShieldDestructionSmooth(t,.065f,.36f));
            frame_.flash=std::exp(-t*21.0f);
            frame_.wingKick=std::sin(t*36.0f)*std::exp(-t*12.0f);
        }

        pose.position.y-=RailVeilModel::BridgeBraceDip*frame_.brace;
        const auto source=storedMuzzle?*storedMuzzle:pose.position;
        const auto aim=ge3::Normalize(ge3::Vector3{impact.x-source.x,impact.y-source.y,impact.z-source.z});
        pose.rotation={std::asin((std::clamp)(aim.y,-1.0f,1.0f)),std::atan2(-aim.x,-aim.z),0.0f};
        pose.flightBank=0.0f;
        if(storedMuzzle) {
            const float instability=1.0f-TwinShieldDestructionSmooth(age,.70f,fireSeconds-.09f);
            pose.rotation.x-=instability*(.075f+.043f*std::sin(age*8.6f));
            pose.rotation.y+=instability*.074f*std::sin(age*7.4f+.65f);
            pose.flightBank=-.065f-instability*(.11f+.065f*std::sin(age*9.7f+.30f))-.12f*frame_.recoil;
            // Place the wreck around the stored launch socket at full extension.
            pose.position={};
            auto rim=RailVeilModel::Muzzle;
            rim.z+=RailVeilModel::BridgeBraceSetback-RailVeilModel::BridgeExtension;
            const auto offset=RearSubsystemWorldCenter(pose,rim);
            pose.position={source.x-offset.x,source.y-offset.y+RailVeilModel::BridgeBraceDip*(1-frame_.brace),source.z-offset.z};
            pose.position.y-=instability*(.45f+.30f*std::sin(age*6.4f));
            frame_.bridgeWreck=true;
        }
        // The gun's local -Z is its forward axis. Recoil moves back along the same line.
        pose.position.x-=aim.x*frame_.recoil*1.15f;
        pose.position.y-=aim.y*frame_.recoil*1.15f;
        pose.position.z-=aim.z*frame_.recoil*1.15f;
        frame_.bridgePose=pose;
    }
    void Update(float dt,bool active,bool firing,float secondsToFire,bool maximumOutput=false) {
        if(!std::isfinite(dt) || dt<=0)return;
        bridgeActive_=false;
        frame_.bridgePose={};
        frame_.bridgeWreck=false;
        frame_.cannonExtension=0;
        dt=(std::min)(dt,.1f);
        const float target=active?1.0f:0.0f;
        frame_.opening+=(std::clamp)(target-frame_.opening,-dt*2.5f,dt*5);
        frame_.charge=active?(std::clamp)(1-secondsToFire/1.8f,0.0f,1.0f):0;
        const float brace=maximumOutput && !firing?std::sqrt(frame_.charge):0;
        frame_.brace+=(brace-frame_.brace)*(1-std::exp(-dt*12));
        if(firing && !wasFiring_)recoilAge_=0;
        else recoilAge_+=dt;
        const float t=recoilAge_;
        frame_.recoil=t<.025f?.10f+.13f*t/.025f:.23f*std::pow(1-(std::clamp)((t-.025f)/.30f,0.0f,1.0f),2.0f);
        frame_.flash=t<.075f?std::exp(-t*34):0;
        const float lag=(std::max)(0.0f,t-.035f);
        frame_.wingKick=t>.035f && lag<.34f?std::sin(lag*37)*std::exp(-lag*13):0;
        frame_.bodyKick=t>.015f && t<.30f?std::sin((t-.015f)*24)*std::exp(-(t-.015f)*15):0;
        wasFiring_=firing;
    }
private:
    RailVeilAttackFrame frame_{};
    bool wasFiring_=false;
    bool bridgeActive_=false;
    float entryOpening_=0;
    float recoilAge_=10;
};

namespace RailVeilModel {
inline constexpr const char* Directory="Resources/enemies/VeilInterceptor";
inline constexpr float ShroudAngle=.64f,ShroudRetraction=.42f;
struct Part {
    const char* id;
    const char* file;
    ge3::Vector3 pivot;
};
inline constexpr std::array<Part,10> Parts{{
    {"veil_hull","VeilHull.obj",{0,0,0}},
    {"veil_wing_left","VeilWingLeft.obj",{-1.02f,0,.08f}},
    {"veil_wing_right","VeilWingRight.obj",{1.02f,0,.08f}},
    {"veil_cannon","VeilCannon.obj",{0,.10f,-.72f}},
    {"veil_armour_top","VeilArmourTop.obj",{0,.64f,-.70f}},
    {"veil_armour_bottom","VeilArmourBottom.obj",{0,-.44f,-.70f}},
    {"veil_sensor","VeilSensor.obj",{-1.10f,.38f,-.68f}},
    {"veil_sensor_cover","VeilSensorCover.obj",{-1.10f,.65f,-.57f}},
    {"veil_cannon_glow","VeilCannonGlow.obj",{0,.10f,-.72f}},
    {"veil_engine_glow","VeilEngineGlow.obj",{0,0,0}},
}};
struct PartPose {ge3::Matrix4x4 local=ge3::MakeIdentity4x4();bool visible=true;};
inline PartPose EvaluatePart(size_t index,const RailVeilAttackFrame& attack,bool sensorExposed,bool sensorDamaged) {
    PartPose result;if(index>=Parts.size()){result.visible=false;return result;}
    ge3::Vector3 rotate{},offset=Parts[index].pivot;
    if(index==0){rotate.x=attack.bodyKick*.008f-attack.brace*.025f;offset.z+=attack.bodyKick*.025f;}
    if(index==1 || index==2) {
        rotate.y=(index==1?1.0f:-1.0f)*(attack.opening*(attack.bridgePose.visible?.34f:.12f)+attack.brace*.10f);
        rotate.z=(index==1?1.0f:-1.0f)*(attack.wingKick*(attack.bridgePose.visible?.13f:.030f)+attack.brace*.08f);
    }
    if(index==3 || index==8)offset.z+=attack.recoil+attack.brace*BridgeBraceSetback-attack.cannonExtension;
    if(index==4 || index==5) {
        rotate.x=(index==4?1.0f:-1.0f)*attack.opening*ShroudAngle;
        offset.z+=attack.opening*ShroudRetraction;
    }
    if(index==6)result.visible=!sensorDamaged;
    if(index==7) {
        rotate.x=sensorExposed?1.45f:0.0f;
        result.visible=!sensorDamaged;
    }
    result.local=ge3::MakeAffineMatrix({1,1,1},rotate,offset);
    return result;
}
inline ge3::Vector3 MuzzleWorld(const TwinShieldDronePose& pose,const RailVeilAttackFrame& attack) {
    auto local=Muzzle;local.z+=attack.recoil+attack.brace*BridgeBraceSetback-attack.cannonExtension;return RearSubsystemWorldCenter(pose,local);
}
}
