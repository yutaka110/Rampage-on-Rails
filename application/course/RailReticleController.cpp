#include "RailReticleController.h"

#include "RailAimState.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace {

// 指定した仮想キーが現在押されているかを調べる。
bool KeyDown(int virtualKey) {
    return (GetAsyncKeyState(virtualKey) & 0x8000) != 0;
}

// 負方向と正方向のボタン入力を1つの軸入力にまとめる。
float AxisValue(bool negative, bool positive) {
    return (positive ? 1.0f : 0.0f) - (negative ? 1.0f : 0.0f);
}

// 照準位置をビューポートのピクセル範囲内に収める。
Vector2 ClampToViewport(Vector2 value, uint32_t width, uint32_t height) {
    const float maxX = width > 0 ? static_cast<float>(width - 1u) : 0.0f;
    const float maxY = height > 0 ? static_cast<float>(height - 1u) : 0.0f;
    value.x = (std::clamp)(value.x, 0.0f, maxX);
    value.y = (std::clamp)(value.y, 0.0f, maxY);
    return value;
}

// カーソルをウィンドウ内の座標に変換し、ビューポート内にある場合に位置を返す。
bool CursorInClient(HWND hwnd, uint32_t width, uint32_t height, Vector2& outPosition) {
    if (hwnd == nullptr || width == 0 || height == 0) {
        return false;
    }
    POINT cursor{};
    if (!GetCursorPos(&cursor) || !ScreenToClient(hwnd, &cursor)) {
        return false;
    }
    if (cursor.x < 0 || cursor.y < 0 ||
        cursor.x >= static_cast<LONG>(width) ||
        cursor.y >= static_cast<LONG>(height)) {
        return false;
    }
    outPosition = {static_cast<float>(cursor.x), static_cast<float>(cursor.y)};
    return true;
}

// 補助のスコアや強さに使う値を0～1に収める。
float Clamp01(float value) {
    return (std::clamp)(value, 0.0f, 1.0f);
}

// 画面上の2点間の直線距離を求める。
float Distance(Vector2 a, Vector2 b) {
    const float dx = a.x - b.x;
    const float dy = a.y - b.y;
    return std::sqrt(dx * dx + dy * dy);
}

// 指定範囲内での値の位置を0～1に正規化し、範囲が狭すぎる場合は0を返す。
float SafeRange01(float value, float minValue, float maxValue) {
    const float range = maxValue - minValue;
    if (range <= 0.0001f) {
        return 0.0f;
    }
    return Clamp01((value - minValue) / range);
}

// 引き寄せ量の上限内で照準を対象へ動かし、対象の位置で止める。
Vector2 PullToward(Vector2 current, Vector2 target, float pullPixels) {
    const float dx = target.x - current.x;
    const float dy = target.y - current.y;
    const float distance = std::sqrt(dx * dx + dy * dy);
    if (distance <= 0.0001f || pullPixels <= 0.0f) {
        return current;
    }
    const float amount = (std::min)(pullPixels, distance);
    const float invDistance = 1.0f / distance;
    return {
        current.x + dx * invDistance * amount,
        current.y + dy * invDistance * amount,
    };
}
} // 無名名前空間の終わり

// 照準の状態と入力機器の判定、カーソルの追跡情報を初期化する。
void RailReticleController::Reset() {
    state_ = {};
    inputDeviceRouter_.Reset();
    previousRawPointerPosition_ = {};
    rawPointerInitialized_ = false;
}

