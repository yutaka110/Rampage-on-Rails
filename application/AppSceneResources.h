#pragma once

#include <array>
#include <d3d12.h>
#include <span>
#include <wrl.h>
#include <string>
#include <vector>

#include "../Resources/CombatMarkConfig.hlsli"
#include "../../externals/DirectXTex/DirectXTex.h"
#include "AppRuntimeState.h"
#include "CaveLighting.h"
#include "AnimationClip.h"
#include "course/CourseMeshRenderQueue.h"
#include "course/CourseRailTrackRenderer.h"
#include "course/RailSceneryImpact.h"
#include "diagnostics/DebugDrawSystem.h"
#include "Skeleton.h"
#include "terrain/TerrainMaterialLibrary.h"
#include "WeaponAttachment.h"
#include "utils/math/MathUtils.h"
#include "utils/math/Vector.h"
#include "utils/dx12/BufferHelper.h"
#include "ModelLoaderAssimp.h"

struct RailVehicleRenderFrame;
struct RailVehicleOccupantActorFrame;
class EnemyCombatPresentationBridge;
class EnemyEncounterReadabilityDirector;
struct SphereMeshData {
    Microsoft::WRL::ComPtr<ID3D12Resource> vertexResource;
    D3D12_VERTEX_BUFFER_VIEW vbv{};
    Microsoft::WRL::ComPtr<ID3D12Resource> cbvResource;
    ge3::TransformationMatrix* mappedCBV = nullptr;
    UINT vertexCount = 0;
};

struct SkyboxMeshData {
    Microsoft::WRL::ComPtr<ID3D12Resource> vertexResource;
    D3D12_VERTEX_BUFFER_VIEW vbv{};
    Microsoft::WRL::ComPtr<ID3D12Resource> cbvResource;
    ge3::TransformationMatrix* mappedCBV = nullptr;
    UINT vertexCount = 0;
};

struct RingMeshData {
    Microsoft::WRL::ComPtr<ID3D12Resource> vertexResource;
    D3D12_VERTEX_BUFFER_VIEW vbv{};
    UINT vertexCount = 0;
};

struct CylinderMeshData {
    Microsoft::WRL::ComPtr<ID3D12Resource> vertexResource;
    D3D12_VERTEX_BUFFER_VIEW vbv{};
    UINT vertexCount = 0;
};

struct SpearMeshData {
    Microsoft::WRL::ComPtr<ID3D12Resource> vertexResource;
    D3D12_VERTEX_BUFFER_VIEW vbv{};
    UINT vertexCount = 0;
};

struct OrbitRibbonMeshData {
    Microsoft::WRL::ComPtr<ID3D12Resource> vertexResource;
    D3D12_VERTEX_BUFFER_VIEW vbv{};
    UINT vertexCount = 0;
};

struct GpuMeshResource {
    Microsoft::WRL::ComPtr<ID3D12Resource> vertexResource;
    Microsoft::WRL::ComPtr<ID3D12Resource> indexResource;
    D3D12_VERTEX_BUFFER_VIEW vbv{};
    D3D12_INDEX_BUFFER_VIEW ibv{};
    UINT vertexCount = 0;
    UINT indexCount = 0;
};

struct AppGpuMaterialResource {
    ge3::MaterialData source;
    Microsoft::WRL::ComPtr<ID3D12Resource> constantBuffer;
    ge3::Material* mappedConstants = nullptr;
    D3D12_GPU_DESCRIPTOR_HANDLE albedoTextureGpu{};
    D3D12_GPU_DESCRIPTOR_HANDLE normalTextureGpu{};
    bool albedoFallback = true;
    bool normalFallback = true;
};

static constexpr uint32_t kNumMaxInfluence = 4;

struct VertexInfluence {
    std::array<float, kNumMaxInfluence> weights{};
    std::array<int32_t, kNumMaxInfluence> jointIndices{};
};

