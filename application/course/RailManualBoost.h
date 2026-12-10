#pragma once

#include <algorithm>
#include <cmath>

// Copied with the speed director so warnings forecast the same unlimited
// held boost, ramp and release as actual travel. Future input changes are never assumed.
class RailManualBoost final {
public:
    static constexpr float kSpeedGain = 1.0f;
    static constexpr float kMaximumMultiplier = 1.0f + kSpeedGain;
    // The faster ordinary pace has a small assist; the reward remains stronger.
    static constexpr float kHeldMaximumMultiplier = 1.20f;
    static constexpr float kMinimumBoostSpeed = 40.0f;
    static constexpr float kAttackSeconds = 0.17f;
    static constexpr float kAccelerationMultiplier = 1.9f;
    static constexpr float kMaximumJerk = 240.0f;
    static constexpr float kIgnitionSeconds = 0.26f;
    static constexpr float kIgnitionStrength = 0.68f;
    static constexpr float kReleaseSeconds = 0.70f;

    void Reset() { *this = RailManualBoost{}; }
    // Copied with forecasts/checkpoints. Also permits controlled 1.15/1.20
    // comparisons without changing the movement or curve-safety contracts.
    void SetHeldMaximumMultiplier(float value) {
        heldMaximumMultiplier_ = std::isfinite(value)
            ? (std::clamp)(value, 1.0f, kHeldMaximumMultiplier) : kHeldMaximumMultiplier;
    }
    void SetInput(bool held, bool enabled) { held_ = held; enabled_ = enabled; }
    void Update(float deltaTime) {
        if (!std::isfinite(deltaTime) || deltaTime <= 0.0f) return;
        startedThisFrame_ = false;
        const bool active = Held();
        if (!active) {
            ignited_ = false;
            ignitionAge_ = kIgnitionSeconds;
        }
        float remaining = (std::min)(deltaTime, 0.25f);
        while (remaining > 0.000001f) {
            const float dt = (std::min)(remaining, 1.0f / 120.0f);
            blend_ = active ? (std::min)(1.0f, blend_ + dt / kAttackSeconds)
                            : (std::max)(0.0f, blend_ - dt / kReleaseSeconds);
            remaining -= dt;
        }
    }

    // Resolve ignition after movement has applied the curve and impact limits.
    void UpdateFeedback(float deltaTime, bool canIgnite) {
        startedThisFrame_ = false;
        if (!std::isfinite(deltaTime) || deltaTime <= 0.0f || !Held()) return;
        if (!ignited_ && canIgnite) {
            ignited_ = true;
            startedThisFrame_ = true;
            ignitionAge_ = 0.0f;
        } else {
            ignitionAge_ = (std::min)(kIgnitionSeconds, ignitionAge_ + deltaTime);
        }
    }

    float SpeedMultiplier() const { return 1.0f + (heldMaximumMultiplier_-1.0f) * Blend(); }
    float HeldSpeedMultiplier() const { return Held() ? heldMaximumMultiplier_ : 1.0f; }
    static float ClampMultiplier(float value) {
        return std::isfinite(value) ? (std::clamp)(value, 1.0f, kMaximumMultiplier) : 1.0f;
    }
    float Blend() const { return blend_ * blend_ * (3.0f - 2.0f * blend_); }
    static float RequestedSpeed(float normalSpeed, float multiplier) {
        if (!std::isfinite(normalSpeed) || normalSpeed <= 0.0f) return 0.0f;
        const float boost = ClampMultiplier(multiplier);
        const float blend = (boost - 1.0f) / kSpeedGain;
        // Lift low-speed sections progressively; stops and curve limits
        // remain owned by the shared motion envelope and movement.
        return (std::max)(normalSpeed * boost,
            normalSpeed + (kMinimumBoostSpeed - normalSpeed) * blend);
    }
    bool StartedThisFrame() const { return startedThisFrame_; }
    float IgnitionPulse() const {
        if (!Held() || ignitionAge_ >= kIgnitionSeconds) return 0.0f;
        const float t = (std::clamp)(ignitionAge_ / kIgnitionSeconds, 0.0f, 1.0f);
        return (1.0f - t) * (1.0f - t);
    }
    float SurgePulse() const {
        if (!Held() || ignitionAge_ >= kIgnitionSeconds) return 0.0f;
        const float t = ignitionAge_ / kIgnitionSeconds;
        return std::sin(3.141592654f * (std::clamp)(t, 0.0f, 1.0f));
    }
    // Curves, collisions and speed caps must also suppress the sensation of
    // acceleration: effects follow the speed actually achieved, not the key.
    float PresentationStrength(float speed, float normalSpeed) const {
        if (!std::isfinite(speed) || !std::isfinite(normalSpeed) || normalSpeed < 1.0f) return 0.0f;
        const float extraSpeed = RequestedSpeed(normalSpeed, kMaximumMultiplier) - normalSpeed;
        return (std::min)(Blend(), (std::clamp)(
            (speed - normalSpeed) / (std::max)(1.0f, extraSpeed), 0.0f, 1.0f));
    }

    bool Held() const { return held_ && enabled_; }

private:
    float blend_ = 0.0f;
    float heldMaximumMultiplier_ = kHeldMaximumMultiplier;
    float ignitionAge_ = kIgnitionSeconds;
    bool ignited_ = false;
    bool startedThisFrame_ = false;
    bool held_ = false;
    bool enabled_ = false;
};
