#include "input/DirectInputKeyboard.h"
#include <cassert>

namespace ge3::input {

bool DirectInputKeyboard::Initialize(HINSTANCE instance, HWND window) {
    window_ = window;

    HRESULT result = DirectInput8Create(
        instance, DIRECTINPUT_VERSION, IID_IDirectInput8,
        reinterpret_cast<void**>(directInput_.GetAddressOf()), nullptr);
    if (FAILED(result) || !directInput_) return false;

    result = directInput_->CreateDevice(GUID_SysKeyboard, keyboard_.GetAddressOf(), nullptr);
    if (FAILED(result) || !keyboard_) {
        directInput_.Reset();
        return false;
    }

    // 標準キーボードデータフォーマット
    result = keyboard_->SetDataFormat(&c_dfDIKeyboard);
    if (FAILED(result)) {
        Finalize();
        return false;
    }

    // 協調レベル：フォアグラウンド / 非独占 / WinKey無効（Alt+Tab等は可）
    result = keyboard_->SetCooperativeLevel(
        window_, DISCL_FOREGROUND | DISCL_NONEXCLUSIVE | DISCL_NOWINKEY);
    if (FAILED(result)) {
        Finalize();
        return false;
    }

    // 初回 Acquire
    AcquireIfNeeded();

    // 初期状態クリア
    currentKeyStates_.fill(0);
    previousKeyStates_.fill(0);
    return true;
}

void DirectInputKeyboard::Finalize() {
    if (keyboard_) {
        keyboard_->Unacquire();
        keyboard_.Reset();
    }
    directInput_.Reset();
}

bool DirectInputKeyboard::AcquireIfNeeded() {
    if (!keyboard_) return false;
    HRESULT result = keyboard_->Acquire();
    if (SUCCEEDED(result)) return true;

    // フォーカス喪失等で失敗しても、次回以降のUpdateで再挑戦
    return false;
}

void DirectInputKeyboard::Update() {
    if (!keyboard_) return;

    // 前フレームを保存
    previousKeyStates_ = currentKeyStates_;

    // 取得（ロストしていたら再Acquire）
    HRESULT result = keyboard_->GetDeviceState(static_cast<DWORD>(currentKeyStates_.size()), currentKeyStates_.data());
    if (FAILED(result)) {
        // デバイスロスト/未取得なら取り直し
        if (result == DIERR_INPUTLOST || result == DIERR_NOTACQUIRED) {
            if (AcquireIfNeeded()) {
                result = keyboard_->GetDeviceState(static_cast<DWORD>(currentKeyStates_.size()), currentKeyStates_.data());
                if (FAILED(result)) {
                    // まだ取れない場合はすべて0とみなす
                    currentKeyStates_.fill(0);
                }
            }
            else {
                currentKeyStates_.fill(0);
            }
        }
        else {
            // それ以外の失敗も安全側で0
            currentKeyStates_.fill(0);
        }
    }
}

} // namespace ge3::input
