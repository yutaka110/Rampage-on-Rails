#include <cstdint>
#include "RailRearPursuitRules.h"
#include "RailTurretGeometry.h"
#include "EnemyTargetingSystem.h"
#include "RailGatlingAttack.h"
#include "RailCavernLightning.h"
#include "RailHeavyAttack.h"
#include "RailGroundBatteryAttack.h"

#include "CourseSpawnRuntime.h"
#include "EnemyCombatPresentationBridge.h"
#include "EnemyEncounterReadabilityDirector.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace {
bool CompensatesAutomaticTravel(const CourseEnemyActor& actor) {
    const auto trajectory=actor.desc.projectileDefinition.trajectory;
    return (actor.HoldsCombatPositionUntilResolved() || RailGroundBattery::IsPredictive(actor.desc.actorAssetId) ||
        actor.desc.actorAssetId==RailGatling::kCavernWeapon || actor.desc.actorAssetId==RailCavernLightning::kActor) &&
        (trajectory==EnemyProjectileTrajectory::kDirect || trajectory==EnemyProjectileTrajectory::kPredictive ||
            trajectory==EnemyProjectileTrajectory::kHoming);
}

ge3::Vector3 Unit(ge3::Vector3 v) {
    const float length = std::sqrt(v.x*v.x+v.y*v.y+v.z*v.z);
    return length > 0.0001f ? ge3::Vector3{v.x/length,v.y/length,v.z/length} : ge3::Vector3{0,0,-1};
}

ge3::Vector3 TransformAnchor(ge3::Vector3 p, const TwinShieldDronePose& pose) {
    const auto matrix=ge3::MakeAffineMatrix(pose.scale,pose.rotation,pose.position);
    return {p.x*matrix.m[0][0]+p.y*matrix.m[1][0]+p.z*matrix.m[2][0]+matrix.m[3][0],
        p.x*matrix.m[0][1]+p.y*matrix.m[1][1]+p.z*matrix.m[2][1]+matrix.m[3][1],
        p.x*matrix.m[0][2]+p.y*matrix.m[1][2]+p.z*matrix.m[2][2]+matrix.m[3][2]};
}

ge3::Vector3 ProjectMuzzleToRail(const RailPath& rail, ge3::Vector3 world, float hint) {
    // Solve the local rail cross-section, rather than projecting onto only the
    // actor's center tangent. That approximation detaches barrels on bends.
    const auto residual=[&](float d) {
        const auto sample=rail.Evaluate(d);
        return (world.x-sample.position.x)*sample.tangent.x+
            (world.y-sample.position.y)*sample.tangent.y+
            (world.z-sample.position.z)*sample.tangent.z;
    };
    float distance=(std::clamp)(hint,0.0f,rail.Length());
    for(std::int32_t i=0;i<12;++i) {
        const float f=residual(distance);
        if(std::abs(f)<0.00001f) break;
        const float lo=(std::max)(0.0f,distance-0.05f);
        const float hi=(std::min)(rail.Length(),distance+0.05f);
        const float derivative=(residual(hi)-residual(lo))/(std::max)(0.00001f,hi-lo);
        if(std::abs(derivative)<0.0001f) break;
        distance=(std::clamp)(distance-(std::clamp)(f/derivative,-8.0f,8.0f),0.0f,rail.Length());
    }
    const auto sample=rail.Evaluate(distance);
    const ge3::Vector3 delta{world.x-sample.position.x,world.y-sample.position.y,world.z-sample.position.z};
    return {delta.x*sample.right.x+delta.y*sample.right.y+delta.z*sample.right.z,
        delta.x*sample.up.x+delta.y*sample.up.y+delta.z*sample.up.z,distance};
}

