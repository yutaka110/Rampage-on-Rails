#pragma once

#include <cstdint>

#include <algorithm>
#include <cmath>

namespace RailVehicleHealthDisplay {
inline float Scale(float playerMaximum,float vehicleMaximum) {
    return playerMaximum>0.0f && vehicleMaximum>0.0f ? vehicleMaximum/playerMaximum : 0.0f;
}

inline std::int32_t Points(float integrity) {
    return static_cast<std::int32_t>(std::ceil((std::max)(0.0f,integrity)));
}

inline std::int32_t Loss(float before,float after,float scale) {
    return (std::max)(0,Points(before*scale)-Points(after*scale));
}
}
