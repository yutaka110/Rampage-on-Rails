#include "EditorTerrainBrushTools.h"

#include "EditorTerrainEditCommand.h"
#include "../EditorViewportOverlay.h"
#include "../tools/EditorPlacementQueryService.h"
#include "../world/EditorWorldObjectRecord.h"
#include "../../course/CourseAsset.h"
#include "../../terrain/TerrainGenerationSettings.h"
#include "../../terrain/TerrainVolumeField.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <sstream>
#include <utility>

namespace editor {
namespace {

constexpr uint32_t PackOverlayColor(
    uint8_t red, uint8_t green, uint8_t blue, uint8_t alpha) {
    return static_cast<uint32_t>(red) |
        (static_cast<uint32_t>(green) << 8u) |
        (static_cast<uint32_t>(blue) << 16u) |
        (static_cast<uint32_t>(alpha) << 24u);
}

constexpr uint32_t WithAlpha(uint32_t color, uint8_t alpha) {
    return (color & 0x00ffffffu) | (static_cast<uint32_t>(alpha) << 24u);
}

constexpr std::array<TerrainPaintLayerVisual, 4> kTerrainPaintLayerVisuals{{
    {0u, "Layer 0 - Cool Rock", PackOverlayColor(105, 145, 188, 255),
        PackOverlayColor(105, 145, 188, 52)},
    {1u, "Layer 1 - Neutral Rock", PackOverlayColor(174, 160, 139, 255),
        PackOverlayColor(174, 160, 139, 52)},
    {2u, "Layer 2 - Warm Rock", PackOverlayColor(221, 145, 68, 255),
        PackOverlayColor(221, 145, 68, 52)},
    {3u, "Layer 3 - Bright Accent", PackOverlayColor(246, 202, 94, 255),
        PackOverlayColor(246, 202, 94, 52)},
}};

std::string FormatFloat(float value) {
    std::ostringstream stream;
    stream << std::fixed << std::setprecision(3) << value;
    return stream.str();
}

bool ParseFloat(std::string_view text, float& value) {
    try {
        std::size_t consumed = 0;
        const float parsed = std::stof(std::string(text), &consumed);
        if (consumed != text.size() || !std::isfinite(parsed)) return false;
        value = parsed;
        return true;
    } catch (...) {
        return false;
    }
}

float SurfaceRadialDistance(
    const TerrainVolumeField& field,
    const RailPath& railPath,
    float distance,
    float angle) {
    const RailPathSample rail = railPath.Evaluate(distance);
    const ge3::Vector3 surface = field.SurfacePoint(distance, angle);
    const ge3::Vector3 delta{
        surface.x - rail.position.x,
        surface.y - rail.position.y,
        surface.z - rail.position.z};
    ge3::Vector3 radial{
        rail.right.x * std::cos(angle) + rail.up.x * std::sin(angle),
        rail.right.y * std::cos(angle) + rail.up.y * std::sin(angle),
        rail.right.z * std::cos(angle) + rail.up.z * std::sin(angle)};
    const float radialLength = std::sqrt(
        radial.x * radial.x + radial.y * radial.y + radial.z * radial.z);
    if (radialLength > 0.00001f) {
        radial.x /= radialLength;
        radial.y /= radialLength;
        radial.z /= radialLength;
    }
    return delta.x * radial.x + delta.y * radial.y + delta.z * radial.z;
}

TerrainEditEvaluation EvaluateCombined(
    const TerrainEditLayer& authored,
    const TerrainEditLayer& preview,
    float distance,
    float angle) {
    TerrainEditEvaluation result = authored.Evaluate(distance, angle);
    const TerrainEditEvaluation transient = preview.Evaluate(distance, angle);
    result.radialOffset += transient.radialOffset;
    for (uint32_t index = 0; index < 4u; ++index) {
        result.paintWeights[index] += transient.paintWeights[index];
    }
    return result;
}

class EditorTerrainBrushTool final : public IEditorInteractiveTool {
public:
    EditorTerrainBrushTool(
        EditorTerrainToolBinding* binding,
        TerrainEditOperation operation)
        : binding_(binding), operation_(operation) {}

