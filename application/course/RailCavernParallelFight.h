#pragma once

#include "CourseSpawnRuntime.h"
#include "CourseAsset.h"
#include "RailCavernWaterWave.h"
#include "RailRillCrystalTrap.h"

#include <algorithm>
#include <array>
#include <cmath>

class RailCavernParallelFight final {
public:
    static constexpr float kEntry = 2040.0f;
    static constexpr float kParallel = 2120.0f;
    static constexpr float kBend = 2280.0f;
    static constexpr float kExit = 2420.0f;
    static constexpr float kEnd = 2490.0f;
    static constexpr float kGuideStart = kEntry + 10.0f;
    static constexpr float kGuideExit = kExit + 42.0f;
    static constexpr float kGuideEnd = kGuideExit + 18.0f;
    static constexpr float kRideClearance = 1.30f;
    static constexpr float kHealth = 160.0f;
    static constexpr char kActor[] = "cavern_parallel_interceptor";
    static constexpr char kProjectile[] = "cavern_parallel_round";

    struct FireEvents { bool warning = false, fired = false, split = false; };
    static constexpr char kFragment[] = "cavern_parallel_fragment";
    struct GuidePoint { float lane, height; };
    enum class Maneuver { kNone, kBrake, kBoost };

    static GuidePoint GuideAt(float station) {
        const float approach = Ease(kGuideStart, kParallel + 16.0f, station);
        const float bend = Ease(kBend + 14.0f, 2342.0f, station) *
            (1.0f - Ease(2355.0f, 2410.0f, station));
        const float exit = Ease(kExit, kGuideEnd, station);
        return {std::lerp(22.0f, 10.9f, approach) + 6.6f * bend + 6.2f * exit,
            std::lerp(-5.5f, 1.85f, approach) + 1.8f * bend + 4.0f * exit};
    }

    Maneuver CurrentManeuver() const {
        return maneuver_ < kSpeedChanges.size() && maneuverAge_ >= 0.0f
            ? kSpeedChanges[maneuver_].kind : Maneuver::kNone;
    }
    bool WarningOfManeuver() const { return maneuverAge_ >= 0.0f && maneuverAge_ < kManeuverWarning; }
    float FlightSpeed() const { return speed_; }

    void Reset() { *this = {}; }
    const CourseEnemyActor* Actor(const CourseSpawnRuntime& runtime) const {
        for (const auto& actor : runtime.Enemies())
            if (actor.actorId == id_ && actor.desc.hitPoints > 0.0f) return &actor;
        return nullptr;
    }
    bool Charging() const { return attackAge_ >= 0.0f && !attackDone_; }
    float Charge() const { return (std::clamp)(attackAge_ / kSplitWarning, 0.0f, 1.0f); }
    float Flash() const { return (std::max)(0.0f, 1.0f - flashAge_ / .17f); }
    bool AttackWindow(float distance) const {
        return !attackDone_ && maneuver_ > 0 && distance < kSplitEnd;
    }
    const RailCavernWaterWave::Attack& WaterWave() const { return waterWave_; }
    RailRillCrystalTrap& CrystalTrap() { return crystalTrap_; }
    const RailRillCrystalTrap& CrystalTrap() const { return crystalTrap_; }

    void PrepareCrystalTrap(float distance, float join, const CourseAsset& course, CourseSpawnRuntime& runtime) {
        using Trap = RailRillCrystalTrap;
        if (crystalTrap_.CrystalId() || distance < Trap::kPrepare || distance >= Trap::kTrigger + 7.0f ||
            !Actor(runtime)) return;
        const auto& placements = course.terrainPlacements;
        const auto placement = std::find_if(placements.begin(), placements.end(), [](const auto& item) {
            return item.id == Trap::kPlacementId;
        });
        if (placement == placements.end()) return;
        const float station = placement->distance + placement->forwardOffset;
        const float height = placement->scale.y;
        CourseObstacleActorDesc crystal;
        crystal.id = Trap::kId;
        crystal.meshId.clear(); // The authored terrain placement supplies the only visible mesh.
        crystal.spawnDistance = station;
        crystal.lateralOffset = placement->lateralOffset;
        crystal.verticalOffset = placement->verticalOffset + .56f * height;
        crystal.halfExtents = {.43f * placement->scale.x, .59f * height, .43f * placement->scale.z};
        crystal.hitPoints = 8.0f;
        crystal.lifetime = 45.0f;
        if (runtime.SpawnObstacle(std::move(crystal)))
            crystalTrap_.Bind(runtime.Obstacles().back().actorId,
                {placement->lateralOffset, placement->verticalOffset + .97f * height, station - join});
    }

