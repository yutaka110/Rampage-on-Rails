#pragma once

#include <cstdint>

namespace RailRearPanelMaterial {
inline constexpr std::int32_t kMode = 19;
// Material::padding2 maps to pad_, three float4s, then railLightingAxis in HLSL.
inline constexpr std::int32_t kPanelIndex = 0;
inline constexpr std::int32_t kWorldToPanel = 1;
inline constexpr std::int32_t kTime = 13;
inline constexpr std::int32_t kLockFlash = 14;
inline constexpr std::int32_t kVeilShape = 15;

inline constexpr std::int32_t EncodeIndex(std::int32_t index, bool broken) { return broken ? -1 - index : index; }
}