    bool Activate(
        const EditorInteractiveToolEnvironment& environment,
        std::string& outError) override {
        if (binding_ == nullptr || binding_->course == nullptr ||
            binding_->runtimeTerrain == nullptr || binding_->surfaceQuery == nullptr ||
            !binding_->document.IsValid() || binding_->transactionTarget.stableId.empty()) {
            outError = "Terrain Brush services are unavailable.";
            return false;
        }
        if (environment.activeDocumentKey != binding_->document.Key()) {
            outError = "Terrain Brush requires the active Course document.";
            return false;
        }
        binding_->course->ApplyToRailPath(railPath_);
        if (railPath_.Length() <= 0.0f) {
            outError = "Terrain Brush requires a valid Course rail.";
            return false;
        }
        binding_->runtimeTerrain->previewEditLayer.Clear();
        coordinates_ = environment.coordinates;
        return true;
    }

    void Tick(
        const EditorInteractiveToolEnvironment& environment,
        const EditorInteractiveToolFrameInput& input) override {
        coordinates_ = environment.coordinates;
        hit_ = {};
        if (coordinates_ != nullptr && binding_ != nullptr) {
            hit_ = binding_->surfaceQuery->Query(
                *coordinates_, input.mouseX, input.mouseY,
                railPath_, binding_->runtimeTerrain->settings,
                &binding_->course->terrainEditLayer,
                &binding_->runtimeTerrain->previewEditLayer);
        }

        if (input.viewportPrimaryPressed && hit_.valid) {
            strokeGuid_ = GenerateEditorWorldGuid();
            stamps_.clear();
            sampledHits_.clear();
            smoothApplyCount_ = 0;
            brushSampler_.Begin(hit_.position, BrushSettings());
            flattenTarget_ = EvaluateCombined(
                binding_->course->terrainEditLayer,
                binding_->runtimeTerrain->previewEditLayer,
                hit_.railDistance, hit_.angle).radialOffset;
            AppendStamp(hit_);
        } else if (input.viewportPrimaryDown && hit_.valid && brushSampler_.Active()) {
            if (brushSampler_.Append(hit_.position, BrushSettings())) AppendStamp(hit_);
        }

        if (input.viewportPrimaryReleased && brushSampler_.Active()) {
            brushSampler_.End();
            acceptRequested_ = !stamps_.empty();
        }
    }

    EditorInteractiveToolAcceptResult BuildAccept(
        const EditorInteractiveToolEnvironment&) override {
        if (stamps_.empty() || binding_ == nullptr) {
            return EditorInteractiveToolAcceptResult::Failure(
                "Terrain stroke contains no valid surface samples.");
        }
        TerrainEditLayer beforeSnapshot = binding_->course->terrainEditLayer;
        TerrainEditLayer afterSnapshot = beforeSnapshot;
        std::string snapshotError;
        if (!afterSnapshot.ApplyStroke(stamps_, &snapshotError)) {
            return EditorInteractiveToolAcceptResult::Failure(
                snapshotError.empty()
                    ? "Terrain stroke snapshot could not be constructed."
                    : snapshotError);
        }
        const TerrainEditDirtyRegion dirty = afterSnapshot.DirtyRegionFor(stamps_);
        auto command = std::make_shared<EditorTerrainEditUndoCommand>(
            binding_->document.Key(),
            std::move(beforeSnapshot),
            std::move(afterSnapshot),
            dirty,
            stamps_);
        return EditorInteractiveToolAcceptResult::Commit(
            EditorInteractiveToolCommit{
                std::string(ToString(operation_)) + " Terrain Stroke",
                binding_->transactionTarget,
                std::move(command)},
            CommitMessage());
    }

    void Cancel(EditorInteractiveToolEndReason) override {
        ClearPreview();
        acceptRequested_ = false;
        stamps_.clear();
        sampledHits_.clear();
        smoothApplyCount_ = 0;
        brushSampler_.Cancel();
    }