    bool TryStartWave(float distance, float join, float playerDistance, float cruiseSpeed,
        const CourseSpawnRuntime& runtime) {
        if (distance < kWaveStart || distance >= kWaveStart + 30.0f || waterWave_.Started()) return false;
        const auto* actor = Actor(runtime);
        if (!actor || !actor->weaponMount.ready) return false;
        const float centerDistance = RailCavernWaterWave::CruiseCrossingDistance(playerDistance, cruiseSpeed);
        const float crestLead = RailCavernWaterWave::kCrestSlant * actor->desc.lateralOffset;
        const auto guide = GuideAt(centerDistance + crestLead - join);
        waterWave_.Start(actor->actorId, centerDistance, guide.lane);
        return true;
    }

    std::optional<RailCavernWaterWave::Crossing> UpdateWave(float dt, const CourseSpawnRuntime& runtime,
        RailCavernWaterWave::Target previous, RailCavernWaterWave::Target current) {
        return waterWave_.Update(dt, waterWave_.Fired() || Actor(runtime) != nullptr, previous, current);
    }

    Maneuver UpdateFlight(float dt, float distance, float join, float playerSpeed, CourseSpawnRuntime& runtime) {
        if (dt <= 0.0f || distance < kEntry || finished_) return Maneuver::kNone;
        if (distance >= kEnd) {
            if (id_ != 0) {
                const std::array ids{id_};
                runtime.RetireEnemies(ids, false);
            }
            finished_ = true;
            return Maneuver::kNone;
        }
        if (id_ == 0) {
            if (distance >= kExit) return Maneuver::kNone;
            origin_ = join + distance;
            forward_ = 21.0f;
            const auto guide = GuideAt(distance + forward_);
            CourseEnemyActorDesc desc;
            desc.actorAssetId = kActor;
            desc.meshId = "combat_interceptor_hull";
            desc.role = "interceptor";
            desc.spawnDistance = origin_;
            desc.distanceOffset = forward_;
            desc.lateralOffset = guide.lane;
            desc.verticalOffset = guide.height + kRideClearance;
            desc.forwardSpeed = 0.0f;
            desc.radius = 3.4f;
            desc.localScale = {1.7f, 1.4f, 1.75f};
            desc.color = {.32f, .76f, .92f, 1.0f};
            desc.hitPoints = kHealth;
            desc.lifetime = 120.0f;
            desc.establishedEntrance = true;
            desc.suppressFire = true;
            desc.behaviorDefinition = EnemyBehaviorDefinition::LegacyDirect();
            if (!runtime.SpawnEnemyActor(std::move(desc))) return Maneuver::kNone;
            id_ = runtime.Enemies().back().actorId;
            return Maneuver::kNone;
        }
        if (!Actor(runtime)) { finished_ = true; return Maneuver::kNone; }

        const auto warning = UpdateManeuver(dt, distance);
        const float approach = Ease(kEntry, kParallel, distance);
        const float separate = Ease(kBend, 2330.0f, distance) * (1.0f - Ease(2340.0f, 2390.0f, distance));
        const float leave = Ease(kExit, kEnd, distance);
        const float desiredGap = std::lerp(21.0f, 17.0f, approach) + 4.5f * separate + 18.0f * leave;
        const float gap = origin_ + forward_ - (join + distance);
        const bool changingSpeed = CurrentManeuver() != Maneuver::kNone && !WarningOfManeuver();
        const float correction = (desiredGap - gap) * (changingSpeed ? .57f : 1.33f);
        const float bias = changingSpeed ? kSpeedChanges[maneuver_].speedBias : 0.0f;
        const float minSpeed = (std::clamp)(playerSpeed + (7.0f - gap) * 2.4f, 18.0f, 53.0f);
        const float maxSpeed = (std::clamp)(playerSpeed + (39.0f - gap) * 2.4f, minSpeed, 53.0f);
        const float requested = (std::clamp)(36.5f + bias + correction, minSpeed, maxSpeed);
        speed_ = std::lerp(speed_, requested, 1.0f - std::exp(-dt * 3.4f));
        forward_ += speed_ * dt;
        const float station = origin_ + forward_ - join;
        const auto guide = GuideAt(station);
        const auto lookAhead = GuideAt(station + 4.0f);
        const float lift = Ease(kGuideExit, kEnd + 20.0f, station);
        runtime.SetEnemyRailPose(id_, forward_, guide.lane + 6.0f * lift,
            guide.height + kRideClearance + 42.0f * lift, 0.0f);
        runtime.SetEnemyLocalRotation(id_, {-std::atan2(lookAhead.height - guide.height, 4.0f) - .39f * lift,
            std::atan2(lookAhead.lane - guide.lane, 4.0f) + .21f * lift, .18f * lift});
        return warning;
    }