void PrepareWeaponMount(CourseEnemyActor& actor,const EnemyTargetingFrameInput& input) {
    auto& mount=actor.weaponMount;
    const auto previous=mount.dronePose;
    const bool hadPrevious=mount.ready;
    mount={};
    const bool cavernLightning = actor.desc.meshId == RailCavernLightning::kMesh;
    const bool airframe=cavernLightning || actor.desc.meshId=="combat_sniper_hull" || actor.desc.meshId=="combat_interceptor_hull";
    if(actor.startupFlightControlled || (actor.desc.meshId!="twin_shield_hull" && !airframe) || !input.railPath ||
        !input.hasCameraPosition || input.railPath->Length()<=0 ||
        actor.combatState.phase==EnemyCombatPhase::kDying || actor.combatState.phase==EnemyCombatPhase::kRetired) return;
    const auto animation=ResolveEnemyCombatActorPresentation(actor,input.presentationSettings?
        *input.presentationSettings:EnemyCombatPresentationSettings{});
    const float distance=actor.desc.spawnDistance+actor.desc.distanceOffset;
    const auto sample=input.railPath->Evaluate(distance);
    auto& pose=mount.dronePose;
    pose.visible=true;
    pose.charge=animation.weaponCharge;
    pose.flash=animation.flashStrength;
    pose.position=ResolveEnemyProjectileWorldPosition(*input.railPath, {actor.desc.lateralOffset,actor.desc.verticalOffset,distance});
    pose.position.x+=sample.tangent.x*animation.forwardOffset+sample.right.x*animation.lateralOffset+sample.up.x*animation.verticalOffset;
    pose.position.y+=sample.tangent.y*animation.forwardOffset+sample.right.y*animation.lateralOffset+sample.up.y*animation.verticalOffset;
    pose.position.z+=sample.tangent.z*animation.forwardOffset+sample.right.z*animation.lateralOffset+sample.up.z*animation.verticalOffset;
    if(hadPrevious && std::isfinite(input.deltaTime) && input.deltaTime>0.00001f) {
        const float inverseTime=1.0f/input.deltaTime;
        const ge3::Vector3 velocity{(pose.position.x-previous.position.x)*inverseTime,
            (pose.position.y-previous.position.y)*inverseTime,(pose.position.z-previous.position.z)*inverseTime};
        const float speed2=velocity.x*velocity.x+velocity.y*velocity.y+velocity.z*velocity.z;
        // Reject teleports/editor corrections rather than launching a wreck at
        // an unbounded speed. Prediction copies never publish this velocity.
        if(std::isfinite(speed2) && speed2<=60.0f*60.0f) {
            pose.flightVelocity=velocity;pose.hasFlightVelocity=true;
        }
    } else if(hadPrevious) {
        pose.flightVelocity=previous.flightVelocity;pose.hasFlightVelocity=previous.hasFlightVelocity;
    }
    if(airframe) {
        pose.rotation={std::asin((std::clamp)(-sample.tangent.y,-1.0f,1.0f))+actor.desc.localRotation.x+animation.rotationOffset.x,
            std::atan2(sample.tangent.x,sample.tangent.z)+actor.desc.localRotation.y+animation.rotationOffset.y,
            actor.desc.localRotation.z+animation.rotationOffset.z};
    } else pose.rotation=ResolveTwinShieldDroneFacing(sample.tangent,pose.position,
        input.cameraPosition,actor.desc.localRotation,animation.rotationOffset,false);
    float readableScale=1.0f;
    if(input.readability) if(const auto* readable=input.readability->FindActor(actor.actorId))
        readableScale=(std::max)(1.0f,readable->presentationScale);
    const bool elite=IsRailElitePursuer(actor.desc.actorAssetId);
    const float modelSize=elite?kElitePursuerModelScale:actor.desc.radius*(airframe?1.0f:kTwinShieldGameplayModelScale);
    const float size=(std::max)(0.01f,modelSize*
        (actor.combatState.initialized?actor.combatState.presentationScale:1.0f)*animation.scaleMultiplier*readableScale);
    pose.scale={size*(std::max)(0.01f,actor.desc.localScale.x),size*(std::max)(0.01f,actor.desc.localScale.y),
        size*(std::max)(0.01f,actor.desc.localScale.z)};
    if (cavernLightning || actor.desc.actorAssetId == RailGatling::kCavernWeapon) {
        const auto muzzle = cavernLightning ? RailCavernLightning::kMuzzle : RailGatling::kCavernMuzzle;
        mount.muzzleRail[0] = ProjectMuzzleToRail(*input.railPath, TransformAnchor(muzzle, pose), distance);
        mount.muzzleRail[1] = mount.muzzleRail[0];
        mount.ready = true;
        return;
    }
    // Authored gun lips in TwinShieldHull.obj after Assimp's LH conversion.
    for(std::int32_t barrel=0;barrel<2;++barrel) {
        const float side=barrel==0?-1.0f:1.0f;
        const ge3::Vector3 local=airframe ? (actor.desc.meshId=="combat_sniper_hull"?
            ge3::Vector3{0,-.02f,-1.235f}:ge3::Vector3{side*.19f,-.24f,-1.115f}) :
            elite ? ge3::Vector3{side*.73f,-.18f,actor.desc.actorAssetId=="rear_fang"?-2.03f:-1.43f}
            : ge3::Vector3{side*.30f,-.61f,-.94f};
        mount.muzzleRail[barrel]=ProjectMuzzleToRail(*input.railPath,TransformAnchor(local,pose),distance);
    }
    mount.ready=true;
}

uint32_t PrepareScheduledWeaponMount(CourseEnemyActor& actor,
        const EnemyTargetingFrameInput& input, float delay) {
    auto& mount=actor.weaponMount;
    mount.scheduledPredictionRequested=false;
    mount.scheduledPredictionReady=false;
    const auto* travel=actor.targetingState.forwardTravelPrediction.get();
    if (!mount.ready || !travel || travel->samples.size()<2 ||
        !actor.behaviorState.initialized || !actor.HoldsCombatPositionUntilResolved() ||
        delay<=0.000001f) return 0;
    mount.scheduledPredictionRequested=true;
    mount.scheduledDelaySeconds=delay;
    if (!std::isfinite(delay) || delay>travel->HorizonSeconds()) return 0;

    auto future=actor;
    future.attackState.committedThisFrame=false;
    const auto& behavior=actor.behaviorState;
    const auto& home=actor.formationState;
    const bool spacing=home.hoverInitialized && home.hoverGoalReady;
    // Preserve the already resolved home/entrance contribution. Only the
    // smoothed hover correction is advanced; crowd/terrain queries stay live.
    const ge3::Vector3 additive{
        actor.desc.lateralOffset-behavior.authoredLateralOffset-behavior.behaviorLateralOffset-
            behavior.safetyLateralOffset-(spacing?home.hoverLateralOffset:0.0f),
        actor.desc.verticalOffset-behavior.authoredVerticalOffset-behavior.behaviorVerticalOffset-
            (spacing?home.hoverVerticalOffset:0.0f),
        actor.desc.distanceOffset-behavior.authoredForwardOffset-behavior.integratedForwardOffset-
            behavior.behaviorForwardOffset-(spacing?home.hoverForwardOffset:0.0f)};
    // Follow the moving camera in rail coordinates as well, so camera-facing
    // hulls do not retain today's heading while rounding a future bend.
    const ge3::Vector3 cameraRail=ProjectMuzzleToRail(*input.railPath,input.cameraPosition,input.playerDistance);
    const float startDistance=travel->samples.front().distance;
    const float baseStep=travel->samples[1].seconds;
    // Bound work even for unusually long authored charge times. No model or
    // terrain work is done inside this loop; anchors are evaluated only once.
    const float step=(std::max)(delay/240.0f,baseStep);
    const uint32_t count=(std::min)(240u,static_cast<uint32_t>(std::ceil(delay/step)));
    float previousTime=0.0f,previousDistance=input.playerDistance;
    for(uint32_t index=1;index<=count;++index) {
        const float time=index==count?delay:(std::min)(delay,index*step);
        const float dt=time-previousTime;
        const float distance=input.playerDistance+travel->DistanceAt(time)-startDistance;
        const float speed=(std::clamp)((distance-previousDistance)/dt,0.0f,160.0f);
        EnemyCombatSystem::AdvancePoseForPrediction(future,dt);
        future.behaviorState.stateElapsedSeconds+=dt;
        future.behaviorState.attackTimeRemaining=(std::max)(0.0f,
            actor.behaviorState.attackTimeRemaining-time);
        AdvanceEnemyBehaviorMovement(future,dt,distance,speed);
        if(spacing) AdvanceEnemyHoverSpacing(future,dt);
        future.desc.lateralOffset+=additive.x+(spacing?future.formationState.hoverLateralOffset:0.0f);
        future.desc.verticalOffset+=additive.y+(spacing?future.formationState.hoverVerticalOffset:0.0f);
        future.desc.distanceOffset+=additive.z+(spacing?future.formationState.hoverForwardOffset:0.0f);
        // Production increments age after movement, before preparing mounts.
        future.age+=dt;
        previousTime=time;
        previousDistance=distance;
    }
    auto futureInput=input;
    futureInput.deltaTime=0;
    const float playerTravel=travel->DistanceAt(delay)-startDistance;
    futureInput.cameraPosition=ResolveEnemyProjectileWorldPosition(*input.railPath, {cameraRail.x,cameraRail.y,cameraRail.z+playerTravel});
    PrepareWeaponMount(future,futureInput);
    if(future.weaponMount.ready) {
        for(std::int32_t barrel=0;barrel<2;++barrel) mount.scheduledMuzzleRail[barrel]=future.weaponMount.muzzleRail[barrel];
        mount.scheduledPredictionReady=true;
    }
    return count;
}

} // namespace

