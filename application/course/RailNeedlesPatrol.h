#pragma once

#include <cstdint>

#include "CourseAsset.h"
#include <array>
#include <string_view>

// The optional Stone Needles patrol follows the speed lesson and clears the
// firing lane before the first battery starts its warning.
class RailNeedlesPatrol {
public:
    static constexpr float kFirstDistance=815.0f, kLastArrival=1010.0f, kPeelDistance=1016.0f;
    static constexpr float kStaggerSeconds=2.72f;
    static constexpr std::array<std::string_view,2> kActorWaves{"needles-scout-left","needles-scout-right"};
    static constexpr std::array<std::string_view,2> kRouteIds{"needles-pillar-left","needles-pillar-right"};
    static std::int32_t Slot(std::string_view wave) {
        if(wave==kActorWaves[0])return 0;
        if(wave==kActorWaves[1])return 1;
        return -1;
    }
    void Reset() {*this={};}
    std::int32_t TakeArrival(float dt,float distance,bool lessonComplete) {
        if(dt<=0 || distance<kFirstDistance || distance>=kLastArrival || !lessonComplete || next_>=2)return -1;
        if(next_==1 && (sinceFirst_+=dt)<kStaggerSeconds)return -1;
        return next_++;
    }
    static CourseEventMarker Arrival(std::int32_t slot,float distance) {
        CourseEventMarker event;
        event.distance=distance;
        event.type="enemy_wave";
        event.id=slot==0?"route_patrol_left":"route_patrol_right";
        event.payload="route:support";
        event.editorGuid=kActorWaves[slot];
        return event;
    }
private:
    std::int32_t next_=0;
    float sinceFirst_=0;
};
