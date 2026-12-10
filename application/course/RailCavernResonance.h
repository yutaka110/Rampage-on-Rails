#pragma once

#include "CourseSpawnRuntime.h"
#include "RailCavernShield.h"
#include "../terrain/TerrainVolumeField.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <utility>

class RailCavernResonance final {
public:
    static constexpr auto kActorAsset = "cavern_resonator";
    static constexpr auto kAttackSource = "cavern_resonance_barrage";
    static constexpr float kAppearAt = 4787.0f;
    static constexpr float kWarningAt = 4815.0f;
    static constexpr float kLaunchAt = 5032.0f;
    static constexpr float kCrossingAt = 5109.0f;
    static constexpr float kExposeAt = 5284.0f;
    static constexpr float kLeaveAt = 5425.0f;
    static constexpr float kBarrageDuration = 7.0f;
    static constexpr float kShieldDamage = 24.0f;
    static constexpr float kChargePerch = 4940.0f;

    struct WallNode { ge3::Vector3 point{}, normal{}; };
    struct Contact { ge3::Vector3 point{}, normal{}; bool guarded = false; };
    struct Strike {
        float distance, floorAngle, landing, detonation;
    };
    struct Site {
        RailPathSample basis{};
        ge3::Vector3 floor{};
        float landingAge, burstAge;
    };
    static constexpr std::array kStrikes{
        Strike{5181.0f, -1.5707963f, .26f, 3.67f},
        Strike{5202.0f, -1.88f, .78f, 3.98f},
        Strike{5224.0f, -1.26f, 1.21f, 4.27f},
    };

    void Reset() { *this = {}; }

    const CourseEnemyActor* Actor(const CourseSpawnRuntime& runtime) const {
        const auto& enemies = runtime.Enemies();
        const auto it = std::find_if(enemies.begin(), enemies.end(), [&](const auto& enemy) {
            return enemy.actorId == actorId_;
        });
        return it == enemies.end() ? nullptr : &*it;
    }

    void Update(float dt, float local, float join, const RailPath& rail,
        const TerrainVolumeField& terrain, CourseSpawnRuntime& runtime) {
        launchedNow_ = false;
        if (local < kAppearAt || local >= kLeaveAt) {
            if (local >= kLeaveAt && Actor(runtime)) {
                const std::array ids{actorId_};
                runtime.RetireEnemies(ids, false);
            }
            return;
        }
        if (actorId_ == 0) {
            CourseEnemyActorDesc enemy;
            enemy.actorAssetId = kActorAsset;
            enemy.meshId = "combat_interceptor_hull";
            enemy.role = "resonator";
            enemy.spawnDistance = join + kChargePerch;
            enemy.radius = 2.35f;
            enemy.localScale = {2.18f, 1.72f, 1.78f};
            enemy.color = {.47f, .25f, .67f, 1.0f};
            enemy.hitPoints = 34.0f;
            enemy.lifetime = 90.0f;
            enemy.establishedEntrance = true;
            enemy.suppressFire = true;
            if (!runtime.SpawnEnemyActor(std::move(enemy))) return;
            actorId_ = runtime.Enemies().back().actorId;
            BuildWall(terrain, join);
            for (size_t i = 0; i < kStrikes.size(); ++i) {
                const auto& strike = kStrikes[i];
                const float distance = join + strike.distance;
                const auto basis = rail.Evaluate(distance);
                const auto floor = terrain.SurfacePoint(distance, strike.floorAngle);
                sites_[i] = {basis, Add(floor, Scale(basis.up, .46f)), 0.0f, 0.0f};
            }
        }
        const auto* actor = Actor(runtime);
        if (actor && actor->desc.hitPoints > 0.0f) {
            const float departure = (std::max)(0.0f, local - 4880.0f);
            const float approach = Smooth((local - 5158.0f) / (kExposeAt - 5158.0f));
            const float patrol = kChargePerch + departure * Smooth(departure / 65.0f);
            const float distance = join + std::lerp(patrol, 5393.0f, approach);
            const float flank = ClearFlank(terrain, rail, distance, std::lerp(13.0f, 1.5f, approach));
            const float height = std::lerp(9.7f, 7.2f, approach);
            runtime.SetEnemyStartupFlight(actorId_, distance, 0.0f, flank,
                height + .35f * std::sin(local * .044f), {0.0f, 3.14159265f, .10f * (1.0f - approach)});
            exposed_ = local >= kExposeAt;
            runtime.SetScriptedEnemyTargetable(actorId_, exposed_);
        }
        charge_ = Smooth((local - kWarningAt) / (kLaunchAt - kWarningAt));
        previousAge_ = age_;
        if (launched_) {
            age_ += dt;
        } else if (local >= kLaunchAt) {
            launched_ = launchedNow_ = true;
        }
    }

    std::optional<Contact> CheckContact(float local, const RailCavernShield::Pose& current,
        RailCavernShield& shield) {
        if (!BarrageVisible()) return {};
        for (size_t i = 0; i < kStrikes.size(); ++i) {
            const auto site = StrikeSite(i);
            if (contacts_[i] || site.burstAge < 0.0f || site.burstAge > .36f ||
                std::abs(local - kStrikes[i].distance) > 26.0f) continue;
            const auto& pose = shield.Active() ? shield.CurrentPose() : current;
            const auto delta = Subtract(site.floor, pose.center);
            const float along = Dot(delta, site.basis.tangent);
            const float lateral = Dot(delta, site.basis.right);
            const float height = -Dot(delta, site.basis.up);
            const float radius = std::lerp(5.0f, 20.0f, Smooth(site.burstAge / .31f));
            if (std::hypot(along, lateral) > radius + (shield.Active() ? 3.8f : 1.55f) ||
                height < -2.0f || height > std::lerp(10.0f, 28.0f, Smooth(site.burstAge / .18f))) continue;
            const auto toward = Normalize(Add(Scale(site.basis.tangent, along),
                Add(Scale(site.basis.right, lateral), Scale(site.basis.up, -2.0f))));
            contacts_[i] = true;
            if (!shield.Active()) return Contact{Add(pose.center, Scale(toward, 1.55f)), toward, false};
            const auto horizontal = Normalize({Dot(toward, pose.right), 0.0f, Dot(toward, pose.forward)});
            const ge3::Vector3 unit{horizontal.x * .9693f, -.246f, horizontal.z * .9693f};
            const auto point = pose.Point(unit);
            shield.Record({unit, point, Scale(toward, -1.0f)}, kShieldDamage);
            return Contact{point, toward, true};
        }
        return {};
    }

