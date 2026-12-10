#pragma once

#include <cstdint>

#include "utils/math/MathUtils.h"
#include "utils/math/Vector.h"

enum class RailAimHitKind : uint8_t {
    kNone,
    kEnemy,
    kObstacle,
    kTerrainPlacement,
    kProceduralTerrain,
};

struct RailAimHit {
    RailAimHitKind kind = RailAimHitKind::kNone;
    ge3::Vector3 position{};
    ge3::Vector3 normal{};
    float distance = 0.0f;
    uint32_t actorId = 0;
    uint32_t sourceIndex = UINT32_MAX;
    bool hit = false;
};

// ゲームプレイで使う照準レイと命中点。HUD、武器、照準補助で同じ照準状態を参照する。
struct RailAimState {
    ge3::Vector2 normalizedPosition{}; // NDC: left/bottom=-1, right/top=+1.
    ge3::Vector2 pixelPosition{};
    ge3::Vector3 worldRayOrigin{};
    ge3::Vector3 worldRayDirection{0.0f, 0.0f, 1.0f};
    ge3::Vector3 worldNearPoint{};
    ge3::Vector3 worldFarPoint{};
    ge3::Vector3 worldAimPoint{};
    ge3::Vector3 worldAimNormal{};
    float maxDistance = 0.0f;
    float aimDistance = 0.0f;
    RailAimHitKind hitKind = RailAimHitKind::kNone;
    uint32_t hitActorId = 0;
    uint32_t hitSourceIndex = UINT32_MAX;
    bool hasWorldHit = false;
    bool valid = false;
};

struct RailAimRayBuildInput {
    ge3::Vector2 pixelPosition{};
    uint32_t viewportWidth = 0;
    uint32_t viewportHeight = 0;
    ge3::Matrix4x4 gameplayViewProjection{};
    ge3::Vector3 gameplayCameraPosition{};
    float maxDistance = 120.0f;
};

struct RailAimScreenProjection {
    // ビューポート左上を原点とするピクセル座標。右と下が正方向。
    ge3::Vector2 screen{};
    // 透視除算後の深度。Direct3Dの可視範囲は0～1。
    float depth = 0.0f;
    bool behind = false;
};

// ワールド座標を照準とロック判定が使う画面座標へ投影する。
// wが0.00001以下のときはbehindを立てる。画面端と深度の判定は呼び出し側で行う。
RailAimScreenProjection ProjectRailAimPointToScreen(
    const ge3::Vector3& point,
    const ge3::Matrix4x4& viewProjection,
    uint32_t viewportWidth,
    uint32_t viewportHeight);

// Direct3D の深度範囲 0～1 を使い、画面位置からワールド空間の照準レイを作る。
// ビューポート、行列、距離が使えない場合は無効な照準状態を返す。
RailAimState BuildRailAimState(const RailAimRayBuildInput& input);

// 確認済みの命中点を照準状態に反映する。命中がなければ照準点を最大距離の位置に戻す。
void ApplyRailAimHit(RailAimState& aim, const RailAimHit& hit);
const char* ToRailAimHitKindString(RailAimHitKind kind);