    void OnAccepted() override {
        const TerrainEditDirtyRegion dirty =
            binding_->course->terrainEditLayer.DirtyRegionFor(stamps_);
        ClearPreview();
        if (binding_->onCommitted) {
            binding_->onCommitted(EditorTerrainCommitSummary{
                dirty, operation_, stamps_.size(), materialLayer_});
        }
        stamps_.clear();
        sampledHits_.clear();
        smoothApplyCount_ = 0;
        acceptRequested_ = false;
    }

    bool WantsAccept() const override { return acceptRequested_; }

    bool SetProperty(
        std::string_view name,
        std::string_view value,
        std::string& outError) override {
        if (name == "Invert") {
            invert_ = value == "true" || value == "1";
            return true;
        }
        float parsed = 0.0f;
        if (!ParseFloat(value, parsed)) {
            outError = "Terrain Brush property requires a finite numeric value.";
            return false;
        }
        if (name == "Radius") radius_ = (std::clamp)(parsed, 0.5f, 128.0f);
        else if (name == "Strength") strength_ = (std::clamp)(parsed, 0.01f, 16.0f);
        else if (name == "Hardness") hardness_ = (std::clamp)(parsed, 0.0f, 0.95f);
        else if (name == "Spacing") spacing_ = (std::clamp)(parsed, 0.05f, 64.0f);
        else if (name == "Material Layer") {
            materialLayer_ = static_cast<uint32_t>((std::clamp)(parsed, 0.0f, 3.0f));
        } else {
            outError = "Unknown Terrain Brush property.";
            return false;
        }
        return true;
    }

    void BuildViewportOverlay(EditorViewportOverlayService& overlay) const override {
        if (coordinates_ == nullptr) return;
        auto sink = overlay.Sink(EditorViewportOverlayLayerId::AuthoringHelpers);
        const TerrainPaintLayerVisual& layer = GetTerrainPaintLayerVisual(materialLayer_);
        const uint32_t color = operation_ == TerrainEditOperation::Paint
            ? layer.outlineColor : 0xff54e8ffu;
        const auto projectedBrushRadius = [&](const EditorTerrainSurfaceHit& hit) {
            const EditorViewportProjectedPoint center = coordinates_->ProjectWorld(hit.position);
            const RailPathSample rail = railPath_.Evaluate(hit.railDistance);
            const ge3::Vector3 edge{
                hit.position.x + rail.tangent.x * radius_,
                hit.position.y + rail.tangent.y * radius_,
                hit.position.z + rail.tangent.z * radius_};
            const EditorViewportProjectedPoint projectedEdge = coordinates_->ProjectWorld(edge);
            if (!center.valid || !projectedEdge.valid ||
                !center.render.valid || !projectedEdge.render.valid) {
                return 20.0f;
            }
            return (std::clamp)(
                std::hypot(
                    projectedEdge.render.x - center.render.x,
                    projectedEdge.render.y - center.render.y),
                8.0f,
                180.0f);
        };
        const auto drawHit = [&](const EditorTerrainSurfaceHit& hit, float radius, uint32_t value) {
            const EditorViewportProjectedPoint center = coordinates_->ProjectWorld(hit.position);
            if (!center.valid || !center.render.valid || !center.inDepth) return;
            sink.Circle(center.render.x, center.render.y, radius, value, 2.0f);
        };
        if (hit_.valid) {
            const EditorViewportProjectedPoint center = coordinates_->ProjectWorld(hit_.position);
            const float footprintRadius = projectedBrushRadius(hit_);
            if (operation_ == TerrainEditOperation::Paint &&
                center.valid && center.render.valid && center.inDepth) {
                sink.CircleFilled(
                    center.render.x, center.render.y, footprintRadius, layer.fillColor);
                sink.Circle(
                    center.render.x, center.render.y,
                    footprintRadius * hardness_, WithAlpha(layer.outlineColor, 180), 1.25f);
                EditorViewportOverlayItemOptions labelOptions{};
                labelOptions.background = true;
                labelOptions.priority = 200;
                sink.Label(
                    center.render.x + footprintRadius + 8.0f,
                    center.render.y - 10.0f,
                    layer.label,
                    layer.outlineColor,
                    labelOptions);
            }
            drawHit(hit_, footprintRadius, color);
        }
        for (const EditorTerrainSurfaceHit& sample : sampledHits_) {
            if (operation_ == TerrainEditOperation::Paint) {
                const EditorViewportProjectedPoint point = coordinates_->ProjectWorld(sample.position);
                if (point.valid && point.render.valid && point.inDepth) {
                    sink.CircleFilled(
                        point.render.x, point.render.y, 4.5f,
                        WithAlpha(layer.outlineColor, 210));
                }
            } else {
                drawHit(sample, 5.0f, 0xff7cff91u);
            }
        }
    }