struct JointPaletteEntry {
    ge3::Matrix4x4 skeletonSpaceMatrix{};
    ge3::Matrix4x4 skeletonSpaceInverseTransposeMatrix{};
};

struct SkinningInformation {
    uint32_t numVertices = 0;
    uint32_t padding[3]{};
};

struct SkinCluster {
    std::vector<ge3::Matrix4x4> inverseBindPoseMatrices;
    ge3::Matrix4x4 meshRootInverseMatrix{};
    Microsoft::WRL::ComPtr<ID3D12Resource> influenceResource;
    D3D12_VERTEX_BUFFER_VIEW influenceBufferView{};
    Microsoft::WRL::ComPtr<ID3D12Resource> paletteResource;
    D3D12_RESOURCE_STATES paletteState = D3D12_RESOURCE_STATE_COMMON;
    std::vector<JointPaletteEntry> paletteEntries;
    Microsoft::WRL::ComPtr<ID3D12Resource> paletteUploadResource;
    JointPaletteEntry* mappedPaletteUpload = nullptr;
    bool paletteDirty = false;
    Microsoft::WRL::ComPtr<ID3D12Resource> skinnedVertexResource;
    D3D12_VERTEX_BUFFER_VIEW skinnedVertexBufferView{};
    Microsoft::WRL::ComPtr<ID3D12Resource> skinningInfoResource;
    SkinningInformation* mappedSkinningInfo = nullptr;
    D3D12_CPU_DESCRIPTOR_HANDLE vertexSrvCpu{};
    D3D12_GPU_DESCRIPTOR_HANDLE vertexSrvGpu{};
    D3D12_CPU_DESCRIPTOR_HANDLE influenceSrvCpu{};
    D3D12_GPU_DESCRIPTOR_HANDLE influenceSrvGpu{};
    D3D12_CPU_DESCRIPTOR_HANDLE paletteSrvCpu{};
    D3D12_GPU_DESCRIPTOR_HANDLE paletteSrvGpu{};
    D3D12_CPU_DESCRIPTOR_HANDLE skinnedVertexUavCpu{};
    D3D12_GPU_DESCRIPTOR_HANDLE skinnedVertexUavGpu{};
    D3D12_RESOURCE_STATES skinnedVertexState = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
};

struct SkinnedModelInstance {
    std::string name;
    std::string directory;
    std::string filename;
    ge3::ModelData model;
    AnimationClip animation;
    Skeleton skeleton;
    Animator animator;
    GpuMeshResource mesh;
    SkinCluster skinCluster;
    std::vector<AppGpuMaterialResource> gpuMaterials;
    Microsoft::WRL::ComPtr<ID3D12Resource> transformResource;
    ge3::TransformationMatrix* transformData = nullptr;
    ge3::Transform transform{};
    bool visible = false;
    bool loaded = false;
};

struct SkeletonDebugLineVertex {
    ge3::Vector4 position;
    ge3::Vector4 color;
};

