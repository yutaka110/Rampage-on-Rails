#include <cstdint>
#include "EnemyFormationSystem.h"
#include "RailRearPursuitRules.h"
#include "../diagnostics/DronePerformanceProfile.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <unordered_map>
#include <utility>

#include "CourseSpawnRuntime.h"
#include "../terrain/TerrainCollisionWorld.h"
#include "../terrain/TerrainGenerationSettings.h"
#include "utils/math/MathUtils.h"

namespace {
std::string FormationId(const CourseEnemyActor& actor) {
    if (!actor.desc.formationDefinition.definitionId.empty()) {
        return actor.desc.formationDefinition.definitionId;
    }
    if (!actor.desc.waveId.empty()) return actor.desc.waveId;
    return actor.desc.sourcePlacementGuid.empty()
        ? "actor:" + std::to_string(actor.actorId)
        : "placement:" + actor.desc.sourcePlacementGuid;
}

void AuthoredPosition(const CourseEnemyActor& actor,
                      float& forward, float& lateral, float& vertical) {
    if (actor.behaviorState.initialized) {
        forward = actor.behaviorState.authoredForwardOffset;
        lateral = actor.behaviorState.authoredLateralOffset;
        vertical = actor.behaviorState.authoredVerticalOffset;
    } else {
        forward = actor.desc.distanceOffset;
        lateral = actor.desc.lateralOffset;
        vertical = actor.desc.verticalOffset;
    }
}

struct FormationSlot {
    float forward = 0.0f;
    float lateral = 0.0f;
    float vertical = 0.0f;
};

class EnemyFormationLayout {
public:
    virtual ~EnemyFormationLayout() = default;
    virtual FormationSlot Slot(uint32_t index, uint32_t count,
        const EnemyFormationDefinition& definition) const noexcept = 0;
};

float CenteredSlotIndex(uint32_t index, uint32_t count) noexcept {
    return static_cast<float>(index) - (static_cast<float>(count) - 1.0f) * 0.5f;
}

class AuthoredLayout final : public EnemyFormationLayout {
    FormationSlot Slot(uint32_t, uint32_t,
        const EnemyFormationDefinition&) const noexcept override {
        return {};
    }
};

class VFormationLayout final : public EnemyFormationLayout {
    FormationSlot Slot(uint32_t index, uint32_t count,
        const EnemyFormationDefinition& definition) const noexcept override {
        const float centered = CenteredSlotIndex(index, count);
        return {std::abs(centered) * definition.slotSpacing * 0.72f,
            centered * definition.slotSpacing,
            -std::abs(centered) * definition.verticalSpacing * 0.35f};
    }
};

class LineAbreastLayout final : public EnemyFormationLayout {
    FormationSlot Slot(uint32_t index, uint32_t count,
        const EnemyFormationDefinition& definition) const noexcept override {
        return {0.0f, CenteredSlotIndex(index, count) * definition.slotSpacing};
    }
};

class ColumnLayout final : public EnemyFormationLayout {
    FormationSlot Slot(uint32_t index, uint32_t count,
        const EnemyFormationDefinition& definition) const noexcept override {
        return {static_cast<float>(index) * definition.slotSpacing, 0.0f,
            CenteredSlotIndex(index, count) * definition.verticalSpacing * 0.25f};
    }
};

class EchelonLayout final : public EnemyFormationLayout {
public:
    explicit EchelonLayout(float side) noexcept : side_(side) {}

private:
    FormationSlot Slot(uint32_t index, uint32_t,
        const EnemyFormationDefinition& definition) const noexcept override {
        const float slot = static_cast<float>(index);
        return {slot * definition.slotSpacing * 0.65f,
            side_ * slot * definition.slotSpacing,
            slot * definition.verticalSpacing * 0.25f};
    }

