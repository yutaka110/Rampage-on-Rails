#include <cstdint>
#include "RailLockResolver.h"

#include "RailAimState.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace {

constexpr ge3::Vector2 kHiddenLockScreenPosition{-100000.0f, -100000.0f};

// 画面上の2点間の直線距離を求める。
float Distance(ge3::Vector2 a, ge3::Vector2 b) {
    const float dx = a.x - b.x;
    const float dy = a.y - b.y;
    return std::sqrt(dx * dx + dy * dy);
}

// 対象の画面位置から、前回と今回の照準を結ぶ線分までの最短距離を求める。
float DistancePointToSegment(ge3::Vector2 point, ge3::Vector2 segmentStart, ge3::Vector2 segmentEnd) {
    constexpr float kMinSweepLengthSquared = 0.0001f;
    const ge3::Vector2 segmentDelta{
        segmentEnd.x - segmentStart.x,
        segmentEnd.y - segmentStart.y,
    };
    const float segmentLengthSquared =
        segmentDelta.x * segmentDelta.x + segmentDelta.y * segmentDelta.y;
    // 約0.01ピクセル以下の移動は、除算せず今回の照準位置で判定する。
    if (segmentLengthSquared <= kMinSweepLengthSquared) {
        return Distance(point, segmentEnd);
    }

    const ge3::Vector2 pointOffset{point.x - segmentStart.x, point.y - segmentStart.y};
    // 投影位置を、始点を0、終点を1とする割合で求める。
    const float projection =
        (pointOffset.x * segmentDelta.x + pointOffset.y * segmentDelta.y) / segmentLengthSquared;
    // 照準が移動した区間に収める。区間の外に投影された場合は近い端点を使う。
    const float segmentT = (std::clamp)(projection, 0.0f, 1.0f);
    const ge3::Vector2 closestPoint{
        segmentStart.x + segmentDelta.x * segmentT,
        segmentStart.y + segmentDelta.y * segmentT,
    };
    return Distance(point, closestPoint);
}

// 2つのハンドルが同じロック対象を指しているかを判定する。
bool SameTarget(const RailLockTargetHandle& a, const RailLockTargetHandle& b) {
    return SameRailLockTarget(a,b);
}

// 評価に使う値を0～1に収める。
float Clamp01(float value) {
    return (std::clamp)(value, 0.0f, 1.0f);
}

// 指定範囲内での値の位置を0～1に正規化し、範囲が狭すぎる場合は0を返す。
float SafeRange01(float value, float minValue, float maxValue) {
    constexpr float kMinRangeForNormalization = 0.0001f;
    const float range = maxValue - minValue;
    if (range <= kMinRangeForNormalization) {
        return 0.0f;
    }
    return Clamp01((value - minValue) / range);
}

// ロック対象の種類に応じたスコアの加点を返す。
float KindPriorityBonus(RailLockTargetKind kind, const RailLockSettings& settings) {
    switch (kind) {
    case RailLockTargetKind::kEnemy:
        return settings.lockPriorityEnemyBonus;
    case RailLockTargetKind::kObstacle:
        return settings.lockPriorityObstacleBonus;
    case RailLockTargetKind::kRearPanel:
    case RailLockTargetKind::kVeilSensor:
    case RailLockTargetKind::kProjectile:
        return settings.lockPriorityEnemyBonus;
    }
    return 0.0f;
}

// 照準の軌跡との距離や対象の優先度を重み付けし、候補のスコアを求める。
void ResolvePriorityScore(
    RailLockCandidate& candidate,
    const RailReticleState& reticle,
    const RailLockSettings& settings,
    uint32_t viewportWidth,
    uint32_t viewportHeight) {
    constexpr float kCurrentReticleDistancePenaltyScale = 0.25f;
    const float lockRadius = (std::max)(1.0f, candidate.anchor.screenRadius + settings.assistRadius);
    candidate.reticlePriorityScore = 1.0f - Clamp01(candidate.distanceToReticle / lockRadius);

    const ge3::Vector2 screenCenter{
        static_cast<float>(viewportWidth) * 0.5f,
        static_cast<float>(viewportHeight) * 0.5f};
    const float halfDiagonal = (std::max)(
        1.0f,
        std::sqrt(screenCenter.x * screenCenter.x + screenCenter.y * screenCenter.y));
    candidate.centerPriorityScore = 1.0f - Clamp01(Distance(candidate.anchor.screenPosition, screenCenter) / halfDiagonal);

    candidate.forwardPriorityScore =
        1.0f - SafeRange01(candidate.anchor.forwardDistance, settings.minForwardDistance, settings.maxForwardDistance);
    candidate.kindPriorityScore = KindPriorityBonus(candidate.anchor.target.kind, settings);
    candidate.anchorPriorityScore = candidate.anchor.priority;

    candidate.score =
        candidate.reticlePriorityScore * settings.lockPriorityReticleWeight +
        candidate.centerPriorityScore * settings.lockPriorityCenterWeight +
        candidate.forwardPriorityScore * settings.lockPriorityForwardThreatWeight +
        candidate.anchorPriorityScore * settings.lockPriorityAnchorWeight +
        candidate.kindPriorityScore -
        candidate.distanceToReticle * settings.lockPriorityDistanceTieBreak;

    const float currentReticleDistance = Distance(candidate.anchor.screenPosition, reticle.currentScreenPosition);
    candidate.score -= currentReticleDistance * settings.lockPriorityDistanceTieBreak *
        kCurrentReticleDistancePenaltyScale;
}
} // 無名名前空間の終わり