namespace {
double EarliestQuadraticRoot(double a, double b, double c, double minimum, double maximum) {
    double time = std::numeric_limits<double>::infinity();
    const auto accept = [&](double root) {
        if (std::isfinite(root) && root >= minimum && root <= maximum)
            time = (std::min)(time, root);
    };
    if (std::abs(a) < 1.0e-10) {
        if (b != 0.0) accept(-c / b);
        else if (std::abs(c) < 1.0e-8) accept(minimum);
    } else {
        double discriminant = b*b - 4.0*a*c;
        const double rounding = 8.0*std::numeric_limits<double>::epsilon()*
            (std::max)(1.0, b*b + std::abs(4.0*a*c));
        if (discriminant >= -rounding) {
            const double q = -0.5*(b + std::copysign(std::sqrt((std::max)(0.0, discriminant)), b));
            accept(q / a);
            if (q != 0.0) accept(c / q);
        }
    }
    return time;
}
} // namespace

EnemyForwardInterceptSolution SolveEnemyPredictedForwardIntercept(
        const RailTravelPrediction& prediction, float launchDelaySeconds,
        ge3::Vector3 relativeAtLaunch, float speed, float lifetime) {
    if (prediction.samples.size() < 2 || !std::isfinite(launchDelaySeconds) || launchDelaySeconds < 0.0f ||
        !std::isfinite(relativeAtLaunch.x) || !std::isfinite(relativeAtLaunch.y) || !std::isfinite(relativeAtLaunch.z) ||
        !std::isfinite(speed) || speed <= 0.0f || !std::isfinite(lifetime) || lifetime <= 0.0f)
        return {};
    const double baseDistance = prediction.DistanceAt(launchDelaySeconds);
    const double lateralSquared = static_cast<double>(relativeAtLaunch.x)*relativeAtLaunch.x +
        static_cast<double>(relativeAtLaunch.y)*relativeAtLaunch.y;
    const double speedSquared = static_cast<double>(speed)*speed;
    // Each forecast interval is linear in rail distance. Solve its quadratic
    // exactly, including two crossings or a tangent hit between sample points.
    for (size_t index = 1; index < prediction.samples.size(); ++index) {
        const auto& from = prediction.samples[index - 1];
        const auto& to = prediction.samples[index];
        const double start = (std::max)(0.0, static_cast<double>(from.seconds) - launchDelaySeconds);
        const double end = (std::min)(static_cast<double>(lifetime), static_cast<double>(to.seconds) - launchDelaySeconds);
        if (end < start) continue;
        const double velocity = (to.distance - static_cast<double>(from.distance)) / (to.seconds - static_cast<double>(from.seconds));
        const double z = relativeAtLaunch.z + from.distance - baseDistance +
            velocity*(launchDelaySeconds + start - from.seconds);
        const double root = EarliestQuadraticRoot(velocity*velocity - speedSquared,
            2.0*(z*velocity - speedSquared*start),
            lateralSquared + z*z - speedSquared*start*start, 0.0, end - start);
        if (!std::isfinite(root)) continue;
        const float flight = static_cast<float>(start + root);
        if (start + root >= lifetime || flight >= lifetime)
            return {0.0f, EnemyForwardInterceptStatus::kBeyondLifetime};
        return {flight, EnemyForwardInterceptStatus::kReachable};
    }
    // No extrapolation at the forecast boundary: a long-lived authored shot
    // cannot claim reachability using an invented future speed.
    return {0.0f, EnemyForwardInterceptStatus::kNoFutureIntersection};
}

