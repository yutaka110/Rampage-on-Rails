#pragma once

#include <cstdint>

#include "RailAimAssistSystem.h"
#include "utils/math/Vector.h"

struct AimInputDeviceRouterSettings {
    float mouseMovementThresholdPixels = 0.35f;
    float mouseStrongTakeoverPixels = 1.5f;
    float gamepadActivityThreshold = 0.12f;
    float gamepadStrongTakeoverThreshold = 0.35f;
};

struct AimInputDeviceRouterInput {
    float deltaTime = 0.016f;
    ge3::Vector2 mouseDeltaPixels{};
    bool keyboardAimActive = false;
    bool gamepadConnected = false;
    ge3::Vector2 gamepadAim{};
    AimInputDeviceRouterSettings settings{};
    bool gamepadActionActive = false;
};

struct AimInputDeviceRouterState {
    RailAimAssistInputDevice activeDevice =
        RailAimAssistInputDevice::kMouseKeyboard;
    float mouseMagnitudePixels = 0.0f;
    float gamepadMagnitude = 0.0f;
    float activeDeviceSeconds = 0.0f;
    uint64_t switchRevision = 0;
    bool mouseKeyboardActive = false;
    bool gamepadActive = false;
    bool switchedThisFrame = false;
};

// 意図的に操作された照準入力を選び、マウスのノイズやスティックの微動で切り替わるのを防ぐ。
class AimInputDeviceRouter {
public:
    void Reset(
        RailAimAssistInputDevice initialDevice =
            RailAimAssistInputDevice::kMouseKeyboard);
    void Update(const AimInputDeviceRouterInput& input);

    const AimInputDeviceRouterState& State() const { return state_; }

private:
    AimInputDeviceRouterState state_{};
};
