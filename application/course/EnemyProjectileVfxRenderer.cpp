#include <cstdint>
#include "EnemyProjectileVfxRenderer.h"
#include "RailCavernLightning.h"
#include "RailGatlingAttack.h"
#include "RailGroundBatteryAttack.h"
#include "RailGroundBatteryCharge.h"
#include "RailRearPursuitRules.h"

#include "../EffectRuntime.h"
#include "../diagnostics/DebugDrawSystem.h"
#include "utils/math/MathUtils.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <system_error>
#include <unordered_set>

namespace {
ge3::Vector3 Add(ge3::Vector3 a, ge3::Vector3 b) noexcept {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}
ge3::Vector3 Subtract(ge3::Vector3 a, ge3::Vector3 b) noexcept {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}
ge3::Vector3 Scale(ge3::Vector3 value, float scale) noexcept {
    return {value.x * scale, value.y * scale, value.z * scale};
}
float Length(ge3::Vector3 value) noexcept {
    return std::sqrt(value.x * value.x + value.y * value.y + value.z * value.z);
}
ge3::Vector3 NormalizeOr(ge3::Vector3 value, ge3::Vector3 fallback) noexcept {
    const float length = Length(value);
    return length > 0.00001f ? Scale(value, 1.0f / length) : fallback;
}
float Dot(ge3::Vector3 a, ge3::Vector3 b) noexcept {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}
ge3::Vector3 Cross(ge3::Vector3 a, ge3::Vector3 b) noexcept {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x};
}
ge3::Vector3 TransformDirection(ge3::Vector3 value, const ge3::Matrix4x4& matrix) noexcept {
    return {
        value.x * matrix.m[0][0] + value.y * matrix.m[1][0] + value.z * matrix.m[2][0],
        value.x * matrix.m[0][1] + value.y * matrix.m[1][1] + value.z * matrix.m[2][1],
        value.x * matrix.m[0][2] + value.y * matrix.m[1][2] + value.z * matrix.m[2][2]};
}
ge3::Vector3 TransformPosition(ge3::Vector3 value, const ge3::Matrix4x4& matrix) noexcept {
    return Add(TransformDirection(value, matrix), {matrix.m[3][0], matrix.m[3][1], matrix.m[3][2]});
}

bool FindVehicleSurface(const ge3::ModelData& model, ge3::Vector3 probe, ge3::Vector3& point, ge3::Vector3& normal) {
    float nearest = std::numeric_limits<float>::infinity();
    for (size_t i = 0; i + 2 < model.indices.size(); i += 3) {
        ge3::Vector3 p[3];
        for (size_t j = 0; j < 3; ++j) {
            const auto& v = model.vertices[model.indices[i + j]].position;
            p[j] = {v.x, v.y, v.z};
        }
        const auto faceNormal = NormalizeOr(Cross(Subtract(p[1], p[0]), Subtract(p[2], p[0])), {});
        if (Dot(faceNormal, faceNormal) == 0.0f) continue;
        const auto projected = Subtract(probe, Scale(faceNormal, Dot(Subtract(probe, p[0]), faceNormal)));
        const auto consider = [&](ge3::Vector3 candidate) {
            const auto delta = Subtract(candidate, probe);
            const float distanceSquared = Dot(delta, delta);
            if (distanceSquared >= nearest) return;
            nearest = distanceSquared;
            point = candidate;
            normal = model.vertices[model.indices[i]].normal;
        };
        bool inside = true;
        for (size_t j = 0; j < 3; ++j) {
            const auto edge = Subtract(p[(j + 1) % 3], p[j]);
            if (Dot(Cross(edge, Subtract(projected, p[j])), faceNormal) < 0.0f) {
                inside = false;
            }
            const float t = (std::clamp)(Dot(Subtract(probe, p[j]), edge) / Dot(edge, edge), 0.0f, 1.0f);
            consider(Add(p[j], Scale(edge, t)));
        }
        if (inside) consider(projected);
    }
    return std::isfinite(nearest);
}

ge3::Vector4 WithAlphaScale(ge3::Vector4 color, float scale) noexcept {
    color.w *= (std::clamp)(scale, 0.0f, 1.0f);
    return color;
}

void UpdateEffectInstance(
    EffectRuntime& runtime,
    uint32_t instanceId,
    const ge3::Vector3& position,
    const ge3::Vector4& color,
    float radius) {
    const EffectInstance* instance = runtime.FindInstance(instanceId);
    if (instance == nullptr) return;
    ge3::Transform transform = instance->transform;
    transform.translate = position;
    transform.scale = {radius, radius, radius};
    if (runtime.SetInstanceAppearance(instanceId, transform, color, true)) runtime.SetEffectPreviewLoop(instanceId, true);
}

bool IsRenderableEffectInstance(
    const EffectRuntime* runtime,
    uint32_t instanceId) {
    if (runtime == nullptr || instanceId == 0) return false;
    const EffectInstance* instance = runtime->FindInstance(instanceId);
    if (instance == nullptr || instance->asset == nullptr) return false;

    for (const EffectComponentInstance& componentInstance : instance->components) {
        if (!componentInstance.active) continue;
        bool renderable = false;
        instance->asset->Components().ForEachComponentCommon(
            [&](const EffectComponentCommon& common) {
                if (renderable || common.id != componentInstance.componentId ||
                    common.duration <= 0.0f) {
                    return;
                }
                if (common.type != EffectComponentType::kParticle) {
                    renderable = true;
                    return;
                }
                const ParticleComponentAssetView particle =
                    FindParticleComponent(
                        instance->asset->Components().ParticleStorageView(),
                        common.id);
                renderable = particle && particle.settings->spawnCount > 0.0f;
            });
        if (renderable) return true;
    }
    return false;
}

