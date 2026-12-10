#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "RailAimState.h"
#include "utils/math/MathUtils.h"
#include "utils/math/Vector.h"

enum class RailLockTargetKind {
    kEnemy,
    kObstacle,
    kProjectile,
    kRearPanel,
    kVeilSensor,
};

enum class RailLockRejectReason {
    kNone,
    kBehindCamera,
    kOffscreen,
    kOutOfDepth,
    kOutOfForwardRange,
    kOccluded,
    kNotSwept,
    kAlreadyLocked,
    kStackLimit,
    kLockModeInactive,
    kLockContainerFull,
};

struct RailLockTargetHandle {
    RailLockTargetKind kind = RailLockTargetKind::kEnemy;
    uint32_t actorId = 0;
    uint32_t generationId = 0;
    uint64_t projectileId = 0;
    uint8_t panelIndex = 0;
};

inline bool SameRailLockTarget(const RailLockTargetHandle& a,const RailLockTargetHandle& b) {
    return a.kind==b.kind && a.actorId==b.actorId && a.generationId==b.generationId &&
        (a.kind!=RailLockTargetKind::kProjectile || a.projectileId==b.projectileId) &&
        (a.kind!=RailLockTargetKind::kRearPanel || a.panelIndex==b.panelIndex);
}

struct RailLockAnchor {
    RailLockTargetHandle target{};
    uint32_t anchorId = 0;
    std::string label;
    ge3::Vector3 worldPosition{};
    // Resolverが投影したロック点。ビューポート左上を原点とするピクセル座標。
    ge3::Vector2 screenPosition{};
    // 対象固有の半径（px）。ロック判定では共通のassistRadiusを足す。
    float screenRadius = 32.0f;
    float forwardDistance = 0.0f;
    float priority = 0.0f;
    float lineOfSightBlockT = 0.0f;
    uint32_t lineOfSightOccluderActorId = 0;
    std::int32_t maxStack = 1;
    // 同じロック点に重ねて取得するまでの待ち時間（秒）。0では重複取得を禁止する。
    float stackAcquireIntervalSeconds = 0.0f;
    bool lineOfSightBlocked = false;
};

struct RailLockCandidate {
    RailLockAnchor anchor{};
    // ロック点から前回・今回の照準位置を結ぶ線分までの距離（px）。距離判定に達した候補で計算する。
    float distanceToReticle = 0.0f;
    float score = 0.0f;
    float reticlePriorityScore = 0.0f;
    float centerPriorityScore = 0.0f;
    float forwardPriorityScore = 0.0f;
    float kindPriorityScore = 0.0f;
    float anchorPriorityScore = 0.0f;
    // この更新で取得対象になり得るか。成立した候補からスコアで取得先を選ぶ。
    bool lockable = false;
    RailLockRejectReason rejectReason = RailLockRejectReason::kNone;
};

struct RailLockToken {
    RailLockTargetHandle target{};
    uint32_t anchorId = 0;
    std::int32_t stackIndex = 0;
    // ロック取得時のロックオン経過時間（秒）。取得後もこの時刻を保持する。
    float acquiredTime = 0.0f;
    // 取得済みロック枠の表示位置（px）。対象を追従し、遮蔽時やカメラ背面では画面外の値を使う。
    ge3::Vector2 acquiredScreenPosition{};
    // 取得時の照準の軌跡との距離（px）。対象を追従してもこの距離を保持する。
    float acquiredScreenDistance = 0.0f;
    std::string label;
};

struct RailLockRelease {
    std::vector<RailLockToken> tokens;
    float releaseTime = 0.0f;
};

struct RailLockSettings {
    std::int32_t maxLocks = 8;
    float minForwardDistance = 4.0f;
    float maxForwardDistance = 120.0f;
    float enemyScreenRadius = 34.0f;
    float obstacleScreenRadius = 42.0f;
    float assistRadius = 12.0f;
    float reticleKeyboardSpeed = 820.0f;
    float reticleGamepadSpeed = 920.0f;
    float releaseDamage = 34.0f;
    float lockVfxTravelDurationMin = 0.22f;
    float lockVfxTravelDurationMax = 0.62f;
    float lockVfxTravelDistanceDivisor = 180.0f;
    float lockVfxVisualScaleMin = 2.2f;
    float lockVfxVisualScaleMax = 6.0f;
    float lockVfxVisualScalePerDistance = 0.035f;
    float lockVfxImpactScaleMin = 1.35f;
    float lockVfxImpactScaleMax = 3.4f;
    float lockVfxImpactScalePerDistance = 0.025f;
    float lockVfxReleaseShotInterval = 0.035f;
    float lockVfxMuzzleForwardOffset = 4.0f;
    std::int32_t lockVfxMaxConcurrentShots = 16;
    float lockPriorityReticleWeight = 0.58f;
    float lockPriorityCenterWeight = 0.22f;
    float lockPriorityForwardThreatWeight = 0.18f;
    float lockPriorityAnchorWeight = 0.32f;
    float lockPriorityEnemyBonus = 0.18f;
    float lockPriorityObstacleBonus = 0.04f;
    // 全候補のスコアに適用する距離減点の係数。照準の軌跡と今回位置の両方を参照する。
    float lockPriorityDistanceTieBreak = 0.004f;
    bool lockLineOfSightEnabled = true;
    float lockLineOfSightObstaclePadding = 0.65f;
    bool lockAimFeelEnabled = true;
    float lockAimMagnetRadius = 86.0f;
    float lockAimMagnetStrength = 0.34f;
    float lockAimMaxPullSpeed = 520.0f;
    float lockAimDeadZone = 6.0f;
    float lockAimTargetBlend = 0.62f;
    float lockAimReticleIntentWeight = 0.72f;
    float lockAimCenterIntentWeight = 0.16f;
    float lockAimForwardIntentWeight = 0.12f;
    bool lockHudPolishEnabled = true;
    float lockHudScale = 1.0f;
    float lockHudOpacity = 0.92f;
    float lockHudSafeArea = 34.0f;
    float lockHudTargetScoreAlpha = 0.42f;
    float lockHudReticleGlowScale = 1.0f;
    float lockHudReleaseFlash = 0.22f;

    bool Validate(std::string* errorMessage = nullptr) const;
};

struct RailReticleState {
    RailAimState aim{};
    // 前回・今回の照準位置（px）。ビューポート左上を原点とし、右と下が正方向。
    ge3::Vector2 previousScreenPosition{};
    ge3::Vector2 currentScreenPosition{};
    // 前回から今回までの照準の移動速度（px/秒）。
    ge3::Vector2 velocity{};
    ge3::Vector2 aimFeelTargetScreenPosition{};
    float aimFeelStrength = 0.0f;
    float aimFeelPullPixels = 0.0f;
    float aimFeelTargetScore = 0.0f;
    float appliedAimFrictionScale = 1.0f;
    bool lockHeld = false;
    bool lockPressed = false;
    bool lockReleased = false;
    bool initialized = false;
    bool aimFeelActive = false;
};

struct RailLockDebugFrame {
    std::vector<RailLockCandidate> candidates;
    std::vector<RailLockToken> tokens;
    std::vector<RailLockToken> acquiredTokens;
    std::vector<RailLockToken> releasedTokens;
    RailReticleState reticle{};
    float elapsedTime = 0.0f;
    std::int32_t anchorCount = 0;
    std::int32_t acceptedThisFrame = 0;
    std::int32_t releasedThisFrame = 0;
};
