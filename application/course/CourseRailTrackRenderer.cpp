#include "CourseRailTrackRenderer.h"

#include "utils/dx12/BufferHelper.h"
#include "../CaveSubjectMaterial.h"

#include <algorithm>
#include <cmath>

bool CourseRailTrackRenderer::Initialize(
    Microsoft::WRL::ComPtr<ID3D12Device> device,
    size_t capacity) {
    if (device == nullptr || capacity < 4) return false;
    items_.clear();
    items_.resize(capacity);
    for (CourseMeshRenderItem& item : items_) {
        item.transformResource = ge3::graphics::CreateBufferResource(device, sizeof(ge3::TransformationMatrix));
        item.materialResource = ge3::graphics::CreateBufferResource(device, sizeof(ge3::Material));
        if (item.transformResource == nullptr || item.materialResource == nullptr) return false;
        item.transformResource->Map(
            0, nullptr, reinterpret_cast<void**>(&item.transformData));
        item.materialResource->Map(
            0, nullptr, reinterpret_cast<void**>(&item.materialData));
        if (item.transformData == nullptr || item.materialData == nullptr) return false;
        item.transformData->wvp = ge3::MakeIdentity4x4();
        item.transformData->world = ge3::MakeIdentity4x4();
        item.transformData->worldInverseTranspose = ge3::MakeIdentity4x4();
        *item.materialData = {};
        item.materialData->color = {1.0f, 1.0f, 1.0f, 1.0f};
        item.materialData->enableLighting = true;
        item.materialData->shininess = 18.0f;
        item.materialData->environmentCoefficient = 0.24f;
        item.materialData->specularMode = 1;
        item.materialData->uvTransform = ge3::MakeIdentity4x4();
    }
    Reset();
    return true;
}

void CourseRailTrackRenderer::Reset() {
    visibleCount_ = 0;
    stats_ = {};
    for (CourseMeshRenderItem& item : items_) {
        item.visible = false;
        item.useMaterialOverride = false;
        item.name.clear();
        item.meshId.clear();
    }
}