    std::string ViewportHint() const override {
        if (coordinates_ != nullptr && !hit_.valid) {
            return std::string(ToString(operation_)) +
                " Terrain: " + ToString(hit_.failure);
        }
        std::string hint = std::string(ToString(operation_)) + " Terrain";
        if (operation_ == TerrainEditOperation::Paint) {
            hint += " [";
            hint += GetTerrainPaintLayerVisual(materialLayer_).label;
            hint += "]";
        }
        return hint +
            ": drag on a procedural surface; release commits one Transaction; Esc cancels";
    }

    std::vector<EditorInteractiveToolProperty> Properties() const override {
        std::vector<EditorInteractiveToolProperty> properties{
            {"Operation", ToString(operation_), "Non-destructive Terrain Edit Layer operation."},
            {"Radius", FormatFloat(radius_), "World-space brush radius.",
                EditorInteractiveToolPropertyEditKind::Float, 0.5f, 128.0f},
            {"Strength", FormatFloat(strength_), "Per-sample sculpt delta or paint weight.",
                EditorInteractiveToolPropertyEditKind::Float, 0.01f, 16.0f},
            {"Hardness", FormatFloat(hardness_), "Solid inner radius before smooth falloff.",
                EditorInteractiveToolPropertyEditKind::Float, 0.0f, 0.95f},
            {"Spacing", FormatFloat(spacing_), "Minimum world distance between samples.",
                EditorInteractiveToolPropertyEditKind::Float, 0.05f, 64.0f},
            {"Surface Hit", hit_.valid ? "Valid" : ToString(hit_.failure),
                "Current procedural Terrain ray-query result."},
            {"Stroke Active", brushSampler_.Active() ? "true" : "false",
                "Primary pointer capture and stroke sampling state."},
            {"Stroke Samples", std::to_string(stamps_.size()),
                "One bounded stroke creates one Transaction."}};
        if (operation_ == TerrainEditOperation::Smooth) {
            properties.push_back({
                "Smooth Apply Passes",
                std::to_string(smoothApplyCount_),
                "Each pass reads an immutable 3x3 source buffer and writes a separate destination."});
            properties.push_back({
                "Undo Snapshot",
                brushSampler_.Active() || !stamps_.empty() ? "Captured" : "Pending",
                "The full stroke commits one Before/After Terrain snapshot Transaction."});
        }
        if (operation_ == TerrainEditOperation::Sculpt) {
            properties.push_back({"Invert", invert_ ? "true" : "false",
                "Invert the signed radial sculpt direction.",
                EditorInteractiveToolPropertyEditKind::Boolean});
        }
        if (operation_ == TerrainEditOperation::Paint) {
            const TerrainPaintLayerVisual& layer = GetTerrainPaintLayerVisual(materialLayer_);
            EditorInteractiveToolProperty property{
                "Material Layer",
                std::to_string(materialLayer_),
                "Procedural material variation layer. The color matches the viewport brush preview.",
                EditorInteractiveToolPropertyEditKind::Choice,
                0.0f,
                3.0f};
            for (const TerrainPaintLayerVisual& choice : kTerrainPaintLayerVisuals) {
                property.choices.emplace_back(choice.label);
            }
            property.previewColor = layer.outlineColor;
            properties.push_back(std::move(property));
        }
        return properties;
    }

private:
    std::string CommitMessage() const {
        std::ostringstream message;
        message << ToString(operation_) << " Terrain stroke committed: "
                << stamps_.size() << " sample" << (stamps_.size() == 1 ? "" : "s");
        if (operation_ == TerrainEditOperation::Paint) {
            message << ", " << GetTerrainPaintLayerVisual(materialLayer_).label;
        }
        message << ". Undo available.";
        return message.str();
    }