void AppendProjectilePrimitive(
    const EnemyProjectileVfxProxy& proxy,
    ge3::debug::DebugDrawSystem& draw) {
    const float coreRadius = proxy.coreRadius;
    const float haloRadius = proxy.haloRadius;
    if(proxy.batteryKind!=RailEnemyEnergy::BatteryKind::kNone) {
        // Tools without the shaded world backend retain the same color,
        // compact tail and armored-versus-rapid distinction.
        draw.AddLine(proxy.trailStart,proxy.worldPosition,WithAlphaScale(proxy.trailColor,.08f),proxy.trailColor);
        draw.AddPoint(proxy.worldPosition,coreRadius,proxy.bodyColor);
        draw.AddPoint(proxy.worldPosition,coreRadius*.32f,proxy.hotColor);
        draw.AddCircle(proxy.worldPosition,proxy.cameraRight,proxy.cameraUp,coreRadius,proxy.haloColor,24);
        if(proxy.batteryKind==RailEnemyEnergy::BatteryKind::kHeavy) {
            for(std::int32_t segment=0;segment<18;++segment) {
                if(proxy.shellIntegrity<.999f && segment%3==0)continue;
                const float a=float(segment)*6.2831853f/18,b=float(segment+1)*6.2831853f/18;
                const auto point=[&](float angle){return Add(proxy.worldPosition,Add(Scale(proxy.cameraRight,std::cos(angle)*coreRadius*.80f),Scale(proxy.cameraUp,std::sin(angle)*coreRadius*.80f)));};
                draw.AddLine(point(a),point(b),proxy.surfaceColor);
            }
        }
        return;
    }
    const ge3::Vector3 head = Add(
        proxy.worldPosition,
        Scale(proxy.motionDirection, coreRadius * 1.15f));
    const ge3::Vector3 side = Scale(
        proxy.cameraRight,
        (std::max)(proxy.trailWidth * 0.42f, coreRadius * 0.12f));
    const ge3::Vector4 tailFade = WithAlphaScale(proxy.trailColor, 0.08f);
    draw.AddLine(
        proxy.trailStart,
        head,
        tailFade,
        proxy.coreColor);
    draw.AddLine(
        Add(proxy.trailStart, side),
        Add(proxy.worldPosition, side),
        tailFade,
        WithAlphaScale(proxy.haloColor, 0.72f));
    draw.AddLine(
        Subtract(proxy.trailStart, side),
        Subtract(proxy.worldPosition, side),
        tailFade,
        WithAlphaScale(proxy.haloColor, 0.72f));
    // Navy edge plus magenta diamond remains legible against pale terrain.
    draw.AddCircle(proxy.worldPosition, proxy.cameraRight, proxy.cameraUp,
        coreRadius * 1.18f, {0.018f, 0.008f, 0.035f, 0.95f}, 24);
    const ge3::Vector3 diamondRight = Scale(proxy.cameraRight, coreRadius * 1.35f);
    const ge3::Vector3 diamondUp = Scale(proxy.cameraUp, coreRadius * 1.35f);
    draw.AddLine(Add(proxy.worldPosition, diamondRight), Add(proxy.worldPosition, diamondUp), proxy.haloColor);
    draw.AddLine(Add(proxy.worldPosition, diamondUp), Subtract(proxy.worldPosition, diamondRight), proxy.haloColor);
    draw.AddLine(Subtract(proxy.worldPosition, diamondRight), Subtract(proxy.worldPosition, diamondUp), proxy.haloColor);
    draw.AddLine(Subtract(proxy.worldPosition, diamondUp), Add(proxy.worldPosition, diamondRight), proxy.haloColor);
    draw.AddPoint(
        proxy.worldPosition,
        coreRadius,
        proxy.coreColor);
    draw.AddPoint(
        proxy.worldPosition,
        coreRadius * 0.42f, {1.0f, 1.0f, 1.0f, 1.0f});
    draw.AddCircle(
        proxy.worldPosition,
        proxy.cameraRight,
        proxy.cameraUp,
        haloRadius,
        proxy.haloColor,
        32);
    draw.AddCircle(
        proxy.worldPosition,
        proxy.cameraRight,
        proxy.cameraUp,
        coreRadius,
        proxy.coreColor,
        24);

    // Repeated chevrons make travel direction readable even in a still frame.
    const ge3::Vector3 tailVector = Subtract(proxy.trailStart, proxy.worldPosition);
    for (std::int32_t marker = 1; marker <= 2; ++marker) {
        const float t = static_cast<float>(marker) * 0.32f;
        const ge3::Vector3 center = Add(proxy.worldPosition, Scale(tailVector, t));
        const float spread = coreRadius * (0.62f + 0.14f * marker);
        const ge3::Vector3 tip = Add(
            center,
            Scale(proxy.motionDirection, coreRadius * 0.48f));
        const ge3::Vector4 markerColor = WithAlphaScale(
            proxy.trailColor,
            0.80f - 0.16f * static_cast<float>(marker));
        draw.AddLine(Add(center, Scale(proxy.cameraRight, spread)), tip,
                     markerColor, proxy.haloColor);
        draw.AddLine(Subtract(center, Scale(proxy.cameraRight, spread)), tip,
                     markerColor, proxy.haloColor);
    }

    if (proxy.threat) {
        const float warningRadius = haloRadius *
            (1.18f + 0.22f * proxy.approachNormalized);
        draw.AddCircle(
            proxy.worldPosition,
            proxy.cameraRight,
            proxy.cameraUp,
            warningRadius,
            WithAlphaScale(proxy.haloColor,
                0.34f + 0.34f * proxy.approachNormalized),
            28);
    }

    // Cyan brackets are reserved for projectiles the player can shoot down.
    if (proxy.shootDownEligible) {
        const ge3::Vector4 bracket{0.20f, 0.96f, 1.0f,
            0.58f + 0.28f * proxy.approachNormalized};
        const float outer = haloRadius * 1.34f;
        const float tick = haloRadius * 0.30f;
        const ge3::Vector3 rightOuter = Scale(proxy.cameraRight, outer);
        const ge3::Vector3 upOuter = Scale(proxy.cameraUp, outer);
        const ge3::Vector3 rightTick = Scale(proxy.cameraRight, tick);
        const ge3::Vector3 upTick = Scale(proxy.cameraUp, tick);
        const ge3::Vector3 right = Add(proxy.worldPosition, rightOuter);
        const ge3::Vector3 left = Subtract(proxy.worldPosition, rightOuter);
        const ge3::Vector3 top = Add(proxy.worldPosition, upOuter);
        const ge3::Vector3 bottom = Subtract(proxy.worldPosition, upOuter);
        draw.AddLine(Add(right, upTick), Subtract(right, upTick), bracket);
        draw.AddLine(Add(left, upTick), Subtract(left, upTick), bracket);
        draw.AddLine(Add(top, rightTick), Subtract(top, rightTick), bracket);
        draw.AddLine(Add(bottom, rightTick), Subtract(bottom, rightTick), bracket);
    }

    if (proxy.style == EnemyProjectileVisualStyle::kMissile) {
        const ge3::Vector3 finBase = Add(
            proxy.worldPosition,
            Scale(proxy.motionDirection, -coreRadius * 1.35f));
        draw.AddLine(
            Add(finBase, Scale(proxy.cameraRight, coreRadius * 0.95f)),
            proxy.worldPosition,
            proxy.trailColor,
            proxy.coreColor);
        draw.AddLine(
            Subtract(finBase, Scale(proxy.cameraRight, coreRadius * 0.95f)),
            proxy.worldPosition,
            proxy.trailColor,
            proxy.coreColor);
    } else if (proxy.style == EnemyProjectileVisualStyle::kOrb) {
        const ge3::Vector3 right = Scale(proxy.cameraRight, haloRadius * 0.78f);
        const ge3::Vector3 up = Scale(proxy.cameraUp, haloRadius * 0.78f);
        draw.AddLine(Add(proxy.worldPosition, right),
                     Add(proxy.worldPosition, up), proxy.haloColor);
        draw.AddLine(Add(proxy.worldPosition, up),
                     Subtract(proxy.worldPosition, right), proxy.haloColor);
        draw.AddLine(Subtract(proxy.worldPosition, right),
                     Subtract(proxy.worldPosition, up), proxy.haloColor);
        draw.AddLine(Subtract(proxy.worldPosition, up),
                     Add(proxy.worldPosition, right), proxy.haloColor);
    } else if (proxy.style == EnemyProjectileVisualStyle::kArc) {
        draw.AddCircle(
            proxy.worldPosition,
            proxy.cameraRight,
            proxy.motionDirection,
            haloRadius * 0.82f,
            WithAlphaScale(proxy.haloColor, 0.72f),
            20);
    }
}