void CourseRailTrackRenderer::Sync(
    const CourseRailTrackMeshBakeResult& baked,
    float currentDistance,
    const RailVehicleWheelContactPresentationFrame* wheels,
    std::span<const CourseMeshModelBinding> models,
    const ge3::Matrix4x4& viewMatrix,
    const ge3::Matrix4x4& projMatrix,const RailVehicleRenderFrame* detachedPanel,
    std::span<const RailVehicleRenderFrame> fractures,const RailVehicleRideArc* gap) {
    Reset();
    stats_.revision = ++revision_;
    stats_.sourceValid = baked.valid;
    stats_.sourceBakeRevision = baked.revision;
    stats_.sourceWheelRevision = wheels != nullptr ? wheels->revision : 0;
    if (models.empty()) return;
    const ge3::Matrix4x4 viewProjection = ge3::Multiply(viewMatrix, projMatrix);

    if (baked.valid && baked.definition.enabled) {
        const float minimumDistance = currentDistance - baked.definition.renderBehindDistance;
        const float maximumDistance = currentDistance + baked.definition.renderAheadDistance;
        auto found = std::lower_bound(
            baked.instances.begin(), baked.instances.end(), minimumDistance,
            [](const CourseRailTrackBakedInstance& item, float distance) {
                return item.endDistance < distance;
            });
        const size_t reserved=(wheels && wheels->valid?4u:0u)+(detachedPanel && detachedPanel->visible?1u:0u)+
            std::count_if(fractures.begin(),fractures.end(),[](const auto& part){return part.visible;});
        const size_t staticBudget=items_.size()-(std::min)(reserved,items_.size());
        for (; found != baked.instances.end() &&
               found->startDistance <= maximumDistance; ++found) {
            if(gap && found->endDistance>gap->start && found->startDistance<gap->Landing())continue;
            const float delta = std::abs(found->startDistance-currentDistance);
            const bool detailedPart =
                found->part == CourseRailTrackMeshPart::kSleeper ||
                found->part == CourseRailTrackMeshPart::kLeftSupport ||
                found->part == CourseRailTrackMeshPart::kRightSupport;
            if (detailedPart && delta > baked.definition.nearDetailDistance &&
                found->detailOrdinal % baked.definition.farDetailStride != 0) {
                ++stats_.lodCulledInstances;
                continue;
            }
            if (visibleCount_ >= staticBudget ||
                visibleCount_ >= baked.definition.maximumVisibleInstances) {
                ++stats_.capacityCulledInstances;
                continue;
            }
            const uint32_t modelIndex = ResolveModelIndex(
                models, found->meshId, "course_rail.track_unit");
            const CourseMeshModelBinding& model = models[modelIndex];
            if (!model.loaded) continue;
            CourseMeshRenderItem* item = AllocateItem();
            if (item == nullptr) {
                ++stats_.capacityCulledInstances;
                continue;
            }
            item->kind = found->part == CourseRailTrackMeshPart::kSleeper
                ? CourseMeshRenderKind::kTrackSleeper
                : (found->part == CourseRailTrackMeshPart::kLeftSupport ||
                   found->part == CourseRailTrackMeshPart::kRightSupport)
                    ? CourseMeshRenderKind::kTrackSupport
                    : CourseMeshRenderKind::kTrackRail;
            item->name = "course_track";
            item->meshId = found->meshId;
            item->modelIndex = modelIndex;
            item->sortDistance = found->startDistance;
            item->visible = true;
            WriteItem(*item, model, found->worldMatrix, viewProjection, found->color);
            *item->materialData = WithContinuousRailLighting(*item->materialData,
                found->worldMatrix, found->startDistance, found->endDistance);
            if (item->kind == CourseMeshRenderKind::kTrackRail)
                ++stats_.visibleRailInstances;
            else if (item->kind == CourseMeshRenderKind::kTrackSleeper)
                ++stats_.visibleSleeperInstances;
            else
                ++stats_.visibleSupportInstances;
        }
    }

    // Wheels are presentation-critical and therefore consume the reserved tail
    // of the fixed queue even if static track detail reached its authored budget.
    if (wheels != nullptr && wheels->valid) {
        for (const RailVehicleWheelContactVisual& wheel : wheels->wheels) {
            if (!wheel.visible || visibleCount_ >= items_.size()) continue;
            const uint32_t modelIndex = ResolveModelIndex(
                models, wheel.meshId, "course_rail.wheel_proxy");
            const CourseMeshModelBinding& model = models[modelIndex];
            if (!model.loaded) continue;
            CourseMeshRenderItem* item = AllocateItem();
            if (item == nullptr) break;
            item->kind = CourseMeshRenderKind::kVehicleWheel;
            item->name = "rail_vehicle_wheel";
            item->meshId = wheel.meshId;
            item->modelIndex = modelIndex;
            item->visible = true;
            WriteItem(*item, model, wheel.worldMatrix, viewProjection, wheel.color);
            ++stats_.visibleWheelInstances;
        }
    }
    if(detachedPanel) AppendVehiclePart(*detachedPanel,models,viewMatrix,projMatrix);
    for(const auto& part:fractures) {
        const RailVehicleWheelContactVisual* sourceWheel=nullptr;
        if(wheels && wheels->valid) for(const auto& wheel:wheels->wheels)
            if(wheel.meshId==part.meshId) {sourceWheel=&wheel;break;}
        AppendVehiclePart(part,models,viewMatrix,projMatrix,sourceWheel);
    }
}

CourseMeshRenderItem* CourseRailTrackRenderer::AllocateItem() {
    if (visibleCount_ >= items_.size()) return nullptr;
    CourseMeshRenderItem& item = items_[visibleCount_++];
    item.visible = false;
    item.useMaterialOverride = false;
    return &item;
}

