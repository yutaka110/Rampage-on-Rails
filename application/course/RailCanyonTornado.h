#pragma once

#include <cstdint>

#include "utils/math/MathUtils.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string_view>

namespace RailCanyonTornado {
inline constexpr std::string_view kMarker = "canyon-ridge-tornado";
inline constexpr float kLateral = -20.0f;
inline constexpr float kHeight = 34.0f;
inline constexpr float kIntakeRadius = 11.8f;
inline constexpr float kThroatRadius = 1.78f;
inline constexpr float kIntakeSeconds = 1.86f;
inline constexpr float kRiseSpeed = 7.8f;
inline constexpr float kGroundTurnSpeed = 1.15f;
inline constexpr float kThroatTurnSpeed = 2.18f;
inline constexpr float kLiftHeight = 1.35f;
inline constexpr float kLiftEaseSeconds = .24f;
inline constexpr float kDistantLead = 307.0f;
inline constexpr float kDistantLateral = 259.0f;
inline constexpr float kDistantElevation = 121.0f;
inline constexpr float kDistantScale = 2.05f;
inline constexpr float kDistantFadeInStart = 250.0f;
inline constexpr float kDistantFadeInEnd = 205.0f;
inline constexpr float kDistantFadeOutStart = -40.0f;
inline constexpr float kDistantFadeOutEnd = -88.0f;

inline ge3::Vector3 Add(ge3::Vector3 a, ge3::Vector3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline ge3::Vector3 Subtract(ge3::Vector3 a, ge3::Vector3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline ge3::Vector3 Scale(ge3::Vector3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
inline float Dot(ge3::Vector3 a, ge3::Vector3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline ge3::Vector3 Cross(ge3::Vector3 a, ge3::Vector3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline ge3::Vector3 Unit(ge3::Vector3 value, ge3::Vector3 fallback) {
    const float length = std::sqrt(Dot(value, value));
    return length > .00001f ? Scale(value, 1.0f / length) : fallback;
}

inline float Smooth(float low, float high, float value) {
    const float t = std::clamp((value - low) / (high - low), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

struct Frame {
    ge3::Vector3 ground{};
    ge3::Vector3 discharge{};
    float age = 0.0f;
    float visibility = 0.0f;
    float flash = 0.0f;
    float boltAge = 0.0f;
    float approachAngle = 0.0f;
    std::uint32_t cycle = 0;
};

inline Frame Sample(ge3::Vector3 ground, float gap, float age, ge3::Vector3 approach) {
    Frame result{};
    result.ground = ground;
    result.age = age;
    result.approachAngle = std::atan2(approach.z, approach.x);
    result.visibility = Smooth(-23.0f, 4.0f, gap) * (1.0f - Smooth(110.0f, 177.0f, gap));
    constexpr float kPeriod = 2.76f;
    result.cycle = static_cast<std::uint32_t>(age / kPeriod);
    result.boltAge = std::fmod(age, kPeriod);
    const float first = 1.0f - Smooth(.019f, .137f, result.boltAge);
    const float echo = Smooth(.127f, .143f, result.boltAge) * (1.0f - Smooth(.153f, .242f, result.boltAge));
    result.flash = first + .58f * echo;
    const float angle = 2.39996f * float(result.cycle);
    result.discharge = Add(ground, {std::cos(angle) * 2.6f, 3.15f, std::sin(angle) * 2.6f});
    return result;
}

inline ge3::Vector3 Axis(float height, float age) {
    const float h = height / kHeight;
    const float upper = Smooth(.13f, .67f, h);
    const float swing = 2.42f * h * upper;
    const float bend = h * 2.85f - age * .38f;
    return {swing * std::sin(bend) - .85f * h * h * upper, height,
        swing * std::cos(bend) * .64f};
}

inline ge3::Vector3 VortexPoint(const Frame& storm, float height, float angle, float radius) {
    return Add(storm.ground, Add(Axis(height, storm.age), {radius * std::cos(angle), 0.0f, radius * std::sin(angle)}));
}

struct BoltSpan {
    ge3::Vector3 from;
    ge3::Vector3 to;
    std::int32_t steps;
    float spread;
    float seed;
};

struct MainBolt {
    BoltSpan lower;
    BoltSpan upper;
    float angle;
};

inline MainBolt SampleMainBolt(const Frame& storm) {
    const float angle = 2.39996f * float(storm.cycle);
    const auto root = VortexPoint(storm, .72f, angle - .20f, 3.5f);
    const auto elbow = VortexPoint(storm, 10.0f, angle + .28f, 6.6f);
    const auto tip = VortexPoint(storm, 20.0f, angle + .33f, 10.4f);
    const float seed = float(storm.cycle * 79u + std::uint32_t(storm.boltAge > .13f) * 31u);
    return {{root, elbow, 8, 1.15f, seed}, {elbow, tip, 9, 1.30f, seed + 4.2f}, angle};
}

inline ge3::Vector3 BoltPoint(const BoltSpan& span, std::int32_t index) {
    const float u = float(index) / float(span.steps);
    const float envelope = index == span.steps ? 0.0f : std::sin(u * 3.14159265f) * span.spread;
    const auto point = Add(span.from, Scale(Subtract(span.to, span.from), u));
    return Add(point, {std::sin(float(index) * 12.6f + span.seed) * envelope,
        std::cos(float(index) * 8.53f + span.seed) * envelope * .62f,
        std::cos(float(index) * 11.18f - span.seed) * envelope * .77f});
}

inline float FunnelRadius(float height) {
    const float h = std::clamp(height / kHeight, 0.0f, 1.0f);
    return 2.24f + 6.35f * h * h + .94f * std::sin(h * 3.14159265f);
}

inline float RockVisibilityThroughSmoke(const Frame& storm, ge3::Vector3 center, ge3::Vector3 eye) {
    const auto view = Subtract(eye, center);
    const auto horizontal = ge3::Vector3{view.x, 0.0f, view.z};
    const float viewLength = std::sqrt(Dot(horizontal, horizontal));
    const auto direction = Unit(horizontal, {});
    const auto local = Subtract(center, storm.ground);
    const auto axis = Axis(local.y, storm.age);
    const float depth = Dot(Subtract(axis, local), direction);
    const auto closest = Add(local, Scale(view, std::clamp(depth / (std::max)(viewLength, .001f), 0.0f, 1.0f)));
    const auto fromAxis = Subtract(closest, Axis(closest.y, storm.age));
    const float radialDistance = std::sqrt(Dot(fromAxis, fromAxis));
    const float smokeCore = 1.0f - Smooth(.45f, 1.05f, radialDistance / FunnelRadius(closest.y));
    const float smokeInFront = Smooth(.15f, 1.35f, depth) * (1.0f - Smooth(viewLength - 1.0f, viewLength, depth));
    // Approximate the smoke in front of the rock; these facets are composited after the volume.
    return 1.0f - .99f * smokeCore * smokeInFront * Smooth(2.0f, 5.5f, closest.y);
}

inline float TurnAlongFlow(float travel) {
    const float ground = (std::min)(travel, kIntakeSeconds);
    return kGroundTurnSpeed * ground + .5f * (kThroatTurnSpeed - kGroundTurnSpeed) * ground * ground / kIntakeSeconds +
        kThroatTurnSpeed * (travel - ground);
}

inline ge3::Vector3 DustAlongFlow(float travel, float seed, float clock) {
    const float intake = std::clamp(travel / kIntakeSeconds, 0.0f, 1.0f);
    const float rise = (std::max)(0.0f, travel - kIntakeSeconds);
    const float y = std::lerp(.24f, kLiftHeight, Smooth(.52f, 1.0f, intake)) +
        kRiseSpeed * rise * rise / (rise + kLiftEaseSeconds);
    const float outside = 1.0f - intake;
    const float radius = kThroatRadius + (kIntakeRadius - kThroatRadius) * outside * outside +
        (FunnelRadius(y) - FunnelRadius(0.0f)) * (.66f + .28f * std::sin(seed * 3.17f));
    const float theta = seed * 2.39996f + TurnAlongFlow(travel);
    return Add(Axis(y, clock), {radius * std::cos(theta), 0.0f, radius * std::sin(theta)});
}

template<typename Vertex, typename Billboard>
void Draw(const Frame& storm, ge3::Vector3 eye, ge3::Vector3 right, ge3::Vector3 up, Vertex vertex, Billboard billboard) {
    const float age = storm.age;
    const auto local = [&](ge3::Vector3 p) { return Add(storm.ground, p); };
    const auto point = [&](float y, float theta, float radius) {
        return VortexPoint(storm, y, theta, radius);
    };
    const auto ray = [&](ge3::Vector3 a, ge3::Vector3 b, float halfWidth, ge3::Vector4 ink) {
        const auto side = Scale(Unit(Cross(Subtract(b, a), Subtract(eye, a)), right), halfWidth);
        const auto a0 = Subtract(a, side), a1 = Add(a, side);
        const auto b0 = Subtract(b, side), b1 = Add(b, side);
        vertex(a0, {3710.0f, 0.0f}, ink); vertex(a1, {3711.0f, 0.0f}, ink);
        vertex(b0, {3710.0f, 1.0f}, ink); vertex(b0, {3710.0f, 1.0f}, ink);
        vertex(a1, {3711.0f, 0.0f}, ink); vertex(b1, {3711.0f, 1.0f}, ink);
    };
    const auto bolt = [&](const BoltSpan& span, float width, float light) {
        ge3::Vector3 previous = span.from;
        for (std::int32_t i = 1; i <= span.steps; ++i) {
            const float u = float(i) / float(span.steps);
            const auto next = BoltPoint(span, i);
            ray(previous, next, width * std::lerp(1.0f, .63f, u), {7.6f * light, 11.3f * light, 17.2f * light, storm.visibility});
            previous = next;
        }
    };

    // The ground puff continues up the same path through the intake.
    const float groundTick = 2.0f * std::floor(age * 60.0f);
    const float spill = storm.flash;
    billboard(local({0.0f, .17f, 0.0f}), {kIntakeRadius, 0.0f, 0.0f}, {0.0f, 0.0f, kIntakeRadius},
        3714.0f, {.40f + .69f * spill, .63f + 1.04f * spill, .95f + 1.80f * spill,
            (.17f + .34f * spill) * storm.visibility}, groundTick);
    for (std::int32_t i = 0; i < 25; ++i) {
        const float seed = float(i);
        const float duration = kIntakeSeconds + 3.15f + .19f * float(i % 5);
        const float travel = std::fmod(age + seed * .618034f * duration, duration);
        const auto position = DustAlongFlow(travel, seed, age);
        const auto next = DustAlongFlow(travel + .045f, seed, age);
        const auto flow = Subtract(next, position);
        const auto stretch = Unit(Add(Scale(right, Dot(flow, right)), Scale(up, Dot(flow, up))), up);
        const auto across = Unit(Add(Scale(right, Dot(stretch, up)), Scale(up, -Dot(stretch, right))), right);
        const float lift = Smooth(.6f, 6.2f, position.y);
        const float alpha = Smooth(.05f, .35f, travel) * (1.0f - Smooth(duration - 1.2f, duration, travel));
        const float light = .49f + storm.flash * .71f;
        billboard(local(position), Scale(stretch, std::lerp(2.40f, 1.79f, lift)), Scale(across, std::lerp(.58f, .85f, lift)),
            3698.0f, {.43f * light, .69f * light, 1.13f * light, alpha * std::lerp(.42f, .27f, lift) * storm.visibility}, 2.0f * seed);
    }

    // Separate glints and world-space rock facets establish the vortex scale.
    constexpr std::int32_t kRockCount = 16;
    constexpr std::int32_t kLargeRockCount = 3;
    for (std::int32_t i = 0; i < 64; ++i) {
        const float seed = float(i);
        const bool rock = i < kRockCount;
        const bool largeRock = i < kLargeRockCount;
        const float progress = largeRock ? std::fmod(age / 3.45f + seed * .29f, 1.0f) :
            std::fmod(age * (.22f + .035f * float(i % 5)) + seed * .618034f, 1.0f);
        const float y = largeRock ? std::lerp(.60f, 14.9f - 1.1f * seed, Smooth(.09f, .94f, progress)) :
            .46f + std::pow(progress, 1.6f) * (rock ? 20.0f : 25.0f);
        const float theta = largeRock ? storm.approachAngle - .62f + .35f * seed + 5.45f * progress :
            seed * 2.39996f + age * (rock ? 1.88f : 2.94f) + progress * 2.1f;
        const float outerRadius = largeRock ? std::lerp(8.1f, 1.0f, Smooth(.05f, .67f, progress)) :
            std::lerp(6.2f, 1.2f, progress);
        const auto center = point(y, theta, FunnelRadius(y) + outerRadius);
        const float alpha = largeRock ?
            Smooth(.01f, .11f, progress) * (1.0f - Smooth(.88f, 1.0f, progress)) * storm.visibility *
                RockVisibilityThroughSmoke(storm, center, eye) :
            Smooth(.02f, .18f, progress) * (1.0f - Smooth(.75f, 1.0f, progress)) * storm.visibility;
        if (!rock) {
            const float intensity = .60f + .61f * std::sin(3.0f + seed + age * 8.3f) + storm.flash;
            billboard(center, Scale(right, .043f + .014f * float(i % 4)), Scale(up, .071f),
                3694.0f, {.53f + intensity, .85f + intensity, 1.18f + intensity, alpha * .81f}, 0.0f);
            continue;
        }
        const float size = largeRock ? .82f - .11f * seed : .16f + .058f * float(i % 6);
        const float turn = seed * 3.49f + age * (2.7f + .2f * float(i % 4));
        const ge3::Vector3 side{std::cos(turn) * size, .17f * size * std::sin(turn * 1.3f), std::sin(turn) * size};
        const ge3::Vector3 nose{-std::sin(turn) * size * .77f, -.30f * size, std::cos(turn) * size * .77f};
        const std::array<ge3::Vector3, 6> corners{Add(center, {0, size, 0}), Add(center, {0, -.64f * size, 0}),
            Add(center, side), Add(center, nose), Subtract(center, Scale(side, .76f)), Subtract(center, Scale(nose, 1.22f))};
        for (std::int32_t face = 0; face < 8; ++face) {
            const auto a = corners[face / 4];
            const auto b = corners[2 + face % 4];
            const auto c = corners[2 + (face + 1) % 4];
            const auto normal = Unit(Cross(Subtract(b, a), Subtract(c, a)), {0, 1, 0});
            const float light = std::abs(Dot(normal, {.36f, .84f, -.39f}));
            const float shade = largeRock ? .26f + .96f * light : .16f + .48f * light;
            const auto albedo = largeRock ? ge3::Vector3{.55f, .47f, .37f} : ge3::Vector3{.42f, .32f, .25f};
            const ge3::Vector4 tint{albedo.x * shade + storm.flash * .13f, albedo.y * shade + storm.flash * .23f,
                albedo.z * shade + storm.flash * .38f, alpha * .94f};
            vertex(a, {3712.0f, 0.0f}, tint); vertex(b, {3712.0f, 0.0f}, tint); vertex(c, {3712.0f, 0.0f}, tint);
        }
    }

    const float pulse = std::fmod(age + .19f, .47f);
    if (pulse < .125f) {
        const float theta = std::floor((age + .19f) / .47f) * 2.39996f;
        bolt({point(.50f, theta, 2.3f), point(2.15f, theta + 1.0f, 4.5f), 6, .34f, theta},
            .19f, .29f * (1.0f - Smooth(.025f, .125f, pulse)));
    }
    if (storm.flash > .01f) {
        const auto main = SampleMainBolt(storm);
        bolt(main.lower, .32f, storm.flash);
        bolt(main.upper, .26f, storm.flash);
        bolt({main.upper.from, point(15.0f, main.angle - .47f, 9.3f), 6, .94f, main.lower.seed + 9.5f},
            .16f, storm.flash * .66f);
        bolt({main.lower.from, point(2.20f, main.angle + .84f, 8.4f), 7, .31f, main.lower.seed + 1.6f},
            .22f, storm.flash * .81f);
    }
}
}