    EditorBrushStrokeSettings BrushSettings() const {
        return EditorBrushStrokeSettings{spacing_, TerrainEditLayer::kMaxStrokeStamps};
    }

    float BuildSmoothCorrection(const EditorTerrainSurfaceHit& hit) {
        constexpr std::array<float, 9> kKernelWeights{
            1.0f, 2.0f, 1.0f,
            2.0f, 4.0f, 2.0f,
            1.0f, 2.0f, 1.0f};
        std::array<float, 9> source{};
        std::array<float, 9> destination{};
        const float distanceStep = radius_ * 0.5f;
        const float angleStep =
            radius_ * 0.5f / (std::max)(hit.surfaceRadius, 1.0f);
        const TerrainVolumeField sourceField(
            railPath_,
            binding_->runtimeTerrain->settings,
            &binding_->course->terrainEditLayer,
            &binding_->runtimeTerrain->previewEditLayer);

        std::size_t index = 0;
        for (int angleOffset = -1; angleOffset <= 1; ++angleOffset) {
            for (int distanceOffset = -1; distanceOffset <= 1; ++distanceOffset) {
                const float sampleDistance = (std::max)(
                    0.0f,
                    hit.railDistance +
                        static_cast<float>(distanceOffset) * distanceStep);
                const float sampleAngle =
                    hit.angle + static_cast<float>(angleOffset) * angleStep;
                source[index++] = SurfaceRadialDistance(
                    sourceField, railPath_, sampleDistance, sampleAngle);
            }
        }

        // Immutable source and independent destination mirror the Landscape
        // Smooth read/write split: no value written by this Apply pass can be
        // sampled again until the next pointer Apply.
        destination = source;
        float filtered = 0.0f;
        float weightSum = 0.0f;
        for (std::size_t sample = 0; sample < source.size(); ++sample) {
            filtered += source[sample] * kKernelWeights[sample];
            weightSum += kKernelWeights[sample];
        }
        filtered /= (std::max)(weightSum, 0.0001f);
        const auto bounds = std::minmax_element(source.begin(), source.end());
        destination[4] = (std::clamp)(
            std::lerp(
                source[4],
                filtered,
                (std::clamp)(strength_, 0.0f, 1.0f)),
            *bounds.first,
            *bounds.second);
        ++smoothApplyCount_;
        const float maxCorrection = (std::max)(0.25f, radius_ * 0.25f);
        return (std::clamp)(
            destination[4] - source[4],
            -maxCorrection,
            maxCorrection);
    }

    void AppendStamp(const EditorTerrainSurfaceHit& hit) {
        TerrainBrushStamp stamp{};
        stamp.strokeGuid = strokeGuid_;
        stamp.stampGuid = GenerateEditorWorldGuid();
        stamp.operation = operation_;
        stamp.distance = hit.railDistance;
        stamp.angle = hit.angle;
        stamp.radius = radius_;
        stamp.surfaceRadius = hit.surfaceRadius;
        stamp.hardness = hardness_;
        stamp.materialLayer = materialLayer_;
        const TerrainEditEvaluation current = EvaluateCombined(
            binding_->course->terrainEditLayer,
            binding_->runtimeTerrain->previewEditLayer,
            hit.railDistance, hit.angle);
        switch (operation_) {
        case TerrainEditOperation::Sculpt:
            stamp.strength = strength_ * (invert_ ? -1.0f : 1.0f);
            break;
        case TerrainEditOperation::Smooth: {
            stamp.strength = BuildSmoothCorrection(hit);
            break;
        }
        case TerrainEditOperation::Flatten:
            stamp.strength = (flattenTarget_ - current.radialOffset) *
                (std::clamp)(strength_, 0.0f, 1.0f);
            break;
        case TerrainEditOperation::Paint:
            stamp.strength = strength_;
            break;
        }
        stamps_.push_back(std::move(stamp));
        sampledHits_.push_back(hit);
        RebuildPreview();
    }

