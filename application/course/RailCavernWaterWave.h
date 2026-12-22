#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string_view>

namespace RailCavernWaterWave {
inline constexpr std::string_view kEncounter = "cavern_water_wave";
inline constexpr const char* kAttackSource = "cavern_water_wave_crest";
inline constexpr float kWarningSeconds = .90f;
inline constexpr float kRiseSeconds = .24f;
inline constexpr float kWakeSeconds = .66f;
inline constexpr float kSpeed = 42.0f;
inline constexpr float kLeft = -3.4f;
inline constexpr float kRight = 14.5f;
inline constexpr float kBase = .09f;
inline constexpr float kWaterwayHeight = -7.2f;
inline constexpr float kCrestSlant = .58f;
inline constexpr float kCruiseCrossingAge = 1.365f;
inline constexpr float kBankHoldEnd = 1.15f;
inline constexpr float kFloodFullAge = 1.385f;
inline constexpr float kCollapseStart = 1.43f;
inline constexpr float kCollapseEnd = 1.55f;

inline float CruiseCrossingDistance(float distance, float cruiseSpeed) {
    return distance + cruiseSpeed * kCruiseCrossingAge + kSpeed * (kCruiseCrossingAge - kWarningSeconds);
}

inline float Smooth(float low, float high, float value) {
    const float t = std::clamp((value - low) / (high - low), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

struct Target {
    float distance;
    float lateral;
    float height;
    float radius;
};

struct Crossing {
    float age;
    float distance;
    float lateral;
    float height;
    float radius;
    bool hit;
};

class Attack {
public:
    bool Started() const { return actorId_ != 0; }
    bool Visible() const {
        return Started() && !cancelled_ && age_ < kWarningSeconds + 3.0f &&
            (passedAge_ < 0.0f || age_ - passedAge_ < kWakeSeconds);
    }
    bool Fired() const { return age_ >= kWarningSeconds; }
    bool Passed() const { return passedAge_ >= 0.0f; }
    float Age() const { return age_; }
    uint32_t ActorId() const { return actorId_; }
    float LaunchLane() const { return launchLane_; }
    float Rise(float age) const { return Smooth(kWarningSeconds - kRiseSeconds, kWarningSeconds, age); }
    float BodyOpacity() const {
        return passedAge_ < 0.0f ? 1.0f : 1.0f - Smooth(.03f, .42f, age_ - passedAge_);
    }

    void Start(uint32_t actorId, float centerDistance, float launchLane) {
        actorId_ = actorId;
        origin_ = centerDistance;
        launchLane_ = launchLane;
    }

    float LaneShift(float age) const {
        return (launchLane_ - 3.4f - kLeft) *
            (1.0f - Smooth(kBankHoldEnd, kFloodFullAge, age));
    }
    float Left(float age) const { return kLeft + LaneShift(age); }
    float Right(float age) const { return kRight + LaneShift(age); }

    static float BaseHeight(float lateral) {
        return std::lerp(kBase, kWaterwayHeight, Smooth(1.9f, 7.4f, lateral));
    }

    float CrestDistance(float age, float lateral) const {
        return origin_ + kCrestSlant * lateral - kSpeed * (std::max)(0.0f, age - kWarningSeconds);
    }

    float ExpectedCrossingAge(float distance, float speed) const {
        const float releaseAge = (std::max)(kWarningSeconds, age_);
        const float gap = CrestDistance(releaseAge, 0.0f) - distance - speed * (releaseAge - age_);
        return releaseAge + gap / (kSpeed + speed);
    }

    float CrestHeight(float age, float lateral) const {
        const float u = std::clamp((lateral - Left(age)) / (kRight - kLeft), 0.0f, 1.0f);
        const float shape = 1.0f + .14f * std::sin(u * 5.3f - age * 5.0f) +
            .08f * std::sin(u * 17.0f + age * 8.0f);
        const float height = std::lerp(5.65f, 9.5f, Smooth(1.9f, 7.4f, lateral));
        const float collapse = 1.0f - Smooth(kCollapseStart, kCollapseEnd, age);
        return BaseHeight(lateral) + height * shape * Rise(age) * collapse;
    }

    std::optional<Crossing> Update(float dt, bool sourceAlive, Target previous, Target current) {
        if (!Visible() || dt <= 0.0f) return {};
        if (!Fired() && !sourceAlive) {
            cancelled_ = true;
            return {};
        }
        const float previousAge = age_;
        age_ += dt;
        if (!Fired() || Passed()) return {};

        // Test just the frame interval during which the crest is live. Its
        // rail distance is affine in time and lateral position on that interval.
        const float first = std::clamp((kWarningSeconds - previousAge) / dt, 0.0f, 1.0f);
        const float firstAge = std::lerp(previousAge, age_, first);
        const float firstLateral = std::lerp(previous.lateral, current.lateral, first);
        const float firstGap = CrestDistance(firstAge, firstLateral) -
            std::lerp(previous.distance, current.distance, first);
        const float lastGap = CrestDistance(age_, current.lateral) - current.distance;
        if (lastGap > 0.0f) return {};
        const float crossing = firstGap > 0.0f
            ? std::lerp(first, 1.0f, firstGap / (firstGap - lastGap)) : first;
        passedAge_ = std::lerp(previousAge, age_, crossing);
        const float lateral = std::lerp(previous.lateral, current.lateral, crossing);
        const float height = std::lerp(previous.height, current.height, crossing);
        const float radius = std::lerp(previous.radius, current.radius, crossing);
        const float distance = CrestDistance(passedAge_, lateral);
        const bool hit = firstGap >= 0.0f && lateral + radius >= Left(passedAge_) &&
            lateral - radius <= Right(passedAge_) && height + radius >= BaseHeight(lateral) &&
            height - radius <= CrestHeight(passedAge_, lateral);
        return Crossing{passedAge_, distance, lateral, height, radius, hit};
    }

private:
    uint32_t actorId_ = 0;
    float origin_ = 0.0f;
    float launchLane_ = 0.0f;
    float age_ = 0.0f;
    float passedAge_ = -1.0f;
    bool cancelled_ = false;
};
}
