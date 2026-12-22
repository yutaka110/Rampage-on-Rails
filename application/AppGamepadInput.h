#pragma once

#include <cstdint>

struct AppGamepadStick {
    float x = 0.0f;
    float y = 0.0f;
    float magnitude = 0.0f;
};

struct AppGamepadFrame {
    bool connected = false;
    bool justConnected = false;
    bool justDisconnected = false;
    uint32_t controllerIndex = UINT32_MAX;
    AppGamepadStick leftStick{};
    AppGamepadStick rightStick{};
    bool aPressed = false;
    bool xPressed = false;
    bool bPressed = false;
    bool yPressed = false;
    bool upPressed = false;
    bool downPressed = false;
    bool menuPressed = false;
    bool brakeHeld = false;
    bool boostHeld = false;
    bool primaryHeld = false;
    bool primaryPressed = false;
    bool primaryReleased = false;
    bool lockHeld = false;
    bool lockCancelled = false;
    bool buttonActivity = false;
};

class AppGamepadInput final {
public:
    [[nodiscard]] AppGamepadFrame Poll() noexcept;

    [[nodiscard]] static AppGamepadStick ApplyRadialDeadZone(
        int16_t x,
        int16_t y,
        int16_t deadZone) noexcept;

    [[nodiscard]] static AppGamepadStick ClampUnitCircle(
        float x,
        float y) noexcept;

    [[nodiscard]] static bool SetVibration(
        uint32_t controllerIndex,
        float lowFrequencyMotor,
        float highFrequencyMotor) noexcept;

private:
    uint32_t activeControllerIndex_ = UINT32_MAX;
    uint16_t previousButtons_ = 0;
    bool wasConnected_ = false;
    bool triggerArmed_[2]{};
    bool triggerHeld_[2]{};
};
