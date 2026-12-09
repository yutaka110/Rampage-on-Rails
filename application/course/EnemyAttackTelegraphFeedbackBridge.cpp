#include "EnemyAttackTelegraphFeedbackBridge.h"

#include <algorithm>
#include <cmath>

namespace {
float Clamp01(float value) {
    return (std::clamp)(value, 0.0f, 1.0f);
}

size_t KindIndex(EnemyAttackTelegraphEventKind kind) {
    switch (kind) {
    case EnemyAttackTelegraphEventKind::Acquired: return 0;
    case EnemyAttackTelegraphEventKind::Imminent: return 1;
    case EnemyAttackTelegraphEventKind::Fired: return 2;
    }
    return 0;
}

float CooldownFor(
    EnemyAttackTelegraphEventKind kind,
    const EnemyAttackTelegraphFeedbackSettings& settings) {
    switch (kind) {
    case EnemyAttackTelegraphEventKind::Acquired:
        return settings.acquiredCooldownSeconds;
    case EnemyAttackTelegraphEventKind::Imminent:
        return settings.imminentCooldownSeconds;
    case EnemyAttackTelegraphEventKind::Fired:
        return settings.firedCooldownSeconds;
    }
    return 0.1f;
}

struct HapticProfile {
    float low = 0.0f;
    float high = 0.0f;
    float duration = 0.0f;
};

struct FeedbackProfile {
    EnemyAttackTelegraphEventKind kind{};
    float priority = 0.0f;
    float volume = 0.0f;
    float pitch = 1.0f;
    HapticProfile haptics{};
};

constexpr FeedbackProfile kFeedbackProfiles[]{
    {EnemyAttackTelegraphEventKind::Acquired, 0.25f, 0.52f, 0.94f,
        {0.08f, 0.16f, 0.055f}},
    {EnemyAttackTelegraphEventKind::Imminent, 0.70f, 0.82f, 1.05f,
        {0.28f, 0.52f, 0.115f}},
    {EnemyAttackTelegraphEventKind::Fired, 1.00f, 1.00f, 0.88f,
        {0.48f, 0.66f, 0.095f}},
};

constexpr FeedbackProfile kFallbackFeedbackProfile{};

const FeedbackProfile& FeedbackFor(EnemyAttackTelegraphEventKind kind) {
    for (const FeedbackProfile& profile : kFeedbackProfiles) {
        if (profile.kind == kind) {
            return profile;
        }
    }
    return kFallbackFeedbackProfile;
}

float DirectionFor(
    const EnemyAttackTelegraphFrame& frame,
    uint32_t actorId) {
    for (const EnemyAttackTelegraphCue& cue : frame.cues) {
        if (cue.actorId == actorId) {
            return (std::clamp)(cue.directionFromCenter.x, -1.0f, 1.0f);
        }
    }
    return 0.0f;
}
} // namespace

void EnemyAttackTelegraphFeedbackBridge::Reset() {
    audioCooldownRemaining_.fill(0.0f);
    offscreenAudioCooldownRemaining_.fill(0.0f);
    hapticRemaining_ = 0.0f;
    hapticDuration_ = 0.0f;
    hapticLowPeak_ = 0.0f;
    hapticHighPeak_ = 0.0f;
    frame_ = {};
    revision_ = 0;
}