struct CameraForGPU {
    ge3::Vector3 worldPosition;
    float padding;
    // Object3D b2 extension; the first 16 bytes retain the shared camera ABI.
    // w enables the title rig. Shadows use the actual rolling wheel contacts.
    ge3::Vector4 titleSubject{};
    ge3::Vector4 titleForward{};
    ge3::Vector4 titleHaze{};
    std::array<ge3::Vector4, 4> titleWheelContacts{};
    ge3::Vector4 titleLightSweep{};
    ge3::Vector4 titleRailImpact{};
    ge3::Vector4 sunfallSky{};
    std::array<ge3::Vector4, 4> caveOpenings{};
    ge3::Vector4 caveRailOrigin{};
    ge3::Vector3 caveRailForward{};
    float connectedCavernDetailFade = 0.0f;
    ge3::Vector4 caveRange{};
    std::array<ge3::Vector4,2> railBoostLights{};
    std::array<ge3::Vector4,2> veilBeamLights{}; // muzzle/contact world position + intensity
    ge3::Vector4 veilBeamLightColor{}; // linear RGB and finite influence radius
    std::array<ge3::Vector4, 2> railFrictionLights{};
    ge3::Vector4 bridgeBeamStart{}; // world source and radiant strength
    ge3::Vector4 bridgeBeamEnd{};   // live beam head and influence radius
    std::array<ge3::Vector4, 2> batteryFootContacts{};
    std::array<ge3::Vector4, GE3_COMBAT_MARK_DRAW_CAPACITY> combatMarkPosition{};
    std::array<ge3::Vector4, GE3_COMBAT_MARK_DRAW_CAPACITY> combatMarkNormalAge{};
    std::array<ge3::Vector4, GE3_COMBAT_MARK_DRAW_CAPACITY> combatMarkTintRadius{};
    ge3::Vector4 combatImpactLight{},combatImpactTint{};
    ge3::Vector4 railBounceControl{}; // active patch count and distance fade
    std::array<RailBouncePatch, 5> railBouncePatches{};
    ge3::Vector4 railCanyonGrade{}; // bridge blend, carrier arena blend, near-shadow tagging, outdoor terrain detail blend
    std::array<ge3::Vector4, 2> roadBatteryLights{}; // live shell position and amber light strength
    ge3::Vector4 wreckTrailStart{}, wreckTrailEnd{}; // world anchors and validity
};
static_assert(sizeof(RailBouncePatch) == 48);
static_assert(offsetof(CameraForGPU, connectedCavernDetailFade) == 268);
static_assert(offsetof(CameraForGPU, railBounceControl) == 784);
static_assert(offsetof(CameraForGPU, railCanyonGrade) == 1040);
static_assert(offsetof(CameraForGPU, roadBatteryLights) == 1056);
static_assert(offsetof(CameraForGPU, wreckTrailStart) == 1088);
static_assert(sizeof(CameraForGPU) == 1120);

struct CascadeShadowData {
    ge3::Matrix4x4 lightViewProjection[4]{};
    ge3::Vector4 cascadeSplits{};
    ge3::Vector4 parameters{}; // x: bias, y: strength, z: 0 off / 1 cascades / 2 single map, w: texel size
};

struct TerrainPbrLayerGpuConstants {
    ge3::Vector4 baseColorTintAndNormalStrength{};
    ge3::Vector4 surfaceParameters{};
    ge3::Vector4 scaleParameters{};
};

struct TerrainPbrLibraryGpuConstants {
    // Gameplay keeps layers 0..2; slice/layer 3 is the title-only Ground054.
    static constexpr size_t kGpuLayerCount = TerrainMaterialLibrary::kLayerCount + 1;
    std::array<TerrainPbrLayerGpuConstants, kGpuLayerCount> layers{};
    ge3::Vector4 blendParameters{}; // x: floor start, y: floor end, z: height blend scale, w: layer count
};
static_assert(sizeof(TerrainPbrLibraryGpuConstants) == 208);

struct AppManagedTextureResource {
    std::string name;
    std::string path;
    Microsoft::WRL::ComPtr<ID3D12Resource> resource;
    D3D12_CPU_DESCRIPTOR_HANDLE cpu{};
    D3D12_GPU_DESCRIPTOR_HANDLE gpu{};
    uint32_t descriptorIndex = 0;
    uint32_t width = 0;
    uint32_t height = 0;
};

struct AppManagedModelResource {
    std::string name;
    std::string directory;
    std::string filename;
    ge3::ModelData model;
    GpuMeshResource mesh;
    D3D12_GPU_DESCRIPTOR_HANDLE textureGpu{};
    bool loaded = false;
    std::vector<AppGpuMaterialResource> gpuMaterials;
};

