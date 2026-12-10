#include "EnemyAttackDefenseOutcomeFeedbackBridge.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <optional>
#include <string_view>

namespace {
std::string Utf8(std::u8string_view text) {
    return {
        reinterpret_cast<const char*>(text.data()),
        reinterpret_cast<const char*>(text.data() + text.size())};
}

struct OutcomeProfile final {
    std::u8string_view headline = u8"防御成功!";
    std::u8string_view perfectHeadline = u8"防御成功!";
    std::u8string_view detailText{};
    ge3::Vector4 primaryColor{0.24f, 1.0f, 0.64f, 1.0f};
    ge3::Vector4 secondaryColor{1.0f, 1.0f, 1.0f, 1.0f};
    float displayDurationScale = 1.0f;
    float hapticDurationScale = 1.0f;
    float hapticLow = 0.0f;
    float hapticHigh = 0.0f;
    float cameraShake = 0.0f;
    float cameraPitch = 0.0f;
    float audioVolume = 0.0f;
    float audioPitch = 1.0f;
    float flashStrength = 0.0f;
    float bannerPunch = 0.0f;
};

// Indexed by EnemyAttackDefenseCelebrationStyle.
constexpr OutcomeProfile kOutcomeProfiles[] = {
    {}, // None
    {
        .headline = u8"攻撃阻止!",
        .perfectHeadline = u8"完全阻止!",
        .primaryColor = {1.0f, 0.56f, 0.10f, 1.0f},
        .secondaryColor = {1.0f, 0.88f, 0.30f, 1.0f},
        .displayDurationScale = 1.05f,
        .hapticDurationScale = 1.35f,
        .hapticLow = 0.64f, .hapticHigh = 0.30f,
        .cameraShake = 0.090f, .cameraPitch = -0.016f,
        .audioVolume = 0.54f, .audioPitch = 0.84f,
        .flashStrength = 0.18f, .bannerPunch = 0.12f,
    },
    {
        .headline = u8"迎撃成功!",
        .perfectHeadline = u8"完全迎撃!",
        .primaryColor = {0.18f, 0.92f, 1.0f, 1.0f},
        .secondaryColor = {0.82f, 1.0f, 1.0f, 1.0f},
        .displayDurationScale = 0.98f,
        .hapticDurationScale = 0.82f,
        .hapticLow = 0.18f, .hapticHigh = 0.86f,
        .cameraShake = 0.055f, .cameraPitch = -0.007f,
        .audioVolume = 0.46f, .audioPitch = 1.24f,
        .flashStrength = 0.24f, .bannerPunch = 0.16f,
    },
    {
        .headline = u8"回避成功!",
        .perfectHeadline = u8"完全回避!",
        .primaryColor = {0.96f, 0.24f, 0.84f, 1.0f},
        .secondaryColor = {0.58f, 0.76f, 1.0f, 1.0f},
        .displayDurationScale = 0.90f,
        .hapticDurationScale = 1.15f,
        .hapticLow = 0.30f, .hapticHigh = 0.58f,
        .cameraShake = 0.035f, .cameraPitch = 0.002f,
        .audioVolume = 0.42f, .audioPitch = 1.04f,
        .flashStrength = 0.12f, .bannerPunch = 0.08f,
    },
    {
        .headline = u8"防御失敗",
        .detailText = u8"連続終了",
        .primaryColor = {1.0f, 0.20f, 0.28f, 1.0f},
        .secondaryColor = {1.0f, 0.62f, 0.18f, 1.0f},
        .hapticDurationScale = 1.15f,
        .hapticLow = 0.58f, .hapticHigh = 0.34f,
        .cameraShake = 0.115f, .cameraPitch = 0.018f,
        .audioVolume = 0.34f, .audioPitch = 0.76f,
        .flashStrength = 0.22f, .bannerPunch = 0.10f,
    },
};

struct MethodPresentation final {
    EnemyAttackDefenseCelebrationStyle style =
        EnemyAttackDefenseCelebrationStyle::None;
    float accentDirectionX = 0.0f;
    float cameraYaw = 0.0f;
    std::optional<float> cameraPitchOverride;
};

// Indexed by EnemyAttackDefenseMethod.
constexpr MethodPresentation kMethodPresentations[] = {
    {},
    {EnemyAttackDefenseCelebrationStyle::InterruptBreak},
    {EnemyAttackDefenseCelebrationStyle::ShootDownBurst},
    {EnemyAttackDefenseCelebrationStyle::EvasionFlow, -1.0f, -0.018f},
    {EnemyAttackDefenseCelebrationStyle::EvasionFlow, 1.0f, 0.018f},
    {EnemyAttackDefenseCelebrationStyle::EvasionFlow, 0.0f, 0.0f, 0.014f},
};

const OutcomeProfile& ProfileFor(
    EnemyAttackDefenseCelebrationStyle style) noexcept {
    const auto index = static_cast<size_t>(style);
    return kOutcomeProfiles[index < std::size(kOutcomeProfiles) ? index : 0];
}

const MethodPresentation& PresentationFor(
    EnemyAttackDefenseMethod method) noexcept {
    const auto index = static_cast<size_t>(method);
    return kMethodPresentations[index < std::size(kMethodPresentations) ? index : 0];
}

void ApplyPerfectBonus(OutcomeProfile& profile) noexcept {
    profile.secondaryColor = {1.0f, 0.84f, 0.22f, 1.0f};
    profile.audioVolume *= 1.10f;
    profile.audioPitch *= 1.08f;
    profile.hapticLow = (std::min)(1.0f, profile.hapticLow + 0.08f);
    profile.hapticHigh = (std::min)(1.0f, profile.hapticHigh + 0.08f);
    profile.cameraShake *= 1.18f;
}

std::string Detail(
    const EnemyAttackDefenseResult& result, std::u8string_view detailText) {
    if (!detailText.empty()) return Utf8(detailText);
    std::string detail = "+" + std::to_string(result.scoreAwarded);
    if (result.chainAfter > 1) {
        detail += "  " + Utf8(u8"\u9023\u7d9a") + "x" +
            std::to_string(result.chainAfter);
    }
    return detail;
}

}