    FireEvents UpdateAttack(float dt, float localDistance, float playerDistance, float playerSpeed,
        float playerLane, float playerHeight, bool launchClear, CourseSpawnRuntime& runtime) {
        FireEvents events;
        if (dt <= 0.0f) return events;
        flashAge_ += dt;
        if (splitPending_) {
            events.split = TrySplit(playerDistance, runtime);
            return events;
        }
        if (!AttackWindow(localDistance)) return events;
        const auto* actor = Actor(runtime);
        if (!actor) return events;
        if (attackAge_ < 0.0f) {
            if (!launchClear || !actor->weaponMount.ready) return events;
            attackAge_ = 0.0f;
            events.warning = true;
            return events;
        }
        attackAge_ += dt;
        if (attackAge_ < kSplitWarning) return events;
        if (!launchClear || !actor->weaponMount.ready) {
            wait_ += dt;
            if (wait_ >= .35f) attackDone_ = true;
            return events;
        }

        lockedLane_ = playerLane;
        lockedHeight_ = playerHeight;
        lockedDistance_ = playerDistance;
        lockedSpeed_ = playerSpeed;
        const auto& muzzle = actor->weaponMount.muzzleRail[0];
        const float travel = (std::clamp)((muzzle.z - playerDistance) / (playerSpeed + kSeedSpeed), .12f, 1.5f);
        events.fired = Emit(runtime, muzzle.z, muzzle.x, muzzle.y, travel, 0.0f, 0.0f, false);
        splitPending_ = events.fired;
        if (events.fired) flashAge_ = 0.0f;
        attackDone_ = true;
        return events;
    }

private:
    bool TrySplit(float playerDistance, CourseSpawnRuntime& runtime) {
        const auto& bullets = runtime.Bullets();
        const auto seed = std::find_if(bullets.begin(), bullets.end(), [&](const auto& bullet) {
            return bullet.ownerActorId == id_ && bullet.definitionId == kProjectile &&
                bullet.active && !bullet.hitConsumed;
        });
        if (seed == bullets.end()) { splitPending_ = false; return false; }
        if (seed->age < kSplitFlight) return false;
        splitPending_ = false;
        const float distance = seed->spawnDistance + seed->distanceOffset;
        if (distance - playerDistance < kSplitClearance) return false;
        const float age = seed->age;
        const float lane = seed->lateralOffset;
        const float height = seed->verticalOffset;
        const float projectedCart = lockedDistance_ + lockedSpeed_ * age;
        const float flight = (std::max)(.11f, (distance - projectedCart) / (lockedSpeed_ + kSeedSpeed));
        if (!runtime.ConsumeProjectile(seed->projectileId)) return false;
        bool split = false;
        constexpr std::array lanes{0.0f, -1.72f, 1.72f};
        for (std::size_t i = 0; i < lanes.size(); ++i) {
            split |= Emit(runtime, distance, lane + lanes[i] * .13f, height, flight + .115f * float(i),
                age, lanes[i], true);
        }
        return split;
    }