void EnemyAttackTelegraphFeedbackBridge::Update(
    const EnemyAttackTelegraphFeedbackInput& input) {
    frame_ = {};
    frame_.revision = ++revision_;
    const float dt = (std::clamp)(input.deltaTime, 0.0f, 0.1f);
    for (float& cooldown : audioCooldownRemaining_) {
        cooldown = (std::max)(0.0f, cooldown - dt);
    }
    for (float& cooldown : offscreenAudioCooldownRemaining_) {
        cooldown = (std::max)(0.0f, cooldown - dt);
    }
    hapticRemaining_ = (std::max)(0.0f, hapticRemaining_ - dt);

    if (!input.settings.enabled) {
        if (input.telegraphFrame != nullptr) {
            frame_.stats.inputEvents = static_cast<uint32_t>(
                input.telegraphFrame->events.size());
            frame_.stats.suppressedDisabled = frame_.stats.inputEvents;
        }
        hapticRemaining_ = 0.0f;
        return;
    }
    if (!input.gameplayActive || input.telegraphFrame == nullptr) {
        if (input.telegraphFrame != nullptr) {
            frame_.stats.inputEvents = static_cast<uint32_t>(
                input.telegraphFrame->events.size());
            frame_.stats.suppressedInactive = frame_.stats.inputEvents;
        }
        hapticRemaining_ = 0.0f;
        return;
    }

    const EnemyAttackTelegraphFrame& telegraph = *input.telegraphFrame;
    frame_.stats.inputEvents = static_cast<uint32_t>(telegraph.events.size());
    std::vector<const EnemyAttackTelegraphEvent*> orderedEvents;
    orderedEvents.reserve(telegraph.events.size());
    for (const EnemyAttackTelegraphEvent& event : telegraph.events) {
        orderedEvents.push_back(&event);
    }
    std::stable_sort(
        orderedEvents.begin(),
        orderedEvents.end(),
        [](const EnemyAttackTelegraphEvent* left,
           const EnemyAttackTelegraphEvent* right) {
            if (left->audioOnly != right->audioOnly) {
                return !left->audioOnly;
            }
            const float leftPriority = FeedbackFor(left->kind).priority +
                Clamp01(left->severity) * 0.25f +
                (left->offscreen ? 0.08f : 0.0f);
            const float rightPriority = FeedbackFor(right->kind).priority +
                Clamp01(right->severity) * 0.25f +
                (right->offscreen ? 0.08f : 0.0f);
            if (std::abs(leftPriority - rightPriority) > 0.00001f) {
                return leftPriority > rightPriority;
            }
            return left->actorId < right->actorId;
        });

    if (input.settings.hapticsEnabled) {
        for (const EnemyAttackTelegraphEvent* event : orderedEvents) {
            if (event->audioOnly) continue;
            const HapticProfile& profile = FeedbackFor(event->kind).haptics;
            const float intensity = (std::clamp)(
                0.62f + Clamp01(event->severity) * 0.30f +
                    (event->offscreen ? 0.08f : 0.0f),
                0.0f,
                1.0f);
            const float low = profile.low * intensity;
            const float high = profile.high * intensity;
            if (low > hapticLowPeak_ || high > hapticHighPeak_ ||
                profile.duration > hapticRemaining_) {
                hapticLowPeak_ = (std::max)(hapticLowPeak_, low);
                hapticHighPeak_ = (std::max)(hapticHighPeak_, high);
                hapticDuration_ = (std::max)(hapticDuration_, profile.duration);
                hapticRemaining_ = (std::max)(hapticRemaining_, profile.duration);
            }
            ++frame_.stats.hapticEvents;
        }
    } else {
        hapticRemaining_ = 0.0f;
    }

    if (input.settings.audioEnabled) {
        const uint32_t budget = (std::max)(
            1u, input.settings.maximumAudioCommandsPerFrame);
        for (const EnemyAttackTelegraphEvent* event : orderedEvents) {
            const size_t kindIndex = KindIndex(event->kind);
            // A sound from outside the viewport cannot consume a visible
            // warning's cooldown, even when the events are on different frames.
            float& cooldown = event->audioOnly
                ? offscreenAudioCooldownRemaining_[kindIndex]
                : audioCooldownRemaining_[kindIndex];
            if (cooldown > 0.0f) {
                ++frame_.stats.suppressedCooldown;
                continue;
            }
            if (frame_.audioCommands.size() >= budget) {
                ++frame_.stats.suppressedBudget;
                continue;
            }
            const FeedbackProfile& profile = FeedbackFor(event->kind);
            EnemyAttackTelegraphAudioCommand command{};
            command.kind = event->kind;
            command.actorId = event->actorId;
            command.fireSequence = event->fireSequence;
            command.audioOnly = event->audioOnly;
            const float direction = event->audioOnly
                ? (std::clamp)(event->horizontalDirection, -1.0f, 1.0f)
                : DirectionFor(telegraph, event->actorId);
            command.pan = direction *
                (std::clamp)(input.settings.stereoPanStrength, 0.0f, 1.0f);
            command.volume = Clamp01(
                input.settings.masterVolume *
                (profile.volume + Clamp01(event->severity) * 0.12f +
                    (event->offscreen ? input.settings.offscreenVolumeBoost : 0.0f)));
            command.pitch = (std::clamp)(
                profile.pitch + (Clamp01(event->severity) - 0.5f) * 0.12f,
                0.72f,
                1.30f);
            command.priority = profile.priority +
                Clamp01(event->severity) * 0.25f +
                (event->offscreen ? 0.08f : 0.0f);
            frame_.audioCommands.push_back(command);
            cooldown = (std::max)(
                0.0f, CooldownFor(event->kind, input.settings));
        }
    }

    if (hapticRemaining_ > 0.0f && hapticDuration_ > 0.0f) {
        const float envelope = std::sqrt(Clamp01(
            hapticRemaining_ / hapticDuration_));
        frame_.haptics.lowFrequencyMotor =
            Clamp01(hapticLowPeak_ * envelope);
        frame_.haptics.highFrequencyMotor =
            Clamp01(hapticHighPeak_ * envelope);
        frame_.haptics.active =
            frame_.haptics.lowFrequencyMotor > 0.001f ||
            frame_.haptics.highFrequencyMotor > 0.001f;
    } else {
        hapticLowPeak_ = 0.0f;
        hapticHighPeak_ = 0.0f;
        hapticDuration_ = 0.0f;
    }
    frame_.stats.audioCommands = static_cast<uint32_t>(
        frame_.audioCommands.size());
}
