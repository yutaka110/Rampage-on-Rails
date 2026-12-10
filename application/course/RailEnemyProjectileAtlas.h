#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <span>

#include "EnemyProjectileSystem.h"
#include "EnemyProjectileVfxRenderer.h"
#include "EnemyTargetingSystem.h"
#include "RailCavernLightning.h"
#include "RailGroundBatteryCharge.h"
#include "TwinShieldDronePose.h"
#include "../terrain/RailPath.h"

namespace RailEnemyProjectileAtlas {

struct Camera {
    ge3::Vector3 eye;
    ge3::Vector3 right;
    ge3::Vector3 up;
    ge3::Vector3 towardCamera;
};

struct FlightInput {
    Camera camera;
    float elapsedTime;
    const RailPath& railPath;
    std::span<const CourseBulletActor> rounds;
    const EnemyProjectilePresentationBridge& presentation;
};

namespace detail {

inline ge3::Vector3 NormalizeOr(const ge3::Vector3& value, const ge3::Vector3& fallback) {
    const float len2 = value.x * value.x + value.y * value.y + value.z * value.z;
    if (len2 <= 0.000001f) {
        return fallback;
    }
    const float invLen = 1.0f / std::sqrt(len2);
    return {value.x * invLen, value.y * invLen, value.z * invLen};
}

inline ge3::Vector3 Add(const ge3::Vector3& a, const ge3::Vector3& b) {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}

inline ge3::Vector3 Subtract(const ge3::Vector3& a, const ge3::Vector3& b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}

inline ge3::Vector3 Scale(const ge3::Vector3& value, float scale) {
    return {value.x * scale, value.y * scale, value.z * scale};
}

inline float Dot(const ge3::Vector3& a, const ge3::Vector3& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

inline ge3::Vector3 Cross(const ge3::Vector3& a, const ge3::Vector3& b) {
    return {
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x,
    };
}

inline bool IsSiegeShell(const EnemyProjectileVfxProxy& p) {
    return p.visualDefinitionId == "visual_turret_predictive";
}

inline bool IsGatlingShell(const EnemyProjectileVfxProxy& p) {
    return p.batteryKind == RailEnemyEnergy::BatteryKind::kGatling;
}

inline bool IsHeavyShell(const EnemyProjectileVfxProxy& p) {
    return p.batteryKind == RailEnemyEnergy::BatteryKind::kHeavy;
}

inline bool IsCavernTracer(const EnemyProjectileVfxProxy& p) {
    return p.visualDefinitionId == "visual_cavern_gatling";
}

inline bool IsCavernLightning(const EnemyProjectileVfxProxy& p) {
    return p.visualDefinitionId == RailCavernLightning::kVisual;
}

struct LightningHead {
    ge3::Vector3 forward, side;
    float length, width, projectedTravel, phase, heat;
};
inline LightningHead BuildLightningHead(const EnemyProjectileVfxProxy& shot, const Camera& camera, float clock) {
    const auto view = NormalizeOr(Subtract(camera.eye, shot.worldPosition), camera.towardCamera);
    const auto cross = Cross(shot.motionDirection, view);
    const auto side = NormalizeOr(cross, camera.right);
    const float projectedTravel = (std::min)(1.0f, std::sqrt(Dot(cross, cross)));
    const float seed = static_cast<float>(shot.projectileId % 29);
    return {
        NormalizeOr(Cross(view, side), camera.up),
        side,
        shot.coreRadius * std::lerp(1.78f, 2.76f, projectedTravel),
        shot.coreRadius * 1.76f,
        projectedTravel,
        clock * 15.0f + seed * .84f,
        RailCavernLightning::FlightHeat(clock, seed),
    };
}

} // namespace detail

// 通常弾の本体を既存の半透明パスで使うリストへ登録する。
template <class QueueBody>
void QueueBodies(std::span<const EnemyProjectileVfxProxy> projectiles, QueueBody&& orbBody) {
    using namespace detail;
    for (const auto& proxy : projectiles) {
        if (proxy.spriteBacked && !IsCavernTracer(proxy) && !IsCavernLightning(proxy) && !IsSiegeShell(proxy) &&
            !IsGatlingShell(proxy) && (!IsHeavyShell(proxy) || proxy.shellIntegrity < .999f)) {
            orbBody(proxy.worldPosition, proxy.coreRadius, 1.0f, proxy.orbAnimationUvY,
                proxy.bodyColor, proxy.bodyUvBase);
        }
    }
}

// 砲弾や雷弾の暗い本体を、発光パスに先立って描く。
template <class DrawGlowQuad, class DrawGatlingBacking, class DrawHeavyBacking, class DrawRoadBacking>
void DrawBackings(
    std::span<const EnemyProjectileVfxProxy> projectiles,
    const EnemyProjectilePresentationBridge& presentation,
    const Camera& camera,
    float clock,
    DrawGlowQuad&& glowQuad,
    DrawGatlingBacking&& drawGatlingShellBacking,
    DrawHeavyBacking&& drawHeavyShellBacking,
    DrawRoadBacking&& drawRoadShellBacking) {
    using namespace detail;
    for (const auto& proxy : projectiles) {
        if(!proxy.spriteBacked)continue;
        if(IsCavernLightning(proxy)) {
            const auto head=BuildLightningHead(proxy, camera, clock);
            glowQuad(proxy.worldPosition,Scale(head.forward,head.length),Scale(head.side,head.width),
                RailCavernLightning::kFlightBodyUv,{head.phase,0,0,.91f});
            continue;
        }
        if(IsGatlingShell(proxy)) {
            // 明るい機体の前を通る弾でも、炎の後ろに暗い輪郭を残す。
            drawGatlingShellBacking(proxy.worldPosition,proxy.coreRadius,1.0f,proxy.orbAnimationUvY);
            continue;
        }
        if(IsHeavyShell(proxy) && proxy.shellIntegrity>=.999f) {
            using namespace RailGroundBatteryCharge;
            const auto* projectile=presentation.FindProjectile(proxy.projectileId);
            const float phase=projectile?Orbit(clock,projectile->ownerActorId,
                projectile->attackIntentSequence,FlightHeat(projectile->normalizedAge)):proxy.orbAnimationUvY;
            drawHeavyShellBacking(proxy.worldPosition,proxy.coreRadius,1.0f,phase);
            continue;
        }
        if(!IsSiegeShell(proxy))continue;
        const auto* projectile=presentation.FindProjectile(proxy.projectileId);
        if(!projectile)continue;
        using namespace RailGroundBatteryCharge;
        const float heat=FlightHeat(projectile->normalizedAge);
        const float phase=Orbit(clock,projectile->ownerActorId,projectile->attackIntentSequence,heat);
        drawRoadShellBacking(proxy.worldPosition,proxy.coreRadius,heat,1,phase);
    }
}

// 通常弾の尾と球面の発光を、呼び出し側の頂点出力を通じて描く。
template <class DrawGlowQuad, class DrawOrbSurface>
void DrawOrbTail(
    const Camera& camera, ge3::Vector3 center, ge3::Vector3 tail, ge3::Vector3 direction,
    float radius, float opacity, float animationUvY, float haloRadius,
    DrawGlowQuad&& glowQuad, DrawOrbSurface&& orbSurface) {
    using namespace detail;
    const auto& palette=RailEnemyEnergy::kOrdinary;
    const auto head=Add(center,Scale(direction,-radius*0.55f));
    const auto delta=Add(head,Scale(tail,-1)),middle=Scale(Add(tail,head),0.5f);
    const auto side=NormalizeOr(Cross(direction,NormalizeOr(Add(camera.eye,Scale(middle,-1)),camera.right)),camera.right);
    if(Dot(delta,delta)>0.0001f) {
        glowQuad(middle,Scale(delta,0.5f),Scale(side,radius*.30f),32.0f,RailEnemyEnergy::Alpha(palette.trail,opacity*.50f));
        glowQuad(middle,Scale(delta,0.5f),Scale(side,radius*.10f),32.0f,RailEnemyEnergy::Alpha(palette.hot,opacity*.45f));
    }
    // 弾本体と発光で同じ球面の深度を使い、車体との前後関係をそろえる。
    orbSurface(center,(std::max)(radius*1.35f,haloRadius),radius,16.0f,0.0f,RailEnemyEnergy::Alpha(palette.halo,opacity*.11f));
    orbSurface(center,radius*1.20f,radius,34.0f,animationUvY,RailEnemyEnergy::Alpha(palette.surface,opacity*.80f));
}

// 飛行中の雷弾の雷光、尾、外周リボンを順に出力する。
template <class DrawGlowQuad, class DrawWorldVertex, class DrawLightningArc, class HasVertexBudget>
void DrawLightningFlight(
    const EnemyProjectileVfxProxy& p,
    const FlightInput& input,
    DrawGlowQuad&& glowQuad,
    DrawWorldVertex&& dustVertex,
    DrawLightningArc&& lightningArc,
    HasVertexBudget&& canAppendVertices) {
    using namespace detail;
    const auto& [eye, right, up, towardCamera] = input.camera;
    const auto axis=p.motionDirection;
    const auto head=BuildLightningHead(p, input.camera, input.elapsedTime);
    const auto side=head.side;
    const auto across=NormalizeOr(Cross(side,axis),up);
    const float radius=p.coreRadius;
    const float clock=input.elapsedTime;
    const float seed=float(p.projectileId%29);
    const auto rounds = input.rounds;
    const auto round=std::find_if(rounds.begin(),rounds.end(),
        [&](const auto& candidate){return candidate.projectileId==p.projectileId;});
    const float flightAge=round==rounds.end() ? 0.0f : round->age;
    const float traveled=round==rounds.end() ? 0.0f :
        (std::min)(radius*19.5f,std::abs(round->distanceOffset));
    // Start the additive wake behind the visible shell, including when flight is foreshortened.
    const float gap=(head.length*.68f+radius*.35f)/(std::max)(.13f,head.projectedTravel);
    const float length=traveled-gap;
    const auto tailRoot=Subtract(p.worldPosition,Scale(axis,gap));
    constexpr std::int32_t kStrands=5,kSegments=13;
    const auto arcPoint=[&](float t,std::int32_t strand) {
        const float filament=float(strand);
        const float phase=t*9.8f+filament*1.25664f+seed+clock*(strand%2?-13.0f:10.0f);
        const float angle=phase+.39f*std::sin(t*67.0f+filament*3.9f-clock*27.0f);
        const float kink=.85f+.30f*std::sin(t*87.0f+seed+filament*3.1f+clock*34.0f);
        const float envelope=(.57f+.57f*std::sin(3.141593f*std::sqrt(t)))*(1.0f-t);
        const float span=radius*envelope*kink;
        const auto radial=Add(Scale(side,std::cos(angle)),Scale(across,std::sin(angle)));
        return Add(Subtract(tailRoot,Scale(axis,t*length)),Scale(radial,span));
    };
    if(length>.05f) {
        const auto halfWake=Scale(axis,length*.5f);
        glowQuad(Subtract(tailRoot,halfWake),halfWake,Scale(side,radius*1.8f),
            RailCavernLightning::kWakeUv,{.17f,1.22f,2.87f,.58f},2.0f*std::floor(std::fmod(clock*12.0f+seed,16.0f)));
        for(std::int32_t strand=0;strand<kStrands;++strand) {
            auto start=arcPoint(0.0f,strand);
            for(std::int32_t segment=1;segment<=kSegments;++segment) {
                const float t=float(segment)/kSegments;
                const auto end=arcPoint(t,strand);
                const float flicker=.5f+.5f*std::sin(clock*(24.0f+4.0f*strand)+float(segment)*1.83f+seed);
                const float hot=flicker*flicker*(1.0f-t);
                const float fade=1.0f-TwinShieldDestructionSmooth(t,.47f,.97f);
                const float gain=fade*(.17f+.83f*flicker);
                const ge3::Vector4 color{.17f+.52f*hot,1.22f+2.1f*hot,4.25f+2.05f*hot,gain};
                lightningArc(end,start,radius*(.061f+.089f*hot),color);
                if((segment+strand*2)%3==1 && segment<10) {
                    const auto center=Subtract(tailRoot,Scale(axis,t*length));
                    const auto outward=NormalizeOr(Subtract(end,center),side);
                    const auto fork=Add(Subtract(end,Scale(axis,length*.066f)),
                        Scale(outward,radius*(.40f+.65f*flicker)*(1.0f-t)));
                    const auto kink=NormalizeOr(Add(outward,Scale(across,strand%2?.72f:-.74f)),side);
                    const auto tip=Add(Subtract(fork,Scale(axis,length*.062f)),
                        Scale(kink,radius*(.56f+.27f*flicker)*(1.0f-t)));
                    lightningArc(fork,end,radius*.098f,{.42f,2.46f,6.1f,gain*.82f});
                    lightningArc(tip,fork,radius*.065f,{.22f,1.79f,5.4f,gain*.54f});
                    const float junction=TwinShieldDestructionSmooth(flicker,.59f,.92f)*fade;
                    const float size=radius*(.14f+.15f*hot);
                    glowQuad(end,Scale(right,size),Scale(up,size*.86f),RailCavernLightning::kCoreUv, {8.1f,9.2f,10.7f,junction*.91f});
                }
                start=end;
            }
        }
    }
    if(round!=rounds.end()) {
        constexpr std::array<float,2> kReleaseTimes{.155f,.305f};
        for(size_t peel=0;peel<kReleaseTimes.size();++peel) {
            const float elapsed=flightAge-kReleaseTimes[peel];
            if(elapsed<-.065f || elapsed>.195f) continue;
            const float detached=(std::max)(0.0f,elapsed);
            // Rewind to the release point on this predictive round's rail-local path.
            const float distance=round->spawnDistance+round->distanceOffset-round->forwardSpeed*detached;
            const auto releasePoint=ResolveEnemyProjectileWorldPosition(input.railPath,{
                round->lateralOffset-round->lateralSpeed*detached,
                round->verticalOffset-round->verticalSpeed*detached,distance});
            const auto rail=input.railPath.Evaluate(distance);
            const auto outward=NormalizeOr(Add(Scale(rail.right,peel==0?-1.0f:1.0f),
                Scale(rail.up,.41f)),side);
            const float swell=TwinShieldDestructionSmooth(elapsed,-.065f,0.0f);
            const auto root=Add(Subtract(releasePoint,Scale(axis,radius*.37f)),Scale(outward,radius*.69f));
            const auto peelPoint=[&](float t) {
                const float curl=std::sin(t*3.141593f);
                const float kink=.13f*std::sin(t*24.0f+seed+elapsed*23.0f);
                const auto bend=Add(Scale(outward,radius*curl*(.52f+.95f*swell+kink)+detached*4.1f),
                    Scale(axis,radius*(.53f-t)*(1.3f+.62f*swell)-detached*1.1f));
                return Add(root,bend);
            };
            const float strength=swell*(1.0f-TwinShieldDestructionSmooth(detached,.013f,.145f));
            auto previous=peelPoint(0.0f);
            constexpr std::int32_t kPeelSegments=8;
            for(std::int32_t i=1;i<=kPeelSegments;++i) {
                const float t=float(i)/kPeelSegments;
                const float tip=std::sin((t-.5f/kPeelSegments)*3.141593f);
                const auto point=peelPoint(t);
                lightningArc(previous,point,radius*(.083f+.094f*tip), {1.6f+tip*2.58f,4.51f+tip*2.47f,8.3f,strength*tip});
                previous=point;
            }
            if(elapsed<0.0f) continue;
            for(std::int32_t spark=0;spark<5;++spark) {
                const float life=.104f+.019f*float(spark);
                if(detached>=life) continue;
                const float t=.26f+.13f*float(spark);
                const float age=detached/life;
                const auto direction=NormalizeOr(Add(outward,
                    Add(Scale(rail.up,.36f*std::sin(seed+float(spark)*2.3f)),Scale(axis,.44f-t))),outward);
                const auto point=Add(peelPoint(t),Scale(direction,detached*(2.4f+.58f*float(spark))));
                lightningArc(Subtract(point,Scale(direction,.14f+.09f*(1.0f-age))),point,
                    radius*.068f,{4.1f,6.5f,9.0f,(1.0f-age)*.86f});
            }
        }
    }
    constexpr float kRimPulseStart=.045f,kRimPulseSeconds=.205f;
    const float rimPulse=(flightAge-kRimPulseStart)/kRimPulseSeconds;
    glowQuad(p.worldPosition,Scale(head.forward,head.length),Scale(side,head.width),
        RailCavernLightning::kFlightRimUv,{head.phase,head.heat,rimPulse,.94f});
    const auto view=NormalizeOr(Subtract(eye,p.worldPosition),towardCamera);
    const auto outlinePoint=[&](float angle,float bias,float depth) {
        const float span=RailCavernLightning::FlightOutlineRadius(angle,head.phase)+bias;
        // The texture's V axis is opposite to the positive billboard side vector.
        const auto surface=Add(Scale(head.forward,head.length*(.025f+span*std::cos(angle))),
            Scale(side,-head.width*(.028f*std::sin(head.phase)+span*std::sin(angle))));
        return Add(Add(p.worldPosition,surface),Scale(view,depth));
    };
    constexpr float kOrbitStart=.076f,kOrbitSeconds=.198f;
    const float orbitAge=(flightAge-kOrbitStart)/kOrbitSeconds;
    if(orbitAge>0.0f && orbitAge<1.26f) {
        const float progress=(std::min)(orbitAge,1.0f);
        const float gain=TwinShieldDestructionSmooth(orbitAge,0.0f,.17f)*
            (1.0f-TwinShieldDestructionSmooth(orbitAge,.92f,1.26f));
        const float turn=std::lerp(.32f,3.56f,progress);
        const auto orbitPoint=[&](float angle) {
            const float fold=radius*(.54f+.38f*std::sin((angle-.32f)*.91f));
            const float jump=.16f+.058f*std::sin(angle*14.7f+seed+orbitAge*9.0f);
            return outlinePoint(angle,jump,fold);
        };
        const float start=(std::max)(.29f,turn-1.48f);
        auto previous=orbitPoint(start);
        constexpr std::int32_t kArcSegments=11;
        for(std::int32_t i=1;i<=kArcSegments;++i) {
            const float u=float(i)/kArcSegments;
            const auto point=orbitPoint(std::lerp(start,turn,u));
            const float hot=u*u;
            const float pulse=.65f+.35f*std::sin(u*19.0f+seed-orbitAge*7.6f);
            lightningArc(previous,point,radius*(.066f+.17f*hot), {1.24f+hot*5.95f,3.75f+hot*5.17f,7.56f+hot*3.44f,gain*u*(.48f+.52f*pulse)});
            previous=point;
        }
        const auto tip=orbitPoint(turn);
        glowQuad(tip,Scale(right,radius*.50f),Scale(up,radius*.40f),
            RailCavernLightning::kCoreUv,{8.9f,10.6f,12.0f,gain*.94f});
        const float split=TwinShieldDestructionSmooth(progress,.65f,.94f);
        if(split>.001f) {
            const float branchLength=radius*(.27f+.70f*split);
            const auto outward=NormalizeOr(Subtract(tip,p.worldPosition),side);
            for(float direction:{-1.0f,1.0f}) {
                const auto sweep=Scale(side,direction);
                const auto corner=Add(tip,Scale(NormalizeOr(Add(outward,Scale(sweep,.56f)),outward),branchLength));
                const auto end=Add(corner,Scale(NormalizeOr(Add(outward,Scale(sweep,1.1f)),outward),branchLength*.81f));
                lightningArc(tip,corner,radius*.133f,{6.6f,8.9f,10.9f,gain*split*.92f});
                lightningArc(corner,end,radius*.076f,{1.5f,4.25f,8.2f,gain*split*.71f});
            }
        }
    }
    constexpr float kCrescentStart=.212f,kCrescentSeconds=.245f;
    const float crescentAge=(flightAge-kCrescentStart)/kCrescentSeconds;
    if(crescentAge>0.0f && crescentAge<1.0f) {
        const float open=1.0f-(1.0f-crescentAge)*(1.0f-crescentAge);
        const float opacity=TwinShieldDestructionSmooth(crescentAge,0.0f,.24f)*
            (1.0f-TwinShieldDestructionSmooth(crescentAge,.32f,1.0f));
        const auto center=Add(p.worldPosition,Scale(head.forward,head.length*std::lerp(.18f,.47f,open)));
        glowQuad(center,Scale(head.forward,radius*std::lerp(1.95f,4.6f,open)),
            Scale(side,radius*std::lerp(1.62f,5.35f,open)),
            RailCavernLightning::kFlightCrescentUv,{open,seed,0,opacity*.87f});
    }
    struct FlightBand {
        float startAngle, endAngle, halfWidth, radialBias, depth;
        std::int32_t tailStrand;
    };
    constexpr FlightBand kBands[]{
        {.18f,2.68f,.42f,.018f,.17f,0}, {-.36f,-2.72f,.21f,-.010f,-.12f,2}, {-.45f,1.29f,.14f,.104f,.24f,-1}
    };
    constexpr std::int32_t kRimSegments=12,kJoinSegments=8;
    for(size_t bandIndex=0;bandIndex<std::size(kBands);++bandIndex) {
        const auto& band=kBands[bandIndex];
        const float bandSeed=seed+float(bandIndex)*2.71f;
        const float sway=.15f*std::sin(head.phase*.79f+bandSeed);
        std::array<ge3::Vector3,kRimSegments+kJoinSegments+1> points;
        std::array<float,kRimSegments+kJoinSegments+1> widths;
        for(std::int32_t i=0;i<=kRimSegments;++i) {
            const float t=float(i)/kRimSegments;
            const float angle=std::lerp(band.startAngle+sway,band.endAngle+.21f*sway,t);
            const float bias=band.radialBias+.047f*std::sin(angle*4.0f+head.phase+bandSeed);
            const float fold=radius*(band.depth+.17f*std::sin(angle*2.4f+head.phase));
            points[i]=outlinePoint(angle,bias,fold);
            const float swell=.49f+.50f*std::sin(t*3.141593f)+.14f*std::sin(t*16.0f+head.phase+bandSeed);
            widths[i]=radius*band.halfWidth*swell;
        }
        std::int32_t last=kRimSegments;
        if(band.tailStrand>=0 && length>.05f) {
            const auto tip=points[kRimSegments];
            const auto end=arcPoint(0.0f,band.tailStrand);
            const auto delta=Subtract(end,tip);
            const float reach=(std::min)(radius*1.24f,.43f*std::sqrt(Dot(delta,delta)));
            const auto rimTangent=NormalizeOr(Subtract(tip,points[kRimSegments-1]),Scale(axis,-1));
            const auto wakeTangent=NormalizeOr(Subtract(arcPoint(1.0f/kSegments,band.tailStrand),end),
                Scale(axis,-1));
            const auto first=Add(tip,Scale(rimTangent,reach));
            const auto second=Subtract(end,Scale(wakeTangent,reach*.82f));
            for(std::int32_t i=1;i<=kJoinSegments;++i) {
                const float t=float(i)/kJoinSegments;
                const float s=1.0f-t;
                const auto a=Add(Scale(tip,s*s*s),Scale(first,3.0f*t*s*s));
                const auto b=Add(Scale(second,3.0f*t*t*s),Scale(end,t*t*t));
                points[kRimSegments+i]=Add(a,b);
                widths[kRimSegments+i]=std::lerp(widths[kRimSegments],radius*.13f,t)+
                    radius*band.halfWidth*.37f*std::sin(t*3.141593f);
            }
            last+=kJoinSegments;
        }
        if (!canAppendVertices(static_cast<uint32_t>(last * 6))) break;
        std::array<ge3::Vector3,kRimSegments+kJoinSegments+1> crossSections;
        for(std::int32_t i=0;i<=last;++i) {
            const auto along=Subtract(points[(std::min)(i+1,last)],points[(std::max)(0,i-1)]);
            crossSections[i]=Scale(NormalizeOr(Cross(along,Subtract(eye,points[i])),side),widths[i]);
        }
        const ge3::Vector4 shade{head.phase,bandSeed,head.heat,bandIndex==0?.95f:.79f};
        for(std::int32_t i=0;i<last;++i) {
            const float u=RailCavernLightning::kFlightRibbonUv+float(i)/last;
            const float v=RailCavernLightning::kFlightRibbonUv+float(i+1)/last;
            const auto a=Add(points[i],crossSections[i]),b=Subtract(points[i],crossSections[i]);
            const auto c=Add(points[i+1],crossSections[i+1]),d=Subtract(points[i+1],crossSections[i+1]);
            dustVertex(a,{u,0},shade); dustVertex(b,{u,1},shade); dustVertex(c,{v,0},shade);
            dustVertex(c,{v,0},shade); dustVertex(b,{u,1},shade); dustVertex(d,{v,1},shade);
        }
    }
}

// 飛行中の敵弾を候補の順序どおりに描き、頂点の予約は呼び出し側の残量で判断する。
template <class DrawGlowQuad, class DrawOrbSurface, class DrawWorldVertex,
    class DrawLightningArc, class DrawFireShell, class HasVertexBudget>
void DrawFlight(
    std::span<const EnemyProjectileVfxProxy> projectiles,
    const FlightInput& input,
    DrawGlowQuad&& glowQuad,
    DrawOrbSurface&& orbSurface,
    DrawWorldVertex&& dustVertex,
    DrawLightningArc&& lightningArc,
    DrawFireShell&& drawFireShell,
    HasVertexBudget&& canAppendVertices) {
    using namespace detail;
    const auto& eye = input.camera.eye;
    const auto& right = input.camera.right;
    const auto& up = input.camera.up;
    for (const auto& p : projectiles) {
        if (p.spriteBacked && IsCavernLightning(p)) {
            DrawLightningFlight(p, input, glowQuad, dustVertex, lightningArc, canAppendVertices);
            continue;
        }
        if (p.spriteBacked && IsCavernTracer(p)) {
            const auto side = NormalizeOr(Cross(p.motionDirection, Subtract(eye, p.worldPosition)), right);
            const auto trail = Subtract(p.worldPosition, p.trailStart);
            const float length = (std::min)(6.0f, 2.0f * std::sqrt(Dot(trail, trail)));
            const auto halfTrail = Scale(p.motionDirection, length * .5f);
            glowQuad(Subtract(p.worldPosition, halfTrail), halfTrail, Scale(side, .14f), 150.0f, p.trailColor);
            glowQuad(p.worldPosition, Scale(right, .17f), Scale(up, .15f), 16.0f, p.coreColor);
            continue;
        }
        const bool gatling=IsGatlingShell(p);
        const bool heavy=IsHeavyShell(p);
        if(p.spriteBacked && (IsSiegeShell(p) || gatling || heavy)) {
            const auto axis=p.motionDirection;
            const auto side=NormalizeOr(Cross(axis,Subtract(eye,p.worldPosition)),right);
            const float radius=p.coreRadius;
            const auto* projectile=gatling?nullptr:input.presentation.FindProjectile(p.projectileId);
            const float wake=gatling?1.0f:projectile?TwinShieldDestructionSmooth(projectile->normalizedAge,0,.010f):0;
            const float halfTail=radius*(heavy?.85f:gatling?.53f:1.33f)*wake;
            using namespace RailGroundBatteryCharge;
            const float heat=projectile?FlightHeat(projectile->normalizedAge):1.0f;
            const float phase=Orbit(input.elapsedTime,projectile?projectile->ownerActorId:0,
                projectile?projectile->attackIntentSequence:p.projectileId,heat);
            if(halfTail>.025f)
                glowQuad(Add(p.worldPosition,Scale(axis,-halfTail-radius*.34f)),
                    Scale(axis,halfTail),Scale(side,radius*(heavy?.67f:gatling?.56f:.84f)),heavy?108.0f:96.0f,
                    heavy?ge3::Vector4{1.34f,.16f,3.70f,.79f*wake}:ge3::Vector4{3.35f,.71f,.10f,wake*(gatling?.60f:.91f)},phase);
            // 炎の大きさを既存の迎撃半径に合わせる。
            drawFireShell(p.worldPosition,axis,radius,heat,heavy?.88f*p.energyPulse:gatling?.79f:1.0f,phase,
                heavy?1.28f:gatling?1.23f:1.42f,heavy?.54f:gatling?0.0f:1.0f,heavy);
            if(heavy && p.shellIntegrity<.999f)
                orbSurface(p.worldPosition,radius*1.20f,radius,48.0f,
                    p.orbAnimationUvY,RailEnemyEnergy::Alpha(p.surfaceColor,.52f*p.energyPulse));
            continue;
        }
        if(p.spriteBacked && p.bodyUvBase==2400.0f) {
            orbSurface(p.worldPosition,p.haloRadius,p.coreRadius,16,0,{2.3f,.035f,.080f,.27f});
            const float radius=(std::max)(p.coreRadius*1.95f,p.haloRadius);
            const auto clock=uint32_t(std::fmod(input.elapsedTime*1.65f,1.0f)*64);
            const float phase=float(2*(clock+64*(p.projectileId%16)));
            orbSurface(p.worldPosition,radius,p.coreRadius,56,phase,{2.8f,.025f,.065f,.93f});
            continue;
        }
        if (p.spriteBacked) {
            DrawOrbTail(input.camera, p.worldPosition, p.trailStart, p.motionDirection, p.coreRadius,
                1.0f, p.orbAnimationUvY, p.haloRadius, glowQuad, orbSurface);
        }
    }
}

} // namespace RailEnemyProjectileAtlas
