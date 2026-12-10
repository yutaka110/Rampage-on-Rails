#include <cstdint>
#include "RailSpeedDirector.h"
#include "RailRideMotionEnvelope.h"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace {
bool ContainsInsensitive(std::string value, const char* token) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    std::string needle = token;
    std::transform(needle.begin(), needle.end(), needle.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return value.find(needle) != std::string::npos;
}

bool FiniteInRange(float value, float minimum, float maximum) {
    return std::isfinite(value) && value >= minimum && value <= maximum;
}
} // namespace

bool RailSpeedDirectorSettings::Validate(std::string* errorMessage) const {
    const auto reject = [errorMessage](const char* message) {
        if (errorMessage != nullptr) *errorMessage = message;
        return false;
    };
    if (!FiniteInRange(normalSpeedScale, kMinimumNormalSpeedScale, kMaximumNormalSpeedScale)) {
        return reject("Normal travel speed scale must be between 0.5 and 2.0.");
    }
    if (!FiniteInRange(minSpeed, 0.0f, 1000.0f) ||
        !FiniteInRange(maxSpeed, minSpeed, 1000.0f)) {
        return reject("Rail speed policy min/max speed is invalid.");
    }
    const float multipliers[]{
        cruiseMultiplier, combatMultiplier, highSpeedMultiplier,
        tunnelMultiplier, bossMultiplier, setpieceMultiplier,
        cinematicMultiplier, recoveryMultiplier};
    for (float multiplier : multipliers) {
        if (!FiniteInRange(multiplier, 0.0f, 4.0f)) {
            return reject("Rail speed policy zone multiplier is invalid.");
        }
    }
    if (!FiniteInRange(eventSlowMultiplier, 0.0f, 1.0f) ||
        !FiniteInRange(eventBoostMultiplier, 1.0f, 4.0f) ||
        !FiniteInRange(eventBlendDuration, 0.01f, 30.0f)) {
        return reject("Rail speed policy event response is invalid.");
    }
    if (errorMessage != nullptr) errorMessage->clear();
    return true;
}

const char* ToRailSpeedZoneModeString(RailSpeedZoneMode mode) {
    switch (mode) {
    case RailSpeedZoneMode::kCruise:
        return "Cruise";
    case RailSpeedZoneMode::kCombat:
        return "Combat";
    case RailSpeedZoneMode::kHighSpeed:
        return "High Speed";
    case RailSpeedZoneMode::kTunnel:
        return "Tunnel";
    case RailSpeedZoneMode::kBoss:
        return "Boss";
    case RailSpeedZoneMode::kSetpiece:
        return "Setpiece";
    case RailSpeedZoneMode::kCinematic:
        return "Cinematic";
    case RailSpeedZoneMode::kRecovery:
        return "Recovery";
    }
    return "Cruise";
}

bool RailSpeedDirector::Configure(
    const RailSpeedDirectorSettings& settings,
    bool preservePolicyState,
    std::string* errorMessage) {
    if (!settings.Validate(errorMessage)) return false;
    settings_ = settings;
    if (preservePolicyState) {
        eventSlowTimer_ = (std::min)(eventSlowTimer_, settings_.eventBlendDuration);
        eventBoostTimer_ = (std::min)(eventBoostTimer_, settings_.eventBlendDuration);
        lastFrame_.enabled = settings_.enabled;
    } else {
        Reset();
    }
    if (errorMessage != nullptr) errorMessage->clear();
    return true;
}

void RailSpeedDirector::Reset() {
    manualBoost_.Reset();
    manualBrake_.Reset();
    ResetKillBoost();
    eventSlowTimer_ = 0.0f;
    eventBoostTimer_ = 0.0f;
    lastFrame_ = {};
    lastFrame_.enabled = settings_.enabled;
}