void AppendLifecyclePrimitive(
    const EnemyProjectileLifecycleVfxProxy& burst,
    ge3::debug::DebugDrawSystem& draw) {
    constexpr float kTau = 6.28318530718f;
    const float age = (std::clamp)(burst.normalizedAge, 0.0f, 1.0f);
    const float fade = 1.0f - age;
    const float radius = burst.radius;
    const ge3::Vector4 primary = WithAlphaScale(burst.primaryColor, fade);
    const ge3::Vector4 secondary = WithAlphaScale(burst.secondaryColor, fade * fade);

    if(burst.secondaryClash) {
        const float link=(std::clamp)(1.0f-age/.25f,0.0f,1.0f);
        if(link>0)draw.AddLine(burst.clashCenter,burst.worldPosition,
            WithAlphaScale(burst.secondaryColor,link),WithAlphaScale(burst.primaryColor,link));
    }

    if(burst.clashRadius>0) {
        // The secondary contact is instantaneous too: expose the full actual
        // volume on frame zero, then fade it, rather than showing a ring that
        // reaches an already-removed neighbour several frames later.
        const float shellAlpha=(std::clamp)(1.0f-age/.25f,0.0f,1.0f);
        if(shellAlpha>0) {
            const auto shell=WithAlphaScale(burst.secondaryColor,shellAlpha*.85f);
            draw.AddCircle(burst.clashCenter,burst.cameraRight,burst.cameraUp,burst.clashRadius,shell,48);
            const auto normal=NormalizeOr(ge3::Vector3{
                burst.cameraRight.y*burst.cameraUp.z-burst.cameraRight.z*burst.cameraUp.y,
                burst.cameraRight.z*burst.cameraUp.x-burst.cameraRight.x*burst.cameraUp.z,
                burst.cameraRight.x*burst.cameraUp.y-burst.cameraRight.y*burst.cameraUp.x},{0,0,1});
            draw.AddCircle(burst.clashCenter,burst.cameraRight,normal,burst.clashRadius,WithAlphaScale(shell,.45f),32);
            draw.AddCircle(burst.clashCenter,burst.cameraUp,normal,burst.clashRadius,WithAlphaScale(shell,.45f),32);
        }
    }

    if (burst.kind == EnemyProjectileLifecycleVisualKind::kRoadBatteryLaunch) {
        const auto span=NormalizeOr(Cross({0,1,0},burst.motionDirection),burst.cameraRight);
        const auto height=Cross(burst.motionDirection,span);
        draw.AddCircle(burst.worldPosition,span,height,radius*(.66f+1.85f*(1-fade*fade)),secondary,28);
        return;
    }
    if (burst.kind == EnemyProjectileLifecycleVisualKind::kLaunch) {
        draw.AddCircle(
            burst.worldPosition,
            burst.cameraRight,
            burst.cameraUp,
            radius * (0.35f + age * 1.45f),
            secondary,
            28);
        draw.AddPoint(
            burst.worldPosition,
            radius * (0.82f - age * 0.42f),
            primary);
        const ge3::Vector3 exhaustCenter = Add(
            burst.worldPosition,
            Scale(burst.motionDirection, -radius * (0.4f + age * 1.8f)));
        draw.AddLine(exhaustCenter, burst.worldPosition, secondary, primary);
        return;
    }

    const bool intercepted = burst.kind == EnemyProjectileLifecycleVisualKind::kIntercepted ||
        burst.kind == EnemyProjectileLifecycleVisualKind::kRoadBatteryIntercept ||
        burst.kind == EnemyProjectileLifecycleVisualKind::kOrdinaryIntercept;
    const std::int32_t rayCount = intercepted ? 12 : 10;
    const float expansion = intercepted
        ? 0.55f + age * 2.65f
        : 0.45f + age * 3.20f;
    draw.AddPoint(
        burst.worldPosition,
        radius * (0.72f + fade * 0.70f),
        primary);
    draw.AddCircle(
        burst.worldPosition,
        burst.cameraRight,
        burst.cameraUp,
        radius * expansion,
        secondary,
        36);
    draw.AddCircle(
        burst.worldPosition,
        burst.cameraRight,
        burst.cameraUp,
        radius * expansion * 0.58f,
        primary,
        28);
    for (std::int32_t ray = 0; ray < rayCount; ++ray) {
        const float angle = kTau * static_cast<float>(ray) /
            static_cast<float>(rayCount);
        const ge3::Vector3 direction = Add(
            Scale(burst.cameraRight, std::cos(angle)),
            Scale(burst.cameraUp, std::sin(angle)));
        const float alternating = (ray & 1) == 0 ? 1.0f : 0.68f;
        draw.AddLine(
            Add(burst.worldPosition,
                Scale(direction, radius * expansion * 0.24f)),
            Add(burst.worldPosition,
                Scale(direction, radius * expansion * alternating)),
            primary,
            secondary);
    }
}
} // namespace

