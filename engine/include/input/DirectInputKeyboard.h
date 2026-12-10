#pragma once

#include <cstdint>
#define DIRECTINPUT_VERSION 0x0800
#include <dinput.h>
#include <array>
#include <windows.h>
#include <wrl/client.h>

namespace ge3::input {

class DirectInputKeyboard {
public:
    // 初期化 / 破棄
    bool Initialize(HINSTANCE instance, HWND window);
    void Finalize();

    // 毎フレーム更新（押下状態の取得 & ロスト時再取得）
    void Update();

    // クエリ
    bool IsPressed(std::int32_t scanCode) const { return currentKeyStates_[scanCode] != 0; }
    bool IsTriggered(std::int32_t scanCode) const { return currentKeyStates_[scanCode] && !previousKeyStates_[scanCode]; }
    bool IsReleased(std::int32_t scanCode) const { return !currentKeyStates_[scanCode] && previousKeyStates_[scanCode]; }

    // 生の配列（必要なら参照用）
    const unsigned char* Current() const { return currentKeyStates_.data(); }
    const unsigned char* Previous() const { return previousKeyStates_.data(); }

private:
    bool AcquireIfNeeded();

    Microsoft::WRL::ComPtr<IDirectInput8> directInput_;
    Microsoft::WRL::ComPtr<IDirectInputDevice8> keyboard_;
    HWND                 window_ = nullptr;

    std::array<unsigned char, 256> currentKeyStates_{};
    std::array<unsigned char, 256> previousKeyStates_{};
};

} // namespace ge3::input