float RailSpeedDirector::RewardMaximum(const CourseAsset* course, float distance) {
    constexpr float kBatteryMaximum=1.125f;
    constexpr float kBatteryApproachProtectionDistance = 100.0f;
    constexpr float kBatteryDepartureProtectionDistance = 180.0f;
    constexpr float kBatteryProtectionBlendDistance = 80.0f;
    if(!course) return RailKillBoost::kMaximumMultiplier;
    float protection=0.0f;
    for(const auto& event:course->events) {
        if(event.type!="enemy_wave" || event.payload!="route:turret")continue;
        // The marker precedes the stationary battery. Keep the lower reward
        // speed from first sight through the pass, with room to settle.
        const float offset=distance-event.distance;
        const float t=std::clamp((std::max)(-kBatteryApproachProtectionDistance-offset,
            offset-kBatteryDepartureProtectionDistance)/kBatteryProtectionBlendDistance,0.0f,1.0f);
        protection=(std::max)(protection,1.0f-t*t*(3.0f-2.0f*t));
    }
    return std::lerp(RailKillBoost::kMaximumMultiplier,kBatteryMaximum,protection);
}

void RailSpeedDirector::ApplyBoostToMotionEnvelope(RailRideMotionEnvelopeInput& input,
        float rewardLimit, float panelBoostMultiplier) const {
    input.manualBrakeBlend = manualBrake_.Blend();
    input.manualBoostMultiplier = (std::max)(BoostMultiplier(rewardLimit), panelBoostMultiplier);
    input.manualBoostAttackMultiplier = manualBoost_.HeldSpeedMultiplier();
    input.rewardBoostAttack = panelBoostMultiplier > 1.0f ? 1.0f : killBoost_.Accelerating()
        ? (rewardLimit - 1.0f) / (RailKillBoost::kMaximumMultiplier - 1.0f) : 0.0f;
}

void RailSpeedDirector::NotifyCourseEvents(const std::vector<CourseEventMarker>& events) {
    for (const CourseEventMarker& event : events) {
        const std::string key = event.type + " " + event.id + " " + event.payload;
        if (ContainsInsensitive(key, "boss") ||
            ContainsInsensitive(key, "setpiece") ||
            ContainsInsensitive(key, "obstacle") ||
            ContainsInsensitive(key, "checkpoint")) {
            eventSlowTimer_ = (std::max)(eventSlowTimer_, settings_.eventBlendDuration);
        }
        if (ContainsInsensitive(key, "escape") ||
            ContainsInsensitive(key, "boost") ||
            ContainsInsensitive(key, "recovery")) {
            eventBoostTimer_ = (std::max)(eventBoostTimer_, settings_.eventBlendDuration);
        }
    }
}

RailSpeedDirectorFrame RailSpeedDirector::Evaluate(const RailSpeedDirectorFrameInput& input) {
    RailSpeedDirectorFrame frame{};
    frame.distance = input.distance;
    frame.enabled = settings_.enabled;
    if (input.section != nullptr) {
        frame.sectionName = input.section->name;
    }

    if (input.railPath == nullptr || input.railPath->Length() <= 0.0f) {
        lastFrame_ = frame;
        return frame;
    }

    const float dt = (std::max)(0.0f, input.deltaTime);
    manualBoost_.Update(dt);
    manualBrake_.Update(dt);
    killBoost_.Update(dt,true,input.killBoostAllowed,manualBrake_.Held());
    if (dt > 0.0f && (killBoost_.ResumedThisFrame() || killBoost_.StartedThisFrame()))
        manualBrake_.ReleaseImmediately();
    const RailPathSample sample = input.railPath->Evaluate(input.distance);
    frame.baseSpeed = (std::max)(settings_.minSpeed, sample.speed);
    frame.mode = ResolveMode(input.rideProfile, input.section);
    frame.modeName = ToRailSpeedZoneModeString(frame.mode);
    frame.zoneMultiplier = settings_.enabled ? MultiplierForMode(frame.mode) : 1.0f;

    eventSlowTimer_ = (std::max)(0.0f, eventSlowTimer_ - dt);
    eventBoostTimer_ = (std::max)(0.0f, eventBoostTimer_ - dt);
    const float slowWeight = settings_.eventBlendDuration > 0.001f
        ? (std::clamp)(eventSlowTimer_ / settings_.eventBlendDuration, 0.0f, 1.0f)
        : 0.0f;
    const float boostWeight = settings_.eventBlendDuration > 0.001f
        ? (std::clamp)(eventBoostTimer_ / settings_.eventBlendDuration, 0.0f, 1.0f)
        : 0.0f;
    const float slowMultiplier = 1.0f + (settings_.eventSlowMultiplier - 1.0f) * slowWeight;
    const float boostMultiplier = 1.0f + (settings_.eventBoostMultiplier - 1.0f) * boostWeight;
    frame.eventMultiplier = slowMultiplier * boostMultiplier;

    frame.requestedSpeed = (std::clamp)(
        frame.baseSpeed * frame.zoneMultiplier * frame.eventMultiplier,
        settings_.minSpeed,
        settings_.maxSpeed);
    frame.reason = settings_.enabled
        ? "zone/event speed request"
        : "rail speed request passthrough";

    lastFrame_ = frame;
    return frame;
}

