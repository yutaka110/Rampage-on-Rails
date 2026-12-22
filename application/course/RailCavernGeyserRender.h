#pragma once

#include "CourseRailTrackMeshBakePipeline.h"
#include "RailCavernGeyser.h"
#include "RailCavernWaterWaveRender.h"

#include <cmath>

namespace RailCavernGeyser {

template<class Vertex>
void DrawTrackWarning(const CourseRailTrackMeshBakeResult& track, float distance, float age, Vertex vertex) {
    if (!track.valid || age <= .16f || age >= kEruptAt) return;

    // The wave of reflected light travels outward from the vent, farther toward the cart.
    const float spread = Smooth(.16f, 1.22f, age);
    const float approachReach = std::lerp(2.8f, 14.4f, spread);
    const float exitReach = std::lerp(1.6f, 5.8f, spread);
    const float begin = distance - approachReach;
    const float end = distance + exitReach;
    const float brightness = Smooth(.16f, .41f, age) *
        (.22f + .42f * RootLight(age) + .34f * spread);
    const float clock = 2.0f * std::floor(age * 60.0f);
    const auto longitudinalUv = [&](float partDistance) {
        const float relative = partDistance - distance;
        const float reach = relative < 0.0f ? approachReach : exitReach;
        return clock + (std::clamp)(.5f + .5f * relative / reach, 0.0f, 1.0f);
    };

    // Reuse the track's baked top faces so the glow follows each tie and rail, including bank and slope.
    const auto first = std::lower_bound(track.instances.begin(), track.instances.end(),
        begin - track.definition.bakeSegmentLength - track.definition.sleeperWidth,
        [](const auto& part, float limit) { return part.startDistance < limit; });
    for (auto it = first; it != track.instances.end() && it->startDistance <= end + track.definition.sleeperWidth; ++it) {
        using Part = CourseRailTrackMeshPart;
        const bool sleeper = it->part == Part::kSleeper;
        if (!sleeper && it->part != Part::kLeftRail && it->part != Part::kRightRail) continue;
        const float halfTie = sleeper ? .5f * track.definition.sleeperWidth : 0.0f;
        const float partStart = it->startDistance - halfTie;
        const float partEnd = it->endDistance + halfTie;
        const float litStart = (std::max)(begin, partStart);
        const float litEnd = (std::min)(end, partEnd);
        if (litStart >= litEnd) continue;

        const float height = sleeper ? track.definition.sleeperHeight : track.definition.railHeadHeight;
        const float y = .5f + .018f / height;
        const float span = partEnd - partStart;
        const float frontZ = (litStart - partStart) / span - .5f;
        const float backZ = (litEnd - partStart) / span - .5f;
        const auto& m = it->worldMatrix.m;
        const auto point = [&](float x, float z) -> ge3::Vector3 {
            return {m[3][0] + x * m[0][0] + y * m[1][0] + z * m[2][0],
                m[3][1] + x * m[0][1] + y * m[1][1] + z * m[2][1],
                m[3][2] + x * m[0][2] + y * m[1][2] + z * m[2][2]};
        };
        const ge3::Vector4 color = sleeper ? ge3::Vector4{.33f, .94f, 1.14f, .86f * brightness} :
            ge3::Vector4{.59f, 1.03f, 1.28f, brightness};
        const auto emit = [&](float x, float z, float along) {
            vertex(point(x, z), {3722.5f + x, longitudinalUv(along)}, color);
        };
        emit(-.5f, frontZ, litStart);
        emit(-.5f, backZ, litEnd);
        emit(.5f, frontZ, litStart);
        emit(.5f, frontZ, litStart);
        emit(-.5f, backZ, litEnd);
        emit(.5f, backZ, litEnd);
    }
}

template<class Vertex, class Billboard>
void Draw(const Vent& vent, float age, ge3::Vector3 lip, ge3::Vector3 foot,
    ge3::Vector3 lateral, ge3::Vector3 forward, ge3::Vector3 viewRight, ge3::Vector3 viewUp,
    Vertex vertex, Billboard billboard) {
    using ge3::Vector3;
    using ge3::Vector4;
    constexpr float twoPi = 6.2831853f;
    constexpr ge3::Vector2 solid{3712.0f, .5f};
    constexpr Vector3 up{0.0f, 1.0f, 0.0f};
    const auto scale = [](Vector3 v, float k) -> Vector3 { return {v.x * k, v.y * k, v.z * k}; };
    const auto point = [&](Vector3 origin, float x, float y, float z) {
        return Vector3{origin.x + lateral.x * x + forward.x * z,
            origin.y + lateral.y * x + y + forward.y * z,
            origin.z + lateral.z * x + forward.z * z};
    };
    const auto triangle = [&](Vector3 a, Vector3 b, Vector3 c, Vector4 color) {
        vertex(a, solid, color); vertex(b, solid, color); vertex(c, solid, color);
    };
    const float radius = vent.radius;
    const float light = RootLight(age);
    const float water = Smooth(kEruptAt, kEruptAt + .12f, age) *
        (1.0f - Smooth(kClearAt - .16f, kClearAt, age));

    // A dark mineral chimney, with a broken rim and irregular translucent crystal faces.
    constexpr int corners = 9;
    const auto rim = [&](int i) {
        const float a = twoPi * float(i % corners) / corners;
        const float irregular = .87f + .20f * std::sin(float(i % corners) * 2.84f + .6f);
        return point(lip, std::cos(a) * radius * irregular, .12f * std::sin(a * 3.0f),
            std::sin(a) * radius * irregular * .76f);
    };
    for (int i = 0; i < corners; ++i) {
        const float a = twoPi * float(i) / corners;
        const float b = twoPi * float(i + 1) / corners;
        const auto low = point(foot, std::cos(a) * radius * 1.32f, -.24f, std::sin(a) * radius);
        const auto next = point(foot, std::cos(b) * radius * 1.32f, -.24f, std::sin(b) * radius);
        const float shade = .68f + .32f * std::sin(a + 1.2f);
        const Vector4 stone{.10f * shade, .15f * shade, .24f * shade, 1.0f};
        triangle(low, rim(i), rim(i + 1), stone);
        triangle(low, rim(i + 1), next, stone);
        triangle(rim(i + 1), rim(i), point(lip, 0.0f, -.32f, 0.0f), {.035f, .11f, .14f, 1.0f});
        if (i % 2 != 0) continue;
        const auto crystal = rim(i);
        const float size = radius * (.29f + .12f * std::sin(float(i) * 1.34f + .8f));
        const auto tip = point(crystal, std::cos(a) * size * .40f, size * 1.22f, std::sin(a) * size * .40f);
        const auto left = point(crystal, -.32f * size, 0.0f, 0.0f);
        const auto right = point(crystal, .35f * size, 0.0f, 0.0f);
        const auto ridge = point(crystal, 0.0f, .34f * size, -.31f * size);
        triangle(left, tip, ridge, {.17f + .14f * light, .46f + .48f * light, .62f + .42f * light, .98f});
        triangle(ridge, tip, right, {.11f, .29f + .33f * light, .43f + .42f * light, .94f});
    }
    const float glow = (std::min)(1.0f, .18f + light * .95f);
    billboard(point(lip, 0.0f, .13f, 0.0f), scale(lateral, radius * 1.27f), scale(forward, radius * 1.08f),
        RailCavernWaterWave::kMistUv, {.21f, .97f, 1.19f, glow}, 4.0f);
    if (age >= 0.0f && age < kEruptAt) {
        if (vent.lateral == 0.0f) {
            billboard(point(lip, 0.0f, radius * .29f, -.21f), scale(lateral, radius * 1.10f),
                scale(forward, radius * .75f), RailCavernWaterWave::kMistUv,
                {.28f, .91f, 1.15f, light * .85f}, 8.0f);
        }
        for (float side : {-1.0f, 1.0f}) {
            const auto edge = point(lip, side * radius * .72f, radius * .25f, -.13f);
            billboard(edge, scale(viewRight, radius * .53f), scale(viewUp, radius * .40f),
                RailCavernWaterWave::kSprayUv, {.34f, 1.0f, 1.22f, light * .91f}, 4.0f);
        }
    }

    if (age < kEruptAt || age >= kSprayEnd) return;
    const float t = age - kEruptAt;
    if (water > .001f) {
        const float rise = Smooth(0.0f, .23f, t);
        const float height = vent.plumeHeight * (.18f + .82f * rise);
        const float clock = 2.0f * std::floor(t * 60.0f);
        billboard(point(lip, 0.0f, height * .49f, 0.0f), scale(viewRight, radius * .63f), scale(up, height * .51f),
            3720.0f, {.47f, .88f, 1.10f, .94f * water}, clock);
        billboard(point(lip, radius * .38f, height * .40f, 0.0f), scale(viewRight, radius * .38f),
            scale(up, height * .43f), 3720.0f, {.31f, .70f, .91f, .56f * water}, clock + 28.0f);
    }
    // Emit independent ballistic droplets so the crest breaks apart after the jet falls.
    for (std::uint32_t i = 0; i < (vent.lateral == 0.0f ? 42u : 19u); ++i) {
        const auto noise = [&](unsigned offset) { return RailCavernWaterWave::SprayRandom(i * 17u + offset); };
        const float flight = t - .59f * noise(1);
        const float life = .56f + .35f * noise(3);
        if (flight < 0.0f || flight >= life) continue;
        const float u = flight / life;
        const float a = twoPi * noise(4);
        const float spread = radius * (.12f + u * (1.15f + noise(7)));
        const auto center = point(lip, std::cos(a) * spread,
            vent.plumeHeight * (u * (2.55f + .55f * noise(2)) - 2.47f * u * u),
            std::sin(a) * spread);
        const float size = radius * (.026f + .079f * noise(10));
        billboard(center, scale(viewRight, size), scale(viewUp, size * (1.32f + .75f * (1.0f - u))),
            RailCavernWaterWave::kSprayUv, {.51f, .89f, 1.10f, .80f * (1.0f - Smooth(.62f, 1.0f, u))},
            float((i % 9) * 2));
    }
    const float fog = Smooth(.01f, .19f, t) * (1.0f - Smooth(.71f, 1.44f, t));
    for (float side : {-1.0f, 1.0f}) {
        const auto spray = point(lip, side * radius * (.22f + t * 1.67f), radius * (.27f + t * .43f), 0.0f);
        billboard(spray, scale(viewRight, radius * (.80f + t * .97f)), scale(viewUp, radius * (.52f + t * .46f)),
            RailCavernWaterWave::kMistUv, {.44f, .77f, .97f, .54f * fog}, 6.0f + side * 2.0f);
    }
}
}