    float side_;
};

class RingLayout final : public EnemyFormationLayout {
    FormationSlot Slot(uint32_t index, uint32_t count,
        const EnemyFormationDefinition& definition) const noexcept override {
        const float angle = count > 0
            ? static_cast<float>(index) * 2.0f * std::numbers::pi_v<float> /
                static_cast<float>(count) : 0.0f;
        return {0.0f, std::cos(angle) * definition.slotSpacing,
            std::sin(angle) * definition.slotSpacing * 0.62f};
    }
};

const EnemyFormationLayout& FormationLayoutFor(EnemyFormationPattern pattern) noexcept {
    static const AuthoredLayout sAuthored;
    static const VFormationLayout sVee;
    static const LineAbreastLayout sLineAbreast;
    static const ColumnLayout sColumn;
    static const EchelonLayout sEchelonLeft(-1.0f);
    static const EchelonLayout sEchelonRight(1.0f);
    static const RingLayout sRing;
    switch (pattern) {
    case EnemyFormationPattern::kAuthored: return sAuthored;
    case EnemyFormationPattern::kV: return sVee;
    case EnemyFormationPattern::kLineAbreast: return sLineAbreast;
    case EnemyFormationPattern::kColumn: return sColumn;
    case EnemyFormationPattern::kEchelonLeft: return sEchelonLeft;
    case EnemyFormationPattern::kEchelonRight: return sEchelonRight;
    case EnemyFormationPattern::kRing: return sRing;
    }
    return sAuthored;
}
}

void EnemyFormationSystem::Reset() {
    frame_ = {};
    revision_ = 0;
}

void EnemyFormationSystem::BeginFrame(CourseSpawnRuntime& runtime) {
    runtime.BeginEnemyFormationFrame(*this);
}

void EnemyFormationSystem::BeginFrameActors(std::span<CourseEnemyActor> actors,
        CourseSpawnRuntime& runtime) {
    for (CourseEnemyActor& actor : actors) {
        if(actor.startupFlightControlled || IsRailRearPursuer(actor.desc.actorAssetId)) continue;
        EnemyFormationMemberRuntimeState& member = actor.formationState;
        if (!member.initialized) continue;
        actor.desc.distanceOffset -= member.appliedForwardOffset;
        actor.desc.lateralOffset -= member.appliedLateralOffset;
        actor.desc.verticalOffset -= member.appliedVerticalOffset;
        member.appliedForwardOffset = 0.0f;
        member.appliedLateralOffset = 0.0f;
        member.appliedVerticalOffset = 0.0f;
    }
}

bool EnemyFormationSystem::SetDefinition(
    std::string formationId,
    EnemyFormationDefinition definition,
    std::string* errorMessage) {
    if (formationId.empty() || !definition.Validate(errorMessage)) return false;
    definition.definitionId = formationId;
    definitions_[formationId] = std::move(definition);
    ++revision_;
    return true;
}

void EnemyFormationSystem::ClearDefinition(const std::string& formationId) {
    if (definitions_.erase(formationId) > 0) ++revision_;
}

const EnemyFormationDefinition* EnemyFormationSystem::FindDefinition(
    const std::string& formationId) const noexcept {
    const auto found = definitions_.find(formationId);
    return found == definitions_.end() ? nullptr : &found->second;
}

EnemyFormationDefinition EnemyFormationSystem::ResolveDefinition(
    const std::string& formationId) const {
    const EnemyFormationDefinition* definition = FindDefinition(formationId);
    return definition != nullptr
        ? *definition : EnemyFormationDefinition::CommercialDefault(formationId);
}

void EnemyFormationSystem::Update(CourseSpawnRuntime& runtime, float deltaTime, const RailPath* railPath,
        const CourseEnemyFireSafetyFrameInput* spatialContext) {
    const drone_perf::Scope profile(drone_perf::Stage::kFormation);
    runtime.UpdateEnemyFormations(*this, deltaTime, railPath, spatialContext);
}