EnemyForwardInterceptSolution SolveEnemyForwardIntercept(
    ge3::Vector3 relative, float forwardVelocity, float speed, float lifetime) {
    if (!std::isfinite(relative.x) || !std::isfinite(relative.y) || !std::isfinite(relative.z) ||
        !std::isfinite(forwardVelocity) || !std::isfinite(speed) || !std::isfinite(lifetime) ||
        speed <= 0.0f || lifetime <= 0.0f) return {};
    const double v = forwardVelocity, s = speed;
    const double a = v*v-s*s;
    const double b = 2.0*relative.z*v;
    const double c = static_cast<double>(relative.x)*relative.x+
        static_cast<double>(relative.y)*relative.y+static_cast<double>(relative.z)*relative.z;
    if (c < 0.00000001) return {0.0f, EnemyForwardInterceptStatus::kReachable};
    double time = std::numeric_limits<double>::infinity();
    const auto accept = [&](double root) {
        if (std::isfinite(root) && root >= 0.0) time = (std::min)(time, root);
    };
    if (std::abs(a) <= 1.0e-10*(v*v+s*s)) {
        if (b != 0.0) accept(-c/b);
    } else {
        double discriminant = b*b-4.0*a*c;
        const double rounding = 8.0*std::numeric_limits<double>::epsilon()*
            (std::max)(1.0, b*b+std::abs(4.0*a*c));
        if (discriminant >= -rounding) {
            discriminant = (std::max)(0.0, discriminant);
            const double q = -0.5*(b+std::copysign(std::sqrt(discriminant), b));
            accept(q/a);
            if (q != 0.0) accept(c/q);
        }
    }
    if (!std::isfinite(time)) return {0.0f, EnemyForwardInterceptStatus::kNoFutureIntersection};
    // Runtime expires a projectile at age >= lifetime. A root at that exact
    // boundary is not a usable hit, and must not be clamped to a fake solution.
    const float seconds = static_cast<float>(time);
    if (time >= lifetime || seconds >= lifetime)
        return {0.0f, EnemyForwardInterceptStatus::kBeyondLifetime};
    return {seconds, EnemyForwardInterceptStatus::kReachable};
}

ge3::Vector3 ResolveEnemyProjectileWorldPosition(const RailPath& rail,ge3::Vector3 p) {
    return ResolveEnemyProjectileWorldPosition(rail.Evaluate(p.z),p);
}

ge3::Vector3 ResolveEnemyProjectileWorldPosition(const RailPathSample& sample,ge3::Vector3 p) {
    return {sample.position.x+sample.right.x*p.x+sample.up.x*p.y,
        sample.position.y+sample.right.y*p.x+sample.up.y*p.y,
        sample.position.z+sample.right.z*p.x+sample.up.z*p.y};
}

ge3::Vector3 ResolveEnemyProjectileMuzzleRailPosition(const CourseEnemyActor& actor,std::int32_t index,float launchDelaySeconds) {
    if(actor.desc.meshId=="gatling_turret") {
        const auto forward=ResolveTurretAimDirection(actor);
        const auto right=Unit({-forward.z,0,forward.x});
        const ge3::Vector3 up{right.y*forward.z-right.z*forward.y,right.z*forward.x-right.x*forward.z,
            right.x*forward.y-right.y*forward.x};
        const float phase=RailTurret::RotorAngle(actor.turretMotion,actor.age,launchDelaySeconds);
        const float recoil=launchDelaySeconds>0?0:RailTurret::Recoil(actor.turretMotion,actor.desc.meshId,actor.age);
        const auto p=RailTurret::MuzzleLocalAtPhase(actor.desc.meshId,index,phase,recoil);
        const float r=actor.desc.radius;
        return {actor.desc.lateralOffset+r*(-forward.x*p.z+right.x*p.x+up.x*p.y),
            actor.desc.verticalOffset+r*(-forward.y*p.z+right.y*p.x+up.y*p.y),
            actor.desc.spawnDistance+actor.desc.distanceOffset+r*(-forward.z*p.z+right.z*p.x+up.z*p.y)};
    }
    if(actor.weaponMount.ready && (actor.desc.meshId=="twin_shield_hull" || actor.desc.meshId==RailCavernLightning::kMesh ||
        actor.desc.meshId=="combat_sniper_hull" || actor.desc.meshId=="combat_interceptor_hull")) {
        const std::int32_t barrel=actor.desc.meshId=="combat_interceptor_hull" && actor.desc.bulletCount==1
            ? std::int32_t(actor.fireSequence&1u) : (index&1);
        return actor.weaponMount.muzzleRail[barrel];
    }
    if(actor.desc.meshId=="carrier_heavy_turret")return ResolveTurretMuzzleRailPosition(actor,0);
    if(RailTurret::IsMesh(actor.desc.meshId) && actor.targetingState.solutionLocked &&
        actor.targetingState.attackIntentSequence==actor.attackState.intentSequence &&
        actor.targetingState.attackTokenId==actor.attackState.tokenId) {
        if(RailGroundBattery::IsPredictive(actor.desc.actorAssetId) && actor.desc.bulletCount==1) {
            return ResolveTurretMuzzleRailPosition(actor,ResolvePredictiveTurretBarrel(actor)==0?-1.0f:1.0f);
        }
        return ResolveTurretMuzzleRailPosition(actor,(index & 1)?1.0f:-1.0f);
    }
    const float lane=static_cast<float>(index)-static_cast<float>((std::max)(1,actor.desc.bulletCount)-1)*0.5f;
    return {actor.desc.lateralOffset+lane*actor.desc.radius*0.7f,actor.desc.verticalOffset,
        actor.desc.spawnDistance+actor.desc.distanceOffset-actor.desc.radius*1.5f};
}