struct AppModelObjectInstance {
    std::string name;
    uint32_t modelIndex = 0;
    ge3::Transform transform{};
    Microsoft::WRL::ComPtr<ID3D12Resource> transformResource;
    ge3::TransformationMatrix* transformData = nullptr;
    bool visible = true;
};

// Builds the submission sword as a validated, render-ready MultiMaterial model.
// Kept public so the CPU regression suite can verify the exact procedural asset
// that is uploaded by AppSceneResources.
[[nodiscard]] ge3::ModelData BuildTrainingSwordModelDataForSubmission();
[[nodiscard]] ge3::ModelData BuildRailVehicleModelDataForSubmission();
[[nodiscard]] ge3::ModelData BuildRailVehicleBreakawayModelData(bool panelOnly);
[[nodiscard]] ge3::ModelData BuildRailVehicleFractureModelData(size_t part);
[[nodiscard]] ge3::ModelData BuildRailGameOverWheelModelData();
// Title preview of the original gameplay material under the opening key light.
[[nodiscard]] ge3::Material BuildRailVehicleTitleMaterial(
    const ge3::MaterialData& source, const ge3::Material& gameplayMaterial,
    const ge3::DirectionalLight& gameplayLight, ge3::Vector3 referenceNormal,
    ge3::Vector3 referenceView, float exposureRatio = 1.0f);

class AppSceneResources {
public:
    static constexpr uint32_t kCascadeShadowCount = 4;
    static constexpr uint32_t kCascadeShadowMapSize = 2048;
    static constexpr uint32_t kCascadeShadowSrvBaseIndex = 12;
    static constexpr uint32_t kTerrainPbrSrvBaseIndex = 16;
    static constexpr uint32_t kMaterialTextureSrvBaseIndex = 160;
    static constexpr uint32_t kMaterialTextureSrvCount = 512;

    bool Initialize(
        Microsoft::WRL::ComPtr<ID3D12Device> device,
        ID3D12GraphicsCommandList* uploadCommandList,
        Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> srvDescriptorHeap,
        uint32_t descriptorSizeSRV,
        uint32_t frameCount);
    void BindCameraFrame(uint32_t frameIndex);
    void UploadCameraFrame(uint32_t frameIndex);
    void ReleaseInitialUploadResources();
    [[nodiscard]] bool PollTerrainMaterialHotReload();
    bool ReloadTerrainMaterialAssets(
        ID3D12GraphicsCommandList* uploadCommandList,
        std::string* errorMessage = nullptr);
    void PreviewTerrainMaterialDefinitions(
        const std::array<TerrainPbrMaterialDefinition, TerrainMaterialLibrary::kLayerCount>&
            definitions);
    void ResetTerrainMaterialPreview();
    [[nodiscard]] uint64_t TerrainMaterialRevision() const noexcept {
        return terrainMaterialRevision_;
    }
    [[nodiscard]] bool TerrainMaterialReloadPending() const noexcept {
        return terrainMaterialPendingSignature_ != 0;
    }
    [[nodiscard]] const std::string& TerrainMaterialHotReloadStatus() const noexcept {
        return terrainMaterialHotReloadStatus_;
    }