EnemyProjectileVfxRenderer::EnemyProjectileVfxRenderer()
    : fallbackDirect_(EnemyProjectileVisualDefinitionAsset::CommercialDefault(
          EnemyProjectileTrajectory::kDirect)),
      fallbackPredictive_(EnemyProjectileVisualDefinitionAsset::CommercialDefault(
          EnemyProjectileTrajectory::kPredictive)),
      fallbackHoming_(EnemyProjectileVisualDefinitionAsset::CommercialDefault(
          EnemyProjectileTrajectory::kHoming)),
      fallbackArc_(EnemyProjectileVisualDefinitionAsset::CommercialDefault(
          EnemyProjectileTrajectory::kArc)) {}

bool EnemyProjectileVfxRenderer::LoadDirectory(
    const std::filesystem::path& directory,
    std::string* errorMessage) {
    std::error_code ec;
    if (!std::filesystem::exists(directory, ec) || ec ||
        !std::filesystem::is_directory(directory, ec) || ec) {
        if (errorMessage != nullptr) {
            *errorMessage = "Enemy projectile visual directory is unavailable: " +
                directory.generic_string();
        }
        return false;
    }

    std::vector<std::filesystem::path> files;
    for (std::filesystem::directory_iterator it(directory, ec), end;
         !ec && it != end;
         it.increment(ec)) {
        if (it->is_regular_file(ec) &&
            it->path().extension() == ".projectilevisual") {
            files.push_back(it->path());
        }
    }
    if (ec) {
        if (errorMessage != nullptr) {
            *errorMessage = "Could not enumerate projectile visual directory: " +
                ec.message();
        }
        return false;
    }
    std::sort(files.begin(), files.end());

    std::vector<EnemyProjectileVisualDefinitionAsset> staged;
    std::unordered_map<std::string, size_t> stagedLookup;
    for (const std::filesystem::path& file : files) {
        EnemyProjectileVisualDefinitionAsset asset{};
        std::string assetError;
        if (!asset.LoadFromFile(file.string(), &assetError)) {
            if (errorMessage != nullptr) *errorMessage = assetError;
            return false;
        }
        if (stagedLookup.contains(asset.projectileDefinitionId)) {
            if (errorMessage != nullptr) {
                *errorMessage = "Duplicate projectile visual binding: " +
                    asset.projectileDefinitionId;
            }
            return false;
        }
        stagedLookup.emplace(asset.projectileDefinitionId, staged.size());
        staged.push_back(std::move(asset));
    }
    if (staged.empty()) {
        if (errorMessage != nullptr) {
            *errorMessage = "Projectile visual directory contains no assets.";
        }
        return false;
    }

    directory_ = directory;
    assets_ = std::move(staged);
    byProjectileDefinition_ = std::move(stagedLookup);
    ++assetRevision_;
    return true;
}

void EnemyProjectileVfxRenderer::Reset(EffectRuntime* effectRuntime) {
    if (effectRuntime != nullptr) {
        for (auto& [projectileId, managed] : managedEffects_) {
            (void)projectileId;
            StopManaged(managed, effectRuntime);
        }
    }
    managedEffects_.clear();
    lifecycleBursts_.clear();
    frame_ = {};
    revision_ = 0;
}

