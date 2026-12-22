#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "RailShooterHudDefinitionAsset.h"
#include "RailBatteryThermalTypes.h"
#include "RailHeavyInterceptPresentation.h"
#include "RailBasicTutorial.h"
#include "GameSessionSystem.h"
#include "RailShooterHudPresentationBridge.h"

struct RailGameOverFrame;

enum class RailShooterHudDrawCommandKind : uint8_t {
    kRectangle,
    kText,
    kTitleLogo,
    kPlate,
    kTunnelTransition,
    kGameOverDiorama,
    kHorizontalFade,
};

enum class RailShooterHudTextAlignment : uint8_t {
    kLeft,
    kCenter,
};

enum class RailShooterHudTextStyle : uint8_t {
    kBody,
    kStartCue,
    kClearTime,
};

struct RailShooterHudDrawCommand final {
    RailShooterHudDrawCommandKind kind =
        RailShooterHudDrawCommandKind::kRectangle;
    RailShooterHudTextAlignment textAlignment =
        RailShooterHudTextAlignment::kLeft;
    RailShooterHudTextStyle textStyle = RailShooterHudTextStyle::kBody;
    float x = 0.0f;
    float y = 0.0f;
    float width = 0.0f;
    float height = 0.0f;
    float fontScale = 1.0f;
    ge3::Vector4 color{1.0f, 1.0f, 1.0f, 1.0f};
    std::string text;
    float transitionProgress = 0.0f;
    ge3::Vector2 transitionFocus{0.5f,0.4f};
};

enum class RailVeilDodgeGuide : uint8_t { kNone, kLightning, kBeam };

struct RailShooterHudRenderInput final {
    const RailShooterHudDefinitionAsset* definition = nullptr;
    const RailShooterHudPresentationFrame* presentation = nullptr;
    uint32_t viewportWidth = 0;
    uint32_t viewportHeight = 0;
    bool showTitleScreen = false;
    std::int32_t titleMenuSelection = 0;
    bool titleControlsVisible = false;
    float titleOpacity = 1.0f;
    float titleBlackout = 0.0f;
    bool titleLogoAvailable = true;
    float startupGaugeProgress = 1.0f;
    float startupInformationOpacity = 1.0f;
    float readyOpacity = 0.0f, readyProgress = 0.0f, goOpacity = 0.0f;
    bool startCueActive = false;
    ge3::Vector2 titleTransitionFocus{0.5f,0.4f};
    const GameSessionRuntimeState* resultSession=nullptr;
    bool shortRun=false;
    float attemptTimeLimitSeconds=210;
    float gateClearPulse=0;
    std::string courseVisualLabel;
    std::uint32_t courseVisualIndex=0,courseVisualCount=0;
    bool bossVisible=false;
    float bossHealth=1.0f;
    bool miniBossParts=false;
    std::array<float,2> miniBossPartHealth{};
    std::array<float,2> miniBossPartCharge{},miniBossCooldownRemaining{},miniBossCooldownDuration{1,1};
    std::array<RailBatteryThermalFrame,2> miniBossThermal{};
    bool miniBossHeavyFiring=false;
    const RailLockIntroPresentation* lockIntro=nullptr;
    const RailBasicTutorial* basicTutorial=nullptr;
    bool cavernShieldTutorial=false;
    RailVeilDodgeGuide veilDodgeGuide=RailVeilDodgeGuide::kNone;
    float veilDodgeGuideCharge=0.0f;
    const RailGameOverFrame* gameOver=nullptr;
    bool checkpointRetryAvailable=false;
    bool unlimitedCheckpointRetries=false;
    float miniBossCounterRemaining=0,miniBossCounterDuration=0;
    std::int32_t miniBossCounterPart=-1;
    ge3::Vector2 miniBossCounterScreen{};
    float miniBossCounterMarkerRadius=0;
    bool miniBossGatlingFiring=false,miniBossCounterInstruction=false;
    std::uint32_t miniBossGatlingIntercepts=0;
    float miniBossCounterDamage=0,miniBossCounterFeedbackRemaining=0;
    std::int32_t miniBossCounterFeedbackPart=-1;
    ge3::Vector2 miniBossCounterFeedbackScreen{};
    bool miniBossCounterFeedbackOnscreen=false;
    float miniBossCounterHitPulse=0,miniBossCounterDamageRatio=0;
    float damageGaugePulse=0;
    bool gamepadHints=false;
};

struct RailShooterHudRenderFrame final {
    bool visible = false;
    uint32_t viewportWidth = 0;
    uint32_t viewportHeight = 0;
    uint64_t revision = 0;
    std::vector<RailShooterHudDrawCommand> commands;
};

enum class RailShooterShieldGaugePhase : uint8_t { kLocked, kReady, kDeployed, kBroken, kRecharging };

struct RailShooterShieldGauge final {
    RailShooterShieldGaugePhase phase = RailShooterShieldGaugePhase::kLocked;
    std::int32_t health = 0;
    std::int32_t maximumHealth = 0;
    float fill = 0.0f;
    float preHitFill = 0.0f;
    float flash = 0.0f;
};

// Pure layout renderer. It emits bounded, backend-independent screen-space
// commands and owns no D3D resources or gameplay references.
class RailShooterHudRenderer final {
public:
    void Reset();
    void Update(const RailShooterHudRenderInput& input);
    void Update(const RailShooterHudRenderInput& input, bool rearPursuitCombat);
    void Update(const RailShooterHudRenderInput& input, bool rearPursuitCombat, bool compactReady);
    void Update(const RailShooterHudRenderInput& input, bool rearPursuitCombat, bool compactReady,
        const RailShooterShieldGauge* shieldGauge);
    const RailShooterHudRenderFrame& Frame() const noexcept { return frame_; }

private:
    RailShooterHudRenderFrame frame_{};
    uint64_t revision_ = 0;
};
