#pragma once

#include <d3d12.h>
#include "../../EffectSystem.h"
#include "vfx/VfxRenderContext.h"

namespace vfx {
struct VfxRendererResourceSet;

struct ComponentDrawParams {
    float depthFadeSoftness = 0.02f;
    float distortionDepthAttenuation = 1.0f;
    float particleEdgeSoftness = 0.5f;
    float trailTailFade = 1.35f;
};

ge3::Vector4 MultiplyColor(const ge3::Vector4& instanceColor, const ge3::Vector4& componentColor) noexcept;
ge3::Vector4 ResolveComponentColor(
    const ge3::Vector4& instanceColor, const ge3::Vector4& componentColor, float emissive) noexcept;
float ResolveComponentFadeAlpha(float normalizedAge, float fadeOut) noexcept;

ComponentDrawParams ResolveParticleDrawParams(
    const EffectParticleSettings* settings,
    const EffectParticleSettings* fallback,
    const ComponentDrawParams& defaults);

ComponentDrawParams ResolveTrailDrawParams(
    const EffectTrailSettings* settings,
    const ComponentDrawParams& defaults);

ComponentDrawParams ResolveDistortionDrawParams(
    const EffectDistortionSettings* settings,
    const ComponentDrawParams& defaults);

void DrawIndirectSpriteComponents(
    ID3D12GraphicsCommandList* commandList,
    const VfxRenderContext& context,
    ID3D12PipelineState* pipelineState,
    const ComponentDrawParams& drawParams,
    const VfxRendererResourceSet* rendererResources = nullptr,
    bool useTextureIndexing = false);
} // namespace vfx
