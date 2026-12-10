#pragma once

#include <cstdint>

#include "utils/math/MathUtils.h"
#include <algorithm>
#include <cmath>

// Keep the authored billboard silhouette/UVs, but depth-test its visible
// hemisphere rather than a card through the centre of the projectile.
// Terrain and the vehicle still occlude portions genuinely behind them.
namespace RailProjectileOrbSurface {
inline ge3::Vector4 Project(const ge3::Vector3& point, const ge3::Matrix4x4& matrix) {
    return ge3::TransformToClipSpace({point.x, point.y, point.z, 1.0f}, matrix);
}

inline ge3::Vector4 Vertex(const ge3::Vector3& center, const ge3::Vector3& right,
    const ge3::Vector3& up, const ge3::Vector3& towardCamera, float drawRadius,
    float bodyRadius, ge3::Vector2 uv, const ge3::Matrix4x4& viewProjection) {
    const float x=(uv.x*2.0f-1.0f)*drawRadius;
    const float y=(1.0f-uv.y*2.0f)*drawRadius;
    const ge3::Vector3 plane{center.x+right.x*x+up.x*y,
        center.y+right.y*x+up.y*y,center.z+right.z*x+up.z*y};
    ge3::Vector4 clip=Project(plane,viewProjection);
    const float bulge=std::sqrt((std::max)(0.0f,bodyRadius*bodyRadius-x*x-y*y));
    const ge3::Vector3 surface{plane.x+towardCamera.x*bulge,
        plane.y+towardCamera.y*bulge,plane.z+towardCamera.z*bulge};
    const ge3::Vector4 front=Project(surface,viewProjection);
    if (clip.w>0.0001f && front.w>0.0001f) {
        // Retain XY/W and therefore the original screen footprint and UV
        // interpolation. Only depth changes; no radius or hitbox is enlarged.
        clip.z=front.z/front.w*clip.w;
    }
    return clip;
}

template<class Emit>
void EmitSurface(const ge3::Vector3& center,const ge3::Vector3& right,const ge3::Vector3& up,
    const ge3::Vector3& towardCamera,float drawRadius,float bodyRadius,
    const ge3::Matrix4x4& viewProjection,std::int32_t segments,Emit&& emit) {
    const auto vertex=[&](std::int32_t x,std::int32_t y) {
        const ge3::Vector2 uv{float(x)/float(segments),float(y)/float(segments)};
        emit(Vertex(center,right,up,towardCamera,drawRadius,bodyRadius,uv,viewProjection),uv);
    };
    for(std::int32_t y=0;y<segments;++y) for(std::int32_t x=0;x<segments;++x) {
        vertex(x,y);vertex(x+1,y);vertex(x,y+1);
        vertex(x,y+1);vertex(x+1,y);vertex(x+1,y+1);
    }
}
} // namespace RailProjectileOrbSurface