EnemyProjectileAimSolution ResolveEnemyProjectileAimSolution(
    const CourseEnemyActor& actor, const ge3::Vector3& muzzle, float launchDelaySeconds) {
    const auto& state=actor.targetingState;
    const auto& definition=actor.desc.projectileDefinition;
    const float speedScale=RailHeavy::ProjectileSpeedScale(actor.desc.actorAssetId,definition.id,actor.fireSequence);
    const float initialSpeed=definition.initialSpeed*speedScale;
    EnemyProjectileAimSolution result{{state.targetLateralOffset,state.targetVerticalOffset,state.targetDistance},
        state.predictedFlightSeconds,true,muzzle,initialSpeed};
    if (!state.compensatesForwardTravel) return result;
    const float wait=(std::max)(0.0f,launchDelaySeconds);
    const float enemyVelocity=actor.behaviorState.initialized?
        actor.behaviorState.engagementBandVelocity:actor.desc.forwardSpeed;
    const auto* forecast = state.forwardTravelPrediction.get();
    const float playerTravel = forecast ? forecast->DistanceAt(wait) - forecast->samples.front().distance :
        state.playerForwardVelocity*wait;
    const float playerAtLaunch = state.forwardTravelReferenceDistance + playerTravel;
    // Hover enemies follow automatic rail motion too. Preserve only their
    // current relative band correction when estimating a delayed muzzle.
    const bool fixedMuzzle = RailGroundBattery::IsPredictive(actor.desc.actorAssetId);
    const float muzzleAtLaunch = fixedMuzzle ? muzzle.z :
        muzzle.z + (forecast ? playerTravel +
        (enemyVelocity - state.playerForwardVelocity)*wait : enemyVelocity*wait);
    result.muzzleRail.z = muzzleAtLaunch;
    const auto& mount=actor.weaponMount;
    if(wait>0.000001f && mount.scheduledPredictionRequested) {
        if(!mount.scheduledPredictionReady || std::abs(wait-mount.scheduledDelaySeconds)>0.00001f) {
            result.reachable=false;
            return result;
        }
        const auto squared=[&](ge3::Vector3 p) {
            const float x=p.x-muzzle.x,y=p.y-muzzle.y,z=p.z-muzzle.z;
            return x*x+y*y+z*z;
        };
        const std::int32_t barrel=squared(mount.muzzleRail[0])<=squared(mount.muzzleRail[1])?0:1;
        result.muzzleRail=mount.scheduledMuzzleRail[barrel];
    }
    // The shelf battery opens by cutting across the rail in front of the cart.
    // Later volleys use the ordinary predictive intercept.
    const float crossingLead=actor.desc.waveId==RailGroundBattery::kShelfBatteryWave && actor.fireSequence==0 ? 4.0f : 0.0f;
    const ge3::Vector3 relative{result.targetRail.x-result.muzzleRail.x,result.targetRail.y-result.muzzleRail.y,
        playerAtLaunch+crossingLead-result.muzzleRail.z};
    const bool heavyShell=definition.trajectory==EnemyProjectileTrajectory::kPredictive &&
        RailHeavy::IsWeapon(actor.desc.actorAssetId) && RailHeavy::IsProjectile(definition.id);
    const float heavyCeiling=RailHeavy::kInterceptSpeedCeiling*speedScale;
    if(heavyShell && actor.fireSequence>0 && initialSpeed<heavyCeiling) {
        // At high cart speeds the launch can be close to a tangent intercept.
        // Blend in headroom before that point so muzzle tracking remains stable.
        const float fastTravel=(std::clamp)((state.playerForwardVelocity-28.0f)/7.0f,0.0f,1.0f);
        const float fastSpeed=(std::clamp)(heavyCeiling-.15f,initialSpeed,initialSpeed+3.55f);
        result.projectileSpeed=std::lerp(initialSpeed,fastSpeed,fastTravel);
    }
    const auto solve=[&](float speed) {
        return forecast ? SolveEnemyPredictedForwardIntercept(*forecast,wait,relative,speed,definition.lifetime) :
            SolveEnemyForwardIntercept(relative,state.playerForwardVelocity,speed,definition.lifetime);
    };
    auto flight = solve(result.projectileSpeed);
    if(!flight.Reachable() && heavyShell && result.projectileSpeed<heavyCeiling) {
        const auto ceilingFlight=solve(heavyCeiling);
        if(ceilingFlight.Reachable()) {
            const float compromiseSpeed=std::lerp(result.projectileSpeed,heavyCeiling,.60f);
            const auto compromiseFlight=solve(compromiseSpeed);
            result.projectileSpeed=compromiseFlight.Reachable()?compromiseSpeed:heavyCeiling;
            flight=compromiseFlight.Reachable()?compromiseFlight:ceilingFlight;
        }
    }
    if(definition.trajectory==EnemyProjectileTrajectory::kHoming && definition.acceleration>0.0f) {
        // Integrate the same acceleration/cap as the live projectile. The first
        // crossing is used even when the rail carries the cart past the muzzle.
        const double speed=initialSpeed;
        const double cap=(std::max)(definition.initialSpeed,definition.maximumSpeed)*speedScale;
        const double acceleration=definition.acceleration;
        const auto residual=[&](double seconds) {
            const double accelerated=(std::min)(seconds,(cap-speed)/acceleration);
            const double travelled=speed*accelerated+0.5*acceleration*accelerated*accelerated+
                cap*(seconds-accelerated);
            const double z=relative.z+(forecast ?
                forecast->DistanceAt(wait+static_cast<float>(seconds))-forecast->DistanceAt(wait) :
                state.playerForwardVelocity*seconds);
            return std::sqrt(static_cast<double>(relative.x)*relative.x+
                static_cast<double>(relative.y)*relative.y+z*z)-travelled;
        };
        const float horizon=forecast ? (std::min)(definition.lifetime,forecast->HorizonSeconds()-wait) : definition.lifetime;
        if(horizon<=0.0f) {result.reachable=false;return result;}
        double lo=0.0;
        bool found=false;
        // A constant-speed solution bounds the accelerated crossing. Otherwise
        // search the authored lifetime without extrapolating past the forecast.
        const double end=flight.Reachable()?flight.flightSeconds:horizon;
        const std::int32_t steps=(std::max)(1,static_cast<std::int32_t>(std::ceil(end*120.0)));
        for(std::int32_t i=1;i<=steps;++i) {
            double hi=end*i/steps;
            if(residual(hi)<=0.000001) {
                for(std::int32_t iteration=0;iteration<24;++iteration) {
                    const double middle=(lo+hi)*0.5;
                    if(residual(middle)>0.0)lo=middle;else hi=middle;
                }
                const float seconds=static_cast<float>((lo+hi)*0.5);
                flight={seconds,seconds<definition.lifetime ? EnemyForwardInterceptStatus::kReachable :
                    EnemyForwardInterceptStatus::kBeyondLifetime};
                found=true;
                break;
            }
            lo=hi;
        }
        if(!found)flight={0.0f,EnemyForwardInterceptStatus::kNoFutureIntersection};
    }
    result.reachable=flight.Reachable();
    result.flightSeconds=flight.flightSeconds;
    result.targetRail.z = forecast ? state.forwardTravelReferenceDistance +
        forecast->DistanceAt(wait + flight.flightSeconds) - forecast->samples.front().distance :
        playerAtLaunch + state.playerForwardVelocity*flight.flightSeconds;
    result.targetRail.z+=crossingLead;
    return result;
}

