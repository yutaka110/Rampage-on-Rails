#pragma once

#include <algorithm>
#include <array>
#include <optional>

namespace RailCavernGeyser {

struct Vent {
    float distance, lateral, height, radius, plumeHeight;
};

// Distances follow the cavern rail, including when it is joined to the canyon.
inline constexpr std::array kVents{
    Vent{120.0f, -7.8f, -2.6f, 1.30f, 4.8f},
    Vent{198.0f, 9.2f, -3.0f, 1.50f, 6.2f},
    Vent{1968.0f, 0.0f, -.86f, 3.05f, 10.4f},
};
inline constexpr std::size_t kTrackVent = kVents.size() - 1;
inline constexpr std::array kPulseTimes{0.0f, .55f, 1.00f};
inline constexpr float kEruptAt = 1.40f;
inline constexpr float kClearAt = 2.16f;
inline constexpr float kSprayEnd = 2.92f;
inline constexpr float kApproachSeconds = 1.82f;
inline constexpr float kHalfTrackDepth = 2.45f;
inline constexpr float kShieldCost = 22.0f;
inline constexpr float kCartDamage = 12.0f;
inline constexpr char kAttackSource[] = "cavern_geyser";

inline float Smooth(float low, float high, float t) {
    const float u = (std::clamp)((t - low) / (high - low), 0.0f, 1.0f);
    return u * u * (3.0f - 2.0f * u);
}

struct FrameEvents {
    std::array<int, kVents.size()> pulse{}; // Zero when silent. The three beats are numbered 1–3.
    std::array<bool, kVents.size()> erupted{};
    std::optional<float> contactFraction;
};

class Sequence final {
public:
    void Reset() { *this = {}; }
    float Age(std::size_t index) const { return age_[index]; }
    bool TrackWarning() const { return Age(kTrackVent) >= 0.0f && Age(kTrackVent) < kEruptAt; }

    FrameEvents Update(float dt, float previous, float distance, float speed, bool continuousMotion) {
        FrameEvents events;
        if (dt <= 0.0f) return events;
        for (std::size_t i = 0; i < kVents.size(); ++i) {
            auto& age = age_[i];
            const auto& vent = kVents[i];
            const float gap = vent.distance - distance;
            if (age < 0.0f) {
                const float lead = i == kTrackVent
                    ? kHalfTrackDepth + (std::max)(18.0f, speed * kApproachSeconds) : 76.0f;
                if (gap >= 0.0f && gap <= lead) {
                    age = 0.0f;
                    events.pulse[i] = 1;
                }
                continue;
            }
            if (age >= kSprayEnd) continue;
            const float last = age;
            age = (std::min)(age + dt, kSprayEnd);
            for (std::size_t beat = 1; beat < kPulseTimes.size(); ++beat) {
                if (last < kPulseTimes[beat] && age >= kPulseTimes[beat])
                    events.pulse[i] = int(beat + 1);
            }
            events.erupted[i] = last < kEruptAt && age >= kEruptAt;
            if (i != kTrackVent || contacted_ || !continuousMotion || age < kEruptAt || last >= kClearAt)
                continue;

            // Clip the cart's sweep to the part of this frame when the jet can hit.
            const float first = (std::clamp)((kEruptAt - last) / dt, 0.0f, 1.0f);
            const float end = (std::clamp)((kClearAt - last) / dt, 0.0f, 1.0f);
            const float nearEdge = vent.distance - kHalfTrackDepth;
            const float farEdge = vent.distance + kHalfTrackDepth;
            if (std::lerp(previous, distance, first) > farEdge || std::lerp(previous, distance, end) < nearEdge)
                continue;
            events.contactFraction = distance > previous
                ? (std::clamp)((nearEdge - previous) / (distance - previous), first, end) : first;
            contacted_ = true;
        }
        return events;
    }

private:
    std::array<float, kVents.size()> age_{-1.0f, -1.0f, -1.0f};
    bool contacted_ = false;
};

inline float RootLight(float age) {
    float value = .12f;
    for (std::size_t beat = 0; beat < kPulseTimes.size(); ++beat) {
        const float t = age - kPulseTimes[beat];
        value += (.37f + .20f * float(beat)) * Smooth(-.014f, .075f, t) *
            (1.0f - Smooth(.105f, .36f, t));
    }
    return value + .46f * Smooth(kEruptAt, kEruptAt + .09f, age) *
        (1.0f - Smooth(kClearAt - .15f, kClearAt + .24f, age));
}

inline bool Visible(const Vent& vent, float localDistance) {
    const float gap = vent.distance - localDistance;
    return gap > -28.0f && gap < 132.0f;
}
}
