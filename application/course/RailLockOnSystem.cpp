#include <cstdint>
#include "RailLockOnSystem.h"
#include "GameplaySettingsValidation.h"

#include "../diagnostics/DebugDrawSystem.h"

#include <algorithm>
#include <cmath>

// ロック数、判定距離、照準補助や演出に使う設定値が有効かを確認する。
bool RailLockSettings::Validate(std::string* errorMessage) const {
    using namespace gameplay::settings;
    const bool valid = maxLocks >= 1 && maxLocks <= 64 &&
        lockVfxMaxConcurrentShots >= 1 && lockVfxMaxConcurrentShots <= 256 &&
        NonNegative({minForwardDistance, maxForwardDistance, enemyScreenRadius,
            obstacleScreenRadius, assistRadius, reticleKeyboardSpeed, reticleGamepadSpeed,
            releaseDamage, lockVfxTravelDurationMin, lockVfxTravelDurationMax,
            lockVfxVisualScaleMin, lockVfxVisualScaleMax, lockVfxVisualScalePerDistance,
            lockVfxImpactScaleMin, lockVfxImpactScaleMax, lockVfxImpactScalePerDistance,
            lockVfxReleaseShotInterval, lockPriorityReticleWeight, lockPriorityCenterWeight,
            lockPriorityForwardThreatWeight, lockPriorityAnchorWeight, lockPriorityEnemyBonus,
            lockPriorityObstacleBonus, lockPriorityDistanceTieBreak, lockLineOfSightObstaclePadding,
            lockAimMagnetRadius, lockAimMaxPullSpeed, lockAimDeadZone, lockAimReticleIntentWeight,
            lockAimCenterIntentWeight, lockAimForwardIntentWeight, lockHudScale, lockHudSafeArea,
            lockHudReticleGlowScale, lockHudReleaseFlash}) &&
        maxForwardDistance > minForwardDistance &&
        lockVfxTravelDurationMax >= lockVfxTravelDurationMin &&
        InRange(lockVfxTravelDistanceDivisor, 0.01f, 100000.0f) &&
        lockVfxVisualScaleMin > 0.0f && lockVfxVisualScaleMax >= lockVfxVisualScaleMin &&
        lockVfxImpactScaleMin > 0.0f && lockVfxImpactScaleMax >= lockVfxImpactScaleMin &&
        InRange(lockVfxMuzzleForwardOffset, -100000.0f, 100000.0f) &&
        UnitInterval({lockAimMagnetStrength, lockAimTargetBlend, lockHudOpacity, lockHudTargetScoreAlpha});
    return Result(valid, errorMessage,
        "Lock settings require bounded counts, ordered distance/visual ranges and finite strengths in [0,1].");
}

// ロック設定を検証して反映し、保持中のロック数を新しい上限に合わせる。
bool RailLockOnSystem::Configure(const RailLockSettings& settings, std::string* errorMessage) {
    if (!settings.Validate(errorMessage)) return false;
    settings_ = settings;
    // 上限を縮めても、すでに持っているロックが上限を超えないよう所有者が調整する。
    resolver_.LimitTokenCapacity(static_cast<size_t>(settings_.maxLocks));
    debugFrame_.tokens = resolver_.Tokens();
    debugFrame_.acquiredTokens = resolver_.AcceptedTokensThisFrame();
    debugFrame_.acceptedThisFrame = resolver_.AcceptedThisFrame();
    return true;
}

// 照準補助の設定を検証して反映し、無効化時には補助状態を初期化する。
bool RailLockOnSystem::ConfigureAimAssist(
    const RailAimAssistSettings& settings, std::string* errorMessage) {
    if (!settings.Validate(errorMessage)) return false;
    if (aimAssistSettings_.enabled && !settings.enabled) aimAssist_.Reset();
    aimAssistSettings_ = settings;
    return true;
}

// 照準、照準補助、取得済みロック、およびフレームの記録を初期化する。
void RailLockOnSystem::Reset() {
    reticle_.Reset();
    aimAssist_.Reset();
    resolver_.Reset();
    debugFrame_ = {};
    lastRelease_ = {};
    elapsedTimeSeconds_ = 0.0f;
}