ge3::Vector3 ResolveEnemyProjectileTargetRailPosition(const CourseEnemyActor& actor, const ge3::Vector3& muzzle) {
    return ResolveEnemyProjectileAimSolution(actor,muzzle).targetRail;
}

bool CanEnemyProjectileVolleyReachTarget(const CourseEnemyActor& actor,float launchDelaySeconds) {
    if (!actor.targetingState.compensatesForwardTravel) return true;
    if (!actor.targetingState.solutionLocked) return false;
    for (std::int32_t i=0;i<(std::max)(1,actor.desc.bulletCount);++i)
        if (!ResolveEnemyProjectileAimSolution(actor,ResolveEnemyProjectileMuzzleRailPosition(actor,i),
                launchDelaySeconds).reachable) return false;
    return true;
}

ge3::Vector3 ResolveTurretAimDirection(const CourseEnemyActor& actor) {
    const auto& target = actor.targetingState;
    return Unit({target.targetLateralOffset-actor.desc.lateralOffset,
        target.targetVerticalOffset-actor.desc.verticalOffset-RailTurret::ForMesh(actor.desc.meshId).muzzleHeight*actor.desc.radius,
        target.targetDistance-actor.desc.spawnDistance-actor.desc.distanceOffset});
}

ge3::Vector3 ResolveTurretMuzzleRailPosition(const CourseEnemyActor& actor, float barrelSide) {
    const ge3::Vector3 forward = ResolveTurretAimDirection(actor);
    const ge3::Vector3 right = Unit({-forward.z,0,forward.x});
    const ge3::Vector3 up{right.y*forward.z-right.z*forward.y,
        right.z*forward.x-right.x*forward.z,right.x*forward.y-right.y*forward.x};
    const float r = actor.desc.radius;
    const auto geometry=RailTurret::ForMesh(actor.desc.meshId);
    const float front=geometry.muzzleForward-RailTurret::Recoil(actor.turretMotion,actor.desc.meshId,actor.age);
    return {actor.desc.lateralOffset+r*(forward.x*front+right.x*barrelSide*geometry.muzzleSide+up.x*geometry.muzzleHeight),
        actor.desc.verticalOffset+r*(forward.y*front+right.y*barrelSide*geometry.muzzleSide+up.y*geometry.muzzleHeight),
        actor.desc.spawnDistance+actor.desc.distanceOffset+r*(forward.z*front+right.z*barrelSide*geometry.muzzleSide+up.z*geometry.muzzleHeight)};
}

std::int32_t ResolvePredictiveTurretBarrel(const CourseEnemyActor& actor) {
    const auto left=ResolveTurretMuzzleRailPosition(actor,-1.0f);
    const auto right=ResolveTurretMuzzleRailPosition(actor,1.0f);
    return std::abs(left.x)>std::abs(right.x)?0:1;
}

void EnemyTargetingSystem::Reset() {
    frame_ = {};
    previousPlayerDistance_ = 0.0f;
    previousPlayerLateralOffset_ = 0.0f;
    previousPlayerVerticalOffset_ = 4.0f;
    hasPreviousPlayerSample_ = false;
    revision_ = 0;
}

void EnemyTargetingSystem::Update(CourseSpawnRuntime& runtime,
    const EnemyTargetingFrameInput& input) {
    runtime.UpdateEnemyTargeting(*this, input);
}

