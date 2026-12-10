#pragma once

#include <cstdint>
#include "utils/math/Vector.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace RailGatlingRing {
inline constexpr float kRadius=21.0f;
inline constexpr float kShaderRadius=.68f;
inline constexpr float kGaugeRadius=26.5f;
inline constexpr float kTickInner=30.0f,kTickOuter=33.5f;
inline constexpr float kTravelSeconds=1.35f;
inline constexpr float kCompletionHalfExtent=52.0f;
inline constexpr float kCounterShaderRadius=.72f;
inline constexpr float CounterRadius(std::int32_t part) { return part==1?40.0f:34.0f; }
enum class Layer { kIdle, kContact, kCompletion };
struct DischargeSegment final {ge3::Vector2 start{},end{};float width=0;ge3::Vector4 color{};};
struct Discharge final {std::array<DischargeSegment,4> segments{};std::uint32_t count=0;};
struct Guide final {
    std::array<DischargeSegment,48> track{},fill{};
    std::array<DischargeSegment,4> ticks{};
    std::uint32_t fillCount=0;
    bool valid=false;
};

// The outside gauge represents actual intercepted rounds, clockwise from the
// top. It never advances from elapsed time or from merely holding the trigger.
inline Guide BuildGuide(ge3::Vector2 center,float scale,float progress) {
    Guide result;
    if(!std::isfinite(center.x) || !std::isfinite(center.y) || !std::isfinite(scale) || scale<=0 ||
        !std::isfinite(progress))return result;
    progress=(std::clamp)(progress,0.0f,1.0f);
    constexpr float kTau=6.283185307f,kStart=-kTau*.25f;
    const auto point=[&](float angle,float radius) {return ge3::Vector2{center.x+std::cos(angle)*radius*scale,
        center.y+std::sin(angle)*radius*scale};};
    for(std::uint32_t i=0;i<48;++i) {
        const float from=float(i)/48,to=float(i+1)/48;
        result.track[i]={point(kStart+kTau*from,kGaugeRadius),point(kStart+kTau*to,kGaugeRadius),
            2.2f*scale,{.015f,.06f,.08f,.52f}};
        if(from<progress)result.fill[result.fillCount++]={point(kStart+kTau*from,kGaugeRadius),
            point(kStart+kTau*(std::min)(to,progress),kGaugeRadius),1.7f*scale,{.28f,.92f,1,.96f}};
    }
    for(std::uint32_t i=0;i<4;++i) {
        const float angle=kStart+kTau*float(i)*.25f;
        result.ticks[i]={point(angle,kTickInner),point(angle,kTickOuter),1.1f*scale,{.88f,.98f,1,.94f}};
    }
    result.valid=true;
    return result;
}

// Four short sparks leave the contact point, outside the aiming area.
inline Discharge BuildDischarge(ge3::Vector2 center,float scale,float life,float contactAngle) {
    Discharge result;
    if(!std::isfinite(center.x) || !std::isfinite(center.y) || !std::isfinite(scale) || scale<=0 ||
        !std::isfinite(life) || life<=0 || !std::isfinite(contactAngle))return result;
    const float fade=std::pow((std::clamp)(life,0.0f,1.0f),2.0f);
    const auto point=[&](float angle,float radius) {return ge3::Vector2{center.x+std::cos(angle)*radius*scale,
        center.y+std::sin(angle)*radius*scale};};
    for(std::uint32_t i=0;i<result.segments.size();++i) {
        const float angle=contactAngle+(float(i)-1.5f)*.14f;
        result.segments[result.count++]={point(angle,kRadius+2),point(angle,kRadius+5+float(i%3)*2),
            .85f*scale,{.88f,.99f,1,fade*.84f}};
    }
    return result;
}
} // namespace RailGatlingRing