// ゲームプレイへの切り替えに備え、ロック取得を止めた状態で照準を更新する。
void RailLockOnSystem::PrepareReticleForGameplay(const RailLockOnFrameInput& input, bool allowAim) {
    if (!allowAim) reticle_.Reset();
    RailReticleFrameInput neutral{};
    neutral.hwnd = allowAim ? input.hwnd : nullptr;
    neutral.deltaTime = allowAim ? input.deltaTimeSeconds : 0.0f;
    neutral.viewportWidth = input.viewportWidth;
    neutral.viewportHeight = input.viewportHeight;
    neutral.hasCursorPosition = true;
    neutral.cursorPosition = {float(input.viewportWidth)*0.5f,float(input.viewportHeight)*0.5f};
    if (allowAim) {
        neutral.hasCursorPosition = input.hasCursorPosition;
        neutral.cursorPosition = input.cursorPosition;
        neutral.gamepadConnected = input.gamepadConnected;
        neutral.gamepadAim = input.gamepadAim;
        neutral.gamepadActionActive = input.gamepadActionActive;
        neutral.mouseKeyboardActionActive = input.mouseKeyboardActionActive;
    }
    neutral.hasLockHeldOverride = true;
    neutral.lockHeldOverride = false;
    neutral.keyboardDirectionalAimEnabled = false;
    neutral.gameplayViewProjection = input.gameplayViewProjection;
    neutral.gameplayCameraPosition = input.gameplayCameraPosition;
    neutral.aimRayMaxDistance = input.aimRayMaxDistance;
    neutral.settings = settings_;
    reticle_.Update(neutral);
    debugFrame_.reticle = reticle_.State();
}

// 対象収集、照準更新、ロック判定を順に進め、入力を離したときのロックを取り出す。
void RailLockOnSystem::Update(const RailLockOnFrameInput& input) {
    elapsedTimeSeconds_ += (std::max)(0.0f, input.deltaTimeSeconds);

    RailTargetRegistryFrameInput registryInput{};
    registryInput.spawnRuntime = input.spawnRuntime;
    registryInput.railPath = input.railPath;
    registryInput.playerDistance = input.playerDistance;
    registryInput.settings = settings_;
    registryInput.cameraPosition = input.gameplayCameraPosition;
    registryInput.viewRelativeTargeting = input.viewRelativeTargeting;
    registryInput.viewForward = input.viewForward;
    registryInput.visualOcclusion = input.visualOcclusion;
    // ゲームパッドの照準補助とロック取得の両方で、今フレームのアンカー一覧を使う。
    registry_.Build(registryInput);

    // 操作入力と今フレームのロック点を渡し、照準の前回と今回の位置を更新する。
    RailReticleFrameInput reticleInput{};
    reticleInput.hwnd = input.hwnd;
    reticleInput.deltaTime = input.deltaTimeSeconds;
    reticleInput.viewportWidth = input.viewportWidth;
    reticleInput.viewportHeight = input.viewportHeight;
    reticleInput.hasCursorPosition = input.hasCursorPosition;
    reticleInput.cursorPosition = input.cursorPosition;
    reticleInput.hasLockHeldOverride=input.hasLockHeldOverride;
    reticleInput.lockHeldOverride=input.lockHeldOverride;
    reticleInput.anchors = &registry_.Anchors();
    reticleInput.gameplayViewProjection = input.gameplayViewProjection;
    reticleInput.gameplayCameraPosition = input.gameplayCameraPosition;
    reticleInput.aimRayMaxDistance = input.aimRayMaxDistance;
    reticleInput.gamepadConnected = input.gamepadConnected;
    reticleInput.gamepadAim = input.gamepadAim;
    reticleInput.gamepadActionActive = input.gamepadActionActive;
    reticleInput.mouseKeyboardActionActive = input.mouseKeyboardActionActive;
    reticleInput.gamepadLockHeld = input.gamepadLockHeld;
    reticleInput.keyboardDirectionalAimEnabled =
        input.keyboardDirectionalAimEnabled;
    reticleInput.shiftLockEnabled = input.shiftLockEnabled;
    reticleInput.aimFrictionScale = aimAssist_.Frame().inputFrictionScale;
    reticleInput.settings = settings_;
    reticle_.Update(reticleInput);

    // 照準レイの補正とワールド内の命中点の照会に、同じシーン情報を渡す。
    RailWorldRaycastInput raycastInput{};
    raycastInput.railPath = input.railPath;
    raycastInput.spawnRuntime = input.spawnRuntime;
    raycastInput.course = input.course;
    raycastInput.terrainSettings = input.terrainSettings;
    raycastInput.terrainEdits = input.terrainEdits;
    raycastInput.terrainPreview = input.terrainPreview;
    raycastInput.playerDistance = input.playerDistance;

    // 照準の速度と操作デバイスを使って、ワールド空間の照準レイを補正する。
    const ge3::Vector2 reticleVelocity = reticle_.State().velocity;
    RailAimAssistFrameInput aimAssistInput{};
    aimAssistInput.rawAim = &reticle_.State().aim;
    aimAssistInput.anchors = &registry_.Anchors();
    aimAssistInput.visibilityQuery = &raycastInput;
    aimAssistInput.inputDevice = reticle_.InputDeviceState().activeDevice;
    aimAssistInput.settings = aimAssistSettings_;
    aimAssistInput.deltaTime = input.deltaTimeSeconds;
    aimAssistInput.reticleSpeedPixelsPerSecond = std::sqrt(
        reticleVelocity.x * reticleVelocity.x + reticleVelocity.y * reticleVelocity.y);
    aimAssistInput.enabled = input.aimAssistEnabled;
    aimAssistInput.lockModeActive = reticle_.State().lockHeld;
    aimAssist_.Update(aimAssistInput);
    reticle_.SetAim(aimAssist_.AssistedAim());

    // 補正後のレイでワールドの命中点を調べ、照準状態に保存する。
    raycastInput.aim = &reticle_.State().aim;
    reticle_.ApplyAimHit(RailWorldRaycast::Query(raycastInput));

    // ロック取得の線分判定には、照準の前回と今回の画面座標を使う。
    RailLockResolverFrameInput resolverInput{};
    resolverInput.anchors = &registry_.Anchors();
    resolverInput.reticle = &reticle_.State();
    resolverInput.viewProjection = input.gameplayViewProjection;
    resolverInput.viewportWidth = input.viewportWidth;
    resolverInput.viewportHeight = input.viewportHeight;
    resolverInput.elapsedTime = elapsedTimeSeconds_;
    resolverInput.settings = settings_;
    resolver_.Update(resolverInput);

    // 判定後に、解除時点で有効なロックを発射側へ渡す。
    lastRelease_ = {};
    if (input.cancelLock) {
        resolver_.Reset();
    } else if (reticle_.State().lockReleased && !resolver_.Tokens().empty()) {
        lastRelease_.releaseTime = elapsedTimeSeconds_;
        lastRelease_.tokens = resolver_.ConsumeTokens();
    }

    // 今フレームの候補と取得・解除の結果をデバッグ表示用にまとめる。
    debugFrame_.candidates = resolver_.Candidates();
    debugFrame_.tokens = resolver_.Tokens();
    debugFrame_.acquiredTokens = resolver_.AcceptedTokensThisFrame();
    debugFrame_.releasedTokens = lastRelease_.tokens;
    debugFrame_.reticle = reticle_.State();
    debugFrame_.elapsedTime = elapsedTimeSeconds_;
    debugFrame_.anchorCount = static_cast<std::int32_t>(registry_.Anchors().size());
    debugFrame_.acceptedThisFrame = resolver_.AcceptedThisFrame();
    debugFrame_.releasedThisFrame = static_cast<std::int32_t>(lastRelease_.tokens.size());
}