    void UpdateCameraWorldPosition(const ge3::Vector3& worldPosition);
    void UpdateTransforms(
        const AppRuntimeState& runtimeState,
        ge3::Matrix4x4* wvpData,
        const ge3::Matrix4x4& viewMatrix,
        const ge3::Matrix4x4& projMatrix,
        uint32_t windowWidth,
        uint32_t windowHeight);
    void SyncRuntimeState(AppRuntimeState& runtimeState, float deltaTime,
        float vehicleToneExposure = 1.0f);
    SkinnedModelInstance* GetActiveSkinnedModel();
    const SkinnedModelInstance* GetActiveSkinnedModel() const;
    bool IsSkinnedModelLoaded(size_t index) const noexcept {
        return index < skinnedModels_.size() && skinnedModels_[index].loaded;
    }
    const AppManagedModelResource* FindManagedModel(uint32_t modelIndex) const;
    [[nodiscard]] uint32_t TrainingSwordModelIndex() const noexcept {
        return trainingSwordModelIndex_;
    }
    [[nodiscard]] uint32_t RailVehicleModelIndex() const noexcept {
        return railVehicleModelIndex_;
    }
    [[nodiscard]] const AppModelObjectInstance& WeaponAttachmentObject() const noexcept {
        return weaponAttachmentObject_;
    }
    void UpdateWeaponAttachment(
        const WeaponAttachmentTelemetry& telemetry,
        const ge3::Matrix4x4& viewMatrix,
        const ge3::Matrix4x4& projMatrix);
    const std::vector<AppManagedModelResource>& ManagedModelLibrary() const { return vfxModelLibrary_; }
    std::span<const AppManagedTextureResource> ManagedTextures() const { return vfxTextureLibrary_; }
    const std::vector<AppModelObjectInstance>& ModelObjectInstances() const { return vfxModelObjects_; }
    const AppModelObjectInstance& RailVehicleObject() const noexcept {
        return railVehicleObject_;
    }
    const AppModelObjectInstance& RailVehicleOccupantObject() const noexcept {
        return railVehicleOccupantObject_;
    }
    const CourseMeshRenderQueue& CourseMeshes() const { return courseMeshRenderQueue_; }
    void SetCourseCrystalPresentation(std::string_view id, ge3::Vector4 tint, bool visible) {
        courseMeshRenderQueue_.SetCrystalPresentation(id, tint, visible);
    }
    const TerrainMaterialLibrary& TerrainMaterials() const { return terrainMaterialLibrary_; }
    const RailSceneryImpact::Mesh& SceneryCollisionMesh(const ge3::ModelData& model) {
        return sceneryCollisionMeshes_.Prepare(model);
    }
    const CourseRailTrackRenderer& CourseRailTrackMeshes() const {
        return courseRailTrackRenderer_;
    }
    void SyncCourseMeshRenderQueue(
        const CourseSpawnRuntime& courseRuntime,
        const CourseAsset* course,
        float currentDistance,
        const RailPath& railPath,
        const ge3::Matrix4x4& viewMatrix,
        const ge3::Matrix4x4& projMatrix,
        const EnemyCombatPresentationBridge* enemyPresentation = nullptr,
        const EnemyEncounterReadabilityDirector* enemyReadability = nullptr,
        const TwinShieldDronePose* titlePursuer = nullptr,
        bool includeStartupRearScenery = false,
        const RailMothership::Frame* mothership = nullptr,
        std::span<const CourseTerrainPlacement> sequenceScenery = {},
        const RailVeilAttackFrame* veilAttack = nullptr,
        const RailEliteFirePresentation* eliteFire = nullptr,
        ge3::Vector2 cartAimOffsets = {},
        const TerrainChunkManager* terrain = nullptr);
    void SyncRailVehicleRenderFrame(
        const RailVehicleRenderFrame& frame,
        const ge3::Matrix4x4& viewMatrix,
        const ge3::Matrix4x4& projMatrix);
    void SyncCourseRailTrackRenderer(
        const CourseRailTrackMeshBakeResult& baked,
        float currentDistance,
        const RailVehicleWheelContactPresentationFrame* wheels,
        const ge3::Matrix4x4& viewMatrix,
        const ge3::Matrix4x4& projMatrix,
        const RailVehicleRenderFrame* detachedPanel=nullptr,
        std::span<const RailVehicleRenderFrame> fractures={},
        const RailVehicleRideArc* gap=nullptr);
    void SyncRailVehicleOccupantActorFrame(
        const RailVehicleOccupantActorFrame& frame,
        const ge3::Matrix4x4& viewMatrix,
        const ge3::Matrix4x4& projMatrix);

