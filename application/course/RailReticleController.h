#pragma once

#include <Windows.h>
#include <cstdint>

#include "AimInputDeviceRouter.h"
#include "RailLockOnTypes.h"

struct RailReticleFrameInput {
    HWND hwnd = nullptr;
    float deltaTime = 0.016f;
    uint32_t viewportWidth = 0;
    uint32_t viewportHeight = 0;
    bool hasCursorPosition = false;
    ge3::Vector2 cursorPosition{};
    // テストや呼び出し側がロック入力を指定できる。指定がなければ Win32 の入力を読む。
    bool hasLockHeldOverride = false;
    bool lockHeldOverride = false;
    // 本編で移動キーや Shift を機体操作に割り当てる場合は、照準側でそれらを無効にできる。
    bool keyboardDirectionalAimEnabled = true;
    bool hasKeyboardAimOverride = false;
    ge3::Vector2 keyboardAimOverride{};
    bool shiftLockEnabled = true;
    bool gamepadConnected = false;
    ge3::Vector2 gamepadAim{};
    float aimFrictionScale = 1.0f;
    const std::vector<RailLockAnchor>* anchors = nullptr;
    const ge3::Matrix4x4* gameplayViewProjection = nullptr;
    ge3::Vector3 gameplayCameraPosition{};
    float aimRayMaxDistance = 120.0f;
    RailLockSettings settings{};
    bool mouseKeyboardActionActive = false;
    bool gamepadActionActive = false;
    bool gamepadLockHeld = false;
};

class RailReticleController {
public:
    void Reset();
    void Update(const RailReticleFrameInput& input);
    void SetAim(const RailAimState& aim) { state_.aim = aim; }
    void ApplyAimHit(const RailAimHit& hit) { ApplyRailAimHit(state_.aim, hit); }

    const RailReticleState& State() const { return state_; }
    const AimInputDeviceRouterState& InputDeviceState() const {
        return inputDeviceRouter_.State();
    }

private:
    RailReticleState state_{};
    AimInputDeviceRouter inputDeviceRouter_{};
    ge3::Vector2 previousRawPointerPosition_{};
    bool rawPointerInitialized_ = false;
};

