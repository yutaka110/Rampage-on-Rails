#pragma once

#include <string_view>
#include <vector>

#include "graphics/RenderGraph.h"

namespace vfx {
struct VfxSimulationResourceSet {
    const char* stateBuffer = "";
    const char* renderBuffer = "";
    const char* indirectArgs = "";
    bool usesCompute = false;
};

struct VfxRendererResourceSet {
    const char* sceneColor = "SceneColor";
    const char* sceneDepth = "SceneDepth";
    const char* renderBuffer = "";
    const char* indirectArgs = "";
    const char* accumulationTarget = "VfxAccumulation";
    bool usesIndirectSprite = false;
};

struct TrailMeshStreamResourceSet {
    const char* controlPointBuffer = "";
    const char* segmentBuffer = "";
    const char* vertexBuffer = "";
    const char* indexBuffer = "";
    const char* drawArgs = "";
    bool usesDedicatedMeshStream = false;
};

struct TrailRendererResources {
    VfxRendererResourceSet indirectSprite{};
    TrailMeshStreamResourceSet meshStream{};
};

struct VfxPassRoutingResourceSet {
    const char* simulationPass = "";
    const char* drawPass = "";
    const char* depthTarget = "SceneDepthReadOnly";
};

struct ParticleVfxResourceSet {
    VfxSimulationResourceSet simulation{};
    VfxRendererResourceSet renderer{};
    VfxPassRoutingResourceSet routing{};
};

struct TrailVfxResourceSet {
    VfxSimulationResourceSet simulation{};
    TrailRendererResources renderer{};
    VfxPassRoutingResourceSet routing{};
};

struct BeamVfxResourceSet {
    VfxSimulationResourceSet simulation{};
    VfxRendererResourceSet renderer{};
    VfxPassRoutingResourceSet routing{};
};

struct DistortionVfxResourceSet {
    VfxSimulationResourceSet simulation{};
    VfxRendererResourceSet renderer{};
    VfxPassRoutingResourceSet routing{};
};

struct VfxTypedResourceSet {
    ParticleVfxResourceSet particle{};
    TrailVfxResourceSet trail{};
    BeamVfxResourceSet beam{};
    DistortionVfxResourceSet distortion{};
};

inline VfxTypedResourceSet MakeLegacySharedIndirectVfxResources() {
    VfxTypedResourceSet resources{};

    resources.particle.simulation = {
        "ParticleState",
        "ParticleRenderBuffer",
        "ParticleIndirectArgs",
        true
    };
    resources.particle.renderer = {
        "SceneColor",
        "SceneDepth",
        "ParticleRenderBuffer",
        "ParticleIndirectArgs",
        "VfxAccumulation",
        true
    };
    resources.particle.routing = {
        "VFX.ParticleSimulation",
        "VFX.Particles",
        "SceneDepthReadOnly"
    };

    resources.trail.renderer.indirectSprite = {
        "SceneColor",
        "SceneDepth",
        "TrailRenderBuffer",
        "TrailIndirectArgs",
        "VfxAccumulation",
        true
    };
    resources.trail.renderer.meshStream = {
        "TrailControlPointBuffer",
        "TrailSegmentBuffer",
        "TrailVertexBuffer",
        "TrailIndexBuffer",
        "TrailDrawArgs",
        false
    };
    resources.trail.routing = {
        "VFX.TrailSimulation",
        "VFX.Trails",
        "SceneDepthReadOnly"
    };

    resources.beam.renderer = {
        "SceneColor",
        "SceneDepth",
        "",
        "",
        "VfxAccumulation",
        false
    };
    resources.beam.routing = {
        "",
        "VFX.Beam",
        "SceneDepthReadOnly"
    };

    resources.distortion.renderer = {
        "SceneColor",
        "SceneDepth",
        "DistortionRenderBuffer",
        "DistortionIndirectArgs",
        "VfxAccumulation",
        true
    };
    resources.distortion.routing = {
        "",
        "VFX.Distortion",
        "SceneDepthReadOnly"
    };

    return resources;
}

inline VfxTypedResourceSet MakeParticleDedicatedStorageProbeVfxResources() {
    VfxTypedResourceSet resources = MakeLegacySharedIndirectVfxResources();
    resources.particle.simulation = {
        "ParticleDedicatedState",
        "ParticleDedicatedRenderBuffer",
        "ParticleDedicatedIndirectArgs",
        true
    };
    resources.particle.renderer = {
        "SceneColor",
        "SceneDepth",
        "ParticleDedicatedRenderBuffer",
        "ParticleDedicatedIndirectArgs",
        "VfxAccumulation",
        true
    };
    return resources;
}

inline VfxTypedResourceSet MakeDistortionDedicatedVfxResources() {
    VfxTypedResourceSet resources = MakeLegacySharedIndirectVfxResources();
    resources.distortion.simulation = {
        "DistortionDedicatedState",
        "DistortionDedicatedRenderBuffer",
        "DistortionDedicatedIndirectArgs",
        true
    };
    resources.distortion.renderer = {
        "SceneColor",
        "SceneDepth",
        "DistortionDedicatedRenderBuffer",
        "DistortionDedicatedIndirectArgs",
        "VfxAccumulation",
        true
    };
    resources.distortion.routing = {
        "VFX.DistortionDedicatedSimulation",
        "VFX.DistortionDedicated",
        "SceneDepthReadOnly"
    };
    return resources;
}

inline VfxTypedResourceSet MakeBeamDedicatedVfxResources() {
    VfxTypedResourceSet resources = MakeLegacySharedIndirectVfxResources();
    resources.beam.simulation = {
        "BeamDedicatedState",
        "BeamDedicatedRenderBuffer",
        "BeamDedicatedIndirectArgs",
        true
    };
    resources.beam.renderer = {
        "SceneColor",
        "SceneDepth",
        "BeamDedicatedRenderBuffer",
        "BeamDedicatedIndirectArgs",
        "VfxAccumulation",
        true
    };
    resources.beam.routing = {
        "VFX.BeamDedicatedSimulation",
        "VFX.BeamDedicated",
        "SceneDepthReadOnly"
    };
    return resources;
}

inline void ApplyParticleDedicatedStorageProbe(VfxTypedResourceSet& resources) {
    const VfxTypedResourceSet dedicatedResources = MakeParticleDedicatedStorageProbeVfxResources();
    resources.particle = dedicatedResources.particle;
}

inline void ApplyDistortionDedicatedResources(VfxTypedResourceSet& resources) {
    const VfxTypedResourceSet dedicatedResources = MakeDistortionDedicatedVfxResources();
    resources.distortion = dedicatedResources.distortion;
}

inline void ApplyBeamDedicatedResources(VfxTypedResourceSet& resources) {
    const VfxTypedResourceSet dedicatedResources = MakeBeamDedicatedVfxResources();
    resources.beam = dedicatedResources.beam;
}

inline std::vector<ge3::graphics::RenderPassResourceAccess> SimulationAccesses(
    const VfxSimulationResourceSet& resources) {
    using ge3::graphics::RenderPassResourceAccess;
    using ge3::graphics::RenderResourceAccessType;

    std::vector<RenderPassResourceAccess> accesses;
    if (!resources.usesCompute) {
        return accesses;
    }

    accesses.push_back({resources.stateBuffer, RenderResourceAccessType::kReadUav});
    accesses.push_back({resources.stateBuffer, RenderResourceAccessType::kWriteUav});
    accesses.push_back({resources.renderBuffer, RenderResourceAccessType::kWriteUav});
    if (std::string_view(resources.stateBuffer) == "ParticleState" &&
        std::string_view(resources.renderBuffer) == "ParticleRenderBuffer" &&
        std::string_view(resources.indirectArgs) == "ParticleIndirectArgs") {
        accesses.push_back({"ParticleAliveList", RenderResourceAccessType::kWriteUav});
        accesses.push_back({"ParticleDeadList", RenderResourceAccessType::kWriteUav});
        accesses.push_back({"ParticleCounters", RenderResourceAccessType::kWriteUav});
        accesses.push_back({"ParticleEmitterStates", RenderResourceAccessType::kWriteUav});
        accesses.push_back({"ParticleEmitterSpawnRequests", RenderResourceAccessType::kWriteUav});
        accesses.push_back({"ParticleEmitterSpawnOffsets", RenderResourceAccessType::kWriteUav});
        accesses.push_back({"ParticleSpawnDispatchArgs", RenderResourceAccessType::kWriteUav});
        accesses.push_back({"ParticleSpawnDispatchArgs", RenderResourceAccessType::kReadIndirect});
        accesses.push_back({resources.indirectArgs, RenderResourceAccessType::kWriteUav});
    }
    return accesses;
}

inline std::vector<ge3::graphics::RenderPassResourceAccess> DrawAccesses(
    const VfxRendererResourceSet& resources) {
    using ge3::graphics::RenderPassResourceAccess;
    using ge3::graphics::RenderResourceAccessType;

    std::vector<RenderPassResourceAccess> accesses = {
        {resources.sceneColor, RenderResourceAccessType::kReadSrv}, {resources.sceneDepth, RenderResourceAccessType::kReadDepth},
    };

    if (resources.usesIndirectSprite) {
        accesses.push_back({resources.renderBuffer, RenderResourceAccessType::kReadSrv});
        accesses.push_back({resources.indirectArgs, RenderResourceAccessType::kReadIndirect});
        if (std::string_view(resources.renderBuffer) == "ParticleRenderBuffer" &&
            std::string_view(resources.indirectArgs) == "ParticleIndirectArgs") {
            accesses.push_back({"ParticleAliveList", RenderResourceAccessType::kReadSrv});
        }
    }

    accesses.push_back({resources.accumulationTarget, RenderResourceAccessType::kWriteRtv});
    return accesses;
}

inline std::vector<ge3::graphics::RenderPassResourceAccess> DrawAccesses(
    const TrailRendererResources& resources) {
    using ge3::graphics::RenderPassResourceAccess;
    using ge3::graphics::RenderResourceAccessType;

    std::vector<RenderPassResourceAccess> accesses = DrawAccesses(resources.indirectSprite);
    const TrailMeshStreamResourceSet& meshStream = resources.meshStream;
    if (meshStream.controlPointBuffer[0] != '\0') {
        accesses.push_back({meshStream.controlPointBuffer, RenderResourceAccessType::kReadSrv});
    }
    if (meshStream.segmentBuffer[0] != '\0') {
        accesses.push_back({meshStream.segmentBuffer, RenderResourceAccessType::kReadSrv});
    }
    if (meshStream.vertexBuffer[0] != '\0') {
        accesses.push_back({meshStream.vertexBuffer, RenderResourceAccessType::kReadVertexBuffer});
    }
    if (meshStream.indexBuffer[0] != '\0') {
        accesses.push_back({meshStream.indexBuffer, RenderResourceAccessType::kReadIndexBuffer});
    }
    if (meshStream.drawArgs[0] != '\0') {
        accesses.push_back({meshStream.drawArgs, RenderResourceAccessType::kReadIndirect});
    }
    return accesses;
}

inline std::vector<ge3::graphics::RenderPassResourceAccess> TrailMeshStreamSimulationAccesses(
    const TrailMeshStreamResourceSet& resources) {
    using ge3::graphics::RenderPassResourceAccess;
    using ge3::graphics::RenderResourceAccessType;

    std::vector<RenderPassResourceAccess> accesses;
    if (resources.controlPointBuffer[0] != '\0') {
        accesses.push_back({resources.controlPointBuffer, RenderResourceAccessType::kWriteUav});
    }
    if (resources.segmentBuffer[0] != '\0') {
        accesses.push_back({resources.segmentBuffer, RenderResourceAccessType::kWriteUav});
    }
    return accesses;
}

inline std::vector<ge3::graphics::RenderPassResourceAccess> TrailMeshBuildAccesses(
    const TrailMeshStreamResourceSet& resources) {
    using ge3::graphics::RenderPassResourceAccess;
    using ge3::graphics::RenderResourceAccessType;

    std::vector<RenderPassResourceAccess> accesses;
    if (resources.controlPointBuffer[0] != '\0') {
        accesses.push_back({resources.controlPointBuffer, RenderResourceAccessType::kReadSrv});
    }
    if (resources.segmentBuffer[0] != '\0') {
        accesses.push_back({resources.segmentBuffer, RenderResourceAccessType::kReadSrv});
    }
    if (resources.vertexBuffer[0] != '\0') {
        accesses.push_back({resources.vertexBuffer, RenderResourceAccessType::kWriteUav});
    }
    if (resources.indexBuffer[0] != '\0') {
        accesses.push_back({resources.indexBuffer, RenderResourceAccessType::kWriteUav});
    }
    if (resources.drawArgs[0] != '\0') {
        accesses.push_back({resources.drawArgs, RenderResourceAccessType::kWriteUav});
    }
    return accesses;
}
} // namespace vfx
