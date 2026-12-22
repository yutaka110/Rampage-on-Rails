#pragma once

#include <optional>

#include "RailAimAssistSystem.h"
#include "RailLockResolver.h"
#include "RailReticleController.h"
#include "RailTargetRegistry.h"
#include "RailWorldRaycast.h"

namespace ge3::debug {
class DebugDrawSystem;
}

struct RailLockOnFrameInput {
    HWND hwnd = nullptr;
    float deltaTimeSeconds = 0.016f;
    float playerDistance = 0.0f;
    uint32_t viewportWidth = 0;
    uint32_t viewportHeight = 0;
    bool hasCursorPosition = false;
    ge3::Vector2 cursorPosition{};
    // 呼び出し側がロック入力を指定する場合に使う。指定がなければキーや右ボタンを読む。
    bool hasLockHeldOverride=false;
    bool lockHeldOverride=false;
    const ge3::Matrix4x4* gameplayViewProjection = nullptr;
    const RailPath* railPath = nullptr;
    const CourseSpawnRuntime* spawnRuntime = nullptr;
    const CourseAsset* course = nullptr;
    const TerrainGenerationSettings* terrainSettings = nullptr;
    const TerrainEditLayer* terrainEdits = nullptr;
    const TerrainEditLayer* terrainPreview = nullptr;
    ge3::Vector3 gameplayCameraPosition{};
    bool viewRelativeTargeting = false;
    ge3::Vector3 viewForward{0, 0, 1};
    float aimRayMaxDistance = 120.0f;
    bool gamepadConnected = false;
    ge3::Vector2 gamepadAim{};
    bool keyboardDirectionalAimEnabled = true;
    bool shiftLockEnabled = true;
    bool aimAssistEnabled = true;
    const RailVisualOcclusion* visualOcclusion = nullptr;
    bool mouseKeyboardActionActive = false;
    bool gamepadActionActive = false;
    bool gamepadLockHeld = false;
    bool cancelLock = false;
};

class RailLockOnSystem {
public:
    void Reset();
    // ロック取得を止めた状態で照準を準備する。allowAim が有効なら照準入力を反映する。
    void PrepareReticleForGameplay(const RailLockOnFrameInput& input, bool allowAim = false);
    void Update(const RailLockOnFrameInput& input);
    void AppendDebugDraw(ge3::debug::DebugDrawSystem& debugDraw) const;

    const RailReticleState& Reticle() const { return reticle_.State(); }
    const RailAimState& Aim() const { return reticle_.State().aim; }
    const RailAimState& RawAim() const { return aimAssist_.RawAim(); }
    const RailAimAssistFrame& AimAssist() const { return aimAssist_.Frame(); }
    const std::vector<RailLockToken>& Tokens() const { return resolver_.Tokens(); }
    // 直近のロック判定で評価した候補。ロックが成立しなかった候補も含む。
    const std::vector<RailLockCandidate>& Candidates() const { return resolver_.Candidates(); }
    std::optional<ge3::Vector2> AcquiredScreenPositionThisFrame() const {
        return resolver_.AcquiredScreenPositionThisFrame();
    }
    // 直近の通常更新で解除時に取り出したロック。通常更新ごとに作り直す。
    const RailLockRelease& LastRelease() const { return lastRelease_; }
    const RailLockDebugFrame& DebugFrame() const { return debugFrame_; }
    const RailLockSettings& Settings() const { return settings_; }
    bool Configure(const RailLockSettings& settings, std::string* errorMessage = nullptr);
    const RailAimAssistSettings& AimAssistSettings() const { return aimAssistSettings_; }
    bool ConfigureAimAssist(const RailAimAssistSettings& settings, std::string* errorMessage = nullptr);
    const AimInputDeviceRouterState& AimInputDevice() const {
        return reticle_.InputDeviceState();
    }

private:
    RailLockSettings settings_{};
    RailAimAssistSettings aimAssistSettings_{};
    RailReticleController reticle_;
    RailAimAssistSystem aimAssist_;
    RailTargetRegistry registry_;
    RailLockResolver resolver_;
    RailLockDebugFrame debugFrame_{};
    RailLockRelease lastRelease_{};
    float elapsedTimeSeconds_ = 0.0f;
};
