#pragma once

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <span>
#include <string>

#include "PlayerDamageSystem.h"
#include "RailVehicleHealthDisplay.h"
#include "WeaponFeedbackSystem.h"

class RailDamageNumbers final {
public:
    enum class Target { kEnemyHull, kEnemyShield, kPlayerHull, kPlayerShield };

    struct Number {
        Target target{};
        uint32_t actorId = 0;
        ge3::Vector3 impact{};
        float amount = 0.0f;
        float age = 0.0f;
    };

    static constexpr float kLifetime = 0.64f;

    void Reset(uint64_t lastWeaponSequence = 0) {
        numbers_ = {};
        lastWeaponSequence_ = lastWeaponSequence;
    }

    void Update(float dt, const WeaponFeedbackSystem& weaponFeedback,
        std::span<const PlayerDamageResult> playerHits, float playerShieldDamage, float vehicleHealthScale=0.0f) {
        for (auto& number : numbers_) {
            number.age += dt;
            if (number.age >= kLifetime) number.amount = 0.0f;
        }

        const auto& events = weaponFeedback.RecentEvents();
        if (events.empty() || events.back().sequence < lastWeaponSequence_)
            lastWeaponSequence_ = 0;
        for (const auto& event : events) {
            if (event.sequence <= lastWeaponSequence_) continue;
            lastWeaponSequence_ = event.sequence;
            if (event.hitKind != RailAimHitKind::kEnemy) continue;
            Add(event.shieldHit ? Target::kEnemyShield : Target::kEnemyHull,
                event.targetActorId, event.worldPosition, event.durabilityDamage);
        }
        for (const auto& hit : playerHits) {
            if(!hit.accepted) continue;
            const float amount=vehicleHealthScale>0.0f
                ? static_cast<float>(RailVehicleHealthDisplay::Loss(hit.hitPointsBefore,hit.hitPointsAfter,vehicleHealthScale))
                : hit.appliedDamage;
            Add(Target::kPlayerHull,0,{},amount);
        }
        Add(Target::kPlayerShield, 0, {}, playerShieldDamage);
    }

    const auto& Items() const { return numbers_; }

    static std::string Format(float amount) {
        if (amount < 0.005f) return "<0.01";
        char buffer[48]{};
        const auto result = std::to_chars(buffer, buffer + sizeof(buffer), amount, std::chars_format::fixed, 2);
        auto* end = result.ptr;
        while (end > buffer && end[-1] == '0') --end;
        if (end > buffer && end[-1] == '.') --end;
        return std::string(buffer, end);
    }

private:
    static constexpr float kStackTimeout = 0.5f;

    static bool IsEnemyTarget(Target target) {
        return target == Target::kEnemyHull || target == Target::kEnemyShield;
    }

    void Add(Target target, uint32_t actorId, ge3::Vector3 impact, float amount) {
        if (!std::isfinite(amount) || amount <= 0.0f) return;
        auto slot = std::find_if(numbers_.begin(), numbers_.end(), [&](const Number& number) {
            return number.amount > 0.0f && number.actorId == actorId &&
                (number.target == target || (IsEnemyTarget(number.target) && IsEnemyTarget(target)));
        });
        if (slot != numbers_.end() && slot->age < kStackTimeout) {
            slot->target = target;
            slot->impact = impact;
            slot->amount += amount;
            slot->age = 0.0f;
            return;
        }
        if (slot == numbers_.end()) {
            slot = std::find_if(numbers_.begin(), numbers_.end(),
                [](const Number& number) { return number.amount <= 0.0f; });
            if (slot == numbers_.end()) {
                slot = std::max_element(numbers_.begin(), numbers_.end(),
                    [](const Number& a, const Number& b) { return a.age < b.age; });
            }
        }
        *slot = {target, actorId, impact, amount};
    }

    std::array<Number, 16> numbers_{};
    uint64_t lastWeaponSequence_ = 0;
};
