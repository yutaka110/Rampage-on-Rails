#pragma once

#include "RailCavernLightning.h"
#include "RailCavernVortexCharge.h"
#include "RailGatlingAttack.h"

#include <array>
#include <string_view>

namespace RailCavernAssembly {
inline constexpr float Duration = 1.04f;
inline constexpr float ContactPhase = .49f;

// One side of the arc paths in each model's local coordinates. The feeder
// ends at the same point from which the membrane clears the shoulder.
struct Profile {
    std::array<ge3::Vector3, 8> feeder;
    std::array<ge3::Vector3, 6> upper;
    std::array<ge3::Vector3, 6> lower;
    std::array<ge3::Vector3, 3> outer;

    constexpr ge3::Vector3 Shoulder() const { return feeder.back(); }
};

inline constexpr ge3::Vector3 LightningShoulder{.94f, .49f, -1.125f};
inline constexpr Profile Lightning{
    {{ {.427f, -.145f, -1.461f}, {.505f, -.049f, -1.41f}, {.57f, .019f, -1.35f},
       {.64f, .162f, -1.29f}, {.728f, .226f, -1.25f}, {.802f, .343f, -1.19f},
       {.886f, .417f, -1.15f}, LightningShoulder }},
    {{ LightningShoulder, {.989f, .647f, -1.09f}, {1.137f, .779f, -.972f},
       {1.277f, .937f, -.68f}, {1.439f, 1.112f, -.29f}, {1.652f, 1.158f, .37f} }},
    {{ LightningShoulder, {1.092f, .464f, -1.057f}, {1.212f, .442f, -.88f},
       {1.397f, .542f, -.57f}, {1.576f, .614f, -.24f}, {1.789f, .772f, .18f} }},
    {{ {1.137f, .779f, -.972f}, {1.079f, .832f, -.835f}, {.976f, .859f, -.711f} }}
};

inline constexpr ge3::Vector3 GatlingShoulder{1.07f, .277f, -.665f};
inline constexpr Profile Gatling{
    {{ {.22f, -.19f, -1.34f}, {.32f, -.12f, -1.19f}, {.41f, -.03f, -1.06f},
       {.52f, .06f, -.94f}, {.65f, .13f, -.84f}, {.80f, .184f, -.77f},
       {.94f, .237f, -.704f}, GatlingShoulder }},
    {{ GatlingShoulder, {1.12f, .327f, -.61f}, {1.25f, .396f, -.48f},
       {1.37f, .397f, -.22f}, {1.40f, .375f, .06f}, {1.47f, .316f, .52f} }},
    {{ GatlingShoulder, {1.19f, .23f, -.685f}, {1.32f, .19f, -.68f},
       {1.46f, .155f, -.59f}, {1.61f, .146f, -.57f}, {1.74f, .148f, -.76f} }},
    {{ {1.25f, .396f, -.48f}, {1.19f, .407f, -.22f}, {1.16f, .407f, .06f} }}
};

inline constexpr ge3::Vector3 VortexShoulder{.81f, .48f, -.496f};
inline constexpr Profile Vortex{
    {{ {.292f, .253f, -1.225f}, {.34f, .278f, -1.08f}, {.35f, .271f, -.92f},
       {.41f, .262f, -.71f}, {.52f, .281f, -.54f}, {.60f, .34f, -.50f},
       {.69f, .433f, -.50f}, VortexShoulder }},
    {{ VortexShoulder, {.89f, .554f, -.435f}, {.97f, .568f, -.24f},
       {1.04f, .654f, .05f}, {1.10f, .663f, .28f}, {1.155f, .652f, .50f} }},
    {{ VortexShoulder, {.908f, .40f, -.497f}, {1.03f, .316f, -.50f},
       {1.18f, .265f, -.46f}, {1.302f, .201f, -.38f}, {1.318f, .125f, -.09f} }},
    {{ {.97f, .568f, -.24f}, {.84f, .572f, -.09f}, {.68f, .560f, .16f} }}
};

inline const Profile* FindProfile(std::string_view actor, std::string_view mesh) {
    if (actor == RailCavernLightning::Actor && mesh == RailCavernLightning::Mesh) return &Lightning;
    if (actor == RailGatling::CavernWeapon && mesh == "combat_interceptor_hull") return &Gatling;
    if (actor == RailCavernVortexCharge::Actor && mesh == "combat_sniper_hull") return &Vortex;
    return nullptr;
}

inline bool IsActive(float age, float hitPoints) {
    return age >= 0.0f && age < Duration && hitPoints > 0.0f;
}

inline const Profile* ActiveProfile(std::string_view actor, std::string_view mesh, float age, float hitPoints) {
    return IsActive(age, hitPoints) ? FindProfile(actor, mesh) : nullptr;
}
}