    void RebuildPreview() {
        TerrainEditLayer& preview = binding_->runtimeTerrain->previewEditLayer;
        preview.Clear();
        std::string ignored;
        preview.ApplyStroke(stamps_, &ignored);
        binding_->runtimeTerrain->lastEditDirtyRegion = preview.DirtyRegionFor(stamps_);
    }

    void ClearPreview() {
        if (binding_ == nullptr || binding_->runtimeTerrain == nullptr) return;
        binding_->runtimeTerrain->previewEditLayer.Clear();
        binding_->runtimeTerrain->lastEditDirtyRegion = {};
    }

    EditorTerrainToolBinding* binding_ = nullptr;
    TerrainEditOperation operation_ = TerrainEditOperation::Sculpt;
    RailPath railPath_{};
    EditorBrushStrokeSampler brushSampler_{};
    EditorTerrainSurfaceHit hit_{};
    std::vector<EditorTerrainSurfaceHit> sampledHits_;
    std::vector<TerrainBrushStamp> stamps_;
    const EditorViewportCoordinateService* coordinates_ = nullptr;
    std::string strokeGuid_;
    float radius_ = 8.0f;
    float strength_ = 1.0f;
    float hardness_ = 0.5f;
    float spacing_ = 2.0f;
    float flattenTarget_ = 0.0f;
    uint32_t materialLayer_ = 0;
    std::size_t smoothApplyCount_ = 0;
    bool invert_ = false;
    bool acceptRequested_ = false;
};

EditorInteractiveToolDescriptor MakeDescriptor(
    EditorTerrainToolBinding* binding,
    TerrainEditOperation operation,
    std::string id,
    std::string label,
    std::string shortcut,
    int sortOrder) {
    EditorInteractiveToolDescriptor descriptor{};
    descriptor.id = std::move(id);
    descriptor.modeId = "editor.mode.terrain";
    descriptor.label = std::move(label);
    descriptor.category = operation == TerrainEditOperation::Paint ? "Paint" : "Sculpt";
    descriptor.description = "Edit the procedural Course Terrain through a bounded non-destructive stroke.";
    descriptor.shortcut = std::move(shortcut);
    descriptor.sortOrder = sortOrder;
    descriptor.requiresSelection = false;
    descriptor.requiresViewport = true;
    descriptor.requiresAuthoring = true;
    descriptor.cancelOnSelectionChange = false;
    descriptor.transactionPolicy = EditorInteractiveToolTransactionPolicy::SingleCommandOnAccept;
    descriptor.build = [binding, operation]() {
        return std::make_unique<EditorTerrainBrushTool>(binding, operation);
    };
    return descriptor;
}
} // namespace

const TerrainPaintLayerVisual& GetTerrainPaintLayerVisual(uint32_t layer) noexcept {
    return kTerrainPaintLayerVisuals[(std::min)(
        layer, static_cast<uint32_t>(kTerrainPaintLayerVisuals.size() - 1u))];
}

void RegisterProductionTerrainBrushTools(
    EditorModeRegistry& registry,
    EditorTerrainToolBinding* binding) {
    registry.RegisterMode(EditorModeDescriptor{
        "editor.mode.terrain",
        "Terrain",
        "Sculpt and paint the procedural Course Terrain through non-destructive layers.",
        "Shift+4",
        160});
    registry.RegisterTool(MakeDescriptor(binding, TerrainEditOperation::Sculpt,
        "editor.tool.terrainSculpt", "Sculpt", "S", 100));
    registry.RegisterTool(MakeDescriptor(binding, TerrainEditOperation::Smooth,
        "editor.tool.terrainSmooth", "Smooth", "M", 110));
    registry.RegisterTool(MakeDescriptor(binding, TerrainEditOperation::Flatten,
        "editor.tool.terrainFlatten", "Flatten", "F", 120));
    registry.RegisterTool(MakeDescriptor(binding, TerrainEditOperation::Paint,
        "editor.tool.terrainPaint", "Paint", "P", 200));
}

} // namespace editor
