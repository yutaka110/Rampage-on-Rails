#pragma once

#include "EffectAssetLoader.h"

namespace EffectAuthoringUi {

inline const char* ComponentTypeLabel(EffectComponentType type) {
    switch (type) {
    case EffectComponentType::kParticle:
        return "Particle";
    case EffectComponentType::kTrail:
        return "Trail";
    case EffectComponentType::kBeam:
        return "Beam";
    case EffectComponentType::kDistortion:
        return "Distortion";
    case EffectComponentType::kRing:
        return "Ring";
    case EffectComponentType::kCylinder:
        return "Cylinder";
    }
    return "Unknown";
}

inline const char* EffectTypeLabel(EffectComponentType type) {
    return ComponentTypeLabel(type);
}

inline const char* TechniqueLabel(EffectTechnique technique) {
    switch (technique) {
    case EffectTechnique::kParticleAdditive:
        return "ParticleAdditive";
    case EffectTechnique::kTrailRibbon:
        return "TrailRibbon";
    case EffectTechnique::kBeamLightning:
        return "BeamLightning";
    case EffectTechnique::kDistortionSprite:
        return "DistortionSprite";
    case EffectTechnique::kRingMesh:
        return "RingMesh";
    case EffectTechnique::kCylinderMesh:
        return "CylinderMesh";
    }
    return "Unknown";
}

inline const char* EffectTechniqueLabel(EffectTechnique technique) {
    return TechniqueLabel(technique);
}

inline const char* RendererTypeLabel(EffectRendererType type) {
    switch (type) {
    case EffectRendererType::kParticleRenderer:
        return "ParticleRenderer";
    case EffectRendererType::kTrailRenderer:
        return "TrailRenderer";
    case EffectRendererType::kBeamRenderer:
        return "BeamRenderer";
    case EffectRendererType::kDistortionRenderer:
        return "DistortionRenderer";
    case EffectRendererType::kRingRenderer:
        return "RingRenderer";
    case EffectRendererType::kCylinderRenderer:
        return "CylinderRenderer";
    }
    return "Unknown";
}

inline const char* EffectRendererTypeLabel(EffectRendererType type) {
    return RendererTypeLabel(type);
}

inline const char* SimulationTypeLabel(EffectSimulationType type) {
    switch (type) {
    case EffectSimulationType::kCpuSpawnGpuSim:
        return "CpuSpawnGpuSim";
    case EffectSimulationType::kCpuTimeline:
        return "CpuTimeline";
    case EffectSimulationType::kGpuSimulation:
        return "GpuSimulation";
    case EffectSimulationType::kNone:
        return "None";
    }
    return "Unknown";
}

inline const char* EffectSimulationTypeLabel(EffectSimulationType type) {
    return SimulationTypeLabel(type);
}

inline const char* MetadataSourceLabel(EffectTechniqueMetadataSource source) {
    switch (source) {
    case EffectTechniqueMetadataSource::kComponent:
        return "componentOverride";
    case EffectTechniqueMetadataSource::kAsset:
        return "assetOverride";
    case EffectTechniqueMetadataSource::kRegistry:
        return "registry";
    }
    return "registry";
}

inline const char* TechniqueMetadataSourceLabel(EffectTechniqueMetadataSource source) {
    return MetadataSourceLabel(source);
}

inline const char* AssetMetadataSourceLabel(bool overridden) {
    return overridden ? "assetOverride" : "registry/default";
}

inline const char* RegistryStateLabel(bool hasId, bool resolved) {
    if (!hasId) {
        return "empty";
    }
    return resolved ? "resolved" : "unregistered";
}

inline const char* RegistryState(bool hasId, bool resolved) {
    return RegistryStateLabel(hasId, resolved);
}

inline bool IsRegistryDiagnostic(const EffectAssetDiagnostic& diagnostic) {
    return diagnostic.source == "techniqueRegistry" ||
        diagnostic.source == "rendererRegistry" ||
        diagnostic.source == "simulationRegistry";
}

inline bool IsMetadataOverrideDiagnostic(const EffectAssetDiagnostic& diagnostic) {
    return diagnostic.code == "metadataOverride";
}

} // namespace EffectAuthoringUi