void EnemyFormationSystem::UpdateActors(std::span<CourseEnemyActor> actors,
        CourseSpawnRuntime& runtime,
        float deltaTime, const RailPath* railPath, const CourseEnemyFireSafetyFrameInput* spatialContext) {
    frame_ = {};
    const float dt = std::isfinite(deltaTime)
        ? (std::clamp)(deltaTime, 0.0f, 0.25f) : 0.0f;
    std::unordered_map<std::string, std::vector<CourseEnemyActor*>> groups;
    for (CourseEnemyActor& actor : actors) {
        if(actor.startupFlightControlled || IsRailRearPursuer(actor.desc.actorAssetId)) continue;
        const std::string formationId = FormationId(actor);
        const bool explicitlyAuthored =
            !actor.desc.formationDefinition.definitionId.empty();
        if (!explicitlyAuthored && FindDefinition(formationId) == nullptr) {
            continue;
        }
        groups[formationId].push_back(&actor);
    }

    for (auto& [formationId, actors] : groups) {
        std::sort(actors.begin(), actors.end(), [](const auto* left, const auto* right) {
            return left->actorId < right->actorId;
        });
        EnemyFormationDefinition definition = ResolveDefinition(formationId);
        for (CourseEnemyActor* actor : actors) {
            if (!actor->desc.formationDefinition.definitionId.empty()) {
                definition = actor->desc.formationDefinition;
                break;
            }
        }
        if (!definition.Validate(nullptr) || !definition.commercialFormation) continue;
        ++frame_.formations;
        frame_.members += static_cast<uint32_t>(actors.size());
        if (actors.size() <= 1) ++frame_.singleActors;

        float authoredForwardCenter = 0.0f;
        float authoredLateralCenter = 0.0f;
        float authoredVerticalCenter = 0.0f;
        float currentForwardDelta = 0.0f;
        float currentLateralDelta = 0.0f;
        float currentVerticalDelta = 0.0f;
        for (CourseEnemyActor* actor : actors) {
            float authoredForward = 0.0f, authoredLateral = 0.0f, authoredVertical = 0.0f;
            AuthoredPosition(*actor, authoredForward, authoredLateral, authoredVertical);
            authoredForwardCenter += authoredForward;
            authoredLateralCenter += authoredLateral;
            authoredVerticalCenter += authoredVertical;
            currentForwardDelta += actor->desc.distanceOffset - authoredForward;
            currentLateralDelta += actor->desc.lateralOffset - authoredLateral;
            currentVerticalDelta += actor->desc.verticalOffset - authoredVertical;
        }
        const float inverseCount = 1.0f / static_cast<float>(actors.size());
        authoredForwardCenter *= inverseCount;
        authoredLateralCenter *= inverseCount;
        authoredVerticalCenter *= inverseCount;
        currentForwardDelta *= inverseCount;
        currentLateralDelta *= inverseCount;
        currentVerticalDelta *= inverseCount;
        const float response = 1.0f - std::exp(-definition.cohesionResponse * dt);

        for (uint32_t index = 0; index < actors.size(); ++index) {
            CourseEnemyActor& actor = *actors[index];
            EnemyFormationMemberRuntimeState& member = actor.formationState;
            const bool newlyInitialized = !member.initialized ||
                member.formationId != formationId ||
                member.slotIndex != index || member.slotCount != actors.size();
            member.initialized = true;
            member.formationId = formationId;
            member.slotIndex = index;
            member.slotCount = static_cast<uint32_t>(actors.size());
            member.leader = index == 0;

            float authoredForward = 0.0f, authoredLateral = 0.0f, authoredVertical = 0.0f;
            AuthoredPosition(actor, authoredForward, authoredLateral, authoredVertical);
            if (definition.preserveAuthoredSlots ||
                definition.pattern == EnemyFormationPattern::kAuthored) {
                member.slotForwardOffset = authoredForward - authoredForwardCenter;
                member.slotLateralOffset = authoredLateral - authoredLateralCenter;
                member.slotVerticalOffset = authoredVertical - authoredVerticalCenter;
            } else {
                const EnemyFormationLayout& layout = FormationLayoutFor(definition.pattern);
                const FormationSlot slot = layout.Slot(index, static_cast<uint32_t>(actors.size()), definition);
                member.slotForwardOffset = slot.forward;
                member.slotLateralOffset = slot.lateral;
                member.slotVerticalOffset = slot.vertical;
            }
            const float desiredForward = authoredForwardCenter +
                member.slotForwardOffset + currentForwardDelta;
            const float desiredLateral = authoredLateralCenter +
                member.slotLateralOffset + currentLateralDelta;
            const float desiredVertical = authoredVerticalCenter +
                member.slotVerticalOffset + currentVerticalDelta;
            const auto clampCorrection = [&](float value) {
                return (std::clamp)(value, -definition.maximumCorrection,
                    definition.maximumCorrection);
            };
            const bool individualHover=actor.desc.meshId=="twin_shield_hull" &&
                actor.behaviorDefinition.commercialBehavior &&
                actor.behaviorDefinition.maintainForwardEngagementBand &&
                !actor.behaviorDefinition.choreographedAttackPass;
            const float targetForward = clampCorrection(
                desiredForward - actor.desc.distanceOffset)*(individualHover?0.0f:1.0f);
            const float targetLateral = clampCorrection(
                desiredLateral - actor.desc.lateralOffset)*(individualHover?0.0f:1.0f);
            const float targetVertical = clampCorrection(
                desiredVertical - actor.desc.verticalOffset)*(individualHover?0.0f:1.0f);
            member.smoothedForwardCorrection +=
                (targetForward - member.smoothedForwardCorrection) * response;
            member.smoothedLateralCorrection +=
                (targetLateral - member.smoothedLateralCorrection) * response;
            member.smoothedVerticalCorrection +=
                (targetVertical - member.smoothedVerticalCorrection) * response;
            member.appliedForwardOffset = member.smoothedForwardCorrection;
            member.appliedLateralOffset = member.smoothedLateralCorrection;
            member.appliedVerticalOffset = member.smoothedVerticalCorrection;
            actor.desc.distanceOffset += member.appliedForwardOffset;
            actor.desc.lateralOffset += member.appliedLateralOffset;
            actor.desc.verticalOffset += member.appliedVerticalOffset;
            if (newlyInitialized && index > 0) {
                actor.behaviorState.attackCooldownRemaining +=
                    definition.attackStaggerSeconds * static_cast<float>(index);
                actor.fireTimer = (std::max)(actor.fireTimer,
                    actor.behaviorState.attackCooldownRemaining);
            }
            if (std::abs(member.appliedForwardOffset) > 0.001f ||
                std::abs(member.appliedLateralOffset) > 0.001f ||
                std::abs(member.appliedVerticalOffset) > 0.001f) {
                ++frame_.correctedMembers;
            }
            member.revision = ++revision_;
        }
    }
    ApplyHoverSpacing(actors,dt,railPath,spatialContext);
    frame_.revision = revision_;
}