// 入力を反映して照準の前回・今回位置、ロック入力の状態、照準レイを更新する。
void RailReticleController::Update(const RailReticleFrameInput& input) {
    const float width = static_cast<float>(input.viewportWidth);
    const float height = static_cast<float>(input.viewportHeight);
    if (!state_.initialized) {
        state_.currentScreenPosition = {width * 0.5f, height * 0.5f};
        state_.initialized = true;
    }

    const bool wasHeld = state_.lockHeld;

    // 入力や照準補助で今回位置を更新する前に、線分の始点を保存する。
    state_.previousScreenPosition = state_.currentScreenPosition;
    state_.aimFeelActive = false;
    state_.aimFeelStrength = 0.0f;
    state_.aimFeelPullPixels = 0.0f;
    state_.aimFeelTargetScore = 0.0f;

    Vector2 next = state_.currentScreenPosition;
    Vector2 cursor{};
    bool hasPointerSample = false;
    // 渡されたカーソル位置を優先し、指定がなければウィンドウから取得する。
    if (input.hasCursorPosition) {
        cursor = input.cursorPosition;
        hasPointerSample = true;
    } else if (CursorInClient(input.hwnd, input.viewportWidth, input.viewportHeight, cursor)) {
        hasPointerSample = true;
    }

    const float xAxis = !input.keyboardDirectionalAimEnabled
        ? 0.0f
        : (input.hasKeyboardAimOverride
            ? (std::clamp)(input.keyboardAimOverride.x, -1.0f, 1.0f)
            : AxisValue(
                KeyDown('A') || KeyDown(VK_LEFT),
                KeyDown('D') || KeyDown(VK_RIGHT)));
    const float yAxis = !input.keyboardDirectionalAimEnabled
        ? 0.0f
        : (input.hasKeyboardAimOverride
            ? (std::clamp)(input.keyboardAimOverride.y, -1.0f, 1.0f)
            : AxisValue(
                KeyDown('W') || KeyDown(VK_UP),
                KeyDown('S') || KeyDown(VK_DOWN)));
    const float axisLength = std::sqrt(xAxis * xAxis + yAxis * yAxis);
    Vector2 mouseDelta{};
    bool initialPointerSample = false;
    if (hasPointerSample) {
        cursor = ClampToViewport(cursor, input.viewportWidth, input.viewportHeight);
        if (rawPointerInitialized_) {
            mouseDelta = {
                cursor.x - previousRawPointerPosition_.x,
                cursor.y - previousRawPointerPosition_.y};
        } else {
            previousRawPointerPosition_ = cursor;
            rawPointerInitialized_ = true;
            initialPointerSample = true;
        }
        previousRawPointerPosition_ = cursor;
    }

    AimInputDeviceRouterInput routerInput{};
    routerInput.deltaTime = input.deltaTime;
    routerInput.mouseDeltaPixels = mouseDelta;
    routerInput.keyboardAimActive = axisLength > 0.0001f;
    routerInput.gamepadConnected = input.gamepadConnected;
    routerInput.gamepadAim = input.gamepadAim;
    inputDeviceRouter_.Update(routerInput);

    const bool currentLockHeld = input.hasLockHeldOverride
        ? input.lockHeldOverride
        : ((input.shiftLockEnabled &&
            (KeyDown(VK_LSHIFT) || KeyDown(VK_RSHIFT))) ||
           KeyDown(VK_RBUTTON));
    const float frictionScale = currentLockHeld
        ? 1.0f
        : (std::clamp)(input.aimFrictionScale, 0.15f, 1.0f);
    state_.appliedAimFrictionScale = frictionScale;
    const RailAimAssistInputDevice activeDevice =
        inputDeviceRouter_.State().activeDevice;
    if (initialPointerSample &&
        activeDevice == RailAimAssistInputDevice::MouseKeyboard) {
        next = cursor;
    } else if (activeDevice == RailAimAssistInputDevice::MouseKeyboard) {
        next.x += mouseDelta.x * frictionScale;
        next.y += mouseDelta.y * frictionScale;
    }

    if (axisLength > 0.0001f &&
        activeDevice == RailAimAssistInputDevice::MouseKeyboard) {
        const float invLength = 1.0f / axisLength;
        const float move = input.settings.reticleKeyboardSpeed *
            (std::max)(0.0f, input.deltaTime) * frictionScale;
        next.x += xAxis * invLength * move;
        next.y += yAxis * invLength * move;
    }
    if (activeDevice == RailAimAssistInputDevice::Gamepad &&
        input.gamepadConnected) {
        const float move = input.settings.reticleGamepadSpeed *
            (std::max)(0.0f, input.deltaTime) * frictionScale;
        next.x += input.gamepadAim.x * move;
        next.y -= input.gamepadAim.y * move;
    }

    // マウスでロック中は、画面に見えているカーソルに照準を合わせる。
    // カーソルを持たないゲームパッドでは、対象方向への吸着を使える。
    if (currentLockHeld &&
        activeDevice == RailAimAssistInputDevice::MouseKeyboard &&
        hasPointerSample) {
        next = cursor;
    }

    next = ClampToViewport(next, input.viewportWidth, input.viewportHeight);
    // 前回と今回の押下状態から、押した瞬間と離した瞬間を求める。
    state_.lockHeld = currentLockHeld;
    state_.lockPressed = state_.lockHeld && !wasHeld;
    state_.lockReleased = !state_.lockHeld && wasHeld;

    // ゲームパッドでロック中は、条件を満たす対象へ画面上の照準を引き寄せる。
    if (state_.lockHeld &&
        activeDevice == RailAimAssistInputDevice::Gamepad &&
        input.settings.lockAimFeelEnabled &&
        input.anchors != nullptr &&
        input.gameplayViewProjection != nullptr &&
        input.viewportWidth > 0 &&
        input.viewportHeight > 0) {
        const Vector2 screenCenter{
            static_cast<float>(input.viewportWidth) * 0.5f,
            static_cast<float>(input.viewportHeight) * 0.5f};
        const float halfDiagonal = (std::max)(
            1.0f,
            std::sqrt(screenCenter.x * screenCenter.x + screenCenter.y * screenCenter.y));
        const float dt = (std::max)(input.deltaTime, 0.0f);
        const float intentTotal = (std::max)(
            0.0001f,
            input.settings.lockAimReticleIntentWeight +
                input.settings.lockAimCenterIntentWeight +
                input.settings.lockAimForwardIntentWeight +
                input.settings.lockPriorityAnchorWeight * 0.20f);

        Vector2 bestTarget{};
        float bestDistance = 0.0f;
        float bestScore = -(std::numeric_limits<float>::max)();
        bool hasBest = false;

        for (const RailLockAnchor& anchor : *input.anchors) {
            if (anchor.forwardDistance < input.settings.minForwardDistance ||
                anchor.forwardDistance > input.settings.maxForwardDistance) {
                continue;
            }

            const RailAimScreenProjection projected = ProjectRailAimPointToScreen(
                anchor.worldPosition,
                *input.gameplayViewProjection,
                input.viewportWidth,
                input.viewportHeight);
            if (projected.behind || projected.depth < 0.0f || projected.depth > 1.0f) {
                continue;
            }

            const float magnetRadius =
                (std::max)(1.0f, anchor.screenRadius + input.settings.assistRadius + input.settings.lockAimMagnetRadius);
            const float reticleDistance = Distance(next, projected.screen);
            if (reticleDistance > magnetRadius) {
                continue;
            }

            const float reticleScore = 1.0f - Clamp01(reticleDistance / magnetRadius);
            const float centerScore = 1.0f - Clamp01(Distance(projected.screen, screenCenter) / halfDiagonal);
            const float forwardScore =
                1.0f - SafeRange01(anchor.forwardDistance, input.settings.minForwardDistance, input.settings.maxForwardDistance);
            const float anchorScore = Clamp01(anchor.priority);
            const float score =
                (reticleScore * input.settings.lockAimReticleIntentWeight +
                 centerScore * input.settings.lockAimCenterIntentWeight +
                 forwardScore * input.settings.lockAimForwardIntentWeight +
                 anchorScore * input.settings.lockPriorityAnchorWeight * 0.20f) /
                intentTotal;

            if (!hasBest || score > bestScore) {
                hasBest = true;
                bestScore = score;
                bestTarget = projected.screen;
                bestDistance = reticleDistance;
            }
        }

        if (hasBest && bestDistance > input.settings.lockAimDeadZone) {
            const float normalizedScore = Clamp01(bestScore);
            const float strength = normalizedScore * input.settings.lockAimMagnetStrength;
            const float pullByFeel =
                (bestDistance - input.settings.lockAimDeadZone) *
                strength *
                input.settings.lockAimTargetBlend;
            const float pullBySpeed = input.settings.lockAimMaxPullSpeed * dt;
            const float pullPixels = (std::max)(0.0f, (std::min)(pullByFeel, pullBySpeed));
            next = PullToward(next, bestTarget, pullPixels);
            next = ClampToViewport(next, input.viewportWidth, input.viewportHeight);
            state_.aimFeelActive = pullPixels > 0.0001f;
            state_.aimFeelTargetScreenPosition = bestTarget;
            state_.aimFeelStrength = strength;
            state_.aimFeelPullPixels = pullPixels;
            state_.aimFeelTargetScore = normalizedScore;
        }
    }

    const float dt = (std::max)(input.deltaTime, 0.0001f);
    state_.velocity = {
        (next.x - state_.currentScreenPosition.x) / dt,
        (next.y - state_.currentScreenPosition.y) / dt,
    };
    // 入力と照準補助を反映した位置を、線分の終点として保存する。
    state_.currentScreenPosition = next;

    // 確定した画面位置から、ワールド空間の照準レイを作る。
    state_.aim = {};
    if (input.gameplayViewProjection != nullptr) {
        RailAimRayBuildInput aimInput{};
        aimInput.pixelPosition = state_.currentScreenPosition;
        aimInput.viewportWidth = input.viewportWidth;
        aimInput.viewportHeight = input.viewportHeight;
        aimInput.gameplayViewProjection = *input.gameplayViewProjection;
        aimInput.gameplayCameraPosition = input.gameplayCameraPosition;
        aimInput.maxDistance = input.aimRayMaxDistance;
        state_.aim = BuildRailAimState(aimInput);
    }
}