// 照準レイ、補助対象、ロック候補をデバッグ描画に追加する。
void RailLockOnSystem::AppendDebugDraw(ge3::debug::DebugDrawSystem& debugDraw) const {
    const RailAimState& aim = reticle_.State().aim;
    if (aim.valid) {
        const ge3::Vector4 rayColor = aim.hasWorldHit
            ? ge3::Vector4{1.0f, 0.32f, 0.12f, 0.92f}
            : ge3::Vector4{0.24f, 0.72f, 1.0f, 0.56f};
        debugDraw.AddLine(aim.worldRayOrigin, aim.worldAimPoint, rayColor);
        debugDraw.AddPoint(aim.worldAimPoint, aim.hasWorldHit ? 0.55f : 0.24f, rayColor);
        if (aim.hasWorldHit) {
            debugDraw.AddLine(
                aim.worldAimPoint, {
                    aim.worldAimPoint.x + aim.worldAimNormal.x * 2.0f,
                    aim.worldAimPoint.y + aim.worldAimNormal.y * 2.0f,
                    aim.worldAimPoint.z + aim.worldAimNormal.z * 2.0f}, {0.25f, 1.0f, 0.42f, 0.92f});
        }
    }

    const RailAimAssistFrame& assist = aimAssist_.Frame();
    if (assist.active) {
        debugDraw.AddLine(
            assist.rawAim.worldRayOrigin, {
                assist.rawAim.worldRayOrigin.x +
                    assist.rawAim.worldRayDirection.x * assist.rawAim.maxDistance,
                assist.rawAim.worldRayOrigin.y +
                    assist.rawAim.worldRayDirection.y * assist.rawAim.maxDistance,
                assist.rawAim.worldRayOrigin.z +
                    assist.rawAim.worldRayDirection.z * assist.rawAim.maxDistance}, {0.35f, 0.55f, 1.0f, 0.28f});
        debugDraw.AddPoint(
            assist.targetWorldPosition,
            0.8f, {1.0f, 0.82f, 0.18f, 0.95f});
    }

    for (const RailLockCandidate& candidate : debugFrame_.candidates) {
        ge3::Vector4 color{0.25f, 0.65f, 1.0f, 0.75f};
        if (candidate.lockable) {
            color = {0.1f, 1.0f, 0.45f, 1.0f};
        } else if (candidate.rejectReason == RailLockRejectReason::kAlreadyLocked) {
            color = {1.0f, 0.86f, 0.2f, 1.0f};
        } else if (candidate.rejectReason != RailLockRejectReason::kNotSwept &&
                   candidate.rejectReason != RailLockRejectReason::kLockModeInactive) {
            color = {1.0f, 0.25f, 0.18f, 0.75f};
        }
        debugDraw.AddPoint(candidate.anchor.worldPosition, 1.1f, color);
        debugDraw.AddCircle(
            candidate.anchor.worldPosition, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f},
            1.5f,
            color,
            20);
    }
}
