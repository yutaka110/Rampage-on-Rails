#include "TechniqueRegistry.h"

#include <algorithm>
#include <utility>

namespace {
EffectTechniqueDescriptor MakeTechniqueDescriptor(
    std::string id,
    std::string displayName,
    std::string category,
    std::string description,
    EffectTechnique technique,
    EffectComponentType componentType,
    std::string rendererId,
    std::string simulationId,
    EffectLayer layer,
    uint32_t renderQueueOffset) {
    EffectTechniqueDescriptor descriptor{};
    descriptor.id = std::move(id);
    descriptor.displayName = std::move(displayName);
    descriptor.category = std::move(category);
    descriptor.description = std::move(description);
    descriptor.technique = technique;
    descriptor.componentType = componentType;
    descriptor.rendererId = std::move(rendererId);
    descriptor.simulationId = std::move(simulationId);
    descriptor.layer = layer;
    descriptor.renderQueueOffset = renderQueueOffset;
    return descriptor;
}

TechniqueRegistry BuildDefaultTechniqueRegistry() {
    TechniqueRegistry registry{};
    registry.Register(
        MakeTechniqueDescriptor(
            "ParticleAdditive",
            "Particle Additive",
            "Particle",
            "GPU-simulated additive sprites for sparks, smoke, and general billboard particles.",
            EffectTechnique::kParticleAdditive,
            EffectComponentType::kParticle,
            "ParticleRenderer",
            "CpuSpawnGpuSim",
            EffectLayer::kAdditiveFx,
            0));
    registry.Register(
        MakeTechniqueDescriptor(
            "AuthoringSpark",
            "Authoring Spark",
            "Authoring Samples",
            "Sample particle technique that proves fresh .effect technique IDs can route through the registry without adding another legacy enum.",
            EffectTechnique::kParticleAdditive,
            EffectComponentType::kParticle,
            "ParticleRenderer",
            "CpuSpawnGpuSim",
            EffectLayer::kAdditiveFx,
            40));
    registry.Register(
        MakeTechniqueDescriptor(
            "AuthoringRegistryOnlySpark",
            "Authoring Registry-Only Spark",
            "Authoring Samples",
            "Sample technique routed through registry-only renderer/simulation IDs while sharing compatibility mirrors with ParticleAdditive.",
            EffectTechnique::kParticleAdditive,
            EffectComponentType::kParticle,
            "AuthoringParticleRenderer",
            "AuthoringCpuSpawnGpuSim",
            EffectLayer::kAdditiveFx,
            60));
    registry.Register(
        MakeTechniqueDescriptor(
            "TrailRibbon",
            "Trail Ribbon",
            "Trail",
            "CPU-timeline ribbon trails with mesh stream rendering for streaks and motion accents.",
            EffectTechnique::kTrailRibbon,
            EffectComponentType::kTrail,
            "TrailRenderer",
            "CpuTimeline",
            EffectLayer::kTrailFx,
            100));
    registry.Register(
        MakeTechniqueDescriptor(
            "BeamLightning",
            "Beam Lightning",
            "Beam",
            "CPU-timeline beam routing for lightning-like connected energy effects.",
            EffectTechnique::kBeamLightning,
            EffectComponentType::kBeam,
            "BeamRenderer",
            "CpuTimeline",
            EffectLayer::kAdditiveFx,
            200));
    EffectTechniqueDescriptor distortion = MakeTechniqueDescriptor(
            "DistortionSprite",
            "Distortion Sprite",
            "Distortion",
            "Screen-space distortion sprites routed through the distortion layer and blend mode.",
            EffectTechnique::kDistortionSprite,
            EffectComponentType::kDistortion,
            "DistortionRenderer",
            "None",
            EffectLayer::kDistortionFx,
            300);
    distortion.overrideBlend = true;
    distortion.blend = ge3::graphics::BlendMode::kDistortion;
    registry.Register(std::move(distortion));
    registry.Register(
        MakeTechniqueDescriptor(
            "RingMesh",
            "Ring Mesh",
            "Primitive",
            "Additive mesh primitive ring for impact flashes, expanding circles, and authored VFX accents.",
            EffectTechnique::kRingMesh,
            EffectComponentType::kRing,
            "RingRenderer",
            "None",
            EffectLayer::kAdditiveFx,
            180));
    registry.Register(
        MakeTechniqueDescriptor(
            "CylinderMesh",
            "Cylinder Mesh",
            "Primitive",
            "Additive side-only cylinder primitive for columns, portals, and authored VFX volumes.",
            EffectTechnique::kCylinderMesh,
            EffectComponentType::kCylinder,
            "CylinderRenderer",
            "None",
            EffectLayer::kAdditiveFx,
            190));
    registry.Register(
        MakeTechniqueDescriptor(
            "SpearMesh",
            "Spear Mesh",
            "Primitive",
            "Additive low-poly spear primitive for sharp projectile heads and directional VFX accents.",
            EffectTechnique::kCylinderMesh,
            EffectComponentType::kCylinder,
            "SpearRenderer",
            "None",
            EffectLayer::kAdditiveFx,
            195));
    registry.Register(
        MakeTechniqueDescriptor(
            "OrbitRibbon",
            "Orbit Ribbon",
            "Primitive",
            "Procedural short helical ribbons for Hadoken-like rotating projectile energy.",
            EffectTechnique::kCylinderMesh,
            EffectComponentType::kCylinder,
            "OrbitRibbonRenderer",
            "None",
            EffectLayer::kAdditiveFx,
            196));
    return registry;
}
} // namespace

