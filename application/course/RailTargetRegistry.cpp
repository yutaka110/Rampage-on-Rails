#include "RailSideRock.h"
#include "RailTargetRegistry.h"
#include "RailCavernResonance.h"
#include "RailRouteHazards.h"
#include "RailVisualOcclusion.h"

#include "CourseSpawnRuntime.h"
#include "../terrain/RailPath.h"
#include "RailHeavyAttack.h"

#include <algorithm>
#include <cmath>

namespace {
constexpr float kEnemyScreenRadiusPixelsPerUnit = 12.0f;
constexpr float kObstacleScreenRadiusPixelsPerUnit = 8.0f;
constexpr int kMothershipWeaponMaxStack = 4;
constexpr float kMothershipWeaponLockIntervalSeconds = 0.22f;
constexpr float kMothershipCoreLockIntervalSeconds = 0.12f;

constexpr float kEnemyLockPriority = 1.0f;
constexpr float kVeilSensorScreenRadiusPixels = 17.0f;
constexpr float kVeilSensorLockPriority = 2.0f;
constexpr float kRearPanelScreenRadiusPixels = 15.0f;
constexpr float kRearPanelLockPriority = 1.4f;
constexpr float kHeavyRoundScreenRadiusPixels = 32.0f;
constexpr float kHeavyRoundLockPriority = 1.15f;
constexpr float kObstacleLockPriority = 0.8f;

Vector3 Add(const Vector3& a, const Vector3& b) {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}

Vector3 Subtract(const Vector3& a, const Vector3& b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}

Vector3 Scale(const Vector3& value, float scale) {
    return {value.x * scale, value.y * scale, value.z * scale};
}

// レール上の距離と横・高さのずれから、対象のワールド座標を求める。
Vector3 ResolveRailLocal(
    const RailPath& railPath,
    float spawnDistance,
    float distanceOffset,
    float lateralOffset,
    float verticalOffset) {
    const RailPathSample sample = railPath.Evaluate(spawnDistance + distanceOffset);
    return Add(
        Add(sample.position, Scale(sample.right, lateralOffset)),
        Scale(sample.up, verticalOffset));
}

float EnemyDistance(const CourseEnemyActor& enemy) {
    return enemy.desc.spawnDistance + enemy.desc.distanceOffset;
}

float ObstacleDistance(const CourseObstacleActor& obstacle) {
    return obstacle.desc.spawnDistance + obstacle.desc.distanceOffset;
}

// 視線の区間が障害物の境界箱を通るかを調べる。
bool SegmentIntersectsAabb(
    const Vector3& start,
    const Vector3& end,
    const Vector3& minBounds,
    const Vector3& maxBounds,
    float& outT) {
    // t は視線の始点を0、終点を1とする割合。始点側の2%と終点側の4%を除く。
    constexpr float kObstacleOcclusionMinT = 0.02f;
    constexpr float kObstacleOcclusionMaxT = 0.96f;
    constexpr float kParallelAxisEpsilon = 0.00001f;
    const Vector3 direction = Subtract(end, start);
    float tMin = kObstacleOcclusionMinT;
    float tMax = kObstacleOcclusionMaxT;
    const auto testAxis = [&](float startValue, float dirValue, float minValue, float maxValue) {
        if (std::abs(dirValue) <= kParallelAxisEpsilon) {
            return startValue >= minValue && startValue <= maxValue;
        }
        const float inv = 1.0f / dirValue;
        float t1 = (minValue - startValue) * inv;
        float t2 = (maxValue - startValue) * inv;
        if (t1 > t2) {
            std::swap(t1, t2);
        }
        tMin = (std::max)(tMin, t1);
        tMax = (std::min)(tMax, t2);
        return tMin <= tMax;
    };

    if (!testAxis(start.x, direction.x, minBounds.x, maxBounds.x) ||
        !testAxis(start.y, direction.y, minBounds.y, maxBounds.y) ||
        !testAxis(start.z, direction.z, minBounds.z, maxBounds.z)) {
        return false;
    }
    outT = tMin;
    return true;
}

// カメラからロック点までの視線を調べ、遮られていれば遮蔽物の情報を記録する。
bool ResolveLineOfSightBlock(
    const RailTargetRegistryFrameInput& input,
    const RailLockTargetHandle& target,
    const Vector3& targetPosition,
    uint32_t& outOccluderActorId,
    float& outBlockT) {
    if (!input.settings.lockLineOfSightEnabled) {
        return false;
    }
    const auto& cameraPosition = input.cameraPosition;
    // カメラとロック点の間を地形や岩が遮っていれば、ここで確定する。
    if (input.visualOcclusion && input.visualOcclusion->Blocked(cameraPosition, targetPosition)) {
        outOccluderActorId = 0; // 静的な地形や岩には実行時のアクターIDがない。
        // 静的な遮蔽物の照会では遮蔽の有無だけが分かるので、交差位置には固定値を使う。
        constexpr float kStaticOcclusionPlaceholderT = 0.5f;
        outBlockT = kStaticOcclusionPlaceholderT;
        return true;
    }

    float bestT = 1.0f;
    uint32_t bestOccluder = 0;
    const float padding = (std::max)(0.0f, input.settings.lockLineOfSightObstaclePadding);
    // 障害物自身を狙う場合は、その障害物を遮蔽物の判定から外す。
    for (const CourseObstacleActor& obstacle : input.spawnRuntime->Obstacles()) {
        if (target.kind == RailLockTargetKind::Obstacle && target.actorId == obstacle.actorId) {
            continue;
        }

        const Vector3 center = ResolveRailLocal(
            *input.railPath,
            obstacle.desc.spawnDistance,
            obstacle.desc.distanceOffset,
            obstacle.desc.lateralOffset,
            obstacle.desc.verticalOffset);
        const Vector3 extent{
            obstacle.desc.halfExtents.x + padding,
            obstacle.desc.halfExtents.y + padding,
            obstacle.desc.halfExtents.z + padding,
        };
        float hitT = 0.0f;
        // 視線と障害物の判定用ボックスを交差させ、最も手前の交差位置を残す。
        if (SegmentIntersectsAabb(
                cameraPosition,
                targetPosition,
                {center.x - extent.x, center.y - extent.y, center.z - extent.z},
                {center.x + extent.x, center.y + extent.y, center.z + extent.z},
                hitT) &&
            hitT < bestT) {
            bestT = hitT;
            bestOccluder = obstacle.actorId;
        }
    }

    if (bestOccluder == 0) {
        return false;
    }
    outOccluderActorId = bestOccluder;
    outBlockT = bestT;
    return true;
}
} // namespace