void EnemyFormationSystem::ApplyHoverSpacing(std::span<CourseEnemyActor> actors, float dt, const RailPath* railPath,
        const CourseEnemyFireSafetyFrameInput* spatialContext) {
    struct HoverSlot {
        CourseEnemyActor* actor;
        float forward, lateral, vertical;
        float goalForward, goalLateral, goalVertical;
        bool active;
        bool enteringHome;
        bool terrainBounded = false;
    };
    std::vector<HoverSlot> slots;
    const auto noise=[](uint32_t id,uint32_t salt) {
        uint32_t bits=id^salt;
        bits^=bits>>16; bits*=0x7feb352du; bits^=bits>>15;
        bits*=0x846ca68bu; bits^=bits>>16;
        return static_cast<float>(bits&0xffffu)/65535.0f*2.0f-1.0f;
    };
    // Share source validation once, then use cheap BVH cross-section queries.
    // Do not reintroduce procedural SDF ray marching for each actor/candidate.
    const bool spatialHomes=railPath && spatialContext && spatialContext->terrainSettings &&
        spatialContext->terrainCollision && spatialContext->terrainCollision->Matches(*railPath,
            *spatialContext->terrainSettings,spatialContext->terrainEdits,spatialContext->terrainPreview);
    const auto terrainBound=[&](const CourseEnemyActor& actor,float distance,float& lateral,float& vertical) {
        if(!spatialHomes) return false;
        const auto sample=railPath->Evaluate(distance);
        const auto& scale=actor.desc.localScale;
        const float bodyScale=(std::max)({1.0f,std::abs(scale.x),std::abs(scale.y),std::abs(scale.z)});
        const float padding=actor.desc.radius*2.15f*bodyScale+0.9f;
        const float length=std::sqrt(lateral*lateral+vertical*vertical);
        if(length<0.001f) return false;
        const ge3::Vector3 direction{(sample.right.x*lateral+sample.up.x*vertical)/length,
            (sample.right.y*lateral+sample.up.y*vertical)/length,
            (sample.right.z*lateral+sample.up.z*vertical)/length};
        const auto hit=spatialContext->terrainCollision->Query(sample.position,direction,length+padding*3.0f,
            (std::max)(0.0f,distance-32.0f),(std::min)(railPath->Length()-0.001f,distance+32.0f));
        if(!hit.available) return false;
        if(hit.hit) {
            const float incidence=std::abs(direction.x*hit.normal.x+direction.y*hit.normal.y+direction.z*hit.normal.z);
            const float safeLength=(std::max)(0.0f,hit.distance-padding/(std::max)(0.35f,incidence));
            const float ratio=(std::min)(1.0f,safeLength/length);
            lateral*=ratio;vertical*=ratio;
        }
        return true;
    };
    const auto project=[&](float distance,float lateral,float vertical) {
        if(spatialContext && spatialContext->viewProjection && railPath) {
            const auto sample=railPath->Evaluate(distance);
            const ge3::Vector3 p{sample.position.x+sample.right.x*lateral+sample.up.x*vertical,
                sample.position.y+sample.right.y*lateral+sample.up.y*vertical,
                sample.position.z+sample.right.z*lateral+sample.up.z*vertical};
            const ge3::Vector4 clip = ge3::TransformToClipSpace({p.x, p.y, p.z, 1.0f}, *spatialContext->viewProjection);
            if (clip.w > 0.01f) return ge3::Vector2{clip.x / clip.w, clip.y / clip.w};
            return ge3::Vector2{100.0f,100.0f};
        }
        // Headless terrain previews still score positions in perspective.
        const float depth=(std::max)(12.0f,distance-(spatialContext?spatialContext->playerDistance:0.0f));
        return ge3::Vector2{lateral/depth,vertical/depth};
    };
    for(auto& actor:actors) {
        if(actor.startupFlightControlled || IsRailRearPursuer(actor.desc.actorAssetId)) continue;
        const auto& behavior=actor.behaviorDefinition;
        auto& member=actor.formationState;
        const bool hovering=actor.desc.meshId=="twin_shield_hull" &&
            behavior.commercialBehavior && behavior.maintainForwardEngagementBand &&
            !behavior.choreographedAttackPass;
        if(!hovering && !member.hoverInitialized) continue;
        const bool active=hovering && actor.desc.hitPoints>0.0f &&
            actor.combatState.phase!=EnemyCombatPhase::kDying &&
            actor.combatState.phase!=EnemyCombatPhase::kRetired &&
            !actor.behaviorState.engagementBandExitRequested &&
            !actor.entranceExitState.exitRequested;
        if(!member.initialized) {
            member.initialized=true; member.formationId=FormationId(actor);
        }
        const bool enteringHome=!member.hoverInitialized && actor.age<0.30f;
        member.hoverInitialized=true;
        const float authoredSide=actor.behaviorState.authoredLateralOffset;
        const float spreadBias=authoredSide < -1.0f ? -2.5f : authoredSide > 1.0f ? 2.5f : 0.0f;
        // Homes depend only on stable actor identity, never the live count or
        // slot index. New waves and defeated neighbors cannot reassign them.
        slots.push_back({&actor,actor.desc.spawnDistance+actor.desc.distanceOffset,
            actor.desc.lateralOffset,actor.desc.verticalOffset,
            active?0.0f:member.hoverForwardOffset,
            active?spreadBias+noise(actor.actorId,0x912f56cdu)*5.0f:member.hoverLateralOffset,
            active?8.0f+noise(actor.actorId,0x36b7a981u)*3.5f-actor.desc.verticalOffset:
                member.hoverVerticalOffset,active,enteringHome});
    }
    std::sort(slots.begin(),slots.end(),[](const auto& a,const auto& b){
        return a.actor->actorId<b.actor->actorId;
    });
    for(auto& slot:slots) {
        auto& actor=*slot.actor;
        auto& member=actor.formationState;
        if(!slot.active || !spatialHomes) continue;
        // A short, already-visible authored entrance owns its screen slot.
        // Carrier and exterior flights retain their normal home search. Both
        // paths still fit the real terrain cross-section below.
        const bool localAuthored=actor.desc.entrySource==EnemyEntrySource::kLocalApproach &&
            actor.desc.formationDefinition.preserveAuthoredSlots;
        const float homeDistance=spatialContext->playerDistance+actor.behaviorState.hoverPreferredForwardDistance;
        const float floor=(std::max)(3.5f,actor.desc.radius*2.4f);
        if(!member.hoverHomeReserved && localAuthored) {
            float side=actor.behaviorState.authoredLateralOffset;
            float height=(std::max)(floor,actor.behaviorState.authoredVerticalOffset);
            if(terrainBound(actor,homeDistance,side,height) && height>=floor) {
                member.hoverHomeLateral=side;member.hoverHomeVertical=height;
                member.hoverHomeReserved=true;
            }
        }
        if(!member.hoverHomeReserved) {
            // Reserve across all waves, scoring the projected destination rather
            // than just world-space distance. The actor keeps this home for life.
            const float halfWidth=(std::clamp)(spatialContext->terrainSettings->canyonHalfWidth*0.64f,12.0f,28.0f);
            const float top=(std::clamp)(spatialContext->terrainSettings->wallHeight*0.54f,10.0f,20.0f);
            float bestScore=-1.0f;
            for(uint32_t candidate=0;candidate<28;++candidate) {
                float side=(-1.0f+static_cast<float>(candidate%7)/3.0f)*halfWidth+
                    noise(actor.actorId,0x41c695abu+candidate*7919u)*1.25f;
                float height=floor+(top-floor)*static_cast<float>(candidate/7)/3.0f+
                    noise(actor.actorId,0x536db021u+candidate*6271u)*0.65f;
                height=(std::max)(floor,height);
                if(!terrainBound(actor,homeDistance,side,height) || height<floor) continue;
                const ge3::Vector2 screen=project(homeDistance,side,height);
                if(std::abs(screen.x)>0.78f || screen.y < -0.25f || screen.y>0.70f) continue;
                float nearest=1.0f;
                for(const auto& other:slots) {
                    const auto& otherMember=other.actor->formationState;
                    if(other.actor==&actor || !other.active || !otherMember.hoverHomeReserved) continue;
                    const auto otherScreen=project(spatialContext->playerDistance+
                        other.actor->behaviorState.hoverPreferredForwardDistance,
                        otherMember.hoverHomeLateral,otherMember.hoverHomeVertical);
                    const float dx=screen.x-otherScreen.x,dy=screen.y-otherScreen.y;
                    nearest=(std::min)(nearest,std::sqrt(dx*dx+dy*dy));
                }
                // Small identity jitter breaks visual rows without weakening
                // the minimum separation chosen by the reservation search.
                const float score=nearest+0.012f*std::abs(screen.x)+
                    noise(actor.actorId,0x926ab745u+candidate*3571u)*0.004f;
                if(score>bestScore) {
                    bestScore=score;member.hoverHomeLateral=side;member.hoverHomeVertical=height;
                }
            }
            member.hoverHomeReserved=bestScore>=0.0f;
        }
        if(member.hoverHomeReserved) {
            // Retain each actor's continuous hover motion around its reservation.
            slot.goalLateral=member.hoverHomeLateral+actor.behaviorState.behaviorLateralOffset-slot.lateral;
            slot.goalVertical=member.hoverHomeVertical+actor.behaviorState.behaviorVerticalOffset-slot.vertical;
        }
    }
    const auto bound=[&](HoverSlot& slot) {
        slot.goalForward=(std::clamp)(slot.goalForward,-3.0f,3.0f);
        const float floor=(std::max)(3.0f,slot.actor->desc.radius*2.4f);
        if(spatialHomes && slot.actor->formationState.hoverHomeReserved) {
            float side=slot.lateral+(std::clamp)(slot.goalLateral,-48.0f,48.0f);
            float height=(std::max)(floor,slot.vertical+(std::clamp)(slot.goalVertical,-24.0f,24.0f));
            if(terrainBound(*slot.actor,slot.forward+slot.goalForward,side,height) && height>=floor) {
                slot.goalLateral=side-slot.lateral;slot.goalVertical=height-slot.vertical;
                slot.terrainBounded=true;
                return;
            }
        }
        slot.terrainBounded=false;
        slot.goalLateral=(std::clamp)(slot.goalLateral,-8.0f,8.0f);
        slot.goalVertical=(std::clamp)(slot.goalVertical,(std::max)(-6.0f,floor-slot.vertical),
            (std::max)(9.0f,floor-slot.vertical));
        if(railPath && railPath->Length()>0.0f) {
            const auto sample=railPath->Evaluate(slot.forward+slot.goalForward);
            const auto& scale=slot.actor->desc.localScale;
            const float bodyScale=(std::max)({1.0f,std::abs(scale.x),std::abs(scale.y),std::abs(scale.z)});
            const float clearance=(std::max)(floor+0.5f,
                sample.corridorRadius*0.92f-slot.actor->desc.radius*2.15f*bodyScale-0.7f);
            const float height=(std::clamp)(slot.vertical+slot.goalVertical,floor,clearance-0.25f);
            const float sideLimit=std::sqrt((std::max)(0.0f,clearance*clearance-height*height));
            slot.goalVertical=height-slot.vertical;
            slot.goalLateral=(std::clamp)(slot.lateral+slot.goalLateral,-sideLimit,sideLimit)-slot.lateral;
        }
    };
    for(auto& slot:slots) if(slot.active) bound(slot);
    // Solve all nearby waves together using snapshot goals, then move toward
    // the result. A depth allowance still encourages screen-plane clearance.
    for(std::int32_t iteration=0;iteration<(spatialHomes?2:6);++iteration) {
        for(size_t i=0;i<slots.size();++i) for(size_t j=i+1;j<slots.size();++j) {
            auto& a=slots[i];auto& b=slots[j];
            if(!a.active || !b.active || std::abs(a.forward-b.forward)>24.0f) continue;
            const float size=(std::max)(1.0f,(a.actor->desc.radius+b.actor->desc.radius)/2.1f);
            const bool reserved=a.terrainBounded && b.terrainBounded;
            const float depth=60.0f*size,width=(reserved?5.0f:9.0f)*size,height=(reserved?3.5f:6.0f)*size;
            float x=(a.forward+a.goalForward-b.forward-b.goalForward)/depth;
            float y=(a.lateral+a.goalLateral-b.lateral-b.goalLateral)/width;
            float z=(a.vertical+a.goalVertical-b.vertical-b.goalVertical)/height;
            float distance=std::sqrt(x*x+y*y+z*z);
            if(distance>=1.0f) continue;
            float divisor=distance;
            if(distance<0.001f) {x=0.23f;y=-0.92f;z=0.32f;distance=0.0f;divisor=1.0f;}
            const float push=(1.0f-distance)*0.52f/divisor;
            a.goalForward+=x*push*depth;b.goalForward-=x*push*depth;
            a.goalLateral+=y*push*width;b.goalLateral-=y*push*width;
            a.goalVertical+=z*push*height;b.goalVertical-=z*push*height;
            if(!spatialHomes) {bound(a);bound(b);}
        }
        if(spatialHomes) for(auto& slot:slots) if(slot.active) bound(slot);
    }
    for(auto& slot:slots) {
        auto& actor=*slot.actor;auto& member=actor.formationState;
        if(slot.active) {
            // Enter directly into the private region while entrance staging
            // still hides the actor. Visible survivors always move continuously.
            member.hoverGoalForward=slot.goalForward;
            member.hoverGoalLateral=slot.goalLateral;
            member.hoverGoalVertical=slot.goalVertical;
            member.hoverGoalReady=true;
            AdvanceEnemyHoverSpacing(actor,dt,slot.enteringHome);
        }
        // Frozen offsets also accompany hit/death/exit poses: removing a home
        // at those transitions would make the rendered and collision body jump.
        member.appliedForwardOffset+=member.hoverForwardOffset;
        member.appliedLateralOffset+=member.hoverLateralOffset;
        member.appliedVerticalOffset+=member.hoverVerticalOffset;
        actor.desc.distanceOffset+=member.hoverForwardOffset;
        actor.desc.lateralOffset+=member.hoverLateralOffset;
        actor.desc.verticalOffset+=member.hoverVerticalOffset;
        member.revision=++revision_;
        if(slot.active) {
            auto& state=actor.behaviorState;
            const auto& definition=actor.behaviorDefinition;
            state.engagementBandForwardDistance+=member.appliedForwardOffset;
            state.engagementBandAttackAllowed=state.engagementBandForwardDistance>=
                definition.engagementBandMinimumForwardDistance && state.engagementBandForwardDistance<=
                definition.engagementBandMaximumForwardDistance && !state.engagementBandExitRequested;
        }
    }
}