void EnemyProjectileVfxRenderer::Update(
    const EnemyProjectileVfxRenderInput& input) {
    frame_ = {};
    frame_.assetRevision = assetRevision_;
    const uint64_t touchedRevision = ++revision_;
    if (!input.settings.enabled || !input.gameplayActive ||
        input.presentation == nullptr) {
        lifecycleBursts_.clear();
        StopUntouched(input.effectRuntime, touchedRevision);
        frame_.revision = touchedRevision;
        return;
    }

    const float deltaTime = std::isfinite(input.deltaTime)
        ? (std::clamp)(input.deltaTime, 0.0f, 0.25f)
        : 0.0f;
    for (LifecycleBurst& burst : lifecycleBursts_) {
        burst.ageSeconds += deltaTime;
    }
    std::erase_if(lifecycleBursts_, [](const LifecycleBurst& burst) {
        return burst.ageSeconds >= burst.durationSeconds;
    });

    const ge3::Vector3 cameraRight = NormalizeOr(
        input.cameraRight, {1.0f, 0.0f, 0.0f});
    const ge3::Vector3 cameraUp = NormalizeOr(
        input.cameraUp, {0.0f, 1.0f, 0.0f});
    const float maximumDrawDistance = (std::max)(
        1.0f, input.settings.maximumDrawDistance);
    const size_t budget = (std::max)(
        static_cast<size_t>(1), input.settings.maximumVisibleProjectiles);
    frame_.proxies.reserve((std::min)(
        budget, input.presentation->projectiles.size()));
    const float clock = std::isfinite(input.elapsedTime) ? (std::max)(0.0f, input.elapsedTime) : 0.0f;
    const uint32_t flow = uint32_t(std::fmod(clock * 0.55f, 1.0f) * 64.0f);
    const auto orbAnimationUvY = [flow](uint64_t id) { return float(2 * (flow + 64 * (id % 16))); };

    for (const EnemyProjectilePresentation& projectile :
         input.presentation->projectiles) {
        const float cameraDistance = Length(Subtract(
            projectile.worldPosition, input.cameraWorldPosition));
        if (!std::isfinite(cameraDistance) ||
            cameraDistance > maximumDrawDistance) {
            ++frame_.culledByDistance;
            continue;
        }
        if (frame_.proxies.size() >= budget) {
            ++frame_.droppedByBudget;
            continue;
        }

        const EnemyProjectileVisualDefinitionAsset& visual =
            ResolveVisual(projectile);
        if (!visual.enabled) continue;
        const bool shadedOrb = visual.style==EnemyProjectileVisualStyle::kOrb && input.settings.orbSpritesEnabled;
        const float pulse = shadedOrb ? 1.0f : 1.0f + visual.pulseAmplitude * std::sin(
            input.elapsedTime * visual.pulseFrequencyHz * 6.28318530718f +
            static_cast<float>(projectile.projectileId % 29u) * 0.21f);
        const float threatScale = projectile.threat && !shadedOrb
            ? visual.threatRadiusScale
            : 1.0f;
        const float physicalRadius = projectile.collisionRadius *
            visual.coreRadiusScale;
        const float angularRadius = cameraDistance *
            visual.minimumAngularRadius;
        const float authoredCoreRadius = (std::clamp)(
            (std::max)(physicalRadius, angularRadius) * pulse * threatScale,
            0.04f,
            visual.maximumWorldRadius);
        const float authoredHaloRadius = (std::min)(
            authoredCoreRadius * visual.haloRadiusScale,
            visual.maximumWorldRadius * visual.haloRadiusScale);
        EnemyProjectileScreenSpaceReadabilityInput readabilityInput{};
        readabilityInput.cameraDistance = cameraDistance;
        readabilityInput.verticalFovRadians = input.verticalFovRadians;
        readabilityInput.viewportHeightPixels = input.viewportHeightPixels;
        readabilityInput.authoredCoreRadius = authoredCoreRadius;
        readabilityInput.authoredHaloRadius = authoredHaloRadius;
        readabilityInput.authoredTrailWidth =
            authoredCoreRadius * visual.trailWidthScale;
        readabilityInput.threat = projectile.threat;
        readabilityInput.settings = input.readabilitySettings;
        const EnemyProjectileScreenSpaceReadabilityResult readability =
            EnemyProjectileScreenSpaceReadabilityPolicy{}.Evaluate(
                readabilityInput);
        const bool boundedBody=visual.style==EnemyProjectileVisualStyle::kOrb &&
            std::isfinite(projectile.interceptionRadius) && projectile.interceptionRadius>0;
        const float coreRadius = boundedBody ? projectile.interceptionRadius : readability.coreRadius;
        const float haloRadius = (std::max)(readability.haloRadius,coreRadius*visual.haloRadiusScale);

        EnemyProjectileVfxProxy proxy{};
        proxy.projectileId = projectile.projectileId;
        proxy.visualDefinitionId = visual.id;
        proxy.style = visual.style;
        proxy.spriteBacked = shadedOrb;
        // A periodic internal flow, independent of the collision silhouette.
        proxy.orbAnimationUvY = orbAnimationUvY(projectile.projectileId);
        proxy.worldPosition = projectile.worldPosition;
        proxy.cameraRight = cameraRight;
        proxy.cameraUp = cameraUp;
        proxy.coreColor = visual.coreColor;
        proxy.haloColor = visual.haloColor;
        proxy.trailColor = visual.trailColor;
        if(IsFangChaseRound(projectile.definitionId)) {
            proxy.bodyUvBase=2400;
            proxy.bodyColor={.17f,.012f,.018f,1};
            proxy.haloColor={2.5f,.045f,.10f,.85f};
            proxy.trailColor={3.0f,.075f,.11f,.72f};
        }
        proxy.batteryKind=RailEnemyEnergy::KindForProjectile(projectile.definitionId);
        if(proxy.batteryKind!=RailEnemyEnergy::BatteryKind::kNone) {
            const auto& palette=RailEnemyEnergy::For(proxy.batteryKind);
            proxy.bodyColor=palette.body;proxy.haloColor=palette.halo;proxy.trailColor=palette.trail;
            proxy.hotColor=palette.hot;proxy.surfaceColor=palette.surface;
            proxy.shellIntegrity=projectile.shootDownMaximumHitPoints>0?
                (std::clamp)(projectile.shootDownHitPoints/projectile.shootDownMaximumHitPoints,0.0f,1.0f):1;
            proxy.bodyUvBase=proxy.batteryKind==RailEnemyEnergy::BatteryKind::kGatling?2100.0f:proxy.shellIntegrity<.999f?2300.0f:2200.0f;
            // Only internal light breathes. The aimable body never expands.
            proxy.energyPulse=proxy.batteryKind==RailEnemyEnergy::BatteryKind::kHeavy?
                1+.09f*std::sin(clock*1.2f*6.2831853f+float(projectile.projectileId%13)):1;
        }
        proxy.coreRadius = coreRadius;
        proxy.haloRadius = haloRadius;
        proxy.trailWidth = readability.trailWidth;
        proxy.distanceFromCamera = cameraDistance;
        proxy.coreDiameterPixels = readability.coreDiameterPixels*coreRadius/readability.coreRadius;
        proxy.haloDiameterPixels = readability.haloDiameterPixels*haloRadius/readability.haloRadius;
        proxy.threat = projectile.threat;
        proxy.shootDownEligible = HasDefenseResponse(
            projectile.defenseResponses,
            EnemyAttackDefenseResponse::kShootDown);
        const float approachDistance = (std::max)(
            1.0f, input.settings.threatApproachDistance);
        proxy.approachNormalized = projectile.threat
            ? (std::clamp)(
                1.0f - (std::max)(0.0f, projectile.forwardDistanceToPlayer) /
                    approachDistance,
                0.0f,
                1.0f)
            : 0.0f;
        proxy.readabilityBoosted = readability.boosted;
        proxy.readabilityLimitReached = readability.worldLimitReached;
        if (readability.boosted) ++frame_.readabilityBoostedProjectiles;
        if (readability.worldLimitReached) {
            ++frame_.readabilityLimitedProjectiles;
        }
        const ge3::Vector3 motionDirection = NormalizeOr(
            projectile.motionDirection, {0.0f, 0.0f, -1.0f});
        proxy.motionDirection = motionDirection;
        const float maximumTail=proxy.batteryKind==RailEnemyEnergy::BatteryKind::kGatling?1.4f:
            proxy.batteryKind==RailEnemyEnergy::BatteryKind::kHeavy?2.1f:4.0f;
        proxy.trailStart = Add(
            projectile.worldPosition,
            Scale(motionDirection, -coreRadius * (std::clamp)(visual.trailLengthInRadii, 1.0f, maximumTail)));

        ManagedEffect& managed = managedEffects_[projectile.projectileId];
        if (managed.visualDefinitionId != visual.id) {
            StopManaged(managed, input.effectRuntime);
            managed.visualDefinitionId = visual.id;
        }
        managed.touchedRevision = touchedRevision;
        if(shadedOrb) StopManaged(managed,input.effectRuntime);
        if (!shadedOrb && input.settings.effectRuntimeEnabled && input.effectRuntime != nullptr) {
            if (managed.coreInstanceId == 0) {
                managed.coreInstanceId = input.effectRuntime->PlayEffectWithParams(
                    visual.coreEffectId,
                    projectile.worldPosition,
                    visual.coreColor, {coreRadius, coreRadius, coreRadius});
                if (managed.coreInstanceId != 0) {
                    input.effectRuntime->SetEffectPreviewLoop(
                        managed.coreInstanceId, true);
                }
            }
            if (managed.haloInstanceId == 0) {
                managed.haloInstanceId = input.effectRuntime->PlayEffectWithParams(
                    visual.haloEffectId,
                    projectile.worldPosition,
                    visual.haloColor, {haloRadius, haloRadius, haloRadius});
                if (managed.haloInstanceId != 0) {
                    input.effectRuntime->SetEffectPreviewLoop(
                        managed.haloInstanceId, true);
                }
            }
            UpdateEffectInstance(
                *input.effectRuntime,
                managed.coreInstanceId,
                projectile.worldPosition,
                visual.coreColor,
                coreRadius);
            UpdateEffectInstance(
                *input.effectRuntime,
                managed.haloInstanceId,
                projectile.worldPosition,
                visual.haloColor,
                haloRadius);
        }
        proxy.coreEffectInstanceId = managed.coreInstanceId;
        proxy.haloEffectInstanceId = managed.haloInstanceId;
        proxy.effectBacked =
            IsRenderableEffectInstance(input.effectRuntime, managed.coreInstanceId) &&
            IsRenderableEffectInstance(input.effectRuntime, managed.haloInstanceId);
        if (shadedOrb) {
            proxy.visualState = EnemyProjectileVisualState::kProductionSpriteReady;
            ++frame_.spriteBackedProjectiles;
        } else if (proxy.effectBacked) {
            proxy.visualState = EnemyProjectileVisualState::kProductionEffectReady;
            ++frame_.effectBackedProjectiles;
        } else if (input.settings.productionPrimitivesEnabled ||
                   input.settings.fallbackPrimitivesEnabled) {
            proxy.visualState = EnemyProjectileVisualState::kProductionFallbackReady;
            ++frame_.fallbackProjectiles;
        } else {
            proxy.visualState = EnemyProjectileVisualState::kUnavailable;
            ++frame_.unavailableProjectiles;
        }
        if (shadedOrb || input.settings.productionPrimitivesEnabled ||
            (!proxy.effectBacked && input.settings.fallbackPrimitivesEnabled)) {
            ++frame_.productionSubmittedProjectiles;
        }
        frame_.proxies.push_back(std::move(proxy));
    }

    const size_t lifecycleBudget = (std::max)(
        static_cast<size_t>(1), input.settings.maximumLifecycleBursts);
    std::optional<ge3::Matrix4x4> worldToVehicle;
    const auto vehicleInverse = [&]() -> const ge3::Matrix4x4& {
        if (!worldToVehicle) {
            worldToVehicle = ge3::Inverse(*input.vehicleWorld);
        }
        return *worldToVehicle;
    };
    for (const EnemyProjectilePresentationEvent& event :
         input.presentation->events) {
        const bool cavernLightning = event.definitionId == RailCavernLightning::kProjectile;
        if(input.vehicleOwnsOrdinaryImpact && event.kind==EnemyProjectilePresentationEventKind::kImpacted &&
            !event.surfaceImpact && !cavernLightning && !IsFangChaseRound(event.definitionId) &&
            RailEnemyEnergy::KindForProjectile(event.definitionId)==RailEnemyEnergy::BatteryKind::kNone)continue;
        if (event.kind == EnemyProjectilePresentationEventKind::kExpired) {
            continue;
        }
        if (input.localInterceptOwnerActorId != 0 &&
            event.ownerActorId == input.localInterceptOwnerActorId &&
            event.kind == EnemyProjectilePresentationEventKind::kIntercepted) {
            continue;
        }
        if (lifecycleBursts_.size() >= lifecycleBudget) {
            lifecycleBursts_.erase(lifecycleBursts_.begin());
        }
        LifecycleBurst burst{};
        burst.projectileId = event.projectileId;
        burst.worldPosition = event.worldPosition;
        burst.clashCenter=event.clashCenter;
        burst.clashRadius=event.clashRadius;
        burst.secondaryClash=event.secondaryClash;
        burst.batteryKind=RailEnemyEnergy::KindForProjectile(event.definitionId);burst.bodyRadius=event.bodyRadius;
        burst.motionDirection = NormalizeOr(
            event.motionDirection, {0.0f, 0.0f, -1.0f});
        burst.color = event.color;
        burst.fangImpact=event.kind==EnemyProjectilePresentationEventKind::kImpacted &&
            IsFangChaseRound(event.definitionId);
        burst.surfaceImpact=event.surfaceImpact;
        burst.impactNormal=event.impactNormal;
        if (burst.fangImpact && event.vehicleImpactProbe && input.vehicleWorld && input.vehicleModel) {
            const auto probe = TransformPosition(*event.vehicleImpactProbe, vehicleInverse());
            LifecycleBurst::ArmourAnchor anchor;
            if (FindVehicleSurface(*input.vehicleModel, probe, anchor.position, anchor.normal)) {
                burst.armourAnchor = anchor;
            }
        }
        const auto source=std::find_if(frame_.proxies.begin(),frame_.proxies.end(),
            [&](const auto& p){return p.projectileId==event.projectileId;});
        if(source!=frame_.proxies.end() && source->style==EnemyProjectileVisualStyle::kOrb)
            burst.color=source->haloColor;
        switch (event.kind) {
        case EnemyProjectilePresentationEventKind::kSpawned:
            if (RailGroundBattery::IsProjectile(event.definitionId)) {
                burst.kind = EnemyProjectileLifecycleVisualKind::kRoadBatteryLaunch;
                burst.durationSeconds = RailGroundBatteryCharge::kLaunchBurstSeconds;
            } else {
                burst.kind = EnemyProjectileLifecycleVisualKind::kLaunch;
                burst.durationSeconds = burst.batteryKind==RailEnemyEnergy::BatteryKind::kHeavy ?
                    RailGroundBatteryCharge::kHeavyLaunchBurstSeconds :
                    burst.batteryKind==RailEnemyEnergy::BatteryKind::kGatling ? RailGatling::kMuzzleFlashSeconds :
                    (std::max)(0.05f, input.settings.launchBurstDurationSeconds);
            }
            break;
        case EnemyProjectilePresentationEventKind::kImpacted:
            burst.kind = cavernLightning ? EnemyProjectileLifecycleVisualKind::kCavernLightningImpact :
                EnemyProjectileLifecycleVisualKind::kPlayerImpact;
            burst.durationSeconds = cavernLightning ? RailCavernLightning::kImpactSeconds : (std::max)(
                0.05f, input.settings.impactBurstDurationSeconds);
            break;
        case EnemyProjectilePresentationEventKind::kIntercepted:
            if (RailGroundBattery::IsProjectile(event.definitionId)) {
                burst.kind = EnemyProjectileLifecycleVisualKind::kRoadBatteryIntercept;
                burst.durationSeconds = 0.20f;
            } else if (IsOrdinaryProjectileIntercept(event.definitionId)) {
                burst.kind = EnemyProjectileLifecycleVisualKind::kOrdinaryIntercept;
                burst.durationSeconds = 0.20f;
                burst.interceptedBodyCenter = event.interceptedBodyCenter;
                burst.interceptedBodyUvY = orbAnimationUvY(event.projectileId);
            } else {
                burst.kind = EnemyProjectileLifecycleVisualKind::kIntercepted;
                burst.durationSeconds = (std::max)(
                    0.05f, input.settings.interceptBurstDurationSeconds);
            }
            break;
        case EnemyProjectilePresentationEventKind::kExpired:
            continue;
        case EnemyProjectilePresentationEventKind::kShellCracked:
            burst.kind=EnemyProjectileLifecycleVisualKind::kShellCracked;burst.durationSeconds=.32f;break;
        }
        lifecycleBursts_.push_back(std::move(burst));
    }

    frame_.lifecycleBursts.reserve(lifecycleBursts_.size());
    for (LifecycleBurst& burst : lifecycleBursts_) {
        // The initial flash rides the armour through suspension and recoil.
        // The fading arcs and sparks are left behind in world space.
        constexpr float kFlashAttachmentSeconds = 0.11f;
        if (burst.armourAnchor && input.vehicleWorld &&
            burst.ageSeconds - deltaTime < kFlashAttachmentSeconds) {
            burst.worldPosition = TransformPosition(burst.armourAnchor->position, *input.vehicleWorld);
            burst.impactNormal = NormalizeOr(
                TransformDirection(burst.armourAnchor->normal, ge3::Transpose(vehicleInverse())),
                burst.impactNormal);
        }
        const float cameraDistance = Length(Subtract(
            burst.worldPosition, input.cameraWorldPosition));
        if (!std::isfinite(cameraDistance) ||
            cameraDistance > maximumDrawDistance) {
            continue;
        }
        EnemyProjectileLifecycleVfxProxy proxy{};
        proxy.projectileId = burst.projectileId;
        proxy.kind = burst.kind;
        proxy.worldPosition = burst.worldPosition;
        proxy.clashCenter=burst.clashCenter;
        proxy.clashRadius=burst.clashRadius;
        proxy.secondaryClash=burst.secondaryClash;
        proxy.motionDirection = burst.motionDirection;
        proxy.cameraRight = cameraRight;
        proxy.cameraUp = cameraUp;
        proxy.normalizedAge = (std::clamp)(
            burst.ageSeconds / burst.durationSeconds,
            0.0f,
            1.0f);
        proxy.radius = (std::clamp)(
            (std::max)(0.70f, cameraDistance * 0.010f),
            0.70f,
            4.50f);
        proxy.batteryKind=burst.batteryKind;
        proxy.fangImpact=burst.fangImpact;
        proxy.surfaceImpact=burst.surfaceImpact;
        proxy.vehicleArmourImpact = burst.armourAnchor.has_value();
        proxy.impactNormal=burst.impactNormal;
        const bool roadBattery = burst.kind == EnemyProjectileLifecycleVisualKind::kRoadBatteryIntercept ||
            burst.kind == EnemyProjectileLifecycleVisualKind::kRoadBatteryLaunch;
        proxy.spriteBacked=input.settings.orbSpritesEnabled &&
            (burst.fangImpact || roadBattery || burst.batteryKind!=RailEnemyEnergy::BatteryKind::kNone ||
             burst.kind == EnemyProjectileLifecycleVisualKind::kOrdinaryIntercept ||
             burst.kind == EnemyProjectileLifecycleVisualKind::kCavernLightningImpact);
        if (roadBattery) {
            proxy.radius = (std::max)(0.42f, burst.bodyRadius);
        }
        if(burst.batteryKind!=RailEnemyEnergy::BatteryKind::kNone) {
            const bool heavy=burst.batteryKind==RailEnemyEnergy::BatteryKind::kHeavy;
            proxy.radius=(std::max)(.28f,burst.bodyRadius*(burst.kind==EnemyProjectileLifecycleVisualKind::kLaunch?1.0f:
                burst.kind==EnemyProjectileLifecycleVisualKind::kShellCracked?1.0f:heavy?1.5f:.75f));
        }
        switch (burst.kind) {
        case EnemyProjectileLifecycleVisualKind::kRoadBatteryLaunch:
            proxy.primaryColor = {1.0f,.72f,.25f,1.0f};
            proxy.secondaryColor = {1.0f,.39f,.055f,.84f};
            ++frame_.launchBursts;
            break;
        case EnemyProjectileLifecycleVisualKind::kLaunch:
            proxy.primaryColor = {1.0f, 1.0f, 1.0f, 1.0f};
            proxy.secondaryColor = WithAlphaScale(burst.color, 0.88f);
            ++frame_.launchBursts;
            break;
        case EnemyProjectileLifecycleVisualKind::kPlayerImpact:
            proxy.primaryColor = {1.0f, 0.96f, 0.72f, 1.0f};
            proxy.secondaryColor = {1.0f, 0.12f, 0.02f, 0.92f};
            ++frame_.impactBursts;
            break;
        case EnemyProjectileLifecycleVisualKind::kCavernLightningImpact:
            proxy.radius = (std::max)(.68f, burst.bodyRadius);
            proxy.primaryColor = {0.83f, 0.96f, 1.0f, 1.0f};
            proxy.secondaryColor = {0.16f, 0.69f, 1.0f, 0.90f};
            ++frame_.impactBursts;
            break;
        case EnemyProjectileLifecycleVisualKind::kOrdinaryIntercept:
            proxy.primaryColor = {0.08f, 1.32f, 4.00f, 1.0f};
            proxy.secondaryColor = {3.45f, 0.64f, 0.07f, 1.0f};
            proxy.interceptedBodyCenter = burst.interceptedBodyCenter;
            proxy.interceptedBodyRadius = burst.bodyRadius;
            proxy.interceptedBodyUvY = burst.interceptedBodyUvY;
            ++frame_.interceptBursts;
            break;
        case EnemyProjectileLifecycleVisualKind::kRoadBatteryIntercept:
            proxy.primaryColor = {0.10f, 1.72f, 4.35f, 1.0f};
            proxy.secondaryColor = RailEnemyEnergy::kTrail;
            ++frame_.interceptBursts;
            break;
        case EnemyProjectileLifecycleVisualKind::kIntercepted:
            proxy.primaryColor = {0.88f, 1.0f, 1.0f, 1.0f};
            proxy.secondaryColor = {0.08f, 0.92f, 1.0f, 0.94f};
            ++frame_.interceptBursts;
            break;
        case EnemyProjectileLifecycleVisualKind::kShellCracked:
            proxy.primaryColor=RailEnemyEnergy::kHeavy.hot;proxy.secondaryColor=RailEnemyEnergy::kHeavy.surface;break;
        }
        if(burst.batteryKind!=RailEnemyEnergy::BatteryKind::kNone) {
            const auto& palette=RailEnemyEnergy::For(burst.batteryKind);
            proxy.primaryColor=palette.hot;proxy.secondaryColor=palette.trail;
        }
        frame_.lifecycleBursts.push_back(std::move(proxy));
    }

    StopUntouched(input.effectRuntime, touchedRevision);
    frame_.sourcePresentationRevision = input.presentation->revision;
    frame_.revision = touchedRevision;
}