const TechniqueRegistry& TechniqueRegistry::Default() {
    static const TechniqueRegistry sRegistry = BuildDefaultTechniqueRegistry();
    return sRegistry;
}

void TechniqueRegistry::Register(EffectTechniqueDescriptor descriptor) {
    RendererRegistry::Default().ResolveTechniqueRenderer(descriptor);
    SimulationRegistry::Default().ResolveTechniqueSimulation(descriptor);

    const auto existing = std::find_if(
        descriptors_.begin(),
        descriptors_.end(),
        [&descriptor](const EffectTechniqueDescriptor& registered) {
            return registered.id == descriptor.id;
        });
    if (existing != descriptors_.end()) {
        *existing = std::move(descriptor);
        return;
    }
    descriptors_.push_back(std::move(descriptor));
}

const EffectTechniqueDescriptor* TechniqueRegistry::Find(std::string_view id) const {
    const auto found = std::find_if(
        descriptors_.begin(),
        descriptors_.end(),
        [id](const EffectTechniqueDescriptor& descriptor) {
            return descriptor.id == id;
        });
    return found != descriptors_.end() ? &*found : nullptr;
}

const EffectTechniqueDescriptor* TechniqueRegistry::FindByLegacyTechnique(
    EffectTechnique technique) const {
    const auto found = std::find_if(
        descriptors_.begin(),
        descriptors_.end(),
        [technique](const EffectTechniqueDescriptor& descriptor) {
            return descriptor.technique == technique;
        });
    return found != descriptors_.end() ? &*found : nullptr;
}

const EffectTechniqueDescriptor* TechniqueRegistry::FindDefaultForComponentType(
    EffectComponentType type) const {
    const auto found = std::find_if(
        descriptors_.begin(),
        descriptors_.end(),
        [type](const EffectTechniqueDescriptor& descriptor) {
            return descriptor.componentType == type;
        });
    return found != descriptors_.end() ? &*found : nullptr;
}

const std::vector<EffectTechniqueDescriptor>& TechniqueRegistry::Descriptors() const {
    return descriptors_;
}

void TechniqueRegistry::ApplyDescriptor(
    EffectComponentCommon& common,
    const EffectTechniqueDescriptor& descriptor) const {
    if (common.techniqueId.empty()) {
        common.techniqueId = descriptor.id;
    }
    common.techniqueDisplayName = descriptor.displayName;
    common.techniqueCategory = descriptor.category;
    common.techniqueDescription = descriptor.description;
    common.techniqueMetadataSource = EffectTechniqueMetadataSource::kRegistry;
    common.techniqueDisplayNameSource = EffectTechniqueMetadataSource::kRegistry;
    common.techniqueCategorySource = EffectTechniqueMetadataSource::kRegistry;
    common.techniqueDescriptionSource = EffectTechniqueMetadataSource::kRegistry;
    common.type = descriptor.componentType;
    common.rendererId = descriptor.rendererId;
    common.simulationId = descriptor.simulationId;
    common.layer = descriptor.layer;
    if (descriptor.overrideBlend) {
        common.passState.blend = descriptor.blend;
    }
    UpdateCompatibilityMirrors(common, descriptor);
}

void TechniqueRegistry::UpdateCompatibilityMirrors(
    EffectComponentCommon& common,
    const EffectTechniqueDescriptor& descriptor) const {
    common.technique = descriptor.technique;
    common.rendererType = descriptor.rendererType;
    common.simulationType = descriptor.simulationType;
}

void TechniqueRegistry::ApplyRouting(EffectComponentCommon& common) const {
    const EffectTechniqueDescriptor* descriptor = nullptr;
    if (!common.techniqueId.empty()) {
        descriptor = Find(common.techniqueId);
    }
    if (descriptor == nullptr) {
        // Legacy fallback for assets created before techniqueId was persisted.
        descriptor = FindByLegacyTechnique(common.technique);
    }
    if (descriptor == nullptr) {
        descriptor = Find(std::string_view{"ParticleAdditive"});
    }
    if (descriptor == nullptr) {
        descriptor = FindByLegacyTechnique(EffectTechnique::kParticleAdditive);
    }
    if (descriptor == nullptr) {
        return;
    }
    ApplyDescriptor(common, *descriptor);
}
