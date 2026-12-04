#pragma once

#include <algorithm>
#include <cmath>

namespace RailVehicleHealthDisplay {
inline float Scale(float playerMaximum,float vehicleMaximum) {
    return playerMaximum>0.0f && vehicleMaximum>0.0f ? vehicleMaximum/playerMaximum : 0.0f;
}

inline int Points(float integrity) {
    return static_cast<int>(std::ceil((std::max)(0.0f,integrity)));
}

inline int Loss(float before,float after,float scale) {
    return (std::max)(0,Points(before*scale)-Points(after*scale));
}
}