    bool Emit(CourseSpawnRuntime& runtime, float distance, float lane, float height, float flight,
        float elapsed, float destinationLaneOffset, bool fragment) const {
        CourseBulletActor shot;
        shot.initialized = true;
        shot.frameEndLaunch = true;
        shot.definitionId = fragment ? kFragment : kProjectile;
        shot.sourceRole = "interceptor";
        shot.ownerActorId = id_;
        shot.spawnDistance = distance;
        shot.lateralOffset = shot.previousLateralOffset = lane;
        shot.verticalOffset = shot.previousVerticalOffset = height;
        const float target = lockedDistance_ + lockedSpeed_ * (elapsed + flight);
        shot.forwardSpeed = (target - distance) / flight;
        shot.lateralSpeed = (lockedLane_ + destinationLaneOffset - lane) / flight;
        shot.verticalSpeed = (lockedHeight_ - height) / flight;
        shot.maximumSpeed = std::hypot(shot.forwardSpeed, shot.lateralSpeed, shot.verticalSpeed);
        shot.radius = fragment ? .50f : .36f;
        shot.lifetime = flight + (fragment ? .24f : .38f);
        shot.damage = fragment ? 10.0f : 6.0f;
        shot.color = fragment ? ge3::Vector4{.43f, .72f, 1.0f, 1.0f} : ge3::Vector4{.55f, .97f, 1.0f, 1.0f};
        shot.impactEffectId = "ice_impact";
        shot.defenseResponses = EnemyAttackDefenseResponse::kShootDown |
            EnemyAttackDefenseResponse::kLeanLeft | EnemyAttackDefenseResponse::kLeanRight;
        return runtime.SpawnProjectile(std::move(shot));
    }

    struct SpeedChange { float start, speedBias, duration; Maneuver kind; };
    static constexpr float kSplitEnd = 2260.0f;
    static constexpr float kSplitWarning = .92f;
    static constexpr float kSplitFlight = .30f;
    static constexpr float kSplitClearance = 6.4f;
    static constexpr float kSeedSpeed = 14.0f;
    static constexpr float kWaveStart = 2340.0f;
    static constexpr std::array kSpeedChanges{
        SpeedChange{2120.0f, 14.0f, 1.22f, Maneuver::kBoost},
        SpeedChange{2250.0f, -13.0f, .67f, Maneuver::kBrake},
        SpeedChange{2312.0f, 14.0f, 1.22f, Maneuver::kBoost},
    };
    static constexpr float kManeuverWarning = .60f;
    static float Ease(float a, float b, float x) {
        const float t = (std::clamp)((x - a) / (b - a), 0.0f, 1.0f);
        return t * t * (3.0f - 2.0f * t);
    }
    Maneuver UpdateManeuver(float dt, float distance) {
        if (maneuver_ == kSpeedChanges.size() || distance >= kExit) return Maneuver::kNone;
        const auto& change = kSpeedChanges[maneuver_];
        if (maneuverAge_ < 0.0f) {
            if (distance < change.start) return Maneuver::kNone;
            maneuverAge_ = 0.0f;
            return change.kind;
        }
        maneuverAge_ += dt;
        if (maneuverAge_ >= kManeuverWarning + change.duration) {
            ++maneuver_;
            maneuverAge_ = -1.0f;
        }
        return Maneuver::kNone;
    }

    uint32_t id_ = 0;
    bool finished_ = false;
    bool attackDone_ = false, splitPending_ = false;
    std::size_t maneuver_ = 0;
    float maneuverAge_ = -1.0f;
    float origin_ = 0.0f, forward_ = 0.0f, speed_ = 36.5f;
    float attackAge_ = -1.0f, wait_ = 0.0f, flashAge_ = 1.0f;
    float lockedLane_ = 0.0f, lockedHeight_ = 0.0f, lockedDistance_ = 0.0f, lockedSpeed_ = 0.0f;
    RailCavernWaterWave::Attack waterWave_{};
    RailRillCrystalTrap crystalTrap_{};
};
