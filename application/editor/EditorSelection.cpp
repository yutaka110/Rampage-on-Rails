#include "EditorSelection.h"

#include <algorithm>
#include <sstream>
#include <utility>

namespace editor {

bool EditorObjectHandle::SameObject(const EditorObjectHandle& other) const {
    if (domain != other.domain) {
        return false;
    }
    if (!stableId.empty() || !other.stableId.empty()) {
        return stableId == other.stableId;
    }
    return localIndex == other.localIndex && generation == other.generation;
}

void EditorSelection::Clear() {
    if (handles_.empty()) {
        return;
    }
    handles_.clear();
    Touch();
}

void EditorSelection::SetPrimary(EditorObjectHandle handle) {
    if (handles_.size() == 1 && handles_.front().SameObject(handle)) {
        handles_.front() = std::move(handle);
        return;
    }

    handles_.clear();
    handles_.push_back(std::move(handle));
    Touch();
}

void EditorSelection::Add(EditorObjectHandle handle) {
    const auto found = std::find_if(
        handles_.begin(),
        handles_.end(),
        [&handle](const EditorObjectHandle& current) {
            return current.SameObject(handle);
        });

    if (found != handles_.end()) {
        *found = std::move(handle);
        return;
    }

    handles_.push_back(std::move(handle));
    Touch();
}

void EditorSelection::Remove(const EditorObjectHandle& handle) {
    const auto found = std::find_if(
        handles_.begin(), handles_.end(),
        [&handle](const EditorObjectHandle& current) { return current.SameObject(handle); });
    if (found == handles_.end()) return;
    handles_.erase(found);
    Touch();
}

void EditorSelection::Toggle(EditorObjectHandle handle) {
    if (Contains(handle)) {
        Remove(handle);
    } else {
        Add(std::move(handle));
    }
}

void EditorSelection::Set(std::vector<EditorObjectHandle> handles) {
    bool same = handles_.size() == handles.size();
    if (same) {
        for (std::size_t index = 0; index < handles.size(); ++index) {
            if (!handles_[index].SameObject(handles[index])) {
                same = false;
                break;
            }
        }
    }

    handles_ = std::move(handles);
    if (!same) {
        Touch();
    }
}

const EditorObjectHandle* EditorSelection::Primary() const {
    return handles_.empty() ? nullptr : &handles_.front();
}

bool EditorSelection::Contains(const EditorObjectHandle& handle) const {
    return std::any_of(
        handles_.begin(),
        handles_.end(),
        [&handle](const EditorObjectHandle& current) {
            return current.SameObject(handle);
        });
}

void EditorSelection::Touch() {
    ++revision_;
}

const char* ToString(EditorDomainId domain) {
    switch (domain) {
    case EditorDomainId::kUnknown:
        return "Unknown";
    case EditorDomainId::kAsset:
        return "Asset";
    case EditorDomainId::kVfxEffectAsset:
        return "VFX Effect Asset";
    case EditorDomainId::kVfxEffectInstance:
        return "VFX Effect Instance";
    case EditorDomainId::kCourseTerrainPlacement:
        return "Course Terrain";
    case EditorDomainId::kCourseRockCluster:
        return "Course Rock Cluster";
    case EditorDomainId::kCourseCameraKey:
        return "Course Camera Key";
    case EditorDomainId::kCourseEventMarker:
        return "Course Event";
    case EditorDomainId::kCourseTerrainMaterialPreset:
        return "Course Terrain Material";
    case EditorDomainId::kTerrainGeneration:
        return "Terrain Generation";
    case EditorDomainId::kPostProcessPass:
        return "Post Process Pass";
    case EditorDomainId::kRenderPreset:
        return "Render Preset";
    case EditorDomainId::kCameraRig:
        return "Camera Rig";
    case EditorDomainId::kGameplayTuning:
        return "Gameplay Tuning";
    case EditorDomainId::kRenderGraphPass:
        return "RenderGraph Pass";
    case EditorDomainId::kSceneEntity:
        return "Scene Entity";
    case EditorDomainId::kSequencerKey:
        return "Sequencer Key";
    case EditorDomainId::kMaterialGraphNode:
        return "Material Graph Node";
    case EditorDomainId::kVfxGraphNode:
        return "VFX Graph Node";
    case EditorDomainId::kAnimationStateMachineNode:
        return "Animation State Machine Node";
    case EditorDomainId::kGameplayVisualScriptNode:
        return "Gameplay Visual Script Node";
    case EditorDomainId::kAiAuthoringNode:
        return "AI Authoring Node";
    case EditorDomainId::kNavigationAuthoring:
        return "Navigation Authoring";
    case EditorDomainId::kCourseEnemyPlacement:
        return "Course Enemy Placement";
    case EditorDomainId::kCourseRailControlPoint:
        return "Course Rail Control Point";
    case EditorDomainId::kCourseRailSegment:
        return "Course Rail Segment";
    case EditorDomainId::kCourseWaveDefinition:
        return "Course Wave";
    }
    return "Unknown";
}

std::string BuildStableIndexedId(std::string_view prefix, uint64_t index) {
    std::ostringstream stream;
    stream << prefix << ':' << index;
    return stream.str();
}

} // namespace editor