    struct RenderBindings {
        // Sprite
        Microsoft::WRL::ComPtr<ID3D12Resource> indexResourceSprite;
        Microsoft::WRL::ComPtr<ID3D12Resource> vertexResourceSprite;
        D3D12_VERTEX_BUFFER_VIEW vertexBufferViewSprite{};
        D3D12_INDEX_BUFFER_VIEW indexBufferViewSprite{};
        Microsoft::WRL::ComPtr<ID3D12Resource> transformationMatrixResourceSprite;
        ge3::TransformationMatrix* transformationMatrixDataSprite = nullptr;

        // Material
        Microsoft::WRL::ComPtr<ID3D12Resource> materialResource;
        ge3::Material* materialData = nullptr;
        Microsoft::WRL::ComPtr<ID3D12Resource> terrainMaterialResource;
        ge3::Material* terrainMaterialData = nullptr;
        Microsoft::WRL::ComPtr<ID3D12Resource> terrainPbrMaterialResource;
        TerrainPbrLibraryGpuConstants* terrainPbrMaterialData = nullptr;
        TerrainPbrMaterialDefinition titleGroundMaterialDefinition;

        Microsoft::WRL::ComPtr<ID3D12Resource> materialResourceSprite;
        ge3::Material* materialDataSprite = nullptr;

        // Lights
        ge3::DirectionalLight directionalLightData{};
        Microsoft::WRL::ComPtr<ID3D12Resource> directionalLightResource;
        ge3::DirectionalLight* mappedLight = nullptr;

        ge3::PointLight pointLightData{};
        Microsoft::WRL::ComPtr<ID3D12Resource> pointLightResource;
        ge3::PointLight* mappedPointLight = nullptr;

        ge3::SpotLight spotLight{};
        Microsoft::WRL::ComPtr<ID3D12Resource> spotLightResource;
        ge3::SpotLight* mappedSpotLight = nullptr;

        // Camera
        Microsoft::WRL::ComPtr<ID3D12Resource> cameraResource;
        CameraForGPU* cameraConstants = nullptr;
        ge3::DirectionalLight titleVehicleReferenceLight{};
        ge3::Vector3 titleVehicleReferenceNormal{0,0,-1};
        ge3::Vector3 titleVehicleReferenceView{0,0.32f,-0.95f};

        // Cascaded shadow maps
        Microsoft::WRL::ComPtr<ID3D12Resource> cascadeShadowResource;
        CascadeShadowData* mappedCascadeShadow = nullptr;
        std::array<Microsoft::WRL::ComPtr<ID3D12Resource>, kCascadeShadowCount> cascadeShadowDrawResources{};
        std::array<CascadeShadowData*, kCascadeShadowCount> mappedCascadeShadowDraw{};
        std::array<Microsoft::WRL::ComPtr<ID3D12Resource>, kCascadeShadowCount> cascadeShadowMaps{};
        std::array<D3D12_CPU_DESCRIPTOR_HANDLE, kCascadeShadowCount> cascadeShadowDsvCpu{};
        std::array<D3D12_GPU_DESCRIPTOR_HANDLE, kCascadeShadowCount> cascadeShadowSrvGpuHandles{};
        D3D12_GPU_DESCRIPTOR_HANDLE cascadeShadowSrvGpu{};
        D3D12_GPU_DESCRIPTOR_HANDLE cascadeShadowSrvTableGpu{};
        Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> cascadeShadowDsvHeap;
        std::array<D3D12_RESOURCE_STATES, kCascadeShadowCount> cascadeShadowStates{};