void CourseRailTrackRenderer::AppendVehiclePart(const RailVehicleRenderFrame& frame,
    std::span<const CourseMeshModelBinding> models,const ge3::Matrix4x4& view,const ge3::Matrix4x4& projection,const RailVehicleWheelContactVisual* wheel) {
    if(!frame.visible || models.empty()) return;
    const auto found=std::find_if(models.begin(),models.end(),[&](const auto& model){return model.loaded && model.name==frame.meshId;});
    if(found==models.end()) return;
    auto* item=AllocateItem();if(!item) return;
    item->kind=wheel?CourseMeshRenderKind::kVehicleWheel:CourseMeshRenderKind::kObstacle;
    item->name="rail_vehicle_fragment";item->meshId=frame.meshId;
    item->modelIndex=static_cast<uint32_t>(found-models.begin());item->visible=true;
    WriteItem(*item,*found,frame.worldMatrix,ge3::Multiply(view,projection),wheel?wheel->color:ge3::Vector4{1,1,1,1});
    // Solid body pieces retain their paint/trim; wheels keep their iron override.
    item->useMaterialOverride=wheel!=nullptr;
    if(wheel) ++stats_.visibleWheelInstances;
}

uint32_t CourseRailTrackRenderer::ResolveModelIndex(
    std::span<const CourseMeshModelBinding> models,
    const std::string& meshId,
    const char* fallbackName) const {
    for (uint32_t index = 0; index < models.size(); ++index)
        if (models[index].loaded && models[index].name == meshId) return index;
    for (uint32_t index = 0; fallbackName != nullptr && index < models.size(); ++index)
        if (models[index].loaded && models[index].name == fallbackName) return index;
    for (uint32_t index = 0; index < models.size(); ++index)
        if (models[index].loaded) return index;
    return 0;
}

void CourseRailTrackRenderer::WriteItem(
    CourseMeshRenderItem& item,
    const CourseMeshModelBinding& model,
    const ge3::Matrix4x4& authoredWorld,
    const ge3::Matrix4x4& viewProjection,
    const ge3::Vector4& color) {
    ge3::Matrix4x4 world = ge3::Multiply(model.rootLocal, authoredWorld);
    item.transformData->world = world;
    item.transformData->wvp = ge3::Multiply(world, viewProjection);
    item.transformData->worldInverseTranspose = ge3::Transpose(ge3::Inverse(world));
    // Reused slots may have held title-only shadow/iron material modes.
    // Restore the gameplay defaults before applying any per-frame overrides.
    *item.materialData = {};
    item.materialData->color = color;
    item.materialData->enableLighting = true;
    item.materialData->uvTransform = ge3::MakeIdentity4x4();
    item.materialData->environmentCoefficient = 0.24f;
    item.materialData->specularMode = 1;
    item.materialData->shininess = item.kind == CourseMeshRenderKind::kVehicleWheel ? 10.0f : 22.0f;
    const bool iron = item.kind == CourseMeshRenderKind::kTrackRail || item.kind == CourseMeshRenderKind::kVehicleWheel;
    const bool wheel = item.kind == CourseMeshRenderKind::kVehicleWheel;
    *item.materialData = WithCaveSurfaceLighting(*item.materialData, {color.x, color.y, color.z},
        iron ? 0.56f : 0.82f, iron ? 0.70f : 0.0f, wheel ? 0.62f : 0.90f);
    const auto profile = wheel ? CourseSurfaceProfile::kWheel :
        iron ? CourseSurfaceProfile::kRail : CourseSurfaceProfile::kSleeper;
    *item.materialData = WithCourseSurfaceProfile(*item.materialData,profile);
    if(wheel) {
        const auto axle=ge3::Normalize(ge3::Vector3{world.m[0][0],world.m[0][1],world.m[0][2]});
        item.materialData->padding2[13]=axle.x;
        item.materialData->padding2[14]=axle.y;
        item.materialData->padding2[15]=axle.z;
    }
    item.useMaterialOverride = true;
}