// 取得済みのロックと候補の評価結果を初期化する。
void RailLockResolver::Reset() {
    tokens_.clear();
    candidates_.clear();
    acceptedTokensThisFrame_.clear();
    acceptedThisFrame_ = 0;
}

// 保持しているロックの件数を、変更後の上限に収める。
void RailLockResolver::LimitTokenCapacity(size_t capacity) {
    if (tokens_.size() <= capacity) return;
    tokens_.resize(capacity);
    acceptedTokensThisFrame_.clear();
    acceptedThisFrame_ = 0;
}

// 取得済みのロックを更新し、今フレームの候補から最大1件を追加する。
void RailLockResolver::Update(const RailLockResolverFrameInput& input) {
    // 候補ごとの判定結果と新規取得の記録を、今フレーム用に初期化する。
    candidates_.clear();
    acceptedTokensThisFrame_.clear();
    acceptedThisFrame_ = 0;
    if (input.anchors == nullptr || input.reticle == nullptr || input.viewProjection == nullptr ||
        input.viewportWidth == 0 || input.viewportHeight == 0) {
        return;
    }

    // ロックボタンを押した瞬間に、前回のロックを消して新しい取得を始める。
    if (input.reticle->lockPressed) {
        tokens_.clear();
    }

    // 消えたロック点の取得済み枠を取り除き、残った枠は上限に達していても対象に追従させる。
    // 取得時刻を維持し、確定アニメーションの再生は取得時の一度に限る。
    std::erase_if(tokens_,[&](RailLockToken& token) {
        const auto anchor=std::find_if(input.anchors->begin(),input.anchors->end(),[&](const auto& a) {
            return SameTarget(a.target,token.target) && a.anchorId==token.anchorId;
        });
        if(anchor==input.anchors->end()) return true;
        const RailAimScreenProjection point = ProjectRailAimPointToScreen(
            anchor->worldPosition, *input.viewProjection, input.viewportWidth, input.viewportHeight);
        // カーブで一時的に遮られてもロックを保持し、手前の崖に枠が出ないよう画面外へ移す。
        // 新規ロックは、後段で遮蔽されている候補を除外する。
        token.acquiredScreenPosition = point.behind || anchor->lineOfSightBlocked
            ? kHiddenLockScreenPosition : point.screen;
        return false;
    });

    RailLockCandidate best{};
    best.score = -(std::numeric_limits<float>::max)();
    bool hasBest = false;

    for (const RailLockAnchor& anchor : *input.anchors) {
        RailLockCandidate candidate{};
        candidate.anchor = anchor;

        // ロック入力、空き枠、前方距離を確認し、対象外なら除外理由を残す。
        if (!input.reticle->lockHeld) {
            candidate.rejectReason = RailLockRejectReason::kLockModeInactive;
            candidates_.push_back(candidate);
            continue;
        }
        if (static_cast<std::int32_t>(tokens_.size()) >= input.settings.maxLocks) {
            candidate.rejectReason = RailLockRejectReason::kLockContainerFull;
            candidates_.push_back(candidate);
            continue;
        }
        if (anchor.forwardDistance < input.settings.minForwardDistance ||
            anchor.forwardDistance > input.settings.maxForwardDistance) {
            candidate.rejectReason = RailLockRejectReason::kOutOfForwardRange;
            candidates_.push_back(candidate);
            continue;
        }

        // ロック点を画面に投影し、カメラの背後や描画できる奥行きの範囲外を除外する。
        const RailAimScreenProjection projected = ProjectRailAimPointToScreen(
            anchor.worldPosition, *input.viewProjection, input.viewportWidth, input.viewportHeight);
        candidate.anchor.screenPosition = projected.screen;
        if (projected.behind) {
            candidate.rejectReason = RailLockRejectReason::kBehindCamera;
            candidates_.push_back(candidate);
            continue;
        }
        if (projected.depth < 0.0f || projected.depth > 1.0f) {
            candidate.rejectReason = RailLockRejectReason::kOutOfDepth;
            candidates_.push_back(candidate);
            continue;
        }
        const float lockRadius = anchor.screenRadius + input.settings.assistRadius;
        // 画面端のすぐ外に中心があっても、判定半径が照準の軌跡に届く場合がある。
        if (projected.screen.x < -lockRadius ||
            projected.screen.y < -lockRadius ||
            projected.screen.x > static_cast<float>(input.viewportWidth) + lockRadius ||
            projected.screen.y > static_cast<float>(input.viewportHeight) + lockRadius) {
            candidate.rejectReason = RailLockRejectReason::kOffscreen;
            candidates_.push_back(candidate);
            continue;
        }
        // 収集時の遮蔽結果を使い、遮られた点は新規ロックから外す。
        if (anchor.lineOfSightBlocked) {
            candidate.rejectReason = RailLockRejectReason::kOccluded;
            candidates_.push_back(candidate);
            continue;
        }

        // 前回と今回の照準位置を結び、途中でロック点の近くを通った場合も拾う。
        candidate.distanceToReticle = DistancePointToSegment(
            projected.screen,
            input.reticle->previousScreenPosition,
            input.reticle->currentScreenPosition);
        if (candidate.distanceToReticle > lockRadius) {
            candidate.rejectReason = RailLockRejectReason::kNotSwept;
            candidates_.push_back(candidate);
            continue;
        }
        // 同じロック点への追加取得は、待ち時間と対象ごとの上限を確認する。
        const auto latest=std::find_if(tokens_.rbegin(),tokens_.rend(),[&](const auto& token) {
            return SameTarget(token.target,anchor.target) && token.anchorId==anchor.anchorId;
        });
        if (HasToken(anchor) && (anchor.stackAcquireIntervalSeconds<=0 ||
                (latest!=tokens_.rend() && input.elapsedTime-latest->acquiredTime<anchor.stackAcquireIntervalSeconds))) {
            candidate.rejectReason = RailLockRejectReason::kAlreadyLocked;
            candidates_.push_back(candidate);
            continue;
        }
        if (StackCount(anchor) >= anchor.maxStack) {
            candidate.rejectReason = RailLockRejectReason::kStackLimit;
            candidates_.push_back(candidate);
            continue;
        }

        // 条件を通った候補を採点し、今フレームで最も優先度の高い候補を残す。
        candidate.lockable = true;
        candidate.rejectReason = RailLockRejectReason::kNone;
        ResolvePriorityScore(
            candidate,
            *input.reticle,
            input.settings,
            input.viewportWidth,
            input.viewportHeight);
        if (!hasBest || candidate.score > best.score) {
            best = candidate;
            hasBest = true;
        }
        candidates_.push_back(candidate);
    }

    // 条件を満たす候補をすべて比較し、この更新で確定するロックを最大1件に絞る。
    if (hasBest) {
        TryAcceptCandidate(best, input.elapsedTime);
    }
}

