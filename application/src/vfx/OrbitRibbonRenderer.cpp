#include "vfx/OrbitRibbonRenderer.h"

#include "VfxComponentDraw.h"
#include "../../AppFrameGraphBuilder.h"
#include "../../AppFrameState.h"
#include "../../AppPipelines.h"
#include "../../AppRuntimeState.h"
#include "../../AppSceneResources.h"
#include "graphics/RenderGraph.h"
#include "vfx/AppVfxRendererSet.h"
#include "vfx/VfxPassRegistration.h"

#include <algorithm>

namespace {
struct OrbitRibbonDrawConstants {
    ge3::Matrix4x4 worldViewProjection{};
    ge3::Vector4 color{};
    ge3::Vector4 ribbonParams0{}; // orbitRadius, ribbonWidth, length, phase
    ge3::Vector4 ribbonParams1{}; // alpha, twist, turbulence, unused
};


bool IsOrbitRibbonComponent(const EffectComponentCommon& component) {
    return component.rendererId == "OrbitRibbonRenderer" || component.techniqueId == "OrbitRibbon";
}
} // namespace

void OrbitRibbonRenderer::RegisterPasses(
    const AppFrameGraphBuildContext& ctx,
    const vfx::VfxTypedResourceSet& resources) const {
    (void)resources;
    ctx.renderGraph->AddPass({
        "VFX.OrbitRibbon",
        ge3::graphics::RenderPassLayer::kVfx, {
            {"SceneDepth", ge3::graphics::RenderResourceAccessType::kReadDepth}, {"VfxAccumulation", ge3::graphics::RenderResourceAccessType::kWriteRtv},
        },
        "SceneDepth",
        [this, ctx](ge3::graphics::RenderPassContext& passContext) {
            if (ctx.effectRuntime == nullptr || ctx.effectRuntime->cylinderQueue.empty()) {
                return;
            }
            VfxRenderContext renderContext{};
            renderContext.appPipelines = ctx.appPipelines;
            renderContext.renderResources = ctx.renderResources;
            renderContext.scene = ctx.scene;
            renderContext.gpuParticleSystem = ctx.gpuParticleSystem;
            renderContext.beam = ctx.vfxRenderers != nullptr ? ctx.vfxRenderers->beam : nullptr;
            renderContext.frameState = ctx.frameState;
            renderContext.srvDescriptorHeap = ctx.srvDescriptorHeap;
            renderContext.vfxTextureHandle = ctx.vfxTextureHandle;
            renderContext.depthTextureHandle = ctx.depthTextureHandle;
            renderContext.beamTime = ctx.beamTime;
            Draw(
                passContext.commandList,
                renderContext,
                ctx.effectRuntime->cylinderQueue);
        }});
}

void OrbitRibbonRenderer::Draw(
    ID3D12GraphicsCommandList* commandList,
    const VfxRenderContext& context,
    const CylinderRenderQueue& queue) const {
    if (commandList == nullptr ||
        context.appPipelines == nullptr ||
        context.scene == nullptr ||
        context.frameState == nullptr ||
        context.srvDescriptorHeap == nullptr ||
        context.scene->Bindings().orbitRibbon.vbv.BufferLocation == 0 ||
        context.scene->Bindings().gradationLineTextureSrvHandleGPU.ptr == 0 ||
        context.appPipelines->GetCylinderRootSignature() == nullptr ||
        context.appPipelines->GetOrbitRibbonPSO() == nullptr) {
        return;
    }

    ID3D12DescriptorHeap* descriptorHeaps[] = { context.srvDescriptorHeap };
    commandList->SetDescriptorHeaps(1, descriptorHeaps);
    commandList->SetGraphicsRootSignature(context.appPipelines->GetCylinderRootSignature());
    commandList->SetPipelineState(context.appPipelines->GetOrbitRibbonPSO());
    commandList->IASetVertexBuffers(0, 1, &context.scene->Bindings().orbitRibbon.vbv);
    commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    commandList->SetGraphicsRootDescriptorTable(1, context.scene->Bindings().gradationLineTextureSrvHandleGPU);

    for (const CylinderRenderItem& item : queue) {
        if (item.common.instance == nullptr ||
            item.common.componentCommon == nullptr ||
            item.settings == nullptr ||
            !IsOrbitRibbonComponent(*item.common.componentCommon)) {
            continue;
        }

        const EffectInstance& instance = *item.common.instance;
        const EffectComponentCommon& component = *item.common.componentCommon;
        const EffectCylinderSettings& settings = *item.settings;

        const ge3::Vector3 scale = {
            instance.transform.scale.x * component.size.x,
            instance.transform.scale.y * component.size.y,
            instance.transform.scale.z * component.size.z,
        };
        const ge3::Matrix4x4 world = ge3::MakeAffineMatrix(
            scale,
            instance.transform.rotate,
            instance.transform.translate);

        const float alpha = vfx::ResolveComponentFadeAlpha(item.common.normalizedAge, settings.fadeOut);
        const ge3::Vector4 color = vfx::ResolveComponentColor(instance.color, component.color, settings.emissive);

        OrbitRibbonDrawConstants constants{};
        constants.worldViewProjection = ge3::Multiply(world, context.frameState->viewProjectionMatrix);
        constants.color = color;
        constants.ribbonParams0 = {
            (std::max)(0.01f, settings.topRadius),
            (std::max)(0.002f, settings.bottomRadius),
            (std::max)(0.05f, settings.height),
            context.beamTime * settings.uvScrollSpeed,
        };
        constants.ribbonParams1 = {
            alpha,
            5.65f,
            0.085f,
            0.0f,
        };

        commandList->SetGraphicsRoot32BitConstants(
            0,
            static_cast<UINT>(sizeof(OrbitRibbonDrawConstants) / sizeof(uint32_t)),
            &constants,
            0);
        commandList->DrawInstanced(context.scene->Bindings().orbitRibbon.vertexCount, 1, 0, 0);
    }
}
