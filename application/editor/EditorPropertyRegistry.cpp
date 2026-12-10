#include "EditorPropertyRegistry.h"

#include <algorithm>
#include <utility>

namespace editor {
namespace {

EditorPropertyDescriptor MakeDescriptor(
    EditorDomainId domain,
    std::string name,
    std::string displayName,
    EditorPropertyKind kind,
    std::string category,
    std::string valueType,
    float minValue = 0.0f,
    float maxValue = 0.0f,
    bool hasRange = false) {
    EditorPropertyDescriptor descriptor{};
    descriptor.domain = domain;
    descriptor.name = std::move(name);
    descriptor.displayName = std::move(displayName);
    descriptor.kind = kind;
    descriptor.category = std::move(category);
    descriptor.valueType = std::move(valueType);
    descriptor.minValue = minValue;
    descriptor.maxValue = maxValue;
    descriptor.hasRange = hasRange;
    return descriptor;
}

EditorPropertyDescriptor MakeEnumDescriptor(
    EditorDomainId domain,
    std::string name,
    std::string displayName,
    std::string category,
    std::vector<std::string> options) {
    EditorPropertyDescriptor descriptor = MakeDescriptor(
        domain,
        std::move(name),
        std::move(displayName),
        EditorPropertyKind::kEnum,
        std::move(category),
        "enum");
    descriptor.enumOptions = std::move(options);
    return descriptor;
}

EditorPropertyDescriptor MakeAssetDescriptor(
    EditorDomainId domain,
    std::string name,
    std::string displayName,
    std::string category,
    EditorAssetKind assetKind) {
    EditorPropertyDescriptor descriptor = MakeDescriptor(
        domain,
        std::move(name),
        std::move(displayName),
        EditorPropertyKind::kAssetRef,
        std::move(category),
        ToString(assetKind));
    descriptor.assetKind = assetKind;
    return descriptor;
}

EditorPropertyDescriptor WithDefault(EditorPropertyDescriptor descriptor, std::string defaultValue) {
    descriptor.defaultValue = std::move(defaultValue);
    descriptor.resettable = true;
    return descriptor;
}

EditorPropertyDescriptor WithValidationHint(EditorPropertyDescriptor descriptor, std::string hint) {
    descriptor.validationHint = std::move(hint);
    return descriptor;
}

EditorPropertyDescriptor WithReadOnlyReason(EditorPropertyDescriptor descriptor, std::string reason) {
    descriptor.readOnly = true;
    descriptor.readOnlyReason = std::move(reason);
    return descriptor;
}

EditorPropertyDescriptor RuntimeReadOnly(EditorPropertyDescriptor descriptor) {
    descriptor.runtimeOnly = true;
    return WithReadOnlyReason(std::move(descriptor), "Runtime inspection only; authoring data is not mutated.");
}

} // namespace

void EditorPropertyRegistry::Clear() {
    if (descriptors_.empty()) {
        return;
    }
    descriptors_.clear();
    Touch();
}

bool EditorPropertyRegistry::Register(EditorPropertyDescriptor descriptor) {
    if (descriptor.name.empty()) {
        return false;
    }

    auto it = std::find_if(
        descriptors_.begin(),
        descriptors_.end(),
        [&](const EditorPropertyDescriptor& existing) {
            return existing.domain == descriptor.domain && existing.name == descriptor.name;
        });
    if (it != descriptors_.end()) {
        *it = std::move(descriptor);
        Touch();
        return true;
    }

    descriptors_.push_back(std::move(descriptor));
    Touch();
    return true;
}

const EditorPropertyDescriptor* EditorPropertyRegistry::Find(
    EditorDomainId domain,
    std::string_view name) const {
    const auto it = std::find_if(
        descriptors_.begin(),
        descriptors_.end(),
        [&](const EditorPropertyDescriptor& descriptor) {
            return descriptor.domain == domain && descriptor.name == name;
        });
    return it != descriptors_.end() ? &*it : nullptr;
}

std::vector<const EditorPropertyDescriptor*> EditorPropertyRegistry::FindByDomain(EditorDomainId domain) const {
    return FindByDomainCached(domain);
}

const std::vector<const EditorPropertyDescriptor*>& EditorPropertyRegistry::FindByDomainCached(
    EditorDomainId domain) const {
    const uint32_t key = static_cast<uint32_t>(domain);
    const auto cached = domainCache_.find(key);
    if (cached != domainCache_.end()) return cached->second;

    std::vector<const EditorPropertyDescriptor*> results;
    results.reserve(descriptors_.size());
    for (const EditorPropertyDescriptor& descriptor : descriptors_) {
        if (descriptor.domain == domain) {
            results.push_back(&descriptor);
        }
    }
    return domainCache_.emplace(key, std::move(results)).first->second;
}

void EditorPropertyRegistry::Touch() {
    domainCache_.clear();
    ++revision_;
}

void RegisterBuiltInCourseObjectProperties(EditorPropertyRegistry& registry) {
    using Kind = EditorPropertyKind;

    registry.Register(MakeDescriptor(EditorDomainId::kCourseTerrainPlacement, "CourseTerrainPlacement.id", "Id", Kind::kString, "Identity", "string"));
    registry.Register(MakeAssetDescriptor(EditorDomainId::kCourseTerrainPlacement, "CourseTerrainPlacement.meshId", "Mesh", "Identity", EditorAssetKind::kMesh));
    registry.Register(MakeEnumDescriptor(
        EditorDomainId::kCourseTerrainPlacement,
        "CourseTerrainPlacement.layer",
        "Layer",
        "Identity", {"gameplay_collision", "hero_landmark", "vista_background"}));
    registry.Register(MakeEnumDescriptor(
        EditorDomainId::kCourseTerrainPlacement,
        "CourseTerrainPlacement.collisionMode",
        "Collision",
        "Collision", {"none", "proxy", "solid"}));
    registry.Register(WithDefault(MakeDescriptor(EditorDomainId::kCourseTerrainPlacement, "CourseTerrainPlacement.distance", "Distance", Kind::kFloat, "Transform", "float", 0.0f, 0.0f, true), "0.000"));
    registry.Register(WithDefault(MakeDescriptor(EditorDomainId::kCourseTerrainPlacement, "CourseTerrainPlacement.lateralOffset", "Lateral", Kind::kFloat, "Transform", "float", -500.0f, 500.0f, true), "0.000"));
    registry.Register(WithDefault(MakeDescriptor(EditorDomainId::kCourseTerrainPlacement, "CourseTerrainPlacement.verticalOffset", "Vertical", Kind::kFloat, "Transform", "float", -500.0f, 500.0f, true), "0.000"));
    registry.Register(WithDefault(MakeDescriptor(EditorDomainId::kCourseTerrainPlacement, "CourseTerrainPlacement.forwardOffset", "Forward", Kind::kFloat, "Transform", "float", -500.0f, 500.0f, true), "0.000"));
    registry.Register(WithDefault(MakeDescriptor(EditorDomainId::kCourseTerrainPlacement, "CourseTerrainPlacement.scale", "Scale", Kind::kVec3, "Transform", "vec3", 0.01f, 200.0f, true), "1.000, 1.000, 1.000"));
    registry.Register(WithDefault(MakeDescriptor(EditorDomainId::kCourseTerrainPlacement, "CourseTerrainPlacement.rotation", "Rotation Deg", Kind::kVec3, "Transform", "vec3", -360.0f, 360.0f, true), "0.000, 0.000, 0.000"));
    registry.Register(WithDefault(MakeDescriptor(EditorDomainId::kCourseTerrainPlacement, "CourseTerrainPlacement.renderPriority", "Render Priority", Kind::kInt, "Rendering", "int", -100.0f, 100.0f, true), "0"));
    registry.Register(WithDefault(MakeDescriptor(EditorDomainId::kCourseTerrainPlacement, "CourseTerrainPlacement.cullBehindDistance", "Cull Behind", Kind::kFloat, "Rendering", "float", -1.0f, 2000.0f, true), "-1.000"));
    registry.Register(WithDefault(MakeDescriptor(EditorDomainId::kCourseTerrainPlacement, "CourseTerrainPlacement.cullAheadDistance", "Cull Ahead", Kind::kFloat, "Rendering", "float", -1.0f, 3000.0f, true), "-1.000"));

    registry.Register(MakeDescriptor(EditorDomainId::kCourseRockCluster, "CourseRockCluster.id", "Id", Kind::kString, "Identity", "string"));
    registry.Register(MakeAssetDescriptor(EditorDomainId::kCourseRockCluster, "CourseRockCluster.meshId", "Mesh", "Identity", EditorAssetKind::kMesh));
    registry.Register(MakeEnumDescriptor(
        EditorDomainId::kCourseRockCluster,
        "CourseRockCluster.anchor",
        "Anchor",
        "Placement", {"left_wall", "right_wall", "floor", "ceiling_break", "vista_wall"}));
    registry.Register(MakeEnumDescriptor(
        EditorDomainId::kCourseRockCluster,
        "CourseRockCluster.type",
        "Type",
        "Placement", {"attached_debris", "hero_fracture", "falling_debris", "vista_silhouette"}));
    registry.Register(WithDefault(MakeDescriptor(EditorDomainId::kCourseRockCluster, "CourseRockCluster.rotation", "Rotation Deg", Kind::kVec3, "Transform", "vec3", -360.0f, 360.0f, true), "0.000, 0.000, 0.000"));
    registry.Register(WithDefault(MakeDescriptor(EditorDomainId::kCourseRockCluster, "CourseRockCluster.distance", "Distance", Kind::kFloat, "Placement", "float", 0.0f, 0.0f, true), "0.000"));
    registry.Register(WithDefault(MakeDescriptor(EditorDomainId::kCourseRockCluster, "CourseRockCluster.count", "Count", Kind::kUInt, "Instances", "uint", 0.0f, 32.0f, true), "1"));
    registry.Register(WithDefault(MakeDescriptor(EditorDomainId::kCourseRockCluster, "CourseRockCluster.minScale", "Min Scale", Kind::kFloat, "Instances", "float", 0.01f, 20.0f, true), "1.000"));
    registry.Register(WithDefault(MakeDescriptor(EditorDomainId::kCourseRockCluster, "CourseRockCluster.maxScale", "Max Scale", Kind::kFloat, "Instances", "float", 0.01f, 20.0f, true), "1.000"));
    registry.Register(WithDefault(MakeDescriptor(EditorDomainId::kCourseRockCluster, "CourseRockCluster.spread", "Spread", Kind::kVec3, "Instances", "vec3", 0.0f, 500.0f, true), "0.000, 0.000, 0.000"));
    registry.Register(WithDefault(MakeDescriptor(EditorDomainId::kCourseRockCluster, "CourseRockCluster.clearLaneRadius", "Clear Lane", Kind::kFloat, "Gameplay", "float", 0.0f, 200.0f, true), "0.000"));
    registry.Register(WithDefault(MakeDescriptor(EditorDomainId::kCourseRockCluster, "CourseRockCluster.cullBehindDistance", "Cull Behind", Kind::kFloat, "Rendering", "float", 0.0f, 2000.0f, true), "0.000"));
    registry.Register(WithDefault(MakeDescriptor(EditorDomainId::kCourseRockCluster, "CourseRockCluster.cullAheadDistance", "Cull Ahead", Kind::kFloat, "Rendering", "float", 0.0f, 3000.0f, true), "0.000"));
    registry.Register(MakeDescriptor(EditorDomainId::kCourseRockCluster, "CourseRockCluster.instanceOverrides.index", "Instance Index", Kind::kUInt, "Instance Overrides", "uint", 0.0f, 31.0f, true));
    registry.Register(MakeDescriptor(EditorDomainId::kCourseRockCluster, "CourseRockCluster.instanceOverrides.localOffset", "Instance Offset", Kind::kVec3, "Instance Overrides", "vec3", -500.0f, 500.0f, true));
    registry.Register(MakeDescriptor(EditorDomainId::kCourseRockCluster, "CourseRockCluster.instanceOverrides.scale", "Instance Scale", Kind::kVec3, "Instance Overrides", "vec3", 0.01f, 20.0f, true));
    registry.Register(MakeDescriptor(EditorDomainId::kCourseRockCluster, "CourseRockCluster.instanceOverrides.rotation", "Instance Rotation", Kind::kVec3, "Instance Overrides", "vec3", -360.0f, 360.0f, true));
}

void RegisterBuiltInVfxProperties(EditorPropertyRegistry& registry) {
    using Kind = EditorPropertyKind;

    registry.Register(WithValidationHint(MakeDescriptor(EditorDomainId::kVfxEffectAsset, "VfxEffectAsset.name", "Name", Kind::kString, "Identity", "string"), "Must be stable enough for asset references and diagnostics."));
    registry.Register(WithReadOnlyReason(MakeEnumDescriptor(EditorDomainId::kVfxEffectAsset, "VfxEffectAsset.technique", "Technique", "Renderer", {"particle", "trail", "beam", "ring", "cylinder", "distortion", "mixed"}), "Technique is derived from typed VFX components; use typed component replacement to change it."));
    registry.Register(WithDefault(MakeDescriptor(EditorDomainId::kVfxEffectAsset, "VfxEffectAsset.spawnRate", "Spawn Rate", Kind::kFloat, "Particle", "float", 0.0f, 2000.0f, true), "64.000"));
    registry.Register(WithDefault(MakeDescriptor(EditorDomainId::kVfxEffectAsset, "VfxEffectAsset.lifetime", "Lifetime", Kind::kFloat, "Particle", "float", 0.01f, 30.0f, true), "1.000"));
    registry.Register(WithDefault(MakeDescriptor(EditorDomainId::kVfxEffectAsset, "VfxEffectAsset.initialSpeed", "Initial Speed", Kind::kFloat, "Particle", "float", 0.0f, 250.0f, true), "8.000"));
    registry.Register(WithDefault(MakeDescriptor(EditorDomainId::kVfxEffectAsset, "VfxEffectAsset.color", "Color", Kind::kColor, "Shading", "color", 0.0f, 1.0f, true), "1.000, 1.000, 1.000"));
    registry.Register(MakeAssetDescriptor(EditorDomainId::kVfxEffectAsset, "VfxEffectAsset.texture", "Texture", "Shading", EditorAssetKind::kTexture));
    registry.Register(RuntimeReadOnly(MakeDescriptor(EditorDomainId::kVfxEffectInstance, "VfxEffectInstance.active", "Active", Kind::kBool, "Runtime", "bool")));
    registry.Register(RuntimeReadOnly(MakeDescriptor(EditorDomainId::kVfxEffectInstance, "VfxEffectInstance.age", "Age", Kind::kFloat, "Runtime", "float", 0.0f, 0.0f, false)));
    registry.Register(RuntimeReadOnly(MakeDescriptor(EditorDomainId::kVfxEffectInstance, "VfxEffectInstance.particleCount", "Particle Count", Kind::kUInt, "Runtime", "uint")));
}

void RegisterBuiltInTerrainProperties(EditorPropertyRegistry& registry) {
    using Kind = EditorPropertyKind;

    registry.Register(WithDefault(MakeDescriptor(EditorDomainId::kTerrainGeneration, "TerrainGeneration.seed", "Seed", Kind::kUInt, "Generation", "uint"), "0"));
    registry.Register(WithDefault(MakeDescriptor(EditorDomainId::kTerrainGeneration, "TerrainGeneration.chunkLength", "Chunk Length", Kind::kFloat, "Generation", "float", 16.0f, 2048.0f, true), "192.000"));
    registry.Register(WithDefault(MakeDescriptor(EditorDomainId::kTerrainGeneration, "TerrainGeneration.chunkRadius", "Chunk Radius", Kind::kUInt, "Streaming", "uint", 1.0f, 16.0f, true), "4"));
    registry.Register(WithDefault(MakeDescriptor(EditorDomainId::kTerrainGeneration, "TerrainGeneration.noiseScale", "Noise Scale", Kind::kFloat, "Shape", "float", 0.001f, 1.0f, true), "0.085"));
    registry.Register(WithDefault(MakeDescriptor(EditorDomainId::kTerrainGeneration, "TerrainGeneration.wallHeight", "Wall Height", Kind::kFloat, "Shape", "float", 0.0f, 200.0f, true), "24.000"));
    registry.Register(MakeAssetDescriptor(EditorDomainId::kCourseTerrainMaterialPreset, "CourseTerrainMaterialPreset.albedo", "Albedo", "Material", EditorAssetKind::kTexture));
    registry.Register(MakeAssetDescriptor(EditorDomainId::kCourseTerrainMaterialPreset, "CourseTerrainMaterialPreset.normal", "Normal", "Material", EditorAssetKind::kTexture));
    registry.Register(WithDefault(MakeDescriptor(EditorDomainId::kCourseTerrainMaterialPreset, "CourseTerrainMaterialPreset.roughness", "Roughness", Kind::kFloat, "Material", "float", 0.04f, 1.0f, true), "0.650"));
}

void RegisterBuiltInPostProcessProperties(EditorPropertyRegistry& registry) {
    using Kind = EditorPropertyKind;

    registry.Register(MakeDescriptor(EditorDomainId::kPostProcessPass, "PostProcessPass.enabled", "Enabled", Kind::kBool, "Pass", "bool"));
    registry.Register(WithReadOnlyReason(MakeEnumDescriptor(EditorDomainId::kPostProcessPass, "PostProcessPass.stage", "Stage", "Pass", {"pre_tonemap", "tonemap", "post_tonemap", "debug"}), "Stage is derived from the production post-process pipeline."));
    registry.Register(WithDefault(MakeDescriptor(EditorDomainId::kPostProcessPass, "PostProcessPass.intensity", "Intensity", Kind::kFloat, "Tuning", "float", 0.0f, 10.0f, true), "1.000"));
    registry.Register(WithDefault(MakeDescriptor(EditorDomainId::kPostProcessPass, "PostProcessPass.threshold", "Threshold", Kind::kFloat, "Tuning", "float", 0.0f, 8.0f, true), "1.000"));
    registry.Register(WithDefault(MakeDescriptor(EditorDomainId::kPostProcessPass, "PostProcessPass.radius", "Radius", Kind::kFloat, "Tuning", "float", 0.0f, 64.0f, true), "8.000"));
}

void RegisterBuiltInRenderProperties(EditorPropertyRegistry& registry) {
    using Kind = EditorPropertyKind;

    registry.Register(WithReadOnlyReason(MakeDescriptor(EditorDomainId::kRenderPreset, "RenderPreset.name", "Name", Kind::kString, "Identity", "string"), "Render preset authoring store is not bound yet."));
    registry.Register(WithReadOnlyReason(MakeEnumDescriptor(EditorDomainId::kRenderPreset, "RenderPreset.quality", "Quality", "Frame", {"low", "medium", "high", "cinematic"}), "Render preset authoring store is not bound yet."));
    registry.Register(WithReadOnlyReason(WithDefault(MakeDescriptor(EditorDomainId::kRenderPreset, "RenderPreset.renderScale", "Render Scale", Kind::kFloat, "Frame", "float", 0.25f, 2.0f, true), "1.000"), "Render preset authoring store is not bound yet."));
    registry.Register(WithReadOnlyReason(WithDefault(MakeDescriptor(EditorDomainId::kRenderPreset, "RenderPreset.vsync", "VSync", Kind::kBool, "Frame", "bool"), "true"), "Render preset authoring store is not bound yet."));
    registry.Register(RuntimeReadOnly(MakeDescriptor(EditorDomainId::kRenderGraphPass, "RenderGraphPass.gpuMs", "GPU ms", Kind::kFloat, "Runtime", "float")));
    registry.Register(RuntimeReadOnly(MakeDescriptor(EditorDomainId::kRenderGraphPass, "RenderGraphPass.enabled", "Enabled", Kind::kBool, "Runtime", "bool")));
}

void RegisterBuiltInCameraProperties(EditorPropertyRegistry& registry) {
    using Kind = EditorPropertyKind;

    registry.Register(WithDefault(MakeDescriptor(EditorDomainId::kCourseCameraKey, "CourseCameraKey.distance", "Distance", Kind::kFloat, "Timeline", "float", 0.0f, 0.0f, true), "0.000"));
    registry.Register(WithDefault(MakeDescriptor(EditorDomainId::kCourseCameraKey, "CourseCameraKey.backDistance", "Back Distance", Kind::kFloat, "Rig", "float", 0.0f, 200.0f, true), "18.000"));
    registry.Register(WithDefault(MakeDescriptor(EditorDomainId::kCourseCameraKey, "CourseCameraKey.verticalOffset", "Vertical Offset", Kind::kFloat, "Rig", "float", -100.0f, 100.0f, true), "6.000"));
    registry.Register(WithDefault(MakeDescriptor(EditorDomainId::kCourseCameraKey, "CourseCameraKey.lateralOffset", "Lateral Offset", Kind::kFloat, "Rig", "float", -100.0f, 100.0f, true), "0.000"));
    registry.Register(WithDefault(MakeDescriptor(EditorDomainId::kCourseCameraKey, "CourseCameraKey.lookAheadDistance", "Look Ahead", Kind::kFloat, "Rig", "float", 0.0f, 500.0f, true), "54.000"));
    registry.Register(WithDefault(MakeDescriptor(EditorDomainId::kCourseCameraKey, "CourseCameraKey.lookUpOffset", "Look Up", Kind::kFloat, "Rig", "float", -100.0f, 100.0f, true), "2.200"));
    registry.Register(WithDefault(MakeDescriptor(EditorDomainId::kCourseCameraKey, "CourseCameraKey.lookForwardOffset", "Look Forward", Kind::kFloat, "Rig", "float", -100.0f, 100.0f, true), "8.000"));
    registry.Register(WithDefault(MakeDescriptor(EditorDomainId::kCourseCameraKey, "CourseCameraKey.fov", "FOV", Kind::kFloat, "Lens", "float", 10.0f, 140.0f, true), "54.000"));
    registry.Register(WithDefault(MakeDescriptor(EditorDomainId::kCourseCameraKey, "CourseCameraKey.roll", "Roll", Kind::kFloat, "Lens", "float", -180.0f, 180.0f, true), "0.000"));
    registry.Register(MakeEnumDescriptor(EditorDomainId::kCameraRig, "CameraRig.mode", "Mode", "Rig", {"authoring", "gameplay", "cinematic", "debug"}));
    registry.Register(WithDefault(MakeDescriptor(EditorDomainId::kCameraRig, "CameraRig.nearClip", "Near Clip", Kind::kFloat, "Lens", "float", 0.001f, 10.0f, true), "0.100"));
    registry.Register(WithDefault(MakeDescriptor(EditorDomainId::kCameraRig, "CameraRig.farClip", "Far Clip", Kind::kFloat, "Lens", "float", 10.0f, 100000.0f, true), "10000.000"));
}

void RegisterBuiltInCourseEventProperties(EditorPropertyRegistry& registry) {
    using Kind = EditorPropertyKind;

    registry.Register(WithDefault(MakeDescriptor(EditorDomainId::kCourseEventMarker, "CourseEventMarker.distance", "Distance", Kind::kFloat, "Timeline", "float", 0.0f, 0.0f, true), "0.000"));
    registry.Register(WithValidationHint(MakeDescriptor(EditorDomainId::kCourseEventMarker, "CourseEventMarker.type", "Type", Kind::kString, "Dispatch", "string"), "Must match a production course event dispatcher route."));
    registry.Register(WithValidationHint(MakeDescriptor(EditorDomainId::kCourseEventMarker, "CourseEventMarker.id", "Id", Kind::kString, "Dispatch", "string"), "Must resolve to a production event asset or scripted event id."));
    registry.Register(MakeDescriptor(EditorDomainId::kCourseEventMarker, "CourseEventMarker.payload", "Payload", Kind::kString, "Dispatch", "string"));
}

void RegisterBuiltInGameplayProperties(EditorPropertyRegistry& registry) {
    using Kind = EditorPropertyKind;

    registry.Register(WithDefault(MakeDescriptor(EditorDomainId::kGameplayTuning, "GameplayTuning.playerSpeed", "Player Speed", Kind::kFloat, "Player", "float", 0.0f, 500.0f, true), "60.000"));
    registry.Register(WithDefault(MakeDescriptor(EditorDomainId::kGameplayTuning, "GameplayTuning.lockOnRange", "Lock-on Range", Kind::kFloat, "Combat", "float", 0.0f, 5000.0f, true), "900.000"));
    registry.Register(WithDefault(MakeDescriptor(EditorDomainId::kGameplayTuning, "GameplayTuning.reticleAssist", "Reticle Assist", Kind::kFloat, "Combat", "float", 0.0f, 1.0f, true), "0.350"));
    registry.Register(WithDefault(MakeDescriptor(EditorDomainId::kGameplayTuning, "GameplayTuning.enemySpawnBudget", "Enemy Spawn Budget", Kind::kUInt, "Encounter", "uint", 0.0f, 256.0f, true), "32"));
}

void RegisterBuiltInEditorProperties(EditorPropertyRegistry& registry) {
    RegisterBuiltInCourseObjectProperties(registry);
    RegisterBuiltInVfxProperties(registry);
    RegisterBuiltInTerrainProperties(registry);
    RegisterBuiltInPostProcessProperties(registry);
    RegisterBuiltInRenderProperties(registry);
    RegisterBuiltInCameraProperties(registry);
    RegisterBuiltInCourseEventProperties(registry);
    RegisterBuiltInGameplayProperties(registry);
}

const char* ToString(EditorPropertyKind kind) {
    switch (kind) {
    case EditorPropertyKind::kBool:
        return "Bool";
    case EditorPropertyKind::kInt:
        return "Int";
    case EditorPropertyKind::kUInt:
        return "UInt";
    case EditorPropertyKind::kFloat:
        return "Float";
    case EditorPropertyKind::kString:
        return "String";
    case EditorPropertyKind::kVec2:
        return "Vec2";
    case EditorPropertyKind::kVec3:
        return "Vec3";
    case EditorPropertyKind::kVec4:
        return "Vec4";
    case EditorPropertyKind::kColor:
        return "Color";
    case EditorPropertyKind::kEnum:
        return "Enum";
    case EditorPropertyKind::kAssetRef:
        return "AssetRef";
    case EditorPropertyKind::kObjectRef:
        return "ObjectRef";
    case EditorPropertyKind::kArray:
        return "Array";
    case EditorPropertyKind::kMap:
        return "Map";
    case EditorPropertyKind::kStruct:
        return "Struct";
    }
    return "Unknown";
}

} // namespace editor
