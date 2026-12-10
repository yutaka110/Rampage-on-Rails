#include <cstdint>
#include "RailRearPursuitRules.h"
#include "RailWorldRaycast.h"
#include "RailCavernResonance.h"
#include "RailRouteHazards.h"
#include "../diagnostics/DronePerformanceProfile.h"

#include "CourseAsset.h"
#include "CourseSpawnRuntime.h"
#include "../terrain/RailPath.h"
#include "../terrain/TerrainGenerationSettings.h"
#include "../terrain/TerrainVolumeField.h"
#include "../terrain/TerrainCollisionWorld.h"
#include "utils/math/MathUtils.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <limits>
#include <vector>

namespace {
constexpr float kEpsilon = 0.00001f;
constexpr float kTieEpsilon = 0.0001f;

ge3::Vector3 Add(const ge3::Vector3& a, const ge3::Vector3& b) {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}

ge3::Vector3 Subtract(const ge3::Vector3& a, const ge3::Vector3& b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}

ge3::Vector3 Scale(const ge3::Vector3& value, float scale) {
    return {value.x * scale, value.y * scale, value.z * scale};
}

float Dot(const ge3::Vector3& a, const ge3::Vector3& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

float LengthSquared(const ge3::Vector3& value) {
    return Dot(value, value);
}

bool Finite(float value) {
    return std::isfinite(value);
}

bool Finite(const ge3::Vector3& value) {
    return Finite(value.x) && Finite(value.y) && Finite(value.z);
}

ge3::Vector3 NormalizeOr(const ge3::Vector3& value, const ge3::Vector3& fallback) {
    const float lengthSquared = LengthSquared(value);
    if (!Finite(lengthSquared) || lengthSquared <= kEpsilon * kEpsilon) {
        return fallback;
    }
    return Scale(value, 1.0f / std::sqrt(lengthSquared));
}

ge3::Vector3 FaceAgainstRay(const ge3::Vector3& normal, const ge3::Vector3& rayDirection) {
    ge3::Vector3 result = NormalizeOr(normal, Scale(rayDirection, -1.0f));
    if (Dot(result, rayDirection) > 0.0f) {
        result = Scale(result, -1.0f);
    }
    return result;
}

ge3::Vector3 ResolveRailLocal(
    const RailPath& railPath,
    float distance,
    float lateral,
    float vertical) {
    const RailPathSample sample = railPath.Evaluate(distance);
    return Add(sample.position, Add(Scale(sample.right, lateral), Scale(sample.up, vertical)));
}

ge3::Vector3 RotationFromRailTangent(const ge3::Vector3& tangent) {
    const float yaw = std::atan2(tangent.x, tangent.z);
    const float pitch = std::asin((std::clamp)(-tangent.y, -1.0f, 1.0f));
    return {pitch, yaw, 0.0f};
}

std::array<ge3::Vector3, 3> AxesFromEuler(const ge3::Vector3& rotation) {
    const ge3::Matrix4x4 matrix = ge3::MakeAffineMatrix( {1.0f, 1.0f, 1.0f}, rotation, {0.0f, 0.0f, 0.0f});
    return {
        NormalizeOr({matrix.m[0][0], matrix.m[0][1], matrix.m[0][2]}, {1.0f, 0.0f, 0.0f}),
        NormalizeOr({matrix.m[1][0], matrix.m[1][1], matrix.m[1][2]}, {0.0f, 1.0f, 0.0f}),
        NormalizeOr({matrix.m[2][0], matrix.m[2][1], matrix.m[2][2]}, {0.0f, 0.0f, 1.0f})};
}

bool RaySphere(
    const ge3::Vector3& origin,
    const ge3::Vector3& direction,
    float maxDistance,
    const ge3::Vector3& center,
    float radius,
    float& outDistance,
    ge3::Vector3& outNormal) {
    const ge3::Vector3 offset = Subtract(origin, center);
    const float b = Dot(offset, direction);
    const float c = Dot(offset, offset) - radius * radius;
    const float discriminant = b * b - c;
    if (discriminant < 0.0f) {
        return false;
    }
    const float root = std::sqrt((std::max)(discriminant, 0.0f));
    float distance = -b - root;
    if (distance < 0.0f) {
        distance = -b + root;
    }
    if (distance < 0.0f || distance > maxDistance) {
        return false;
    }
    const ge3::Vector3 point = Add(origin, Scale(direction, distance));
    outDistance = distance;
    outNormal = FaceAgainstRay(Subtract(point, center), direction);
    return true;
}

bool RayObb(
    const ge3::Vector3& origin,
    const ge3::Vector3& direction,
    float maxDistance,
    const ge3::Vector3& center,
    const std::array<ge3::Vector3, 3>& axes,
    const ge3::Vector3& halfExtents,
    float& outDistance,
    ge3::Vector3& outNormal) {
    const ge3::Vector3 relativeOrigin = Subtract(origin, center);
    const float extents[3] = {
        (std::max)(std::abs(halfExtents.x), 0.01f),
        (std::max)(std::abs(halfExtents.y), 0.01f),
        (std::max)(std::abs(halfExtents.z), 0.01f)};
    float nearDistance = 0.0f;
    float farDistance = maxDistance;
    ge3::Vector3 nearNormal = Scale(direction, -1.0f);

    for (uint32_t axisIndex = 0; axisIndex < 3; ++axisIndex) {
        const float originOnAxis = Dot(relativeOrigin, axes[axisIndex]);
        const float directionOnAxis = Dot(direction, axes[axisIndex]);
        if (std::abs(directionOnAxis) <= kEpsilon) {
            if (originOnAxis < -extents[axisIndex] ||
                originOnAxis > extents[axisIndex]) {
                return false;
            }
            continue;
        }

        float first = (-extents[axisIndex] - originOnAxis) / directionOnAxis;
        float second = (extents[axisIndex] - originOnAxis) / directionOnAxis;
        ge3::Vector3 firstNormal = Scale(axes[axisIndex], -1.0f);
        ge3::Vector3 secondNormal = axes[axisIndex];
        if (first > second) {
            std::swap(first, second);
            std::swap(firstNormal, secondNormal);
        }
        if (first > nearDistance) {
            nearDistance = first;
            nearNormal = firstNormal;
        }
        farDistance = (std::min)(farDistance, second);
        if (nearDistance > farDistance) {
            return false;
        }
    }

    if (farDistance < 0.0f || nearDistance > maxDistance) {
        return false;
    }
    outDistance = (std::max)(nearDistance, 0.0f);
    outNormal = FaceAgainstRay(nearNormal, direction);
    return true;
}

struct TerrainLocalPoint {
    float distance = 0.0f;
    float lateral = 0.0f;
    float vertical = 0.0f;
};

bool SameVector(const ge3::Vector3& a, const ge3::Vector3& b) {
    return a.x == b.x && a.y == b.y && a.z == b.z;
}

std::array<float, 12> RailGeometryKey(const RailPathControlPoint& point) {
    return {point.position.x, point.position.y, point.position.z,
        point.corridorRadius, point.speed, static_cast<float>(point.tangentMode),
        point.incomingTangent.x, point.incomingTangent.y, point.incomingTangent.z,
        point.outgoingTangent.x, point.outgoingTangent.y, point.outgoingTangent.z};
}

struct EditGeometryKey {
    TerrainEditOperation operation{};
    uint32_t materialLayer = 0;
    std::array<float, 6> values{};
    std::string strokeGuid;
    bool operator==(const EditGeometryKey&) const = default;
};

EditGeometryKey EditKey(const TerrainBrushStamp& stamp) {
    return {stamp.operation, stamp.materialLayer, {stamp.distance, stamp.angle, stamp.radius, stamp.surfaceRadius,
         stamp.strength, stamp.hardness}, stamp.strokeGuid};
}

bool MatchesEditKey(const EditGeometryKey& key, const TerrainBrushStamp& stamp) {
    // No GUID/string allocation on the per-query validation path.
    return key.operation == stamp.operation && key.materialLayer == stamp.materialLayer &&
        key.strokeGuid == stamp.strokeGuid && key.values == std::array<float, 6>{
            stamp.distance, stamp.angle, stamp.radius, stamp.surfaceRadius,
            stamp.strength, stamp.hardness};
}

struct EditSnapshot {
    const TerrainEditLayer* layer = nullptr;
    uint32_t revision = 0;
    std::vector<EditGeometryKey> stamps;

    bool Matches(const TerrainEditLayer* candidate) const {
        if (layer != candidate) return false;
        if (candidate == nullptr) return true;
        if (revision != candidate->Revision() ||
            stamps.size() != candidate->Stamps().size()) return false;
        for (size_t i = 0; i < stamps.size(); ++i) {
            if (!MatchesEditKey(stamps[i], candidate->Stamps()[i])) return false;
        }
        return true;
    }
    void Capture(const TerrainEditLayer* candidate) {
        layer = candidate;
        revision = candidate != nullptr ? candidate->Revision() : 0;
        stamps.clear();
        if (candidate != nullptr) {
            for (const auto& stamp : candidate->Stamps()) stamps.push_back(EditKey(stamp));
        }
    }
};

struct TerrainRayResult {
    ge3::Vector3 origin{}, direction{}, normal{};
    float maxDistance = 0.0f, playerDistance = 0.0f, hitDistance = 0.0f;
    bool hit = false;
};

struct TerrainOriginResult {
    ge3::Vector3 origin{};
    float searchStart=0.0f, searchEnd=0.0f, sdf=0.0f;
    TerrainLocalPoint local{};
};

struct RayFrameCache {
    struct RailSampleEntry {
        RailPathSample sample{};
        uint32_t key = 0, generation = 0;
    };
    static constexpr uint32_t kRailSampleSlots = 16384;
    uint32_t scopeDepth = 0;
    const RailPath* rail = nullptr;
    float railLength = 0.0f;
    std::vector<std::array<float, 12>> railGeometry;
    std::vector<RailSampleEntry> railSamples;
    uint32_t railSampleGeneration = 0;
    std::array<unsigned char, sizeof(TerrainGenerationSettings)> settingsBytes{};
    bool terrainConfigured = false;
    EditSnapshot edits, preview;
    std::vector<TerrainRayResult> terrainResults;
    std::vector<TerrainOriginResult> origins;
    RailWorldRaycast::FrameCacheStats stats{};

    void InvalidateRailSamples() {
        if (railSamples.empty()) railSamples.resize(kRailSampleSlots);
        if (++railSampleGeneration == 0) {
            for (auto& entry : railSamples) entry.generation = 0;
            railSampleGeneration = 1;
        }
    }

    void BeginFrame() {
        rail = nullptr;
        railGeometry.clear();
        InvalidateRailSamples();
        terrainConfigured = false;
        terrainResults.clear();
        origins.clear();
        stats = {};
    }
    void Prepare(const RailWorldRaycastInput& input) {
        const auto& points = input.railPath->ControlPoints();
        bool sameRail = rail == input.railPath && railLength == input.railPath->Length() &&
            railGeometry.size() == points.size();
        for (size_t i = 0; sameRail && i < points.size(); ++i) {
            sameRail = railGeometry[i] == RailGeometryKey(points[i]);
        }
        if (!sameRail) {
            rail = input.railPath;
            railLength = rail->Length();
            railGeometry.clear();
            for (const auto& point : points) railGeometry.push_back(RailGeometryKey(point));
            InvalidateRailSamples();
            terrainConfigured = false;
        }
        // Snapshot actual bytes so padding cannot be lost through assignment.
        // A mismatch merely invalidates a cache; no approximate float matching.
        std::array<unsigned char, sizeof(TerrainGenerationSettings)> incomingSettings{};
        std::memcpy(incomingSettings.data(), input.terrainSettings, incomingSettings.size());
        if (!terrainConfigured || settingsBytes != incomingSettings ||
            !edits.Matches(input.terrainEdits) || !preview.Matches(input.terrainPreview)) {
            settingsBytes = incomingSettings;
            edits.Capture(input.terrainEdits);
            preview.Capture(input.terrainPreview);
            terrainResults.clear();
            origins.clear();
            terrainConfigured = true;
        }
    }
};

thread_local RayFrameCache gRayCache;
thread_local const TerrainCollisionWorld* gTerrainCollision = nullptr;

RailPathSample EvaluateTerrainRail(const RailPath& rail, float distance) {
    const uint32_t key = std::bit_cast<uint32_t>(distance);
    // Direct-mapped exact-key cache: collision replaces an entry, never returns
    // another distance's sample. Generations avoid per-frame clearing/allocating.
    uint32_t hash = key;
    hash ^= hash >> 16;
    hash *= 0x7feb352du;
    hash ^= hash >> 15;
    hash *= 0x846ca68bu;
    hash ^= hash >> 16;
    RayFrameCache::RailSampleEntry* entry = nullptr;
    if (gRayCache.scopeDepth > 0) {
        entry = &gRayCache.railSamples[hash & (RayFrameCache::kRailSampleSlots - 1)];
        if (entry->generation == gRayCache.railSampleGeneration && entry->key == key) {
            ++gRayCache.stats.railSampleHits;
            drone_perf::FrameProfile::CountRailSampleCacheHit();
            return entry->sample;
        }
    }
    drone_perf::FrameProfile::CountNearestRailEvaluation();
    const RailPathSample sample = rail.Evaluate(distance);
    if (gRayCache.scopeDepth > 0) {
        ++gRayCache.stats.railEvaluations;
        *entry = {sample, key, gRayCache.railSampleGeneration};
    }
    return sample;
}

// The original coarse grid and refinement order are retained exactly. Build
// its world positions once per ray, rather than for every marching/SDF sample.
struct TerrainRailProjection {
    const RailPath& rail;
    float start, end, span;
    uint32_t samples;
    std::array<float, 65> distances{};
    std::array<ge3::Vector3, 65> positions{};

    TerrainRailProjection(const RailPath& path, float searchStart, float searchEnd)
        : rail(path), start(searchStart), end(searchEnd),
          span((std::max)(searchEnd - searchStart, 0.001f)),
          samples((std::clamp)(static_cast<uint32_t>(std::ceil(span / 6.0f)), 16u, 64u)) {
        if (gRayCache.scopeDepth > 0) {
            for (uint32_t i = 0; i <= samples; ++i) {
                distances[i] = start + span * static_cast<float>(i) / static_cast<float>(samples);
                positions[i] = EvaluateTerrainRail(rail, distances[i]).position;
            }
        }
    }

    TerrainLocalPoint FindNearest(const ge3::Vector3& world) const {
        float bestDistance = start;
        float bestDistanceSquared = (std::numeric_limits<float>::max)();
        for (uint32_t i = 0; i <= samples; ++i) {
            const float distance = gRayCache.scopeDepth > 0 ? distances[i] :
                start + span * static_cast<float>(i) / static_cast<float>(samples);
            const ge3::Vector3 position = gRayCache.scopeDepth > 0 ? positions[i] :
                EvaluateTerrainRail(rail, distance).position;
            const float candidate = LengthSquared(Subtract(world, position));
            if (candidate < bestDistanceSquared) {
                bestDistanceSquared = candidate;
                bestDistance = distance;
            }
        }
        float window = span / static_cast<float>(samples);
        for (uint32_t iteration = 0; iteration < 5; ++iteration) {
            const float left = (std::max)(start, bestDistance - window);
            const float right = (std::min)(end, bestDistance + window);
            const float candidates[] = {left, (left + bestDistance) * 0.5f, bestDistance,
                (bestDistance + right) * 0.5f, right};
            for (float distance : candidates) {
                const float candidate = LengthSquared(
                    Subtract(world, EvaluateTerrainRail(rail, distance).position));
                if (candidate < bestDistanceSquared) {
                    bestDistanceSquared = candidate;
                    bestDistance = distance;
                }
            }
            window *= 0.5f;
        }
        const RailPathSample sample = EvaluateTerrainRail(rail, bestDistance);
        const ge3::Vector3 delta = Subtract(world, sample.position);
        return {bestDistance, Dot(delta, sample.right), Dot(delta, sample.up)};
    }
};

bool ComputeProceduralTerrain(
    const RailWorldRaycastInput& input,
    const ge3::Vector3& origin,
    const ge3::Vector3& direction,
    float maxDistance,
    float& outDistance,
    ge3::Vector3& outNormal) {
    if (!input.includeProceduralTerrain || input.terrainSettings == nullptr ||
        input.railPath == nullptr || input.railPath->Length() <= 0.0f) {
        return false;
    }
    const drone_perf::Scope profile(drone_perf::Stage::kProceduralRay);

    const float railEnd = (std::max)(input.railPath->Length() - 0.001f, 0.0f);
    const float searchMargin = maxDistance + 32.0f;
    const float searchStart = (std::clamp)(
        input.playerDistance - searchMargin, 0.0f, railEnd);
    const float searchEnd = (std::clamp)(
        input.playerDistance + searchMargin, searchStart, railEnd);
    const TerrainRailProjection projection(*input.railPath, searchStart, searchEnd);
    TerrainVolumeField field(
        *input.railPath,
        *input.terrainSettings,
        input.terrainEdits,
        input.terrainPreview);

    const uint32_t steps = (std::clamp)(
        static_cast<uint32_t>(std::ceil(maxDistance / 2.0f)), 24u, 128u);
    float previousDistance = 0.0f;
    TerrainLocalPoint previousLocal = projection.FindNearest(origin);
    float previousSdf = field.SampleLocal(
        previousLocal.distance, previousLocal.lateral, previousLocal.vertical).sdf;
    if (previousSdf >= 0.0f) {
        outDistance = 0.0f;
        outNormal = FaceAgainstRay(
            field.EstimateNormal(
                previousLocal.distance,
                previousLocal.lateral,
                previousLocal.vertical),
            direction);
        return true;
    }

    for (uint32_t index = 1; index <= steps; ++index) {
        const float distance = maxDistance * static_cast<float>(index) /
            static_cast<float>(steps);
        const ge3::Vector3 point = Add(origin, Scale(direction, distance));
        const TerrainLocalPoint local = projection.FindNearest(point);
        const float sdf = field.SampleLocal(
            local.distance, local.lateral, local.vertical).sdf;
        if (previousSdf < 0.0f && sdf >= 0.0f) {
            float low = previousDistance;
            float high = distance;
            TerrainLocalPoint hitLocal = local;
            for (uint32_t refinement = 0; refinement < 10; ++refinement) {
                const float middle = (low + high) * 0.5f;
                const ge3::Vector3 middlePoint = Add(origin, Scale(direction, middle));
                const TerrainLocalPoint middleLocal = projection.FindNearest(middlePoint);
                const float middleSdf = field.SampleLocal(
                    middleLocal.distance,
                    middleLocal.lateral,
                    middleLocal.vertical).sdf;
                if (middleSdf < 0.0f) {
                    low = middle;
                } else {
                    high = middle;
                    hitLocal = middleLocal;
                }
            }
            outDistance = (low + high) * 0.5f;
            outNormal = FaceAgainstRay(
                field.EstimateNormal(
                    hitLocal.distance,
                    hitLocal.lateral,
                    hitLocal.vertical),
                direction);
            return true;
        }
        previousDistance = distance;
        previousSdf = sdf;
    }
    return false;
}

bool RayReferenceTerrain(
    const RailWorldRaycastInput& input,
    const ge3::Vector3& origin, const ge3::Vector3& direction, float maxDistance,
    float& outDistance, ge3::Vector3& outNormal) {
    if (!input.includeProceduralTerrain || input.terrainSettings == nullptr ||
        input.railPath == nullptr || input.railPath->Length() <= 0.0f) return false;
    if (gRayCache.scopeDepth == 0) {
        return ComputeProceduralTerrain(input, origin, direction, maxDistance, outDistance, outNormal);
    }
    gRayCache.Prepare(input);
    for (const auto& result : gRayCache.terrainResults) {
        if (SameVector(origin, result.origin) && SameVector(direction, result.direction) &&
            maxDistance == result.maxDistance && input.playerDistance == result.playerDistance) {
            ++gRayCache.stats.terrainResultHits;
            drone_perf::FrameProfile::CountTerrainRayCacheHit();
            outDistance = result.hitDistance;
            outNormal = result.normal;
            return result.hit;
        }
    }
    TerrainRayResult result{};
    result.origin = origin;
    result.direction = direction;
    result.maxDistance = maxDistance;
    result.playerDistance = input.playerDistance;
    result.hit = ComputeProceduralTerrain(input, origin, direction, maxDistance,
        result.hitDistance, result.normal);
    outDistance = result.hitDistance;
    outNormal = result.normal;
    if (gRayCache.terrainResults.size() >= 512) gRayCache.terrainResults.clear();
    gRayCache.terrainResults.push_back(result);
    return result.hit;
}

TerrainRaycastMode RuntimeTerrainMode(TerrainRaycastMode requested) {
    static const TerrainRaycastMode sOverrideMode = [] {
        char value[32]{}; size_t size=0;
        if (getenv_s(&size,value,sizeof(value),"CG4_TERRAIN_RAY_MODE") == 0) {
            if (std::strcmp(value,"reference")==0) return TerrainRaycastMode::kReference;
            if (std::strcmp(value,"compare")==0) return TerrainRaycastMode::kCompare;
        }
        return TerrainRaycastMode::kHybrid;
    }();
    // An explicit reference/compare query remains deterministic in validation.
    return requested==TerrainRaycastMode::kHybrid ? sOverrideMode : requested;
}

bool RayProceduralTerrain(
    const RailWorldRaycastInput& input,
    const ge3::Vector3& origin,const ge3::Vector3& direction,float maxDistance,
    const RailAimHit& nearestActor,float& outDistance,ge3::Vector3& outNormal) {
    if (!input.includeProceduralTerrain || !input.terrainSettings || !input.railPath ||
        input.railPath->Length()<=0) return false;
    const auto mode=RuntimeTerrainMode(input.terrainMode);
    const auto* world=input.terrainCollision?input.terrainCollision:gTerrainCollision;
    const auto reference=[&]() {
        ++gRayCache.stats.referenceFallbacks;
        drone_perf::FrameProfile::CountTerrainReferenceFallback();
        return RayReferenceTerrain(input,origin,direction,maxDistance,outDistance,outNormal);
    };
    if (mode==TerrainRaycastMode::kReference || !world ||
        !world->Matches(*input.railPath,*input.terrainSettings,input.terrainEdits,input.terrainPreview))
        return reference();
    if (gRayCache.scopeDepth>0) gRayCache.Prepare(input);
    const float end=(std::max)(input.railPath->Length()-0.001f,0.0f);
    const float start=(std::clamp)(input.playerDistance-maxDistance-32.0f,0.0f,end);
    const float finish=(std::clamp)(input.playerDistance+maxDistance+32.0f,start,end);
    TerrainCollisionWorld::Hit accelerated{};
    {
        const drone_perf::Scope profile(drone_perf::Stage::kTerrainBvh);
        accelerated=world->Query(origin,direction,maxDistance,start,finish);
    }
    if (!accelerated.available) return reference();
    ++gRayCache.stats.bvhQueries;
    drone_perf::FrameProfile::RecordTerrainBvhQuery(accelerated.nodesVisited, accelerated.trianglesTested);
    // A triangle surface alone cannot distinguish a ray starting in solid rock.
    // Preserve the reference's origin-in-solid rule. This is one SDF sample,
    // shared for identical origins/windows, rather than a full ray march.
    TerrainOriginResult originResult{}; bool found=false;
    if (gRayCache.scopeDepth>0) for (const auto& item:gRayCache.origins) {
        if (SameVector(item.origin,origin) && item.searchStart==start && item.searchEnd==finish) {
            originResult=item; found=true; break;
        }
    }
    TerrainVolumeField field(*input.railPath,*input.terrainSettings,input.terrainEdits,input.terrainPreview);
    const TerrainRailProjection projection(*input.railPath,start,finish);
    if (!found) {
        originResult.origin=origin; originResult.searchStart=start; originResult.searchEnd=finish;
        originResult.local=projection.FindNearest(origin);
        originResult.sdf=field.SampleLocal(originResult.local.distance,
            originResult.local.lateral,originResult.local.vertical).sdf;
        if (gRayCache.scopeDepth>0) {
            if (gRayCache.origins.size()>=128) gRayCache.origins.clear();
            gRayCache.origins.push_back(originResult);
        }
    }
    if (originResult.sdf>=0.0f) {
        accelerated.hit=true; accelerated.distance=0.0f;
        accelerated.normal=FaceAgainstRay(field.EstimateNormal(originResult.local.distance,
            originResult.local.lateral,originResult.local.vertical),direction);
    }
    // The authoritative SDF extends the terminal cross-section indefinitely;
    // uncapped collision triangles intentionally do not introduce a fake wall.
    // Queries beyond a course endpoint must therefore use the reference.
    const TerrainLocalPoint targetLocal=projection.FindNearest(Add(origin,Scale(direction,maxDistance)));
    const auto endpointOutside=[&](const TerrainLocalPoint& local,const ge3::Vector3& position) {
        if (local.distance>0.05f && local.distance<end-0.05f) return false;
        const auto sample=EvaluateTerrainRail(*input.railPath,local.distance);
        const float along=Dot(Subtract(position,sample.position),sample.tangent);
        return (local.distance<=0.05f && along< -0.01f) || (local.distance>=end-0.05f && along>0.01f);
    };
    if (endpointOutside(originResult.local,origin) ||
        endpointOutside(targetLocal,Add(origin,Scale(direction,maxDistance)))) return reference();

    if (mode==TerrainRaycastMode::kCompare) {
        const bool oldHit=RayReferenceTerrain(input,origin,direction,maxDistance,outDistance,outNormal);
        ++gRayCache.stats.comparisonQueries;
        if (oldHit!=accelerated.hit) ++gRayCache.stats.comparisonHitMismatches;
        if (oldHit && accelerated.hit) {
            const double error=std::abs(static_cast<double>(outDistance)-accelerated.distance);
            gRayCache.stats.comparisonMaximumDistanceError=(std::max)(gRayCache.stats.comparisonMaximumDistanceError,error);
            if (error>0.75) ++gRayCache.stats.comparisonDistanceMismatches;
        }
        const auto& comparison = gRayCache.stats;
        drone_perf::FrameProfile::RecordTerrainComparison(comparison.comparisonQueries,
            comparison.comparisonHitMismatches, comparison.comparisonDistanceMismatches,
            comparison.comparisonMaximumDistanceError);
        return oldHit;
    }
    // Preserve precise weapon impact points with the reference when terrain
    // would be the actual target. Visibility rays only need reliable ordering.
    // Near an actor/ray endpoint, approximation could change that ordering.
    constexpr float kOrderingMargin=1.5f;
    const float targetDistance=nearestActor.hit?nearestActor.distance:maxDistance;
    if (std::abs(originResult.sdf)<0.025f ||
        (accelerated.hit && (std::abs(accelerated.distance-targetDistance)<=kOrderingMargin ||
            (!input.includeVisualColumns && accelerated.distance<=targetDistance+kOrderingMargin))))
        return reference();
    if (!accelerated.hit && accelerated.nearSurface) return reference();
    if (accelerated.hit && accelerated.distance>0.0f) {
        const auto local=projection.FindNearest(Add(origin,Scale(direction,accelerated.distance)));
        // A coarse triangle on a steep edited/noisy surface may not lie close
        // enough to the analytic contour. Only such hits require a full march.
        if (std::abs(field.SampleLocal(local.distance,local.lateral,local.vertical).sdf)>0.01f)
            return reference();
    }
    // If the endpoint lies in solid terrain but triangles reported a miss,
    // retain the analytic rule rather than allowing a wall-crossing shot.
    if (!accelerated.hit && field.SampleLocal(targetLocal.distance,
        targetLocal.lateral,targetLocal.vertical).sdf>= -0.025f) return reference();
    outDistance=accelerated.distance; outNormal=accelerated.normal;
    return accelerated.hit;
}

std::int32_t HitPriority(RailAimHitKind kind) {
    switch (kind) {
    case RailAimHitKind::kProceduralTerrain: return 5;
    case RailAimHitKind::kTerrainPlacement: return 4;
    case RailAimHitKind::kObstacle: return 3;
    case RailAimHitKind::kEnemy: return 2;
    case RailAimHitKind::kNone: return 0;
    }
    return 0;
}

void ConsiderHit(
    RailAimHit& best,
    RailAimHitKind kind,
    float distance,
    const ge3::Vector3& origin,
    const ge3::Vector3& direction,
    const ge3::Vector3& normal,
    uint32_t actorId,
    uint32_t sourceIndex) {
    if (!Finite(distance) || distance < 0.0f ||
        (best.hit && distance > best.distance + kTieEpsilon)) {
        return;
    }
    if (best.hit && std::abs(distance - best.distance) <= kTieEpsilon &&
        HitPriority(kind) <= HitPriority(best.kind)) {
        return;
    }
    best.hit = true;
    best.kind = kind;
    best.distance = distance;
    best.position = Add(origin, Scale(direction, distance));
    best.normal = FaceAgainstRay(normal, direction);
    best.actorId = actorId;
    best.sourceIndex = sourceIndex;
}
} // namespace

RailWorldRaycast::FrameCacheScope::FrameCacheScope(const TerrainCollisionWorld* terrainCollision) {
    if (gRayCache.scopeDepth == 0) gRayCache.BeginFrame();
    previousCollision_=gTerrainCollision;
    if (terrainCollision) gTerrainCollision=terrainCollision;
    ++gRayCache.scopeDepth;
}

RailWorldRaycast::FrameCacheScope::~FrameCacheScope() {
    gTerrainCollision=previousCollision_;
    --gRayCache.scopeDepth;
}

RailWorldRaycast::FrameCacheStats RailWorldRaycast::CacheStats() {
    return gRayCache.stats;
}

RailAimHit RailWorldRaycast::Query(const RailWorldRaycastInput& input) {
    const drone_perf::Scope profile(drone_perf::Stage::kWorldRay);
    RailAimHit best{};
    if (input.aim == nullptr || !input.aim->valid || input.railPath == nullptr ||
        input.railPath->Length() <= 0.0f || !Finite(input.aim->worldRayOrigin) ||
        !Finite(input.aim->worldRayDirection) || !Finite(input.aim->maxDistance) ||
        input.aim->maxDistance <= 0.0f) {
        return best;
    }

    const ge3::Vector3 origin = input.aim->worldRayOrigin;
    const ge3::Vector3 direction = NormalizeOr(input.aim->worldRayDirection, {});
    if (LengthSquared(direction) <= kEpsilon * kEpsilon) {
        return best;
    }
    const float maxDistance = input.aim->maxDistance;
    const float padding = (std::max)(input.collisionPadding, 0.0f);

    if (input.spawnRuntime != nullptr) {
        for (const CourseEnemyActor& enemy : input.spawnRuntime->Enemies()) {
            if (enemy.desc.hitPoints <= 0.0f ||
                (enemy.combatState.initialized &&
                 !enemy.combatState.canBeTargeted) ||
                (enemy.entranceExitState.initialized &&
                 !enemy.entranceExitState.targetable)) {
                continue;
            }
            const float railDistance = enemy.desc.spawnDistance + enemy.desc.distanceOffset;
            if(enemy.energyShield.Active(enemy.desc.energyShield) && enemy.weaponMount.ready) {
                const auto shield=EnemyEnergyShield::Intersect(enemy.weaponMount.dronePose,origin,direction,maxDistance);
                if(shield.hit)ConsiderHit(best,RailAimHitKind::kEnemy,shield.distance,origin,direction,
                    shield.normal,enemy.actorId,UINT32_MAX);
            }
            const ge3::Vector3 center = enemy.desc.actorAssetId == RailCavernResonance::kActorAsset
                ? RailCavernResonance::WeakPointCenter(enemy, *input.railPath)
                : ResolveRailLocal(
                *input.railPath,
                railDistance,
                enemy.desc.lateralOffset,
                enemy.desc.verticalOffset);
            float distance = 0.0f;
            ge3::Vector3 normal{};
            const bool sensor=enemy.veilSensorExposed && enemy.veilSensorHitPoints>0;
            if (sensor && enemy.weaponMount.ready) {
                const auto& pose=enemy.weaponMount.dronePose;
                const float radius=.37f*(std::max)({pose.scale.x,pose.scale.y,pose.scale.z});
                const auto subsystemCenter=VeilSensorWorldCenter(pose);
                if (RaySphere(origin,direction,maxDistance,subsystemCenter,radius,distance,normal))
                    ConsiderHit(best,RailAimHitKind::kEnemy,distance,origin,direction,normal,
                        enemy.actorId,kVeilSensorHitSource);
            }
            if (RaySphere(
                    origin,
                    direction,
                    maxDistance,
                    center,
                    (std::max)(enemy.desc.radius + padding, 0.01f),
                    distance,
                    normal)) {
                ConsiderHit(
                    best,
                    RailAimHitKind::kEnemy,
                    distance,
                    origin,
                    direction,
                    normal,
                    enemy.actorId,
                    UINT32_MAX);
            }
        }

        for (const CourseObstacleActor& obstacle : input.spawnRuntime->Obstacles()) {
            const bool slab=RailRouteHazards::IsSlab(obstacle);
            if (slab ? obstacle.age>=RailRouteHazards::kGroundImpact : obstacle.desc.hitPoints<=0.0f) {
                continue;
            }
            auto rail=ge3::Vector3{obstacle.desc.lateralOffset,obstacle.desc.verticalOffset,
                obstacle.desc.spawnDistance+obstacle.desc.distanceOffset};
            float roll=0;
            if(slab) {
                const auto pose=RailRouteHazards::VisibleStone(obstacle,obstacle.age);
                rail=pose.rail;
                roll=pose.roll;
            }
            const float railDistance=rail.z;
            const RailPathSample sample = input.railPath->Evaluate(railDistance);
            const ge3::Vector3 center = ResolveRailLocal(
                *input.railPath,
                railDistance,
                rail.x,
                rail.y);
            auto rotation=RotationFromRailTangent(sample.tangent);
            rotation.z+=roll;
            const std::array<ge3::Vector3, 3> axes = AxesFromEuler(
                rotation);
            const ge3::Vector3 halfExtents{
                obstacle.desc.halfExtents.x + padding,
                obstacle.desc.halfExtents.y + padding,
                obstacle.desc.halfExtents.z + padding};
            float distance = 0.0f;
            ge3::Vector3 normal{};
            if (RayObb(
                    origin,
                    direction,
                    maxDistance,
                    center,
                    axes,
                    halfExtents,
                    distance,
                    normal)) {
                ConsiderHit(
                    best,
                    RailAimHitKind::kObstacle,
                    distance,
                    origin,
                    direction,
                    normal,
                    obstacle.actorId,
                    UINT32_MAX);
            }
        }
    }

    if (input.course != nullptr) {
        for (uint32_t index = 0;
             index < static_cast<uint32_t>(input.course->terrainPlacements.size());
             ++index) {
            const CourseTerrainPlacement& placement =
                input.course->terrainPlacements[index];
            const float defaultBehind = placement.layer == CourseTerrainLayer::kGameplayCollision
                ? 70.0f : (placement.layer == CourseTerrainLayer::kVistaBackground ? 420.0f : 180.0f);
            const float defaultAhead = placement.layer == CourseTerrainLayer::kGameplayCollision
                ? 220.0f : (placement.layer == CourseTerrainLayer::kVistaBackground ? 760.0f : 360.0f);
            const float behind = placement.cullBehindDistance >= 0.0f
                ? placement.cullBehindDistance : defaultBehind;
            const float ahead = placement.cullAheadDistance >= 0.0f
                ? placement.cullAheadDistance : defaultAhead;
            const float presentationDelta = placement.distance - input.playerDistance;
            const bool visualColumn = input.includeVisualColumns &&
                placement.meshId == "root_spire_column" &&
                presentationDelta >= -behind && presentationDelta <= ahead;
            if (!visualColumn &&
                (placement.layer != CourseTerrainLayer::kGameplayCollision ||
                 placement.collisionMode == CourseTerrainCollisionMode::kNone)) {
                continue;
            }
            const float railDistance = placement.distance + placement.forwardOffset;
            const RailPathSample sample = input.railPath->Evaluate(railDistance);
            const ge3::Vector3 center = ResolveRailLocal(
                *input.railPath,
                railDistance,
                placement.lateralOffset,
                placement.verticalOffset);
            const ge3::Vector3 railRotation = RotationFromRailTangent(sample.tangent);
            const std::array<ge3::Vector3, 3> axes = AxesFromEuler({
                railRotation.x + placement.rotation.x,
                railRotation.y + placement.rotation.y,
                railRotation.z + placement.rotation.z});
            const ge3::Vector3 halfExtents{
                std::abs(placement.scale.x) + padding,
                std::abs(placement.scale.y) + padding,
                std::abs(placement.scale.z) + padding};
            float distance = 0.0f;
            ge3::Vector3 normal{};
            if (RayObb(
                    origin,
                    direction,
                    maxDistance,
                    center,
                    axes,
                    halfExtents,
                    distance,
                    normal)) {
                ConsiderHit(
                    best,
                    RailAimHitKind::kTerrainPlacement,
                    distance,
                    origin,
                    direction,
                    normal,
                    0,
                    index);
            }
        }
    }

    float terrainDistance = 0.0f;
    ge3::Vector3 terrainNormal{};
    if (RayProceduralTerrain(
            input,
            origin,
            direction,
            maxDistance,
            best,
            terrainDistance,
            terrainNormal)) {
        ConsiderHit(
            best,
            RailAimHitKind::kProceduralTerrain,
            terrainDistance,
            origin,
            direction,
            terrainNormal,
            0,
            UINT32_MAX);
    }
    return best;
}