void EnemyTargetingSystem::UpdateActors(std::span<CourseEnemyActor> actors,
        EnemyAttackCoordinator& coordinator, float minimumVisibleBeforeFire,
        const EnemyTargetingFrameInput& sourceInput) {
    EnemyTargetingFrameInput input = sourceInput;
    input.minimumVisibleBeforeFire = minimumVisibleBeforeFire;
    bool builtForecast = false;
    if (input.travelPredictionInput && input.deltaTime > 0.0f && !input.travelPrediction) {
        float horizon = 0.0f;
        for (const auto& actor : actors) {
            if (actor.behaviorDefinition.commercialBehavior && CompensatesAutomaticTravel(actor)) {
                horizon = (std::max)(horizon, actor.desc.projectileDefinition.lifetime +
                    (std::max)(actor.behaviorDefinition.attackLeadSeconds, actor.behaviorState.attackTimeRemaining) + 0.1f);
            }
        }
        if (horizon > 0.0f) {
            input.travelPrediction = BuildRailTravelPrediction(*input.travelPredictionInput, horizon);
            builtForecast = input.travelPrediction != nullptr;
        }
    }
    const float dt = (std::max)(0.0f, input.deltaTime);
    const bool hasMeasuredVelocity=hasPreviousPlayerSample_ && dt>0.000001f;
    float forwardVelocity = 0.0f;
    float lateralVelocity = 0.0f;
    float verticalVelocity = 0.0f;
    if (hasPreviousPlayerSample_ && dt > 0.000001f) {
        forwardVelocity =
            (input.playerDistance - previousPlayerDistance_) / dt;
        lateralVelocity =
            (input.playerLateralOffset - previousPlayerLateralOffset_) / dt;
        verticalVelocity =
            (input.playerVerticalOffset - previousPlayerVerticalOffset_) / dt;
    }
    forwardVelocity = (std::clamp)(forwardVelocity, -160.0f, 160.0f);
    lateralVelocity = (std::clamp)(lateralVelocity, -40.0f, 40.0f);
    verticalVelocity = (std::clamp)(verticalVelocity, -40.0f, 40.0f);
    previousPlayerDistance_ = input.playerDistance;
    previousPlayerLateralOffset_ = input.playerLateralOffset;
    previousPlayerVerticalOffset_ = input.playerVerticalOffset;
    hasPreviousPlayerSample_ = true;

    frame_ = {};
    frame_.travelForecastsBuilt = builtForecast ? 1 : 0;
    frame_.travelForecastSamples = input.travelPrediction ? static_cast<uint32_t>(input.travelPrediction->samples.size()) : 0;
    for (CourseEnemyActor& actor : actors) {
        if(actor.stationaryDormant) continue;
        PrepareWeaponMount(actor,input);
        if(actor.veilSensorExposed && !actor.veilDescentAimCaptured) {
            actor.veilDescentAim={input.playerLateralOffset,input.playerVerticalOffset};
            actor.veilDescentAimCaptured=true;
        }
        const bool turret = RailTurret::IsMesh(actor.desc.meshId);
        const std::int32_t carrierPart=RailMothership::PartIndex(actor.desc.actorAssetId);
        if(carrierPart>=0 && dt>0 && actor.age<=dt+.0001f) {
            actor.targetingState.turretAimDirection=Unit({
                input.playerLateralOffset-actor.desc.lateralOffset,
                input.playerVerticalOffset-actor.desc.verticalOffset-RailMothership::kPartMuzzleHeight*actor.desc.radius,
                input.playerDistance-actor.desc.spawnDistance-actor.desc.distanceOffset});
        }
        const ge3::Vector3 previousAim = actor.targetingState.turretAimDirection;
        if (turret && actor.combatState.canBeTargeted) {
            if (!actor.attackState.tokenReserved || !actor.targetingState.solutionLocked) {
                actor.targetingState.targetDistance = input.playerDistance;
                actor.targetingState.targetLateralOffset = input.playerLateralOffset;
                actor.targetingState.targetVerticalOffset = input.playerVerticalOffset;
            }
            const ge3::Vector3 desired = ResolveTurretAimDirection(actor);
            const float response=carrierPart==0?12.0f:carrierPart==1?4.8f:8.0f;
            const float blend = 1.0f-std::exp(-response*dt);
            actor.targetingState.turretAimDirection = Unit({
                previousAim.x+(desired.x-previousAim.x)*blend,
                previousAim.y+(desired.y-previousAim.y)*blend,
                previousAim.z+(desired.z-previousAim.z)*blend});
        }
        EnemyTargetingRuntimeState& state = actor.targetingState;
        const ge3::Vector3 previousShotDirection = Unit({state.targetLateralOffset - state.originLateralOffset,
            state.targetVerticalOffset - state.originVerticalOffset, state.targetDistance - state.originDistance});
        const bool hadPresentedWarning = state.solutionLocked && state.initialized &&
            actor.attackState.telegraphPresented && actor.behaviorState.telegraphPresented &&
            state.attackIntentSequence == actor.attackState.intentSequence &&
            state.attackTokenId == actor.attackState.tokenId && !state.waitingForReachableLaunch;
        if (dt > 0.0f || input.travelPrediction) state.forwardTravelPrediction = input.travelPrediction;
        const float actorForwardVelocity=hasMeasuredVelocity?forwardVelocity:state.playerForwardVelocity;
        const bool deferredAnchor = state.waitingForReachableLaunch && state.solutionLocked &&
            state.attackIntentSequence == actor.attackState.intentSequence &&
            state.attackIntentSequence == actor.behaviorState.attackIntentSequence &&
            actor.behaviorState.attackIntentActive;
        if (!actor.behaviorDefinition.commercialBehavior ||
            (!actor.attackState.tokenReserved && !deferredAnchor) ||
            actor.attackState.intentSequence == 0) continue;
        if(actor.attackState.tokenReserved) ++frame_.activeReservations;
        if(deferredAnchor) {
            if(actor.attackState.tokenReserved && state.attackTokenId!=actor.attackState.tokenId) {
                state.attackTokenId=actor.attackState.tokenId;
                state.revision=++revision_;
            }
            if(dt>0.000001f) RefreshForwardIntercept(actor,input,actorForwardVelocity);
        } else if (!state.solutionLocked ||
            state.attackIntentSequence != actor.attackState.intentSequence ||
            state.attackTokenId != actor.attackState.tokenId) {
            LockSolution(
                actor,
                input,
                forwardVelocity,
                lateralVelocity,
                verticalVelocity);
            ++frame_.solutionsLockedThisFrame;
        } else if(state.compensatesForwardTravel && dt>0.000001f) {
            RefreshForwardIntercept(actor,input,actorForwardVelocity);
        }
        if(state.compensatesForwardTravel) {
            if (dt > 0.0f && state.forwardTravelPrediction && state.forwardInterceptReachable && hadPresentedWarning) {
                const ge3::Vector3 direction = Unit({state.targetLateralOffset - state.originLateralOffset,
                    state.targetVerticalOffset - state.originVerticalOffset, state.targetDistance - state.originDistance});
                const float agreement = direction.x*previousShotDirection.x + direction.y*previousShotDirection.y +
                    direction.z*previousShotDirection.z;
                // A large correction (12 degrees) needs a fresh readable warning,
                // rather than turning a nearly completed warning into a new shot.
                if (agreement < 0.9781476f) {
                    coordinator.RestartTelegraphForAimChange(actor);
                    RefreshForwardIntercept(actor,input,actorForwardVelocity);
                }
            }
            ++frame_.forwardCompensatedSolutions;
            if(!state.forwardInterceptReachable) {
                ++frame_.unreachableSolutions;
                coordinator.DeferUnreachableAttack(actor);
            } else if(actor.attackState.tokenReserved) {
                state.waitingForReachableLaunch=false;
            }
        }
        if (actor.desc.projectileDefinition.trajectory ==
            EnemyProjectileTrajectory::kPredictive) {
            ++frame_.predictiveSolutions;
        } else if (actor.desc.projectileDefinition.trajectory ==
                   EnemyProjectileTrajectory::kHoming) {
            ++frame_.homingSolutions;
        }
    }
    frame_.revision = revision_;
}