        // Texture
        Microsoft::WRL::ComPtr<ID3D12Resource> textureResource;
        Microsoft::WRL::ComPtr<ID3D12Resource> textureResource2;
        Microsoft::WRL::ComPtr<ID3D12Resource> terrainAlbedoTextureResource;
        Microsoft::WRL::ComPtr<ID3D12Resource> terrainDetailCacheTextureResource;
        Microsoft::WRL::ComPtr<ID3D12Resource> terrainDetailNormalMapTextureResource;
        Microsoft::WRL::ComPtr<ID3D12Resource> terrainPbrNormalTextureResource;
        Microsoft::WRL::ComPtr<ID3D12Resource> terrainPbrOrmTextureResource;
        Microsoft::WRL::ComPtr<ID3D12Resource> terrainPbrHeightTextureResource;
        Microsoft::WRL::ComPtr<ID3D12Resource> circle2TextureResource;
        Microsoft::WRL::ComPtr<ID3D12Resource> gradationLineTextureResource;
        Microsoft::WRL::ComPtr<ID3D12Resource> skyboxTextureResource;
        Microsoft::WRL::ComPtr<ID3D12Resource> animatedCubeTextureResource;
        Microsoft::WRL::ComPtr<ID3D12Resource> flatNormalTextureResource;
        D3D12_GPU_DESCRIPTOR_HANDLE textureSrvHandleGPU{};
        D3D12_GPU_DESCRIPTOR_HANDLE textureSrvHandleGPU2{};
        D3D12_GPU_DESCRIPTOR_HANDLE terrainAlbedoTextureSrvHandleGPU{};
        D3D12_GPU_DESCRIPTOR_HANDLE terrainDetailCacheTextureSrvHandleGPU{};
        D3D12_GPU_DESCRIPTOR_HANDLE terrainDetailNormalMapTextureSrvHandleGPU{};
        D3D12_GPU_DESCRIPTOR_HANDLE terrainPbrNormalTextureSrvHandleGPU{};
        D3D12_GPU_DESCRIPTOR_HANDLE terrainPbrOrmTextureSrvHandleGPU{};
        D3D12_GPU_DESCRIPTOR_HANDLE terrainPbrHeightTextureSrvHandleGPU{};
        D3D12_GPU_DESCRIPTOR_HANDLE circle2TextureSrvHandleGPU{};
        D3D12_GPU_DESCRIPTOR_HANDLE gradationLineTextureSrvHandleGPU{};
        D3D12_GPU_DESCRIPTOR_HANDLE skyboxTextureSrvHandleGPU{};
        D3D12_GPU_DESCRIPTOR_HANDLE animatedCubeTextureSrvHandleGPU{};
        D3D12_GPU_DESCRIPTOR_HANDLE flatNormalTextureSrvHandleGPU{};
        D3D12_CPU_DESCRIPTOR_HANDLE textureSrvHandleCPU{};
        D3D12_CPU_DESCRIPTOR_HANDLE textureSrvHandleCPU2{};
        D3D12_CPU_DESCRIPTOR_HANDLE terrainAlbedoTextureSrvHandleCPU{};
        D3D12_CPU_DESCRIPTOR_HANDLE terrainDetailCacheTextureSrvHandleCPU{};
        D3D12_CPU_DESCRIPTOR_HANDLE terrainDetailNormalMapTextureSrvHandleCPU{};
        D3D12_CPU_DESCRIPTOR_HANDLE terrainPbrNormalTextureSrvHandleCPU{};
        D3D12_CPU_DESCRIPTOR_HANDLE terrainPbrOrmTextureSrvHandleCPU{};
        D3D12_CPU_DESCRIPTOR_HANDLE terrainPbrHeightTextureSrvHandleCPU{};
        D3D12_CPU_DESCRIPTOR_HANDLE circle2TextureSrvHandleCPU{};
        D3D12_CPU_DESCRIPTOR_HANDLE gradationLineTextureSrvHandleCPU{};
        D3D12_CPU_DESCRIPTOR_HANDLE skyboxTextureSrvHandleCPU{};
        D3D12_CPU_DESCRIPTOR_HANDLE animatedCubeTextureSrvHandleCPU{};
        D3D12_CPU_DESCRIPTOR_HANDLE flatNormalTextureSrvHandleCPU{};
        // Sphere
        SphereMeshData sphere{};

