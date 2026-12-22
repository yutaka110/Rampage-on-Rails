#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include "utils/math/Vector.h"

class RailRillCrystalTrap final {
public:
    static constexpr float kTrigger = 2164.0f;
    static constexpr float kPrepare = kTrigger - 34.0f;
    static constexpr float kBlastRadius = 34.0f;
    static constexpr float kBlastTravelSeconds = .60f;
    static constexpr float kLockConfirmed = .48f;
    static constexpr float kIgnitionLaunch = .62f;
    static constexpr float kIgnitionTravel = .30f;
    static constexpr float kIgnitionContact = kIgnitionLaunch + kIgnitionTravel;
    static constexpr std::array kIgnitionRoundDelay{0.0f, .12f, .24f};
    static constexpr float kFieldOnset = kIgnitionContact + kIgnitionRoundDelay.back() + .11f;
    // At cruise speed the front reaches the rails as the cart draws level with the crystal.
    static constexpr float kRelease = 4.02f;
    static constexpr float kOverload = kRelease - .72f;
    static constexpr float kClear = kRelease + kBlastTravelSeconds;
    static constexpr float kAfterglowEnd = kRelease + 1.65f;
    static constexpr float kFeedback = .38f;
    static constexpr float kDamage = 16.0f;
    static constexpr float kReturnDamage = 32.0f;
    static constexpr char kId[] = "rill_crystal_trap";
    static constexpr char kPlacementId[] = "crystal-ravine-floor-vein";

    struct Events {
        bool charging = false;
        bool locked = false;
        uint8_t ignitionFired = 0;
        uint8_t ignitionHit = 0;
        bool detonated = false;
        bool broken = false;
        bool overload = false;
        std::optional<float> contactFraction;
    };

    uint32_t CrystalId() const { return crystalId_; }
    void Bind(uint32_t id, ge3::Vector3 source) { crystalId_ = id; source_ = source; }
    const ge3::Vector3& Source() const { return source_; } // x is lateral, y is height, z is course distance.
    bool CrystalGone() const { return crystalBroken_ || age_ >= kRelease; }
    bool Charging() const { return !finished_ && age_ >= 0.0f && age_ < kRelease; }
    bool Exploding() const { return age_ >= kRelease && age_ < kClear; }
    bool BlastVisible() const { return age_ >= kRelease && age_ < kAfterglowEnd; }
    static float BlastRadiusAt(float age) {
        return kBlastRadius * (std::clamp)((age - kRelease) / kBlastTravelSeconds, 0.0f, 1.0f);
    }
    bool Overloading() const { return overload_ && feedbackAge_ < kFeedback; }
    bool Breaking() const { return feedbackAge_ >= 0.0f && feedbackAge_ < kFeedback; }
    bool ReadyToOverload() const { return Charging() && age_ >= kOverload; }
    float FeedbackAge() const { return feedbackAge_; }
    float Age() const { return age_; }
    float Charge() const { return (std::clamp)(age_ / kRelease, 0.0f, 1.0f); }

    Events Update(float dt, float previous, float current, bool validMovement, bool sourceAlive,
        bool crystalAlive, bool warningAllowed, float previousLane = 0.0f, float currentLane = 0.0f) {
        Events events;
        if (!crystalId_ || dt <= 0.0f) return events;
        if (feedbackAge_ >= 0.0f) feedbackAge_ += dt;
        if (!crystalAlive && !CrystalGone()) {
            events.overload = overload_ = sourceAlive && ReadyToOverload();
            events.broken = true;
            feedbackAge_ = 0.0f;
            crystalBroken_ = true;
            finished_ = true;
            return events;
        }
        if (finished_) {
            if (BlastVisible()) age_ += dt;
            return events;
        }
        if (!sourceAlive && age_ < kRelease) {
            finished_ = true;
            return events;
        }
        if (age_ < 0.0f) {
            if (current >= kTrigger + 7.0f) finished_ = true;
            else if (current >= kTrigger && warningAllowed) {
                age_ = 0.0f;
                events.charging = true;
            }
            return events;
        }
        const float before = age_;
        age_ += dt;
        events.locked = before < kLockConfirmed && age_ >= kLockConfirmed;
        for (std::size_t i = 0; i < kIgnitionRoundDelay.size(); ++i) {
            const float launch = kIgnitionLaunch + kIgnitionRoundDelay[i];
            const float contact = kIgnitionContact + kIgnitionRoundDelay[i];
            if (before < launch && age_ >= launch) events.ignitionFired |= uint8_t(1u << i);
            if (before < contact && age_ >= contact) events.ignitionHit |= uint8_t(1u << i);
        }
        events.detonated = before < kRelease && age_ >= kRelease;
        if (!contacted_ && validMovement && current >= previous && age_ >= kRelease && before < kClear) {
            const float first = (std::clamp)((kRelease - before) / dt, 0.0f, 1.0f);
            const float last = (std::clamp)((kClear - before) / dt, 0.0f, 1.0f);
            const float x = std::lerp(previous, current, first) - source_.z;
            const float y = std::lerp(previousLane, currentLane, first) - source_.x;
            const float dx = (current - previous) * (last - first);
            const float dy = (currentLane - previousLane) * (last - first);
            const float radius = BlastRadiusAt(std::lerp(before, age_, first));
            const float expansion = BlastRadiusAt(std::lerp(before, age_, last)) - radius;
            // Sweep both the vehicle and the expanding disc within this frame.
            const float a = dx * dx + dy * dy - expansion * expansion;
            const float b = x * dx + y * dy - radius * expansion;
            const float c = x * x + y * y - radius * radius;
            if (c <= 0.0f) {
                events.contactFraction = first;
            } else {
                const auto separation = [a, b, c](float u) { return (a * u + 2.0f * b) * u + c; };
                float contact = a > 0.0f ? (std::clamp)(-b / a, 0.0f, 1.0f) : 1.0f;
                if (separation(contact) <= 0.0f) {
                    float outside = 0.0f;
                    for (int step = 0; step < 18; ++step) {
                        const float middle = (outside + contact) * .5f;
                        if (separation(middle) <= 0.0f) contact = middle;
                        else outside = middle;
                    }
                    events.contactFraction = std::lerp(first, last, contact);
                }
            }
            contacted_ = events.contactFraction.has_value();
        }
        if (age_ >= kClear) finished_ = true;
        return events;
    }

private:
    uint32_t crystalId_ = 0;
    ge3::Vector3 source_{};
    float age_ = -1.0f;
    float feedbackAge_ = -1.0f;
    bool finished_ = false, contacted_ = false, overload_ = false, crystalBroken_ = false;
};