void EnemyTargetingSystem::LockSolution(
    CourseEnemyActor& actor,
    const EnemyTargetingFrameInput& input,
    float playerForwardVelocity,
    float playerLateralVelocity,
    float playerVerticalVelocity) {
    const EnemyProjectileDefinitionAsset& definition =
        actor.desc.projectileDefinition;
    EnemyTargetingRuntimeState& state = actor.targetingState;
    const ge3::Vector3 previousAim = state.turretAimDirection;
    state = {};
    state.turretAimDirection = previousAim;
    state.attackIntentSequence = actor.attackState.intentSequence;
    state.attackTokenId = actor.attackState.tokenId;
    state.originDistance = actor.desc.spawnDistance + actor.desc.distanceOffset -
        actor.desc.radius * 1.5f;
    state.originLateralOffset = actor.desc.lateralOffset;
    state.originVerticalOffset = actor.desc.verticalOffset;
    state.playerForwardVelocity = playerForwardVelocity;
    state.playerLateralVelocity = playerLateralVelocity;
    state.playerVerticalVelocity = playerVerticalVelocity;
    const float distanceToPlayer = std::abs(state.originDistance - input.playerDistance);
    const float speedScale=RailHeavy::ProjectileSpeedScale(actor.desc.actorAssetId,definition.id,actor.fireSequence);
    const float speed = (std::max)(1.0f, definition.initialSpeed*speedScale);
    state.predictedFlightSeconds = (std::clamp)(
        distanceToPlayer / speed,
        0.0f,
        (std::max)(0.0f, definition.maximumPredictionSeconds));
    const bool predictive =
        definition.trajectory == EnemyProjectileTrajectory::kPredictive ||
        definition.trajectory == EnemyProjectileTrajectory::kHoming;
    const float predictionSeconds = predictive
        ? state.predictedFlightSeconds * definition.predictionScale
        : 0.0f;
    state.targetDistance = input.playerDistance +
        playerForwardVelocity * predictionSeconds;
    state.targetLateralOffset = input.playerLateralOffset +
        playerLateralVelocity * predictionSeconds;
    state.targetVerticalOffset = input.playerVerticalOffset +
        playerVerticalVelocity * predictionSeconds;
    if(actor.desc.waveId==RailGroundBattery::kShelfBatteryWave && actor.fireSequence==0)
        state.targetLateralOffset=-1.75f;
    // A damaged sensor keeps the position it acquired when the descent began.
    // The forward intercept still accounts for the cart's automatic travel.
    if(actor.desc.actorAssetId=="rear_veil" && actor.veilSensorHitPoints<=0 &&
        actor.veilDescentAimCaptured) {
        state.targetLateralOffset=actor.veilDescentAim.x;
        state.targetVerticalOffset=actor.veilDescentAim.y;
    }
    state.compensatesForwardTravel=CompensatesAutomaticTravel(actor);
    state.forwardTravelPrediction = input.travelPrediction;
    state.solutionLocked = true;
    if(state.compensatesForwardTravel) RefreshForwardIntercept(actor,input,playerForwardVelocity);
    if (RailTurret::IsMesh(actor.desc.meshId)) {
        const ge3::Vector3 muzzle = ResolveTurretMuzzleRailPosition(actor,0.0f);
        state.originDistance = muzzle.z;
        state.originLateralOffset = muzzle.x;
        state.originVerticalOffset = muzzle.y;
    }
    state.initialized = true;
    state.solutionLocked = true;
    state.revision = ++revision_;
}

void EnemyTargetingSystem::RefreshForwardIntercept(CourseEnemyActor& actor,
        const EnemyTargetingFrameInput& input,float playerForwardVelocity) {
    auto& state=actor.targetingState;
    state.playerForwardVelocity=state.forwardTravelPrediction ? state.forwardTravelPrediction->sourceSpeed : playerForwardVelocity;
    state.forwardTravelReferenceDistance=input.playerDistance;
    state.predictedLaunchDelaySeconds=(std::max)(0.0f,actor.behaviorState.attackTimeRemaining);
    if(actor.fireSafetyReason=="visible time warming")
        state.predictedLaunchDelaySeconds=(std::max)(state.predictedLaunchDelaySeconds,
            input.minimumVisibleBeforeFire-actor.fireVisibleTime);
    const uint32_t steps=PrepareScheduledWeaponMount(actor,input,state.predictedLaunchDelaySeconds);
    if(actor.weaponMount.scheduledPredictionRequested) ++frame_.muzzleForecastsBuilt;
    frame_.muzzleForecastSteps+=steps;
    const ge3::Vector3 muzzle=ResolveEnemyProjectileMuzzleRailPosition(actor,0);
    const auto aim=ResolveEnemyProjectileAimSolution(actor,muzzle,state.predictedLaunchDelaySeconds);
    // Warning-direction corrections must use the same future origin as the
    // scheduled launch template, rather than adding the warning lead twice.
    state.originDistance=aim.muzzleRail.z;
    state.originLateralOffset=aim.muzzleRail.x;
    state.originVerticalOffset=aim.muzzleRail.y;
    state.predictedFlightSeconds=aim.flightSeconds;
    state.targetDistance=aim.targetRail.z;
    state.forwardInterceptReachable=aim.reachable &&
        CanEnemyProjectileVolleyReachTarget(actor,state.predictedLaunchDelaySeconds) &&
        CanEnemyProjectileVolleyReachTarget(actor);
    // The token and lateral/up anchor never change here. A stalled warning or
    // moving muzzle changes only the automatic forward-travel compensation.
}