void AdvanceEnemyHoverSpacing(CourseEnemyActor& actor, float dt, bool enteringHome) {
    auto& member=actor.formationState;
    if (!member.hoverGoalReady) return;
    if (enteringHome) {
        member.hoverForwardOffset=member.hoverGoalForward;
        member.hoverLateralOffset=member.hoverGoalLateral;
        member.hoverVerticalOffset=member.hoverGoalVertical;
    }
    const bool warning=actor.behaviorState.state==EnemyBehaviorState::kAiming ||
        (actor.behaviorState.attackIntentActive && actor.attackState.tokenReserved);
    const float response=1.0f-std::exp(-1.8f*dt);
    const float df=(member.hoverGoalForward-member.hoverForwardOffset)*response;
    const float dl=(member.hoverGoalLateral-member.hoverLateralOffset)*response;
    const float dv=(member.hoverGoalVertical-member.hoverVerticalOffset)*response;
    const float length=std::sqrt(df*df+dl*dl+dv*dv);
    const float limit=(warning?0.65f:2.0f)*dt;
    const float scale=length>limit && length>0.0001f ? limit/length:1.0f;
    member.hoverForwardOffset+=df*scale;
    member.hoverLateralOffset+=dl*scale;
    member.hoverVerticalOffset+=dv*scale;
}
