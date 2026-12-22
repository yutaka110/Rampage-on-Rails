#pragma once

#include <array>

#include "RailCavernParallelFight.h"
#include "RailCavernWaterWaveRender.h"

namespace RailCavernParallelFightRender {

inline constexpr float kCrimsonSmokeUv = 3670.0f;

inline float CrystalBlastSurfaceHeight(float lane) {
    return std::lerp(.76f, RailCavernWaterWave::kWaterwayHeight + .21f,
        RailCavernWaterWave::Smooth(3.5f, 6.0f, lane));
}

inline ge3::Vector3 CrystalBurstOrigin(const RailRillCrystalTrap& trap) {
    const auto source = trap.Source();
    return {source.x, CrystalBlastSurfaceHeight(source.x), source.z};
}

inline float CrystalBurstAge(const RailRillCrystalTrap& trap) {
    return trap.BlastVisible() ? trap.Age() - RailRillCrystalTrap::kRelease : -1.0f;
}

inline float CrystalActivation(const RailRillCrystalTrap& trap) {
    if (trap.Charging()) {
        return (std::clamp)((trap.Age() - RailRillCrystalTrap::kIgnitionContact) / .32f, 0.0f, 1.0f);
    }
    return 0.0f;
}

inline float CrystalContactLight(const RailRillCrystalTrap& trap) {
    if (!trap.Charging()) return 0.0f;
    using Trap = RailRillCrystalTrap;
    float light = 0.0f;
    for (float delay : Trap::kIgnitionRoundDelay) {
        const float hitAge = trap.Age() - Trap::kIgnitionContact - delay;
        light += RailCavernWaterWave::Smooth(0.0f, .038f, hitAge) *
            (1.0f - RailCavernWaterWave::Smooth(.058f, .22f, hitAge));
    }
    return (std::min)(light, 1.0f);
}

inline bool Visible(float localDistance) {
    return localDistance >= RailCavernParallelFight::kEntry - 92.0f &&
        localDistance < RailCavernParallelFight::kEnd + 45.0f;
}

template<typename WorldPoint, typename Vertex>
void DrawWaterway(float distance, float age, WorldPoint point, Vertex vertex) {
    constexpr float waterStart = RailCavernParallelFight::kEntry - 5.0f;
    constexpr float waterEnd = RailCavernParallelFight::kEnd + 24.0f;
    constexpr float step = 7.0f;
    const float floorStart = (std::max)(waterStart, waterStart + step * std::floor((distance - 43.0f - waterStart) / step));
    const float floorEnd = (std::min)(waterEnd, distance + 245.0f);
    const float clock = 64.0f * std::floor(std::fmod(age, 20.0f) * 30.0f);
    const auto emit = [&](float along, float edge) {
        const float bend = std::sin((along - waterStart) * .022f);
        const float margin = std::lerp(4.3f + 1.1f * bend, 37.0f + 3.5f * bend, edge);
        const float alpha = .82f * (std::clamp)((along - waterStart) / 28.0f, 0.0f, 1.0f) *
            (std::clamp)((waterEnd - along) / 41.0f, 0.0f, 1.0f);
        vertex(point(along, margin, RailCavernWaterWave::kWaterwayHeight), {3730.0f + edge, clock + (along - waterStart) * .10f},
            {.13f, .41f, .52f, alpha});
    };
    for (float a = floorStart; a < floorEnd; a += step) {
        const float b = (std::min)(a + step, waterEnd);
        emit(a, 0.0f); emit(b, 0.0f); emit(a, 1.0f);
        emit(a, 1.0f); emit(b, 0.0f); emit(b, 1.0f);
    }
}

template<typename WorldPoint, typename Vertex>
void DrawGuide(float distance, float riderStation, WorldPoint point, Vertex vertex) {
    using Fight = RailCavernParallelFight;
    constexpr float step = 4.0f;
    const float start = (std::max)(Fight::kGuideStart,
        Fight::kGuideStart + step * std::floor((distance - 37.0f - Fight::kGuideStart) / step));
    const float end = (std::min)(Fight::kGuideEnd, distance + 195.0f);
    const auto surface = [&](float at, float width, float drop) {
        const auto guide = Fight::GuideAt(at);
        return point(at, guide.lane + width, guide.height - drop);
    };
    const auto quad = [&](auto a, auto b, auto c, auto d, ge3::Vector4 color) {
        constexpr ge3::Vector2 solid{3712.0f, 0.0f};
        vertex(a, solid, color); vertex(b, solid, color); vertex(c, solid, color);
        vertex(c, solid, color); vertex(b, solid, color); vertex(d, solid, color);
    };
    for (float a = start; a < end; a += step) {
        const float b = (std::min)(a + step, Fight::kGuideEnd);
        const auto bay = static_cast<int>((a - Fight::kGuideStart) / step);
        if (bay % 5 == 0) {
            const auto guide = Fight::GuideAt(a);
            const float base = -7.55f;
            quad(surface(a, -.35f, .66f), surface(a + .85f, -.35f, .66f),
                point(a, guide.lane - 1.0f, base), point(a + .85f, guide.lane - 1.0f, base),
                {.18f, .24f, .27f, 1.0f});
            quad(surface(a, .35f, .66f), surface(a, -.35f, .66f),
                point(a, guide.lane + .65f, base), point(a, guide.lane - 1.0f, base),
                {.24f, .30f, .33f, 1.0f});
        }
        quad(surface(a, .68f, 0.0f), surface(b, .68f, 0.0f),
            surface(a, .68f, .70f), surface(b, .68f, .70f), {.18f, .24f, .28f, 1.0f});
        quad(surface(a, -.68f, 0.0f), surface(b, -.68f, 0.0f),
            surface(a, .68f, 0.0f), surface(b, .68f, 0.0f), {.32f, .41f, .45f, 1.0f});
        quad(surface(a, -.68f, 0.0f), surface(b, -.68f, 0.0f),
            surface(a, -.68f, .70f), surface(b, -.68f, .70f), {.21f, .26f, .29f, 1.0f});
        quad(surface(a, -.69f, .12f), surface(b, -.69f, .12f),
            surface(a, -.69f, .30f), surface(b, -.69f, .30f), {.73f, .46f, .21f, 1.0f});
        if (bay % 3 == 0) {
            const float marker = (std::min)(a + .60f, b);
            quad(surface(a, -.63f, -.025f), surface(marker, -.63f, -.025f),
                surface(a, .63f, -.025f), surface(marker, .63f, -.025f), {.66f, .75f, .73f, 1.0f});
        }
    }
    if (riderStation >= Fight::kGuideStart && riderStation <= Fight::kGuideExit) {
        const float rear = (std::max)(riderStation - 1.65f, Fight::kGuideStart);
        const float nose = riderStation + 1.45f;
        quad(surface(rear, -.55f, -.76f), surface(nose, -.55f, -.76f),
            surface(rear, .55f, -.76f), surface(nose, .55f, -.76f), {.25f, .32f, .35f, 1.0f});
        quad(surface(rear, -.70f, -.55f), surface(nose, -.70f, -.55f),
            surface(rear, -.70f, .18f), surface(nose, -.70f, .18f), {.33f, .40f, .43f, 1.0f});
        quad(surface(rear, -.70f, -.55f), surface(rear, .70f, -.55f),
            surface(rear, -.70f, .18f), surface(rear, .70f, .18f), {.43f, .50f, .51f, 1.0f});
    }
}

inline ge3::Vector4 ManeuverColor(RailCavernParallelFight::Maneuver maneuver) {
    return maneuver == RailCavernParallelFight::Maneuver::kBrake
        ? ge3::Vector4{1.0f, .29f, .34f, 1.0f}
        : ge3::Vector4{.35f, .78f, 1.0f, 1.0f};
}

template<typename WorldPoint, typename Vertex, typename Billboard>
void DrawCrystalTrap(const RailRillCrystalTrap& trap, ge3::Vector3 right, ge3::Vector3 up,
    WorldPoint point, Vertex vertex, Billboard billboard) {
    using Trap = RailRillCrystalTrap;
    const auto scaled = [](ge3::Vector3 axis, float amount) {
        return ge3::Vector3{axis.x * amount, axis.y * amount, axis.z * amount};
    };
    if (trap.Breaking()) {
        const auto source = trap.Source();
        const float strength = 1.0f - trap.FeedbackAge() / Trap::kFeedback;
        const ge3::Vector4 glow = trap.Overloading() ? ge3::Vector4{1.72f, .62f, .24f, strength} :
            ge3::Vector4{1.53f, .17f, .24f, strength};
        billboard(point(source.z, source.x, source.y), scaled(right, 2.3f), scaled(up, 2.8f),
            RailCavernWaterWave::kSprayUv, glow, 6.0f);
    }
    const bool aftermath = trap.BlastVisible();
    if ((!trap.Charging() && !aftermath) || trap.Age() < Trap::kFieldOnset) return;
    const auto origin = CrystalBurstOrigin(trap);
    const float burstAge = CrystalBurstAge(trap);
    const float warningAge = trap.Age() - Trap::kFieldOnset;
    constexpr float extent = Trap::kBlastRadius * 1.10f;
    const float radius = aftermath ? Trap::BlastRadiusAt(trap.Age()) :
        std::lerp(.07f, 1.0f, RailCavernWaterWave::Smooth(0.0f, .93f, warningAge)) * Trap::kBlastRadius;
    const float strength = aftermath ? 1.0f - RailCavernWaterWave::Smooth(Trap::kBlastTravelSeconds,
        Trap::kBlastTravelSeconds + .08f, burstAge) : trap.Charge();
    const ge3::Vector4 state{warningAge, radius / extent, aftermath ? 1.0f + burstAge : 0.0f, strength};
    const auto fieldVertex = [&](float u, float v) {
        const float lane = origin.x + (u * 2.0f - 1.0f) * extent;
        const float station = origin.z + (v * 2.0f - 1.0f) * extent;
        vertex(point(station, lane, CrystalBlastSurfaceHeight(lane)), {3740.0f + u, v}, state);
    };
    constexpr int columns = 32, rows = 8;
    for (int row = 0; row < rows; ++row) {
        const float v = float(row) / rows, nextV = float(row + 1) / rows;
        for (int column = 0; column < columns; ++column) {
            const float u = float(column) / columns, nextU = float(column + 1) / columns;
            fieldVertex(u, v); fieldVertex(nextU, v); fieldVertex(u, nextV);
            fieldVertex(u, nextV); fieldVertex(nextU, v); fieldVertex(nextU, nextV);
        }
    }
    if (burstAge <= 0.0f) return;
    if (trap.Exploding()) {
        const float rise = RailCavernWaterWave::Smooth(.025f, .17f, burstAge);
        const float opacity = rise * (1.0f - RailCavernWaterWave::Smooth(Trap::kBlastTravelSeconds - .035f,
            Trap::kBlastTravelSeconds, burstAge));
        const auto crestVertex = [&](float u, float height) {
            const float angle = std::lerp(-1.54f, 1.54f, u);
            const float lane = origin.x - std::cos(angle) * radius;
            const float station = origin.z + std::sin(angle) * radius;
            const float crest = std::lerp(1.74f, 4.05f, RailCavernWaterWave::Smooth(2.8f, 8.5f, lane));
            vertex(point(station, lane, CrystalBlastSurfaceHeight(lane) + crest * rise * height),
                {3790.0f + u, height}, {burstAge, 0.0f, 0.0f, opacity});
        };
        constexpr int segments = 52;
        for (int i = 0; i < segments; ++i) {
            const float u = float(i) / segments, nextU = float(i + 1) / segments;
            crestVertex(u, 0.0f); crestVertex(nextU, 0.0f); crestVertex(u, 1.0f);
            crestVertex(u, 1.0f); crestVertex(nextU, 0.0f); crestVertex(nextU, 1.0f);
        }
    }
    struct WakeWisp {
        float lane, station, size, life;
    };
    constexpr std::array wakeWisps{
        WakeWisp{-1.46f, -4.3f, .82f, .48f}, WakeWisp{.81f, 1.2f, 1.07f, .58f},
        WakeWisp{-1.05f, 5.5f, 1.29f, .60f}, WakeWisp{1.42f, 9.7f, .91f, .67f},
        WakeWisp{-.42f, 13.4f, 1.12f, .57f}};
    const float across = std::copysign(1.0f, origin.x);
    for (std::size_t i = 0; i < wakeWisps.size(); ++i) {
        const auto& wisp = wakeWisps[i];
        const float startLane = wisp.lane * across;
        const float distance = std::hypot(startLane - origin.x, wisp.station);
        if (distance > Trap::kBlastRadius) continue;
        // Leave the smoke at the rails after the expanding front has swept past it.
        const float sweptAt = distance / Trap::kBlastRadius * Trap::kBlastTravelSeconds;
        const float age = burstAge - sweptAt - .084f;
        if (age <= 0.0f || age >= wisp.life) continue;
        const float lane = startLane - across * 2.2f * age;
        const float station = origin.z + wisp.station + 2.5f * age;
        const float lift = CrystalBlastSurfaceHeight(lane) + .60f + 2.3f * age;
        const float size = wisp.size * (1.0f + .91f * age / wisp.life);
        const float opacity = .69f * RailCavernWaterWave::Smooth(0.0f, .075f, age) *
            (1.0f - RailCavernWaterWave::Smooth(.09f, wisp.life, age));
        billboard(point(station, lane, lift), scaled(right, size * 1.38f), scaled(up, size * .66f),
            kCrimsonSmokeUv, {0.0f, age, 1.0f, opacity}, 2.0f * float(117u + i * 11u));
    }
    struct SmokeLobe {
        float lane, station, height, birth, size, heat;
    };
    // Keep the hottest pockets at the crystal's base. The upper lobes immediately carry soot.
    constexpr std::array lobes{
        SmokeLobe{-1.70f,  1.75f, 1.95f, .017f,  .94f, .33f}, SmokeLobe{1.83f,  1.75f, 3.8f, .013f, 1.04f, .11f},
        SmokeLobe{ 2.54f,   .17f, 5.55f, .023f, 1.17f, .10f}, SmokeLobe{ .54f, -.60f, 1.2f, .000f,  .99f, .91f},
        SmokeLobe{-2.45f, -1.18f, 1.15f, .013f, 1.02f, .41f}, SmokeLobe{2.37f, -2.50f, .78f, .033f, .92f, .26f},
        SmokeLobe{-1.45f, -2.10f, 4.30f, .012f, 1.23f, .15f}, SmokeLobe{.75f, -1.83f, 6.1f, .028f, 1.01f, .08f}};
    for (std::size_t i = 0; i < lobes.size(); ++i) {
        const auto& lobe = lobes[i];
        const float age = burstAge - lobe.birth;
        constexpr float life = 1.33f;
        if (age <= 0.0f || age >= life) continue;
        const float spread = std::sqrt(age);
        const float along = origin.z + lobe.station * (1.0f + .51f * spread);
        const float lane = origin.x + lobe.lane * (1.0f + 1.05f * spread) - 5.2f * spread;
        const float lift = origin.y + lobe.height * (.72f + .46f * spread) + 7.85f * spread;
        const float size = lobe.size * (2.25f + 8.05f * spread);
        const float heat = lobe.heat * (1.0f - RailCavernWaterWave::Smooth(.010f, .17f, age));
        const float opacity = RailCavernWaterWave::Smooth(0.0f, .040f, age) *
            (1.0f - RailCavernWaterWave::Smooth(.34f, life, age));
        billboard(point(along, lane, lift), scaled(right, size), scaled(up, size * 1.04f),
            kCrimsonSmokeUv, {heat, age, 1.0f, opacity * .99f}, 2.0f * float(43u + i * 7u));
    }
    for (uint32_t i = 0; i < 21; ++i) {
        const float age = burstAge - .006f * float(i % 5u);
        const float life = .36f + .08f * float(i % 5u);
        if (age <= 0.0f || age >= life) continue;
        const float bearing = .61f + float(i) * 2.39996f;
        const float drift = .65f + age * (6.2f + 1.70f * float(i % 7u));
        const float rise = .65f + age * (8.0f + 1.8f * float(i % 6u) - 14.5f * age);
        const float tumble = bearing + age * (5.0f + float(i % 6u));
        const float c = std::cos(tumble), s = std::sin(tumble);
        const ge3::Vector3 x{right.x * c + up.x * s, right.y * c + up.y * s, right.z * c + up.z * s};
        const ge3::Vector3 y{up.x * c - right.x * s, up.y * c - right.y * s, up.z * c - right.z * s};
        const float size = .15f + .074f * float(i % 5u);
        const float heat = 1.0f - RailCavernWaterWave::Smooth(.06f, .49f, age);
        const float opacity = 1.0f - RailCavernWaterWave::Smooth(life * .49f, life, age);
        billboard(point(origin.z + std::cos(bearing) * drift, origin.x + std::sin(bearing) * drift, origin.y + rise),
            scaled(x, size * .80f), scaled(y, size * 1.32f), 3674.0f,
            {3.8f * heat, .25f * heat, .067f * heat, opacity}, 2.0f * float(i + 67u));
    }
}
}
