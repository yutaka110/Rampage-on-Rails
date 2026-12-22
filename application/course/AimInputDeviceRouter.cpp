#include "AimInputDeviceRouter.h"

#include <algorithm>
#include <cmath>

namespace {
float Magnitude(ge3::Vector2 value) {
    const float squared = value.x * value.x + value.y * value.y;
    return std::isfinite(squared) && squared > 0.0f ? std::sqrt(squared) : 0.0f;
}
} // namespace

// 入力機器の切り替え記録を消し、指定された機器で開始する。
void AimInputDeviceRouter::Reset(RailAimAssistInputDevice initialDevice) {
    state_ = {};
    state_.activeDevice = initialDevice;
}

// 入力の強さと接続状態から、今フレームの照準に使う機器を選ぶ。
void AimInputDeviceRouter::Update(const AimInputDeviceRouterInput& input) {
    state_.switchedThisFrame = false;
    state_.mouseMagnitudePixels = Magnitude(input.mouseDeltaPixels);
    state_.gamepadMagnitude = input.gamepadConnected
        ? Magnitude(input.gamepadAim)
        : 0.0f;
    state_.mouseKeyboardActive = input.keyboardAimActive ||
        state_.mouseMagnitudePixels >=
            (std::max)(0.0f, input.settings.mouseMovementThresholdPixels);
    state_.gamepadActive = input.gamepadConnected && (input.gamepadActionActive ||
        state_.gamepadMagnitude >= (std::max)(0.0f, input.settings.gamepadActivityThreshold));

    RailAimAssistInputDevice resolved = state_.activeDevice;
    if (!input.gamepadConnected &&
        resolved == RailAimAssistInputDevice::kGamepad) {
        resolved = RailAimAssistInputDevice::kMouseKeyboard;
    } else if (state_.mouseKeyboardActive && !state_.gamepadActive) {
        resolved = RailAimAssistInputDevice::kMouseKeyboard;
    } else if (state_.gamepadActive && !state_.mouseKeyboardActive) {
        resolved = RailAimAssistInputDevice::kGamepad;
    } else if (state_.mouseKeyboardActive && state_.gamepadActive) {
        // 同時に弱い入力が来たら現在の機器を維持し、別の機器の強い操作で切り替える。
        if (resolved == RailAimAssistInputDevice::kGamepad &&
            (input.keyboardAimActive ||
             state_.mouseMagnitudePixels >= input.settings.mouseStrongTakeoverPixels)) {
            resolved = RailAimAssistInputDevice::kMouseKeyboard;
        } else if (resolved == RailAimAssistInputDevice::kMouseKeyboard &&
                   (input.gamepadActionActive || state_.gamepadMagnitude >=
                       input.settings.gamepadStrongTakeoverThreshold) &&
                   !input.keyboardAimActive) {
            resolved = RailAimAssistInputDevice::kGamepad;
        }
    }

    if (resolved != state_.activeDevice) {
        state_.activeDevice = resolved;
        state_.activeDeviceSeconds = 0.0f;
        ++state_.switchRevision;
        state_.switchedThisFrame = true;
    } else {
        state_.activeDeviceSeconds +=
            (std::clamp)(input.deltaTime, 0.0f, 0.1f);
    }
}