// 保持しているロックをまとめて取り出し、内部の一覧を空にする。
std::vector<RailLockToken> RailLockResolver::ConsumeTokens() {
    std::vector<RailLockToken> consumed = std::move(tokens_);
    tokens_.clear();
    return consumed;
}

// 指定された対象のロック点を取得済みかどうかを調べる。
bool RailLockResolver::HasToken(const RailLockAnchor& anchor) const {
    for (const RailLockToken& token : tokens_) {
        if (SameTarget(token.target, anchor.target) && token.anchorId == anchor.anchorId) {
            return true;
        }
    }
    return false;
}

// 同じロック点に重ねて取得したロックの件数を数える。
std::int32_t RailLockResolver::StackCount(const RailLockAnchor& anchor) const {
    std::int32_t count = 0;
    for (const RailLockToken& token : tokens_) {
        if (SameTarget(token.target, anchor.target) && token.anchorId == anchor.anchorId) {
            ++count;
        }
    }
    return count;
}

// 選ばれた候補をロックとして確定し、取得時刻と画面上の判定結果を記録する。
void RailLockResolver::TryAcceptCandidate(const RailLockCandidate& candidate, float elapsedTime) {
    RailLockToken token{};
    token.target = candidate.anchor.target;
    token.anchorId = candidate.anchor.anchorId;
    token.stackIndex = StackCount(candidate.anchor);
    token.acquiredTime = elapsedTime;
    token.acquiredScreenPosition = candidate.anchor.screenPosition;
    token.acquiredScreenDistance = candidate.distanceToReticle;
    token.label = candidate.anchor.label;
    acceptedTokensThisFrame_.push_back(token);
    tokens_.push_back(std::move(token));
    acceptedThisFrame_ = 1;
}
