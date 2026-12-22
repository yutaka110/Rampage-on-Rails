#include <cstdint>
#include "application/course/RailCavernWaterWave.h"
#include "application/course/RailVehicleMountedDefenseSystem.h"
#include "application/course/RailVehicleMountedEvasionSystem.h"

#include <cmath>
#include <iostream>

namespace {
using namespace RailCavernWaterWave;

bool RunCrossing(float dt, float speedFactor, float dodgeDirection, bool expectedHit) {
    Attack attack;
    constexpr float kPlayerSpeed = 36.45f;
    attack.Start(1, CruiseCrossingDistance(0.0f, kPlayerSpeed), 12.0f);
    RailVehicleMountedEvasionSystem evasion;
    RailVehicleMountedDefenseSystem defense;
    const RailVehicleDefinition vehicleDefinition{};
    RailVehicleRuntimeState vehicle{};
    vehicle.initialized = true;
    float speed = kPlayerSpeed;
    Target previous{0.0f, 0.0f, 1.4f, .82f};
    std::uint32_t crossings = 0;
    bool correct = true;
    for (float time = dt; time < 2.9f; time += dt) {
        if (time >= .20f)
            speed = std::lerp(speed, kPlayerSpeed * speedFactor, 1.0f - std::exp(-dt * 9.0f));
        vehicle.distance += speed * dt;
        const float gap = attack.CrestDistance(attack.Age(), 0.0f) - vehicle.distance;
        RailVehicleMountedEvasionInput input{};
        input.deltaTime = dt;
        input.vehicleDefinition = &vehicleDefinition;
        input.vehicleState = &vehicle;
        input.directionX = dodgeDirection;
        input.evadePressed = dodgeDirection != 0.0f && attack.Fired() && !attack.Passed() &&
            gap > 0.0f && gap <= (kSpeed + kPlayerSpeed) * .155f;
        const auto& motion = evasion.Update(input);
        const auto& defenseFrame = defense.Update({&vehicleDefinition, &vehicle, &motion, true});
        const Target current{vehicle.distance, motion.state.lateralOffset, 1.4f,
            .82f * defenseFrame.state.hitboxRadiusScale};
        if (const auto crossing = attack.Update(dt, true, previous, current)) {
            const float fraction = (crossing->age - (attack.Age() - dt)) / dt;
            const float playerDistance = std::lerp(previous.distance, current.distance, fraction);
            const float crestDistance = attack.CrestDistance(crossing->age, crossing->lateral);
            correct &= crossing->hit == expectedHit && std::abs(crestDistance - playerDistance) < .002f &&
                std::abs(crossing->distance - crestDistance) < .002f && crossing->age >= kWarningSeconds;
            ++crossings;
        }
        previous = current;
    }
    return correct && crossings == 1 && attack.Passed() && !attack.Visible();
}

bool RunInterruptions() {
    Attack interrupted;
    interrupted.Start(1, 78.0f, 12.0f);
    const Target still{0.0f, 0.0f, 1.4f, .82f};
    if (interrupted.Update(.4f, false, still, still) || interrupted.Visible()) return false;

    Attack committed;
    committed.Start(2, 78.0f, 12.0f);
    if (committed.Update(1.0f, true, still, still) || !committed.Fired()) return false;
    const Target forward{68.0f, 0.0f, 1.4f, .82f};
    const auto crossing = committed.Update(.4f, false, still, forward);
    return crossing && crossing->hit;
}

bool RunApproach() {
    Attack attack;
    attack.Start(1, 78.0f, 12.0f);
    const float middle = (kBankHoldEnd + kFloodFullAge) * .5f;
    const float launchInnerEdge = attack.Left(kWarningSeconds);
    return launchInnerEdge > 0.0f && launchInnerEdge < attack.LaunchLane() &&
        attack.Right(kWarningSeconds) > attack.LaunchLane() &&
        attack.Left(middle) > kLeft && attack.Left(middle) < launchInnerEdge &&
        attack.Left(kFloodFullAge) == kLeft &&
        Attack::BaseHeight(attack.LaunchLane()) == kWaterwayHeight &&
        attack.CrestDistance(middle, attack.LaunchLane()) > attack.CrestDistance(middle, 0.0f);
}
}

int main() {
    for (const float dt : {1.0f / 120.0f, 1.0f / 60.0f, 1.0f / 30.0f, 1.0f / 20.0f}) {
        if (RunCrossing(dt, 1.0f, 0.0f, true) && RunCrossing(dt, 1.0f, -1.0f, true) &&
            RunCrossing(dt, .60f, 0.0f, false) && RunCrossing(dt, 1.20f, 0.0f, false)) continue;
        std::cerr << "Wave crossing failed at dt=" << dt << '\n';
        return 1;
    }
    if (!RunInterruptions()) {
        std::cerr << "Wave interruption failed\n";
        return 1;
    }
    if (!RunApproach()) {
        std::cerr << "Wave did not move from the waterway to the track\n";
        return 1;
    }
    std::cout << "Boost clears before the crest spreads, braking clears after it collapses, and the normal-speed cart is hit at 20–120 fps.\n";
}