RailSpeedZoneMode RailSpeedDirector::ResolveMode(
    const CourseRideProfileDefinition* rideProfile,
    const CourseSection* section) const {
    if (rideProfile != nullptr && rideProfile->enabled &&
        rideProfile->speedMode != CourseRideSpeedMode::kInherit) {
        switch (rideProfile->speedMode) {
        case CourseRideSpeedMode::kCruise: return RailSpeedZoneMode::kCruise;
        case CourseRideSpeedMode::kCombat: return RailSpeedZoneMode::kCombat;
        case CourseRideSpeedMode::kHighSpeed: return RailSpeedZoneMode::kHighSpeed;
        case CourseRideSpeedMode::kTunnel: return RailSpeedZoneMode::kTunnel;
        case CourseRideSpeedMode::kBoss: return RailSpeedZoneMode::kBoss;
        case CourseRideSpeedMode::kSetpiece: return RailSpeedZoneMode::kSetpiece;
        case CourseRideSpeedMode::kCinematic: return RailSpeedZoneMode::kCinematic;
        case CourseRideSpeedMode::kRecovery: return RailSpeedZoneMode::kRecovery;
        case CourseRideSpeedMode::kInherit: break;
        }
    }
    if (section == nullptr) {
        return RailSpeedZoneMode::kCruise;
    }

    const std::string key = section->name + " " + section->category;
    if (ContainsInsensitive(key, "boss")) {
        return RailSpeedZoneMode::kBoss;
    }
    if (ContainsInsensitive(key, "tunnel") || ContainsInsensitive(key, "obstacle")) {
        return RailSpeedZoneMode::kTunnel;
    }
    if (ContainsInsensitive(key, "escape") || ContainsInsensitive(key, "high speed")) {
        return RailSpeedZoneMode::kHighSpeed;
    }
    if (ContainsInsensitive(key, "setpiece") || ContainsInsensitive(key, "falling")) {
        return RailSpeedZoneMode::kSetpiece;
    }
    if (ContainsInsensitive(key, "finale") || ContainsInsensitive(key, "cinematic")) {
        return RailSpeedZoneMode::kCinematic;
    }
    if (ContainsInsensitive(key, "combat") || ContainsInsensitive(key, "contact") ||
        ContainsInsensitive(key, "crossfire") || ContainsInsensitive(key, "pressure")) {
        return RailSpeedZoneMode::kCombat;
    }
    if (ContainsInsensitive(key, "recovery")) {
        return RailSpeedZoneMode::kRecovery;
    }
    return RailSpeedZoneMode::kCruise;
}

float RailSpeedDirector::MultiplierForMode(RailSpeedZoneMode mode) const {
    switch (mode) {
    case RailSpeedZoneMode::kCruise:
        return settings_.cruiseMultiplier;
    case RailSpeedZoneMode::kCombat:
        return settings_.combatMultiplier;
    case RailSpeedZoneMode::kHighSpeed:
        return settings_.highSpeedMultiplier;
    case RailSpeedZoneMode::kTunnel:
        return settings_.tunnelMultiplier;
    case RailSpeedZoneMode::kBoss:
        return settings_.bossMultiplier;
    case RailSpeedZoneMode::kSetpiece:
        return settings_.setpieceMultiplier;
    case RailSpeedZoneMode::kCinematic:
        return settings_.cinematicMultiplier;
    case RailSpeedZoneMode::kRecovery:
        return settings_.recoveryMultiplier;
    }
    return settings_.cruiseMultiplier;
}