        // Skybox
        SkyboxMeshData skybox{};

        // VFX primitives
        RingMeshData ring{};
        CylinderMeshData cylinder{};
        SpearMeshData spear{};
        OrbitRibbonMeshData orbitRibbon{};

        // Model
        GpuMeshResource modelMesh{};

        GpuMeshResource animatedCubeMesh{};
        Microsoft::WRL::ComPtr<ID3D12Resource> animatedCubeTransformResource;
        ge3::TransformationMatrix* animatedCubeTransformData = nullptr;

        Microsoft::WRL::ComPtr<ID3D12Resource> skeletonDebugVertexResource;
        Microsoft::WRL::ComPtr<ID3D12Resource> skeletonDebugTransformResource;
        D3D12_VERTEX_BUFFER_VIEW skeletonDebugVBV{};
        SkeletonDebugLineVertex* mappedSkeletonDebugLines = nullptr;
        ge3::TransformationMatrix* skeletonDebugTransformData = nullptr;
        UINT skeletonDebugVertexCapacity = 0;
        UINT skeletonDebugVertexCount = 0;
        ge3::debug::DebugDrawSystem debugDraw;
        // Dedicated gameplay production buffer. It deliberately does not share
        // Debug.Draw visibility flags so hostile fire remains visible in Release.
        ge3::debug::DebugDrawSystem enemyThreatVisualDraw;
    };

    RenderBindings& Bindings() noexcept { return renderBindings_; }
    const RenderBindings& Bindings() const noexcept { return renderBindings_; }

private:
    RenderBindings renderBindings_;
    std::vector<AppManagedTextureResource> vfxTextureLibrary_;
    std::vector<AppManagedModelResource> vfxModelLibrary_;
    std::vector<AppModelObjectInstance> vfxModelObjects_;
    uint32_t trainingSwordModelIndex_ = UINT32_MAX;
    uint32_t railVehicleModelIndex_ = UINT32_MAX;
    AppModelObjectInstance weaponAttachmentObject_{};
    AppModelObjectInstance railVehicleObject_{};
    AppModelObjectInstance railVehicleOccupantObject_{};
    ge3::ModelData modelData_{};
    ge3::ModelData animatedCubeData_{};
    AnimationClip animatedCubeAnimation_{};
    static constexpr uint32_t kSkinnedModelCount = 3;
    std::array<SkinnedModelInstance, kSkinnedModelCount> skinnedModels_{};
    uint32_t activeSkinnedModelIndex_ = 0;
    TerrainMaterialLibrary terrainMaterialLibrary_;
    CourseMeshRenderQueue courseMeshRenderQueue_;
    CourseRailTrackRenderer courseRailTrackRenderer_;
    RailSceneryImpact::MeshCache sceneryCollisionMeshes_;
    std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>> initialUploadResources_;
    std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>> terrainRuntimeUploadResources_;
    Microsoft::WRL::ComPtr<ID3D12Device> terrainPbrDevice_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> terrainPbrSrvHeap_;
    uint32_t terrainPbrDescriptorSize_ = 0;
    uint64_t terrainMaterialWatchSignature_ = 0;
    uint64_t terrainMaterialPendingSignature_ = 0;
    uint64_t terrainMaterialPendingSinceMs_ = 0;
    uint64_t terrainMaterialNextPollMs_ = 0;
    uint64_t terrainMaterialRevision_ = 1;
    std::string terrainMaterialHotReloadStatus_ = "Not initialized";
    struct CameraFrameUpload {
        Microsoft::WRL::ComPtr<ID3D12Resource> resource;
        CameraForGPU* destination = nullptr;
    };
    CameraForGPU cameraData_{};
    std::vector<CameraFrameUpload> cameraFrames_;
};