void EnemyAttackDefenseOutcomeFeedbackBridge::Reset() {
    lastConsumedSequence_ = 0;
    displayRemainingSeconds_ = 0.0f;
    displayDurationSeconds_ = 0.0f;
    hapticRemainingSeconds_ = 0.0f;
    frame_ = {};
    revision_ = 0;
}

void EnemyAttackDefenseOutcomeFeedbackBridge::Update(
    const EnemyAttackDefenseOutcomeFeedbackInput& input) {
    const float dt = std::isfinite(input.deltaTime)
        ? (std::clamp)(input.deltaTime, 0.0f, 0.25f) : 0.0f;
    EnemyAttackDefenseOutcomeFeedbackFrame next = frame_;
    next.audioCues.clear();
    next.cameraShake = 0.0f;
    next.cameraPitchImpulse = 0.0f;
    next.cameraYawImpulse = 0.0f;
    const auto localSuccess=[&](uint32_t actor,uint64_t projectile,EnemyAttackDefenseMethod method,EnemyAttackDefenseOutcome outcome) {
        return actor!=0 && outcome==EnemyAttackDefenseOutcome::Success &&
            ((method==EnemyAttackDefenseMethod::ShootDown && (actor==input.localShootDownActorId ||
                std::find(input.localShootDownProjectiles.begin(),input.localShootDownProjectiles.end(),projectile)!=input.localShootDownProjectiles.end())) ||
             std::find(input.localSuccessActors.begin(),input.localSuccessActors.end(),actor)!=input.localSuccessActors.end());
    };
    if(localSuccess(next.actorId,0,next.method,next.outcome)) {
        // Also clear a retained toast when entering this presentation policy.
        next={};displayRemainingSeconds_=displayDurationSeconds_=hapticRemainingSeconds_=0;
    }
    displayRemainingSeconds_ = (std::max)(0.0f, displayRemainingSeconds_ - dt);
    hapticRemainingSeconds_ = (std::max)(0.0f, hapticRemainingSeconds_ - dt);

    if (input.settings.enabled && input.gameplayActive) {
        for (const EnemyAttackDefenseResult& result : input.results) {
            if (!result.accepted || result.sequence <= lastConsumedSequence_) continue;
            lastConsumedSequence_ = result.sequence;
            if(localSuccess(result.actorId,result.projectileId,result.method,result.outcome))continue;
            next.resultSequence = result.sequence;
            next.actorId = result.actorId;
            next.method = result.method;
            next.outcome = result.outcome;
            next.grade = result.grade;
            const MethodPresentation& method = PresentationFor(result.method);
            const bool failed = result.outcome == EnemyAttackDefenseOutcome::Failed;
            const bool perfect = !failed && result.grade == EnemyAttackDefenseGrade::Perfect;
            next.celebrationStyle = failed
                ? EnemyAttackDefenseCelebrationStyle::FailureImpact : method.style;
            OutcomeProfile profile = ProfileFor(next.celebrationStyle);
            if (perfect) ApplyPerfectBonus(profile);
            next.headline = Utf8(perfect ? profile.perfectHeadline : profile.headline);
            next.detail = Detail(result, profile.detailText);
            next.scoreAwarded = result.scoreAwarded;
            next.chain = result.chainAfter;
            const bool success = result.outcome == EnemyAttackDefenseOutcome::Success;
            next.color = profile.primaryColor;
            next.secondaryColor = profile.secondaryColor;
            next.accentDirectionX = method.accentDirectionX;
            displayDurationSeconds_ = success
                ? input.settings.displayDurationSeconds *
                    profile.displayDurationScale
                : input.settings.failureDisplayDurationSeconds;
            displayRemainingSeconds_ = displayDurationSeconds_;
            hapticRemainingSeconds_ = input.settings.hapticDurationSeconds *
                profile.hapticDurationScale;
            next.hapticLow = profile.hapticLow;
            next.hapticHigh = profile.hapticHigh;
            next.cameraShake = profile.cameraShake;
            next.cameraPitchImpulse = failed
                ? profile.cameraPitch
                : method.cameraPitchOverride.value_or(profile.cameraPitch);
            next.cameraYawImpulse = failed ? 0.0f : method.cameraYaw;
            if (next.audioCues.size() < input.settings.maximumAudioCuesPerFrame) {
                EnemyAttackDefenseOutcomeAudioCue cue{};
                cue.resultSequence = result.sequence;
                cue.method = result.method;
                cue.outcome = result.outcome;
                cue.grade = result.grade;
                cue.volume = profile.audioVolume;
                cue.pitch = profile.audioPitch;
                next.audioCues.push_back(cue);
            }
        }
    }

    next.visible = input.settings.enabled && displayRemainingSeconds_ > 0.0f &&
        !next.headline.empty();
    next.alpha = next.visible && displayDurationSeconds_ > 0.0f
        ? (std::clamp)(displayRemainingSeconds_ /
            (std::min)(0.18f, displayDurationSeconds_), 0.0f, 1.0f)
        : 0.0f;
    const float lifeRatio = next.visible && displayDurationSeconds_ > 0.0f
        ? (std::clamp)(
            displayRemainingSeconds_ / displayDurationSeconds_, 0.0f, 1.0f)
        : 0.0f;
    next.normalizedAge = next.visible ? 1.0f - lifeRatio : 1.0f;
    next.impactPulse = next.visible
        ? std::pow((std::max)(0.0f,
              1.0f - next.normalizedAge / 0.28f), 2.0f)
        : 0.0f;
    const OutcomeProfile& presentation = ProfileFor(next.celebrationStyle);
    next.screenFlashAlpha = next.impactPulse * presentation.flashStrength;
    next.bannerScale = 1.0f + next.impactPulse * presentation.bannerPunch;
    next.hapticRemainingSeconds = hapticRemainingSeconds_;
    if (hapticRemainingSeconds_ <= 0.0f) {
        next.hapticLow = 0.0f;
        next.hapticHigh = 0.0f;
    }
    next.revision = ++revision_;
    frame_ = std::move(next);
}

const char* ToString(EnemyAttackDefenseCelebrationStyle style) noexcept {
    switch (style) {
    case EnemyAttackDefenseCelebrationStyle::None: return "None";
    case EnemyAttackDefenseCelebrationStyle::InterruptBreak:
        return "InterruptBreak";
    case EnemyAttackDefenseCelebrationStyle::ShootDownBurst:
        return "ShootDownBurst";
    case EnemyAttackDefenseCelebrationStyle::EvasionFlow: return "EvasionFlow";
    case EnemyAttackDefenseCelebrationStyle::FailureImpact:
        return "FailureImpact";
    }
    return "Unknown";
}
