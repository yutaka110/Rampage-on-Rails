#pragma once

#include <cstdint>

#include "RailCavernWaterWave.h"
#include "utils/math/Vector.h"

#include <array>

namespace RailCavernWaterWave {
// The world overlay pass alpha-blends these surfaces against terrain depth.
inline constexpr float kBodyUv = 3690.0f;
inline constexpr float kWakeUv = 3692.0f;
inline constexpr float kSprayUv = 3694.0f;
inline constexpr float kWarningUv = 3696.0f;
inline constexpr float kMistUv = 3698.0f;
inline constexpr float kCurlUv = 3700.0f;
inline constexpr std::int32_t kCrestSegments = 56;
inline constexpr std::int32_t kWarningSegments = 14;
inline constexpr std::int32_t kWakeSegments = 10;
inline constexpr std::int32_t kBreakerCount = 19;
inline constexpr std::int32_t kJetsPerBreaker = 2;
inline constexpr std::int32_t kDropsPerJet = 27;
inline constexpr std::int32_t kJetSegments = 8;
inline constexpr std::int32_t kJetSides = 7;
inline constexpr std::array kBodyDepth{9.0f, 7.1f, 5.2f, 3.4f, 1.55f, 0.0f, .18f, .97f};
inline constexpr std::array kBodyHeight{0.0f, .10f, .28f, .50f, .77f, 1.0f, .94f, .74f};
inline constexpr size_t kCrestRow = 5;
inline constexpr uint32_t kSurfaceVertices = 6 * (kCrestSegments * (uint32_t(kBodyDepth.size()) - 1) + 5 * kWarningSegments + kWakeSegments);

inline float SprayRandom(uint32_t value) {
    value = (value ^ (value >> 16)) * 0x21f0aaadu;
    value = (value ^ (value >> 15)) * 0x735a2d97u;
    return float((value ^ (value >> 15)) >> 8) / 16777216.0f;
}

struct RefractionSpan {
    uint32_t first = 0;
    uint32_t count = 0;
};

struct Breaker {
    float lateral;
    float birth;
    float halfWidth;
    uint32_t seed;
};

inline auto BuildBreakers() {
    std::array<Breaker, kBreakerCount> breakers{};
    for (uint32_t i = 0; i < breakers.size(); ++i) {
        const uint32_t seed = 397u + i * 17u;
        const float band = (float(i % 7u) + .24f + .53f * SprayRandom(seed)) / 7.0f;
        breakers[i] = {std::lerp(kLeft + .70f, kRight - .73f, band),
            kWarningSeconds + .055f + .20f * float(i / 7u) + .17f * SprayRandom(seed + 1u),
            std::lerp(.60f, 1.18f, SprayRandom(seed + 2u)), seed};
    }
    return breakers;
}

struct CurlJet {
    ge3::Vector3 origin; // lateral, height, rail distance
    float birth;
    float radius;
    float thickness;
    float forwardSpeed;
    float spread;
};

inline CurlJet MakeCurlJet(const Attack& wave, const Breaker& breaker, std::int32_t index) {
    const uint32_t seed = breaker.seed + uint32_t(index) * 211u;
    const float side = index == 0 ? -1.0f : 1.0f;
    const float birth = breaker.birth + .027f * SprayRandom(seed + 11u);
    const float x = std::clamp(breaker.lateral + side * breaker.halfWidth * .38f, kLeft, kRight) + wave.LaneShift(birth);
    const float size = SprayRandom(seed + 8u);
    return {{x, wave.CrestHeight(birth, x) - .24f, wave.CrestDistance(birth, x) + .39f},
        birth, std::lerp(.59f, 1.34f, size), std::lerp(.12f, .28f, size),
        std::lerp(29.0f, 38.0f, SprayRandom(seed + 9u)), side * std::lerp(.80f, 2.60f, SprayRandom(seed + 10u))};
}

inline float JetExtent(float t) {
    return 1.0f - .57f * Smooth(.082f, .244f, t);
}

inline ge3::Vector3 SampleCurlJet(const CurlJet& jet, float t, float along) {
    constexpr float kRootAngle = -.69f;
    const float growth = Smooth(.0f, .109f, t);
    const float angle = kRootAngle + along * (.45f + 2.28f * growth);
    const float arc = jet.radius * (.68f + .42f * growth);
    const float lateral = jet.origin.x + jet.spread * (t + .20f * along * growth);
    const float height = jet.origin.y + arc * (std::cos(angle) - std::cos(kRootAngle)) +
        .25f * std::sin(along * 2.4f) * growth + 1.5f * t - 12.6f * t * t;
    const float distance = jet.origin.z - jet.forwardSpeed * t - arc * (std::sin(angle) - std::sin(kRootAngle));
    return {lateral, height, distance};
}

template<typename WorldPoint, typename Vertex, typename Billboard>
RefractionSpan Draw(const Attack& wave, float playerDistance, ge3::Vector3 cameraRight, ge3::Vector3 cameraUp, uint32_t vertexBudget,
          WorldPoint worldPoint, Vertex vertex, Billboard billboard) {
    static const auto sBreakers = BuildBreakers();
    const float age = wave.Age();
    const float laneShift = wave.LaneShift(age);
    const float tick = 2.0f * std::floor(age * 60.0f);
    RefractionSpan refraction{};
    uint32_t surfaceVertices = 0;
    const auto quad = [&](ge3::Vector3 a, ge3::Vector3 b, ge3::Vector3 c, ge3::Vector3 d,
                          ge3::Vector2 uv0, ge3::Vector2 uv1, ge3::Vector4 leftColor, ge3::Vector4 rightColor) {
        vertex(a, uv0, leftColor);
        vertex(b, {uv1.x, uv0.y}, rightColor);
        vertex(c, {uv0.x, uv1.y}, leftColor);
        vertex(c, {uv0.x, uv1.y}, leftColor);
        vertex(b, {uv1.x, uv0.y}, rightColor);
        vertex(d, uv1, rightColor);
        surfaceVertices += 6;
    };
    const auto surface = [&](ge3::Vector3 a, ge3::Vector3 b, ge3::Vector3 c, ge3::Vector3 d,
                             ge3::Vector2 uv0, ge3::Vector2 uv1, ge3::Vector4 color) {
        quad(a, b, c, d, uv0, uv1, color, color);
    };

    if (!wave.Fired()) {
        const float strength = Smooth(.0f, .20f, age);
        for (std::int32_t segment = 0; segment < kWarningSegments; ++segment) {
            const float start = std::lerp(playerDistance + 1.0f, wave.CrestDistance(age, kLeft),
                float(segment) / kWarningSegments);
            const float end = std::lerp(playerDistance + 1.0f, wave.CrestDistance(age, kLeft),
                float(segment + 1) / kWarningSegments);
            const auto strip = [&](float left, float right, ge3::Vector4 color) {
                const float leftHeight = Attack::BaseHeight(left) + .15f;
                const float rightHeight = Attack::BaseHeight(right) + .15f;
                surface(worldPoint(start, left, leftHeight), worldPoint(start, right, rightHeight),
                    worldPoint(end, left, leftHeight), worldPoint(end, right, rightHeight),
                    {kWarningUv, tick}, {kWarningUv + 1.0f, tick + 1.0f}, color);
            };
            const ge3::Vector4 wash{.12f, .40f, .86f, .10f * strength};
            strip(kLeft, 1.9f, wash);
            strip(1.9f, 7.4f, wash);
            strip(7.4f, kRight, wash);
            strip(kLeft, kLeft + .24f, {.40f, .76f, 1.16f, .78f * strength});
            strip(kRight - .22f, kRight, {.28f, .62f, 1.0f, .38f * strength});
        }
        const float lane = wave.LaunchLane();
        const float origin = wave.CrestDistance(kWarningSeconds, lane);
        const float boil = Smooth(.22f, .79f, age);
        const float width = .9f + 3.6f * boil;
        const auto source = worldPoint(origin, lane, Attack::BaseHeight(lane) + .52f + 1.4f * boil);
        billboard(source, {cameraRight.x * width, cameraRight.y * width, cameraRight.z * width},
            {cameraUp.x * width * .56f, cameraUp.y * width * .56f, cameraUp.z * width * .56f},
            kMistUv, {.60f, 1.48f, 1.56f, boil * .82f}, tick);
    }

    if (wave.Fired()) {
        for (std::int32_t i = kWakeSegments - 1; i >= 0; --i) {
            const float nearFraction = float(i) / kWakeSegments;
            const float farFraction = float(i + 1) / kWakeSegments;
            const float latest = age - .08f - nearFraction * .82f;
            const float earliest = age - .08f - farFraction * .82f;
            if (latest <= kWarningSeconds) continue;
            const float old = (std::max)(kWarningSeconds, earliest);
            const float endFraction = farFraction - (old - earliest) / .82f;
            const float fade = (1.0f - nearFraction) * Smooth(kWarningSeconds, kWarningSeconds + .10f, latest);
            const auto wakePoint = [&](float sampleAge, float lane) {
                const float x = lane + wave.LaneShift(sampleAge);
                return worldPoint(wave.CrestDistance(sampleAge, x), x, Attack::BaseHeight(x) + .13f);
            };
            surface(wakePoint(latest, kLeft), wakePoint(latest, kRight),
                wakePoint(old, kLeft), wakePoint(old, kRight),
                {kWakeUv, tick + nearFraction}, {kWakeUv + 1.0f, tick + endFraction}, {.30f, .58f, 1.0f, .33f * fade});
        }
    }

    const float rise = wave.Rise(age);
    const float opacity = wave.BodyOpacity();
    if (rise > 0.0f && opacity > 0.0f) {
        // The curl moves down and breaks apart around each emitter. Its
        // leading rail distance stays tied to the swept collision plane.
        std::array<std::array<ge3::Vector3, kCrestSegments + 1>, kBodyDepth.size()> points{};
        std::array<ge3::Vector4, kCrestSegments + 1> colors{};
        const float lip = wave.Fired() ? 1.0f : .34f + .40f * rise;
        for (std::int32_t i = 0; i <= kCrestSegments; ++i) {
            const float u = float(i) / kCrestSegments;
            const float lane = std::lerp(kLeft, kRight, u);
            const float lateral = lane + laneShift;
            const float base = Attack::BaseHeight(lateral);
            const float crest = wave.CrestHeight(age, lateral);
            const float front = wave.CrestDistance(age, lateral);
            float collapse = 0.0f;
            for (const auto& breaker : sBreakers) {
                const float t = age - breaker.birth;
                if (t < -.055f || t > .31f) continue;
                const float width = breaker.halfWidth * (1.0f + Smooth(.00f, .20f, t) * .42f);
                const float across = 1.0f - Smooth(0.0f, width, std::abs(lane - breaker.lateral));
                const float strength = Smooth(-.055f, .061f, t) * (1.0f - Smooth(.125f, .31f, t));
                collapse = (std::max)(collapse, across * strength);
            }
            colors[i] = {lip, collapse, 0.0f, opacity * Smooth(0.0f, .36f, rise)};
            for (size_t row = 0; row < kBodyDepth.size(); ++row) {
                const float phase = u * 47.0f + float(row) * .57f - age * 9.0f;
                const float shape = 1.0f + .20f * std::sin(u * 13.0f + age * 6.0f) + .12f * std::sin(phase);
                const float ripple = .12f * rise * (kBodyDepth[row] / kBodyDepth.front()) * std::sin(phase + .9f);
                const float drop = collapse * Smooth(.43f, .95f, kBodyHeight[row]);
                const float curlBack = row > kCrestRow ? drop * float(row - kCrestRow) * .38f : 0.0f;
                points[row][i] = worldPoint(front + kBodyDepth[row] * shape + curlBack, lateral,
                    std::lerp(base, crest, kBodyHeight[row]) + ripple * kBodyHeight[row] - drop * (.96f + .21f * std::sin(phase)));
            }
        }
        refraction.first = surfaceVertices;
        for (size_t row = 0; row + 1 < kBodyDepth.size(); ++row) {
            const float v0 = float(row) / float(kBodyDepth.size() - 1);
            const float v1 = float(row + 1) / float(kBodyDepth.size() - 1);
            for (std::int32_t i = 0; i < kCrestSegments; ++i) {
                const float u0 = float(i) / kCrestSegments;
                const float u1 = float(i + 1) / kCrestSegments;
                quad(points[row][i], points[row][i + 1], points[row + 1][i], points[row + 1][i + 1], {kBodyUv + u0, tick + v0}, {kBodyUv + u1, tick + v1}, colors[i], colors[i + 1]);
            }
            if (row + 1 == kCrestRow) refraction.count = surfaceVertices - refraction.first;
        }
    }

    if (!wave.Fired()) return refraction;
    uint32_t sprites = (vertexBudget - surfaceVertices) / 6;
    const auto stretch = [](ge3::Vector3 axis, float size) {
        return ge3::Vector3{axis.x * size, axis.y * size, axis.z * size};
    };

    std::array<CurlJet, kBreakerCount * kJetsPerBreaker> jets{};
    for (std::int32_t i = 0; i < kBreakerCount; ++i) {
        for (std::int32_t j = 0; j < kJetsPerBreaker; ++j)
            jets[i * kJetsPerBreaker + j] = MakeCurlJet(wave, sBreakers[i], j);
    }

    // Sweep a tapered round section along each curling water jet. The rounded
    // sections carry the highlights around the turn as the jet pinches off.
    constexpr uint32_t kJetQuads = kJetSegments * kJetSides;
    uint32_t jetBudget = sprites * 2 / 3;
    for (const auto& jet : jets) {
        if (jetBudget < kJetQuads) break;
        const float t = age - jet.birth;
        const float amount = Smooth(0.0f, .039f, t) * (1.0f - Smooth(.112f, .265f, t));
        if (amount <= 0.0f) continue;
        const float extent = JetExtent(t);
        std::array<std::array<ge3::Vector3, kJetSides>, kJetSegments + 1> rings{};
        for (std::int32_t ring = 0; ring <= kJetSegments; ++ring) {
            const float u = float(ring) / kJetSegments;
            const float along = u * extent;
            const auto point = SampleCurlJet(jet, t, along);
            const auto ahead = SampleCurlJet(jet, t, along + .015f);
            const ge3::Vector3 tangent{ahead.x - point.x, ahead.y - point.y, ahead.z - point.z};
            const float directionLength = std::hypot(tangent.x, tangent.y, tangent.z);
            const float crossLength = std::hypot(tangent.y, tangent.z);
            const ge3::Vector3 radialUp{0.0f, -tangent.z / crossLength, tangent.y / crossLength};
            const ge3::Vector3 radialRight{crossLength / directionLength,
                -tangent.x * tangent.y / (crossLength * directionLength),
                -tangent.x * tangent.z / (crossLength * directionLength)};
            const float taper = std::pow((std::max)(.001f, 1.0f - u * u), .62f);
            const float radius = jet.thickness * amount * taper * (.83f + .27f * std::sin(5.8f * u + 16.0f * t));
            for (std::int32_t side = 0; side < kJetSides; ++side) {
                const float angle = 6.2831853f * float(side) / kJetSides + .18f * u;
                const float across = radius * std::cos(angle);
                const float up = radius * .83f * std::sin(angle);
                rings[ring][side] = worldPoint(point.z + radialRight.z * across + radialUp.z * up,
                    point.x + radialRight.x * across, point.y + radialRight.y * across + radialUp.y * up);
            }
        }
        const ge3::Vector4 waterColor{1.0f, .88f, .79f, amount * .88f};
        for (std::int32_t ring = 0; ring < kJetSegments; ++ring) {
            const float u0 = float(ring) / kJetSegments;
            const float u1 = float(ring + 1) / kJetSegments;
            for (std::int32_t side = 0; side < kJetSides; ++side) {
                const std::int32_t next = (side + 1) % kJetSides;
                const float v0 = float(side) / kJetSides;
                const float v1 = float(side + 1) / kJetSides;
                surface(rings[ring][side], rings[ring + 1][side], rings[ring][next], rings[ring + 1][next], {kCurlUv + u0, tick + v0}, {kCurlUv + u1, tick + v1}, waterColor);
            }
        }
        jetBudget -= kJetQuads;
        sprites -= kJetQuads;
    }

    for (const auto& breaker : sBreakers) {
        if (sprites == 0) break;
        const float seed = SprayRandom(breaker.seed + 5u);
        const float t = age - breaker.birth - .03f;
        if (t <= 0.0f || t >= .46f) continue;
        const float x = breaker.lateral + wave.LaneShift(breaker.birth);
        const float crown = wave.CrestHeight(breaker.birth, x);
        const float distance = wave.CrestDistance(breaker.birth, x) - t * (20.0f + seed * 11.0f);
        const auto center = worldPoint(distance, x, crown + .46f * seed + t * 3.2f);
        const float envelope = Smooth(0.0f, .065f, t) * (1.0f - Smooth(.18f, .46f, t));
        billboard(center, stretch(cameraRight, 1.04f + t * 2.7f), stretch(cameraUp, .57f + t * 1.9f),
            kMistUv, {.48f, .83f, 1.45f, envelope * (.16f + .14f * seed)}, 2.0f * float(breaker.seed % 23u));
        --sprites;
    }

    for (std::int32_t i = 0; i < std::int32_t(jets.size()) * kDropsPerJet && sprites > 0; ++i) {
        const auto& jet = jets[i % jets.size()];
        const auto seed = uint32_t(i) * 7u + 1u;
        const float sizeClass = SprayRandom(seed + 6u);
        const bool big = sizeClass > .93f;
        const float release = .048f + .143f * SprayRandom(seed);
        const float t = age - jet.birth - release;
        const float lifetime = big ? .52f : std::lerp(.22f, .45f, SprayRandom(seed + 1u));
        if (t <= 0.0f || t >= lifetime) continue;
        const float energy = SprayRandom(seed + 2u);
        const float along = JetExtent(release) * std::lerp(.62f, 1.0f, SprayRandom(seed + 3u));
        const auto start = SampleCurlJet(jet, release, along);
        const auto previous = SampleCurlJet(jet, release - .0125f, along);
        const float scatter = big ? .49f : 1.0f;
        const float drift = (start.x - previous.x) * 80.0f + (SprayRandom(seed + 5u) - .5f) * 10.0f * scatter;
        const float riseSpeed = (start.y - previous.y) * 59.0f + std::lerp(-2.6f, 9.0f, energy) * scatter;
        const float forward = (start.z - previous.z) * 65.0f - std::lerp(0.0f, 8.0f, energy);
        const auto center = worldPoint(start.z + forward * t, (std::max)(kLeft - .18f, start.x + drift * t),
            start.y + riseSpeed * t - 15.0f * t * t);
        const float alpha = (.53f + .41f * energy) * Smooth(0.0f, .026f, t) *
            (1.0f - Smooth(lifetime * .22f, lifetime, t));
        const float size = big ? std::lerp(.077f, .154f, energy) : std::lerp(.017f, .069f, sizeClass * sizeClass);
        const float glint = .72f + 1.94f * energy * energy;
        const float aspect = big ? std::lerp(.99f, 1.30f, energy) : std::lerp(.91f, 1.86f, energy);
        const std::uint32_t variant = seed % 11u + (big ? 11u : 0u);
        billboard(center, stretch(cameraRight, size), stretch(cameraUp, size * aspect),
            kSprayUv, {glint * .77f, glint * .91f, glint * 1.1f, alpha}, 2.0f * float(variant));
        --sprites;
    }
    return refraction;
}
}
