#pragma once
#include <cstdint>
#include <string>

struct AppVfxRuntimeState;
struct AppRuntimeState;

enum class AppStartupScene {
    kRailShooter,
    kVfxPreview,
    kMultiMaterialShowcase,
};

enum class CombatLoopDefenseUiProofVariant {
    kDisabled,
    kSequence,
    kInterrupt,
    kShootDown,
    kEvade,
};

AppStartupScene ParseAppStartupSceneArguments(
    std::int32_t argumentCount,
    const wchar_t* const* arguments);
AppStartupScene ResolveAppStartupSceneFromCommandLine();
bool ParseCombatLoop10SecondModeArguments(
    std::int32_t argumentCount,
    const wchar_t* const* arguments) noexcept;
bool ResolveCombatLoop10SecondModeFromCommandLine();
bool ParseCombatLoopExpansionModeArguments(
    std::int32_t argumentCount,
    const wchar_t* const* arguments) noexcept;
bool ResolveCombatLoopExpansionModeFromCommandLine();
bool ParseCombatLoopDefenseUiProofArguments(
    std::int32_t argumentCount,
    const wchar_t* const* arguments) noexcept;
bool ResolveCombatLoopDefenseUiProofFromCommandLine();
CombatLoopDefenseUiProofVariant ParseCombatLoopDefenseUiProofVariantArguments(
    std::int32_t argumentCount,
    const wchar_t* const* arguments) noexcept;
CombatLoopDefenseUiProofVariant
ResolveCombatLoopDefenseUiProofVariantFromCommandLine();

void ResetMultiMaterialShowcaseHumanoidPose(AppRuntimeState& runtimeState);
float ResolveHumanoidMovementYaw(float moveX, float moveY) noexcept;
bool DidHumanoidMovementStart(
    float previousMoveMagnitude,
    float currentMoveMagnitude) noexcept;
float AdvanceHumanoidMovementYaw(
    float currentYaw,
    float targetYaw,
    float maxDelta) noexcept;
void ApplyMultiMaterialShowcasePresentationDefaults(AppRuntimeState& runtimeState);
bool BeginSkinnedAnimationBlend(
    AppRuntimeState& runtimeState,
    std::uint32_t targetModelIndex,
    float durationSeconds = 0.25f) noexcept;
float AdvanceSkinnedAnimationBlend(
    AppRuntimeState& runtimeState,
    float deltaTime) noexcept;
void CompleteSkinnedAnimationBlend(AppRuntimeState& runtimeState) noexcept;
void CancelSkinnedAnimationBlend(AppRuntimeState& runtimeState) noexcept;
bool ShouldAdvancePreviewRuntime(
    bool editorRuntimeAdvance,
    bool submissionShowcaseEnabled) noexcept;

void ApplyEnvironmentRuntimeConfig(AppRuntimeState& runtimeState);
void ApplyEnvironmentRuntimeConfig(AppVfxRuntimeState& runtimeState);

std::string ParseRailCourseArguments(std::int32_t count,const wchar_t* const* args);
std::string ResolveRailCoursePathFromCommandLine();
bool IsCrystalCavernDemoMode();
bool IsCrystalCavernShieldPreviewMode();
