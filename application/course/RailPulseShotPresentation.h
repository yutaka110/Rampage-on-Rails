#pragma once

#include "utils/math/Vector.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <span>
#include <vector>

// Each hitscan shot has two visual bolts. Both paths end at the resolved
// contact (or range limit), regardless of subsequent vehicle or target motion.
struct RailPulseShot final {
    static constexpr float kContactRadius = .35f;
    static constexpr float kBoltLength = 9.0f;
    static constexpr float kBoltSpeed = 1500.0f;
    static constexpr float kTrailSeconds = 0.050f;
    static constexpr float kMuzzleSeconds = 0.030f;
    uint64_t shotId = 0;
    ge3::Vector3 start{}, end{}, muzzleOffset{};
    float length = 0.0f, age = 0.0f;
    float radius = kContactRadius;
    static float InitialDistance(float length) { return (std::min)(length * .25f, 2.1f); }
    static float TravelDuration(float length) {
        return (std::max)(.035f,(length-InitialDistance(length))/kBoltSpeed);
    }
    float Duration() const { return TravelDuration(length); }
    float VisibleDuration() const { return Duration() + kTrailSeconds; }
    bool InFlight() const { return age < Duration(); }
    float HeadDistance() const {
        return std::lerp(InitialDistance(length),length,(std::clamp)(age/Duration(),0.0f,1.0f));
    }
    ge3::Vector3 Head(float side = 0.0f) const { return Position(HeadDistance(),side); }
    ge3::Vector3 Tail(float side = 0.0f) const {
        return Position((std::max)(0.0f,HeadDistance()-kBoltLength),side);
    }
    float TrailStartDistance() const {
        const float elapsed = age - kTrailSeconds;
        return std::clamp(std::lerp(InitialDistance(length), length, elapsed / Duration()), 0.0f, length);
    }
    ge3::Vector3 TrailStart(float side = 0.0f) const { return Position(TrailStartDistance(), side); }
    float TrailOpacity() const {
        const float remaining = std::clamp((VisibleDuration() - age) / kTrailSeconds, 0.0f, 1.0f);
        return remaining * remaining * (3.0f - 2.0f * remaining);
    }
    float MuzzleOpacity() const { return std::clamp(1.0f - age / kMuzzleSeconds, 0.0f, 1.0f); }

private:
    ge3::Vector3 Position(float distance, float side) const {
        const float progress=distance/length;
        return {
            std::lerp(start.x+muzzleOffset.x*side,end.x,progress),
            std::lerp(start.y+muzzleOffset.y*side,end.y,progress),
            std::lerp(start.z+muzzleOffset.z*side,end.z,progress),
        };
    }
};

class RailPulseShotPresentation final {
public:
    static constexpr size_t kCapacity = 32;
    void Reset() { shots_.clear(); }
    void Update(float dt) {
        if (!std::isfinite(dt) || dt <= 0.0f) return;
        for (auto& shot : shots_) shot.age += dt;
        std::erase_if(shots_, [](const auto& shot) { return shot.age >= shot.VisibleDuration(); });
    }
    bool Enqueue(uint64_t id, ge3::Vector3 start, ge3::Vector3 end, float age = 0.0f,
        float radius = RailPulseShot::kContactRadius, ge3::Vector3 muzzleOffset = {.9f,0,0}) {
        const auto finite = [](ge3::Vector3 p) { return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z); };
        if (!id || !finite(start) || !finite(end) || !finite(muzzleOffset) || !std::isfinite(age) || age < 0.0f ||
            !std::isfinite(radius) || radius<=0 ||
            std::any_of(shots_.begin(), shots_.end(), [id](const auto& shot) { return shot.shotId == id; })) return false;
        const ge3::Vector3 delta{end.x-start.x, end.y-start.y, end.z-start.z};
        const float length = std::sqrt(delta.x*delta.x + delta.y*delta.y + delta.z*delta.z);
        if (!std::isfinite(length) || length < 0.05f) return false;
        RailPulseShot shot{id,start,end,muzzleOffset,length,age,radius};
        if (age >= shot.VisibleDuration()) return false;
        if (shots_.size() >= kCapacity) shots_.erase(shots_.begin());
        shots_.push_back(shot);
        return true;
    }
    bool Visible() const { return !shots_.empty(); }
    std::span<const RailPulseShot> Shots() const { return shots_; }
private:
    std::vector<RailPulseShot> shots_;
};
