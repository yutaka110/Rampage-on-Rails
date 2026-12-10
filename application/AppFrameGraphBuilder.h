#pragma once

#include <functional>
#include <cstdint>
#include <d3d12.h>

#include "AppFrameState.h"
#include "EffectSystem.h"

class AppFrameRenderer;
class AppGpuParticleSystem;
class AppImGuiLayer;
class AppPipelines;
class AppRenderResources;
class AppSceneResources;
class AppVfxRenderTargets;
struct AppVfxRendererSet;
class PostProcessStack;
class TerrainChunkManager;
struct AppRuntimeState;
namespace ge3::resources {
class EffectResourceCache;
}

namespace ge3::graphics {
class RenderGraph;
}
namespace editor {
class EditorProductionScenePipeline;
class EditorTransientMeshRenderPath;
class EditorProductionMaterialPipeline;
class EditorProductionTexturePipeline;
class EditorProductionShaderPipeline;
class EditorProductionLightingPipeline;
class EditorProductionGpuDrivenPipeline;
class EditorWorldPartitionPipeline;
}

enum class RailLensMode : uint8_t { kMuzzleRing, kHeatShimmer, kGroundShock };

struct AppFrameGraphBuildContext {
    ge3::graphics::RenderGraph* renderGraph = nullptr;
    AppRuntimeState* runtimeState = nullptr;
    AppFrameRenderer* frameRenderer = nullptr;
    AppImGuiLayer* imguiLayer = nullptr;
    AppPipelines* appPipelines = nullptr;
    AppRenderResources* renderResources = nullptr;
    AppSceneResources* scene = nullptr;
    AppVfxRenderTargets* vfxRenderTargets = nullptr;
    AppGpuParticleSystem* gpuParticleSystem = nullptr;
    AppVfxRendererSet* vfxRenderers = nullptr;
    PostProcessStack* postProcessStack = nullptr;
    FrameLoopState* frameState = nullptr;
    ID3D12DescriptorHeap* srvDescriptorHeap = nullptr;
    ID3D12Resource* backBuffer = nullptr;
    ID3D12Resource* depthTextureResource = nullptr;
    D3D12_CPU_DESCRIPTOR_HANDLE rtv{};
    D3D12_CPU_DESCRIPTOR_HANDLE dsv{};
    D3D12_GPU_DESCRIPTOR_HANDLE spriteTextureHandle{};
    D3D12_GPU_DESCRIPTOR_HANDLE vfxTextureHandle{};
    uint32_t vfxTextureDescriptorIndex = 0;
    const ge3::resources::EffectResourceCache* effectResourceCache = nullptr;
    D3D12_GPU_DESCRIPTOR_HANDLE depthTextureHandle{};
    const EffectRuntimeFrame* effectRuntime = nullptr;
    ParticleRenderFallback primaryParticleFx{};
    float beamTime = 0.0f;
    bool sunfallActive = false;
    float sunfallGroundHeight = 0.0f;
    float sunfallExposure = 1.0f;
    float sunfallOutdoorBlend = 0.0f;
    // Smoothed world-boost envelope + short ignition; zero allocates no boost targets.
    float railBoostBlurStrength = 0.0f;
    ge3::Vector2 railBoostBlurFocus{0.5f,0.42f};
    float railBoostIgnitionShock=0.0f;
    ge3::Vector2 railBoostLensSources[2]{};
    float railBoostLensVisibility[2]{};
    bool HasRailBoostBlur() const { return railBoostBlurStrength > 0.002f || railBoostIgnitionShock > 0.002f; }
    // Presentation-only; zero keeps the normal render path allocation-free.
    float railFilmBurnProgress = 0.0f;
    // Incoming reveal uses a quieter optical treatment than outgoing blackout.
    float railFilmBurnTreatmentStrength = 1.0f;
    ge3::Vector2 railFilmBurnFocus{0.5f,0.4f};
    ge3::Vector2 railFilmBurnLightSource{0.44f,0.54f};
    float railFilmBurnLensStrength = 0.0f;
    float railFilmBurnLensAge = 0.0f;
    float railFilmBurnTunnelShade = 0.0f;
    float railCollapseDustStrength = 0.0f;
    // Sand becomes fully opaque across the world swap, then clears in gameplay.
    bool railSandTransition = false;
    float railSandTransitionAge = 0.0f;
    bool railFilmBurnIncoming = false;
    bool HasRailFilmBurnPresentation() const {
        // LateCollapseRocks keeps a short, bounded tail after incoming coverage
        // reaches zero. Keep its capture/presentation path alive until it exits.
        const bool rockTail = railSandTransition &&
            railSandTransitionAge >= 0.85f && railSandTransitionAge < 3.30f;
        return railFilmBurnProgress > 0.0f || railFilmBurnLensStrength > 0.0f ||
            railCollapseDustStrength > 0.0f || rockTail;
    }
    // Burn the viewport texture, leaving editor controls outside the effect.
    bool railFilmBurnInEditorViewport = false;
    TerrainChunkManager* terrainChunkManager = nullptr;
    bool rearPursuitTerrainDepthPrepass = false;
    const editor::EditorProductionScenePipeline* productionScenePipeline = nullptr;
    const editor::EditorTransientMeshRenderPath* transientMeshRenderPath = nullptr;
    const editor::EditorProductionMaterialPipeline* productionMaterialPipeline = nullptr;
    const editor::EditorProductionTexturePipeline* productionTexturePipeline = nullptr;
    const editor::EditorProductionShaderPipeline* productionShaderPipeline = nullptr;
    editor::EditorProductionLightingPipeline* productionLightingPipeline = nullptr;
    editor::EditorProductionGpuDrivenPipeline* productionGpuDrivenPipeline = nullptr;
    editor::EditorWorldPartitionPipeline* worldPartitionPipeline = nullptr;
    // xy screen centre, z ring radius, w strength. Zero allocates no lens pass.
    ge3::Vector4 railEliteLens{};
    float railEliteLensAge=0;
    ge3::Vector2 railFirstDefenseAnchor{.5f,.45f};
    float railFirstDefenseWeight=0;
    float railFirstDefenseAge=0;
    bool railFirstDefenseHeavy=false;
    bool railNearShadowActive = false;
    RailLensMode railLensMode = RailLensMode::kMuzzleRing;
    const D3D12_GPU_VIRTUAL_ADDRESS* railShadowAcceleration = nullptr;
    ge3::Vector2 sunfallCanyonGrade{}; // bridge and carrier arena blend weights
};

class AppFrameGraphBuilder {
public:
    using RegisterVfxPasses = std::function<void(const AppFrameGraphBuildContext&)>;

    void Build(const AppFrameGraphBuildContext& context) const;
    void Build(
        const AppFrameGraphBuildContext& context,
        const RegisterVfxPasses& registerVfxPasses) const;
};