// 敵機、露出部位、迎撃対象の大型弾、破壊可能な障害物からロック点を集める。
void RailTargetRegistry::Build(const RailTargetRegistryFrameInput& input) {
    // 前回の要素を消し、今フレームの位置や対象の状態から一覧を作り直す。
    anchors_.clear();
    if (input.spawnRuntime == nullptr || input.railPath == nullptr || input.railPath->Length() <= 0.0f) {
        return;
    }

    // 生存していて狙える敵機を登録し、共鳴装置では専用の弱点座標を使う。
    for (const CourseEnemyActor& enemy : input.spawnRuntime->Enemies()) {
        if (enemy.desc.hitPoints <= 0.0f ||
            (enemy.combatState.initialized &&
             !enemy.combatState.canBeTargeted) ||
            (enemy.entranceExitState.initialized &&
             !enemy.entranceExitState.targetable)) {
            continue;
        }
        const float distance = EnemyDistance(enemy);
        // 敵の識別情報と狙う位置を、共通のロック点データにまとめる。
        RailLockAnchor anchor{};
        anchor.target.kind = RailLockTargetKind::Enemy;
        anchor.target.actorId = enemy.actorId;
        anchor.target.generationId = enemy.actorId;
        anchor.anchorId = 0;
        anchor.label = enemy.desc.role.empty() ? enemy.desc.waveId : enemy.desc.role;
        anchor.worldPosition = enemy.desc.actorAssetId == RailCavernResonance::ActorAsset
            ? RailCavernResonance::WeakPointCenter(enemy, *input.railPath)
            : ResolveRailLocal(
            *input.railPath,
            enemy.desc.spawnDistance,
            enemy.desc.distanceOffset,
            enemy.desc.lateralOffset,
            enemy.desc.verticalOffset);
        // 最低限の画面半径を確保し、機体が大きければ判定半径を広げる。
        anchor.screenRadius = (std::max)(
            input.settings.enemyScreenRadius, enemy.desc.radius * kEnemyScreenRadiusPixelsPerUnit);
        // 通常はコース上の距離差を使い、カメラ基準では視線方向の奥行きを使う。
        anchor.forwardDistance = distance - input.playerDistance;
        if (input.viewRelativeTargeting) {
            const auto delta = Subtract(anchor.worldPosition, input.cameraPosition);
            const auto& f = input.viewForward;
            anchor.forwardDistance = delta.x*f.x + delta.y*f.y + delta.z*f.z;
        }
        anchor.priority = kEnemyLockPriority;
        // 母艦の武装とコアは、部位ごとの上限と間隔で重ねてロックできる。
        const bool weaponPart=RailMothership::PartIndex(enemy.desc.actorAssetId)>=0;
        anchor.maxStack = weaponPart ? (std::min)(kMothershipWeaponMaxStack, input.settings.maxLocks) :
            (enemy.desc.actorAssetId=="short_mothership_core" ? input.settings.maxLocks : 1);
        anchor.stackAcquireIntervalSeconds = weaponPart ? kMothershipWeaponLockIntervalSeconds :
            (enemy.desc.actorAssetId=="short_mothership_core" ? kMothershipCoreLockIntervalSeconds : 0.0f);
        // 遮蔽結果をロック点に保存し、後段の判定で参照できるようにする。
        anchor.lineOfSightBlocked = ResolveLineOfSightBlock(input, anchor.target, anchor.worldPosition,
            anchor.lineOfSightOccluderActorId,
            anchor.lineOfSightBlockT);
        // カメラ基準の照準で機体の姿勢を使える場合は、部位ごとのロック点も登録する。
        if(input.viewRelativeTargeting && enemy.weaponMount.ready) {
            // センサーは露出中で、耐久値が残っている間だけ狙える。
            if(enemy.desc.actorAssetId=="rear_veil" && enemy.veilSensorExposed && enemy.veilSensorHitPoints>0) {
                RailLockAnchor sensor;
                sensor.target={RailLockTargetKind::VeilSensor,enemy.actorId,enemy.actorId};
                sensor.label="VEIL SENSOR";
                sensor.worldPosition=VeilSensorWorldCenter(enemy.weaponMount.dronePose);
                sensor.screenRadius = kVeilSensorScreenRadiusPixels;
                sensor.priority = kVeilSensorLockPriority;
                const auto delta=Subtract(sensor.worldPosition,input.cameraPosition);
                const auto& f=input.viewForward;
                sensor.forwardDistance=delta.x*f.x+delta.y*f.y+delta.z*f.z;
                sensor.lineOfSightBlocked=ResolveLineOfSightBlock(input, sensor.target, sensor.worldPosition,
                    sensor.lineOfSightOccluderActorId,sensor.lineOfSightBlockT);
                anchors_.push_back(std::move(sensor));
            }
            // 残っている背面装甲を個別に登録し、識別にはパネル番号と世代を含める。
            for(size_t index=0;index<kRearPanelAnchors.size();++index) {
                if(!enemy.rearArmor.HasPanel(index)) continue;
                RailLockAnchor panel;
                panel.target.kind=RailLockTargetKind::RearPanel;
                panel.target.actorId=enemy.actorId;
                panel.target.panelIndex=static_cast<uint8_t>(index);
                panel.target.generationId=enemy.rearArmor.generation[index];
                panel.label="BOOST PANEL";
                panel.worldPosition=RearSubsystemWorldCenter(enemy.weaponMount.dronePose,kRearPanelAnchors[index]);
                panel.screenRadius = kRearPanelScreenRadiusPixels;
                const auto delta=Subtract(panel.worldPosition,input.cameraPosition);
                const auto f=input.viewForward;
                panel.forwardDistance=delta.x*f.x+delta.y*f.y+delta.z*f.z;
                panel.priority = kRearPanelLockPriority;
                panel.lineOfSightBlocked=ResolveLineOfSightBlock(input, panel.target, panel.worldPosition,
                    panel.lineOfSightOccluderActorId,panel.lineOfSightBlockT);
                anchors_.push_back(std::move(panel));
            }
        }
        anchors_.push_back(std::move(anchor));
    }

    // 飛行中で撃ち落とせる大型弾だけを迎撃対象として登録する。
    for(const auto& p:input.spawnRuntime->Bullets()) {
        if(!p.active || p.hitConsumed || p.launchDelayRemaining>0 || p.age>=p.lifetime ||
            !p.shootDownEnabled || p.shootDownHitPoints<=0 || !RailHeavy::IsProjectile(p.definitionId))continue;
        // 同じ敵が複数発撃っても区別できるよう、弾ごとのIDと現在位置を登録する。
        RailLockAnchor anchor;anchor.target.kind=RailLockTargetKind::Projectile;
        anchor.target.actorId=p.ownerActorId;anchor.target.generationId=p.ownerActorId;anchor.target.projectileId=p.projectileId;
        anchor.label="HEAVY ROUND";
        anchor.worldPosition=ResolveRailLocal(*input.railPath,p.spawnDistance,p.distanceOffset,p.lateralOffset,p.verticalOffset);
        anchor.screenRadius = kHeavyRoundScreenRadiusPixels;
        anchor.forwardDistance = p.spawnDistance + p.distanceOffset - input.playerDistance;
        if(input.viewRelativeTargeting) {
            const auto d=Subtract(anchor.worldPosition,input.cameraPosition);const auto f=input.viewForward;
            anchor.forwardDistance=d.x*f.x+d.y*f.y+d.z*f.z;
        }
        anchor.priority = kHeavyRoundLockPriority;
        // 残り耐久値を1発あたりの基準ダメージで割り、必要なロック数の目安を求める。
        constexpr float kMinReleaseDamageForLockEstimate = 1.0f;
        const float damagePerLock = (std::max)(kMinReleaseDamageForLockEstimate, input.settings.releaseDamage);
        anchor.maxStack = (std::min)(input.settings.maxLocks, (std::min)(RailHeavy::InterceptLocks,
            (std::max)(1, int(std::ceil(p.shootDownHitPoints / damagePerLock)))));
        anchor.stackAcquireIntervalSeconds=RailHeavy::LockStackSeconds;
        anchor.lineOfSightBlocked=ResolveLineOfSightBlock(input, anchor.target, anchor.worldPosition,
            anchor.lineOfSightOccluderActorId,anchor.lineOfSightBlockT);
        anchors_.push_back(std::move(anchor));
    }
    // 破壊可能な障害物のうち、脇の岩・バリケード・落下板を除いて登録する。
    for (const CourseObstacleActor& obstacle : input.spawnRuntime->Obstacles()) {
        if (RailSideRock::Is(obstacle) || !obstacle.desc.breakable || RailRouteHazards::IsBarricade(obstacle) || RailRouteHazards::IsSlab(obstacle)) {
            continue;
        }
        const float distance = ObstacleDistance(obstacle);
        RailLockAnchor anchor{};
        anchor.target.kind = RailLockTargetKind::Obstacle;
        anchor.target.actorId = obstacle.actorId;
        anchor.target.generationId = obstacle.actorId;
        anchor.anchorId = 0;
        anchor.label = obstacle.desc.id;
        // 障害物の中心を狙う位置とし、サイズに応じて画面上の判定半径を広げる。
        anchor.worldPosition = ResolveRailLocal(
            *input.railPath,
            obstacle.desc.spawnDistance,
            obstacle.desc.distanceOffset,
            obstacle.desc.lateralOffset,
            obstacle.desc.verticalOffset);
        const float size = (std::max)(obstacle.desc.halfExtents.x, obstacle.desc.halfExtents.y);
        anchor.screenRadius = (std::max)(
            input.settings.obstacleScreenRadius, size * kObstacleScreenRadiusPixelsPerUnit);
        anchor.forwardDistance = distance - input.playerDistance;
        if (input.viewRelativeTargeting) {
            const auto delta = Subtract(anchor.worldPosition, input.cameraPosition);
            const auto& f = input.viewForward;
            anchor.forwardDistance = delta.x*f.x + delta.y*f.y + delta.z*f.z;
        }
        anchor.priority = kObstacleLockPriority;
        anchor.maxStack = 1;
        anchor.lineOfSightBlocked = ResolveLineOfSightBlock(input, anchor.target, anchor.worldPosition,
            anchor.lineOfSightOccluderActorId,
            anchor.lineOfSightBlockT);
        anchors_.push_back(std::move(anchor));
    }
}