void EnemyProjectileVfxRenderer::AppendProductionWorldPrimitives(
    ge3::debug::DebugDrawSystem& productionDraw) const {
    for (const EnemyProjectileVfxProxy& proxy : frame_.proxies) {
        if (proxy.visualState == EnemyProjectileVisualState::kUnavailable) continue;
        if (proxy.spriteBacked) continue;
        AppendProjectilePrimitive(proxy, productionDraw);
    }
    for (const EnemyProjectileLifecycleVfxProxy& burst : frame_.lifecycleBursts) {
        if(burst.spriteBacked)continue;
        AppendLifecyclePrimitive(burst, productionDraw);
    }
}

void EnemyProjectileVfxRenderer::AppendFallbackWorldPrimitives(
    ge3::debug::DebugDrawSystem& debugDraw) const {
    for (const EnemyProjectileVfxProxy& proxy : frame_.proxies) {
        if (proxy.effectBacked || proxy.spriteBacked) continue;
        AppendProjectilePrimitive(proxy, debugDraw);
    }
    for (const EnemyProjectileLifecycleVfxProxy& burst : frame_.lifecycleBursts) {
        AppendLifecyclePrimitive(burst, debugDraw);
    }
}

const char* ToString(EnemyProjectileVisualState state) noexcept {
    switch (state) {
    case EnemyProjectileVisualState::kProductionSpriteReady:
        return "ProductionSpriteReady";
    case EnemyProjectileVisualState::kProductionEffectReady:
        return "ProductionEffectReady";
    case EnemyProjectileVisualState::kProductionFallbackReady:
        return "ProductionFallbackReady";
    case EnemyProjectileVisualState::kUnavailable:
        return "Unavailable";
    }
    return "Unknown";
}

