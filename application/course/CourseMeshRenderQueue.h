#pragma once

#include <cstdint>
#include <array>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <d3d12.h>
#include <wrl/client.h>

#include "CourseAsset.h"
#include "TwinShieldDronePose.h"
#include "RailMothershipPresentation.h"
#include "../terrain/RailPath.h"
#include "utils/math/MathUtils.h"
#include "utils/math/Vector.h"

class CourseSpawnRuntime;
class EnemyCombatPresentationBridge;
class EnemyEncounterReadabilityDirector;
struct RailVeilAttackFrame;
struct RailRearArmor;
class RailEliteFirePresentation;
class TerrainChunkManager;

struct CourseMeshModelBinding {
    std::string name;
    ge3::Matrix4x4 rootLocal = ge3::MakeIdentity4x4();
    bool loaded = false;
};

enum class CourseMeshRenderKind {
    kEnemy,
    kObstacle,
    kGameplayTerrain,
    kHeroLandmark,
    kVistaBackground,
    kTrackRail,
    kTrackSleeper,
    kTrackSupport,
    kVehicleWheel,
};

// ball and animated_cube are intentionally rejected for authored scenery,
// but remain the packaged fallback presentation for gameplay enemies.
bool IsCourseMeshRenderEligible(
    CourseMeshRenderKind kind,
    const std::string& meshId);
bool UsesTerrainGroundSupport(const CourseTerrainPlacement& placement);
RailPathSample TerrainPlacementGroundAnchor(const RailPath& railPath, const CourseTerrainPlacement& placement);

// These authored OBJ surfaces share the gameplay terrain PBR pipeline.
bool IsTitleLandscapeMesh(std::string_view meshId);
bool IsGameplayLandscapeMesh(std::string_view meshId);
ge3::Material BuildTitleLandscapePbrMaterial(std::string_view meshId);
ge3::Material BuildGameplayLandscapePbrMaterial(std::string_view meshId = {});
ge3::Material BuildRailStartupRearMaterial(const ge3::Material& gameplayTerrain);
bool IsCarrierBatterySurfaceMesh(std::string_view meshId);
ge3::Material BuildCarrierBatterySurfaceMaterial(std::string_view meshId,const ge3::Vector4& tint,
    float hitFlash=0,float counter=0);

struct RailStartupRearScenery final {
    const char* meshId;
    const char* modelId;
    ge3::Vector3 position{}, rotation{}, scale{1,1,1};
};
float RailStartupRearFloorHeight(float forwardDistance);
std::array<RailStartupRearScenery,3> BuildRailStartupRearScenery(const RailPath& railPath);

struct CourseMeshRenderItem {
    CourseMeshRenderKind kind = CourseMeshRenderKind::kObstacle;
    std::string name;
    std::string meshId;
    CourseTerrainLayer terrainLayer = CourseTerrainLayer::kHeroLandmark;
    CourseTerrainCollisionMode collisionMode = CourseTerrainCollisionMode::kNone;
    uint32_t sourceActorId = 0;
    uint32_t modelIndex = 0;
    float sortDistance = 0.0f;
    bool visible = false;
    Microsoft::WRL::ComPtr<ID3D12Resource> transformResource;
    ge3::TransformationMatrix* transformData = nullptr;
    Microsoft::WRL::ComPtr<ID3D12Resource> materialResource;
    ge3::Material* materialData = nullptr;
    bool useMaterialOverride = false;
};