    bool HasWallWarning() const { return actorId_ != 0 && charge_ > 0.0f && (!launched_ || age_ < .95f); }
    bool BarrageVisible() const { return launched_ && age_ < kBarrageDuration; }
    bool LaunchedNow() const { return launchedNow_; }
    bool Consumed() const { return std::any_of(contacts_.begin(), contacts_.end(), [](bool hit) { return hit; }); }
    bool Exposed() const { return exposed_; }
    bool ShowGuardPrompt() const { return BarrageVisible() && age_ >= 2.35f && age_ < 4.55f && !Consumed(); }
    float Charge() const { return charge_; }
    float Age() const { return age_; }
    bool Reached(float time) const { return launched_ && previousAge_ < time && age_ >= time; }
    Site StrikeSite(size_t index) const {
        auto site = sites_[index];
        site.landingAge = age_ - kStrikes[index].landing;
        site.burstAge = age_ - kStrikes[index].detonation;
        return site;
    }
    const auto& Wall() const { return wall_; }
    const auto& Branches() const { return branches_; }
    static constexpr std::array kBranchStarts{10u, 21u, 33u};

    static ge3::Vector3 EnemyCenter(const CourseEnemyActor& actor, const RailPath& rail) {
        const auto sample = rail.Evaluate(actor.desc.spawnDistance + actor.desc.distanceOffset);
        return Add(sample.position, Add(Scale(sample.right, actor.desc.lateralOffset),
            Scale(sample.up, actor.desc.verticalOffset)));
    }

    static ge3::Vector3 WeakPointCenter(const CourseEnemyActor& actor, const RailPath& rail) {
        const auto sample = rail.Evaluate(actor.desc.spawnDistance + actor.desc.distanceOffset);
        return Add(EnemyCenter(actor, rail), Add(Scale(sample.tangent, -4.30f), Scale(sample.up, .35f)));
    }

private:
    static ge3::Vector3 Add(ge3::Vector3 a, ge3::Vector3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
    static ge3::Vector3 Subtract(ge3::Vector3 a, ge3::Vector3 b) { return Add(a, Scale(b, -1.0f)); }
    static ge3::Vector3 Scale(ge3::Vector3 v, float s) { return {v.x * s, v.y * s, v.z * s}; }
    static float Dot(ge3::Vector3 a, ge3::Vector3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
    static ge3::Vector3 Normalize(ge3::Vector3 v) { return Scale(v, 1.0f / std::sqrt((std::max)(1e-6f, Dot(v, v)))); }
    static float Smooth(float t) { return RailCavernShield::Smooth(t); }

    static float ClearFlank(const TerrainVolumeField& terrain, const RailPath& rail, float distance, float requested) {
        // The wide hull spans about ten metres to either side of its centre.
        constexpr float kWallReserve = 17.0f;
        for (float along : {-7.0f, 0.0f, 7.0f}) {
            const auto section = rail.Evaluate(distance + along);
            for (float angle : {.24f, .49f}) {
                const auto surface = terrain.SurfacePoint(distance + along, angle);
                const float wall = Dot(Subtract(surface, section.position), section.right);
                requested = (std::min)(requested, wall - kWallReserve);
            }
        }
        return (std::max)(requested, 0.0f);
    }

    void BuildWall(const TerrainVolumeField& terrain, float join) {
        const auto sample = [&](float t, float branchAngle) {
            const float distance = join + std::lerp(4924.0f, kCrossingAt, t);
            const float angle = std::lerp(.90f, .08f, t) +
                .065f * std::sin(t * 44.0f) + .043f * std::sin(t * 103.0f) + branchAngle;
            ge3::Vector3 normal;
            const auto surface = terrain.SurfacePoint(distance, angle, &normal);
            return WallNode{Subtract(surface, Scale(normal, .92f)), normal};
        };
        for (size_t i = 0; i < wall_.size(); ++i)
            wall_[i] = sample(float(i) / float(wall_.size() - 1), 0.0f);
        for (size_t branch = 0; branch < branches_.size(); ++branch) {
            const float start = float(kBranchStarts[branch]) / float(wall_.size() - 1);
            const float sign = branch == 1 ? -1.0f : 1.0f;
            for (size_t i = 0; i < branches_[branch].size(); ++i) {
                const float t = float(i) / float(branches_[branch].size() - 1);
                branches_[branch][i] = sample(start + t * .10f, sign * (.27f * t + .045f * std::sin(t * 11.0f)));
            }
        }
    }

    std::array<WallNode, 48> wall_{};
    std::array<std::array<WallNode, 8>, kBranchStarts.size()> branches_{};
    std::array<Site, kStrikes.size()> sites_{};
    std::array<bool, kStrikes.size()> contacts_{};
    uint32_t actorId_ = 0;
    bool launched_ = false, launchedNow_ = false, exposed_ = false;
    float charge_ = 0.0f, previousAge_ = 0.0f, age_ = 0.0f;
};