const EnemyProjectileVisualDefinitionAsset*
EnemyProjectileVfxRenderer::FindVisual(
    const std::string& projectileDefinitionId) const noexcept {
    const auto found = byProjectileDefinition_.find(projectileDefinitionId);
    return found != byProjectileDefinition_.end()
        ? &assets_[found->second]
        : nullptr;
}

std::filesystem::path EnemyProjectileVfxRenderer::DefaultDirectory() {
    return std::filesystem::path{"Resources/courses/projectile_visuals"};
}

const EnemyProjectileVisualDefinitionAsset&
EnemyProjectileVfxRenderer::ResolveVisual(
    const EnemyProjectilePresentation& projectile) const noexcept {
    if (const EnemyProjectileVisualDefinitionAsset* resolved =
            FindVisual(projectile.definitionId==kFangAimVolleyRound ? "enemy_fang_chase" : projectile.definitionId)) {
        return *resolved;
    }
    switch (projectile.trajectory) {
    case EnemyProjectileTrajectory::kDirect: return fallbackDirect_;
    case EnemyProjectileTrajectory::kPredictive: return fallbackPredictive_;
    case EnemyProjectileTrajectory::kHoming: return fallbackHoming_;
    case EnemyProjectileTrajectory::kArc: return fallbackArc_;
    }
    return fallbackDirect_;
}

void EnemyProjectileVfxRenderer::StopManaged(
    ManagedEffect& managed,
    EffectRuntime* runtime) {
    if (runtime != nullptr) {
        if (managed.coreInstanceId != 0) runtime->StopEffect(managed.coreInstanceId);
        if (managed.haloInstanceId != 0) runtime->StopEffect(managed.haloInstanceId);
    }
    managed.coreInstanceId = 0;
    managed.haloInstanceId = 0;
}

void EnemyProjectileVfxRenderer::StopUntouched(
    EffectRuntime* runtime,
    uint64_t touchedRevision) {
    for (auto it = managedEffects_.begin(); it != managedEffects_.end();) {
        if (it->second.touchedRevision == touchedRevision) {
            ++it;
            continue;
        }
        StopManaged(it->second, runtime);
        it = managedEffects_.erase(it);
    }
}