class CourseMeshRenderQueue {
public:
    bool Initialize(Microsoft::WRL::ComPtr<ID3D12Device> device, size_t capacity = 128);
    void Reset();
    void SyncStartupRearMaterial(const ge3::Material& gameplayTerrain);
    void AppendTwinShieldDrone(const TwinShieldDronePose& pose,
        std::span<const CourseMeshModelBinding> models,
        const ge3::Matrix4x4& viewMatrix, const ge3::Matrix4x4& projMatrix);
    void AppendTerrain(std::span<const CourseTerrainPlacement> placements,float currentDistance,
        const RailPath& railPath,std::span<const CourseMeshModelBinding> models,
        const ge3::Matrix4x4& viewMatrix,const ge3::Matrix4x4& projMatrix,
        const TerrainChunkManager* terrain = nullptr);
    void AppendMothership(const RailMothership::Frame& carrier,
        std::span<const CourseMeshModelBinding> models,
        const ge3::Matrix4x4& viewMatrix,const ge3::Matrix4x4& projMatrix,
        const RailPath& railPath,ge3::Vector3 cartRail,float routeShotAge=-1.0f,ge3::Vector3 routeShotTarget={});
    void SyncFromCourseRuntime(
        const CourseSpawnRuntime& runtime,
        const CourseAsset* course,
        float currentDistance,
        const RailPath& railPath,
        std::span<const CourseMeshModelBinding> models,
        const ge3::Matrix4x4& viewMatrix,
        const ge3::Matrix4x4& projMatrix,
        const EnemyCombatPresentationBridge* enemyPresentation = nullptr,
        const EnemyEncounterReadabilityDirector* enemyReadability = nullptr,
        bool includeStartupRearScenery = false,
        const RailVeilAttackFrame* veilAttack = nullptr,
        const RailEliteFirePresentation* eliteFire = nullptr,
        const TerrainChunkManager* terrain = nullptr);

    const std::vector<CourseMeshRenderItem>& Items() const { return items_; }
    void SetCrystalPresentation(std::string_view id, ge3::Vector4 tint, bool visible);
    size_t Capacity() const { return items_.size(); }
    size_t VisibleCount() const { return visibleCount_; }

private:
    bool WriteFang(CourseMeshRenderItem& hull,const TwinShieldDronePose& pose,
        float recoil,const RailRearArmor* armor,
        std::span<const CourseMeshModelBinding> models,const ge3::Matrix4x4& viewProjection);
    bool WriteVeil(CourseMeshRenderItem& hull,const TwinShieldDronePose& pose,
        const RailVeilAttackFrame& attack,bool sensorExposed,bool sensorDamaged,const RailRearArmor* armor,
        std::span<const CourseMeshModelBinding> models,const ge3::Matrix4x4& viewProjection);
    void AddStartupRearScenery(const RailPath& railPath,
        std::span<const CourseMeshModelBinding> models, const ge3::Matrix4x4& viewProjection);
    void WriteTwinShieldDrone(CourseMeshRenderItem& hull,
        const TwinShieldDronePose& pose, std::span<const CourseMeshModelBinding> models,
        const ge3::Matrix4x4& viewProjection,bool energyShield=false);
    void AddObstacleInstances(
        const CourseSpawnRuntime& runtime,
        const RailPath& railPath,
        std::span<const CourseMeshModelBinding> models,
        const ge3::Matrix4x4& viewProjection);
    void AddEnemyInstances(
        const CourseSpawnRuntime& runtime,
        const RailPath& railPath,
        std::span<const CourseMeshModelBinding> models,
        const ge3::Matrix4x4& viewProjection,
        const ge3::Vector3& cameraPosition,
        const EnemyCombatPresentationBridge* enemyPresentation,
        const EnemyEncounterReadabilityDirector* enemyReadability,
        const RailVeilAttackFrame* veilAttack,const RailEliteFirePresentation* eliteFire);
    void AddCourseDebrisInstances(
        const CourseAsset& course,
        float currentDistance,
        const RailPath& railPath,
        std::span<const CourseMeshModelBinding> models,
        const ge3::Matrix4x4& viewProjection);
    CourseMeshRenderItem* AllocateItem();
    uint32_t ResolveModelIndex(
        std::span<const CourseMeshModelBinding> models,
        const std::string& meshId,
        const char* fallbackName) const;
    void WriteItemTransform(
        CourseMeshRenderItem& item,
        const ge3::Matrix4x4& rootLocal,
        const ge3::Vector3& scale,
        const ge3::Vector3& rotate,
        const ge3::Vector3& translate,
        const ge3::Matrix4x4& viewProjection);

    std::vector<CourseMeshRenderItem> items_;
    size_t visibleCount_ = 0;
};
