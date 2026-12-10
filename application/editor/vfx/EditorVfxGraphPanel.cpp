#include <cstdint>
#include "EditorVfxGraphPanel.h"

#include "EditorVfxGraph.h"
#include "../EditorAssetSelection.h"
#include "../EditorNotificationCenter.h"
#include "../documents/EditorDocumentManager.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <iterator>
#include <string>

#include "../../../externals/imgui/imgui.h"

namespace editor {
namespace {

struct PinChoice {
    std::string nodeId;
    std::string pinId;
    std::string label;
};

void NotifyError(EditorNotificationCenter* notifications, const std::string& message) {
    if (notifications != nullptr) {
        notifications->Push(EditorNotificationSeverity::kError, "Advanced VFX Graph", message);
    }
}

std::vector<PinChoice> BuildPinChoices(const EditorVfxGraphAsset& asset,
    const EditorGraphSchema& schema, EditorGraphPinDirection direction) {
    std::vector<PinChoice> choices;
    for (const EditorGraphNode& node : asset.graph.nodes) {
        const EditorGraphNodeTypeDefinition* type = schema.FindNodeType(node.typeId);
        if (type == nullptr) continue;
        for (const EditorGraphPinDefinition& pin : type->pins) {
            if (pin.direction != direction) continue;
            choices.push_back({node.id, pin.id,
                node.label + " / " + pin.label + " [" + pin.typeId + "]"});
        }
    }
    return choices;
}

void DrawCanvas(const EditorVfxGraphAsset& asset, const EditorGraphSchema& schema,
    std::string& selectedNodeId) {
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const ImVec2 available = ImGui::GetContentRegionAvail();
    const ImVec2 size((std::max)(available.x, 360.0f), (std::max)(available.y, 240.0f));
    ImGui::InvisibleButton("##vfxGraphCanvas", size);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(origin, ImVec2(origin.x + size.x, origin.y + size.y),
        IM_COL32(15, 22, 27, 255));
    const ImVec2 offset(origin.x + 30.0f, origin.y + 30.0f);
    const auto pinPosition = [&](const EditorGraphNode& node, std::string_view pinId, bool output) {
        const EditorGraphNodeTypeDefinition* type = schema.FindNodeType(node.typeId);
        std::int32_t index = 0;
        if (type != nullptr) {
            for (const EditorGraphPinDefinition& pin : type->pins) {
                if ((pin.direction == EditorGraphPinDirection::kOutput) == output) {
                    if (pin.id == pinId) break;
                    ++index;
                }
            }
        }
        return ImVec2(offset.x + node.positionX + (output ? 180.0f : 0.0f),
            offset.y + node.positionY + 40.0f + 18.0f * static_cast<float>(index));
    };
    for (const EditorGraphLink& link : asset.graph.links) {
        const EditorGraphNode* from = FindEditorGraphNode(asset.graph, link.fromNodeId);
        const EditorGraphNode* to = FindEditorGraphNode(asset.graph, link.toNodeId);
        if (from == nullptr || to == nullptr) continue;
        const ImVec2 a = pinPosition(*from, link.fromPinId, true);
        const ImVec2 b = pinPosition(*to, link.toPinId, false);
        draw->AddBezierCubic(a, ImVec2(a.x + 65.0f, a.y), ImVec2(b.x - 65.0f, b.y), b,
            IM_COL32(85, 220, 155, 235), 2.0f);
    }
    for (const EditorGraphNode& node : asset.graph.nodes) {
        const ImVec2 minimum(offset.x + node.positionX, offset.y + node.positionY);
        const ImVec2 maximum(minimum.x + 180.0f, minimum.y + 104.0f);
        const bool selected = selectedNodeId == node.id;
        draw->AddRectFilled(minimum, maximum,
            selected ? IM_COL32(31, 92, 75, 255) : IM_COL32(37, 48, 52, 255), 5.0f);
        draw->AddRect(minimum, maximum,
            selected ? IM_COL32(80, 235, 170, 255) : IM_COL32(76, 98, 102, 255), 5.0f, 0, 2.0f);
        draw->AddText(ImVec2(minimum.x + 8.0f, minimum.y + 8.0f), IM_COL32_WHITE, node.label.c_str());
        draw->AddText(ImVec2(minimum.x + 8.0f, minimum.y + 27.0f),
            IM_COL32(145, 172, 173, 255), node.typeId.c_str());
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
            ImGui::IsMouseHoveringRect(minimum, maximum)) selectedNodeId = node.id;
    }
}

} // namespace

void DrawEditorVfxGraphPanel(const EditorVfxGraphPanelContext& context) {
    if (context.service == nullptr || context.documents == nullptr) {
        ImGui::TextDisabled("Advanced VFX Graph services are unavailable.");
        return;
    }
    EditorVfxGraphService& service = *context.service;
    if (service.ActiveAsset() == nullptr) {
        const EditorAssetHandle* selected = context.assetSelection != nullptr
            ? context.assetSelection->Primary() : nullptr;
        if (selected == nullptr || selected->kind != EditorAssetKind::kVfxGraph) {
            ImGui::TextDisabled("Select a VFX Graph asset in the Content Browser.");
            return;
        }
        ImGui::Text("Selected: %s", selected->displayName.c_str());
        if (ImGui::Button("Open VFX Graph")) {
            const EditorDocumentOpenResult result = context.documents->Open(
                EditorDocumentTypes::kVfxGraph, selected->sourcePath);
            if (result.succeeded) {
                context.documents->SetActive(result.id);
                service.SetActiveDocument(result.id);
            } else NotifyError(context.notifications, result.message);
        }
        return;
    }

    EditorVfxGraphAsset& asset = *service.ActiveAsset();
    const EditorVfxCompileArtifact& artifact = service.LastCompileArtifact();
    ImGui::Text("%s  %s  Capacity %u  Emitters %u", asset.name.c_str(),
        ToString(asset.simulationTarget), asset.maxParticles,
        static_cast<std::uint32_t>(artifact.emitters.size()));
    ImGui::SameLine();
    ImGui::TextColored(artifact.succeeded ? ImVec4(0.45f, 0.9f, 0.55f, 1.0f)
        : ImVec4(1.0f, 0.55f, 0.35f, 1.0f),
        artifact.succeeded ? "Compiled %016llx" : "Compile failed",
        static_cast<unsigned long long>(artifact.sourceFingerprint));
    ImGui::SameLine();
    if (ImGui::Button("Compile")) {
        std::string error;
        if (!service.Recompile(error)) NotifyError(context.notifications, error);
    }
    ImGui::SameLine();
    if (ImGui::Button("Apply Preview")) {
        std::string error;
        if (!service.ApplyPreview(error)) NotifyError(context.notifications, error);
    }

    static std::string sSelectedNodeId;
    static std::int32_t sNodeTypeIndex = 0;
    ImGui::BeginDisabled(!context.canMutate);
    static std::string sSettingsDocument;
    static std::int32_t sSimulationTarget = 1;
    static std::int32_t sMaxParticles = 65536;
    static float sFixedTimeStep = 1.0f / 60.0f;
    if (sSettingsDocument != service.ActiveDocument().Key()) {
        sSettingsDocument = service.ActiveDocument().Key();
        sSimulationTarget = asset.simulationTarget == EditorVfxSimulationTarget::kCpu ? 0 : 1;
        sMaxParticles = static_cast<std::int32_t>(asset.maxParticles);
        sFixedTimeStep = asset.fixedTimeStep;
    }
    bool settingsChanged = false;
    ImGui::SetNextItemWidth(100.0f);
    if (ImGui::Combo("Simulation", &sSimulationTarget, "CPU\0GPU\0")) settingsChanged = true;
    ImGui::SameLine();
    ImGui::SetNextItemWidth(130.0f);
    if (ImGui::InputInt("Max Particles", &sMaxParticles)) settingsChanged = true;
    ImGui::SameLine();
    ImGui::SetNextItemWidth(120.0f);
    if (ImGui::InputFloat("Fixed Step", &sFixedTimeStep, 0.0f, 0.0f, "%.6f")) settingsChanged = true;
    if (settingsChanged) {
        std::string error;
        if (!service.SetSimulationSettings(
                sSimulationTarget == 0 ? EditorVfxSimulationTarget::kCpu : EditorVfxSimulationTarget::kGpu,
                sMaxParticles > 0 ? static_cast<uint32_t>(sMaxParticles) : 0u,
                sFixedTimeStep, error)) NotifyError(context.notifications, error);
        ImGui::EndDisabled();
        return;
    }
    if (const EditorGraphNode* selected = FindEditorGraphNode(asset.graph, sSelectedNodeId);
        selected != nullptr && !selected->properties.empty()) {
        static std::string sPropertyNodeId;
        static std::int32_t sPropertyIndex = 0;
        if (sPropertyNodeId != selected->id) {
            sPropertyNodeId = selected->id;
            sPropertyIndex = 0;
        }
        sPropertyIndex = (std::clamp)(sPropertyIndex, 0,
            static_cast<std::int32_t>(selected->properties.size() - 1));
        auto property = selected->properties.begin();
        std::advance(property, sPropertyIndex);
        ImGui::SetNextItemWidth(190.0f);
        if (ImGui::BeginCombo("Property", property->first.c_str())) {
            std::int32_t index = 0;
            for (const auto& [key, value] : selected->properties) {
                (void)value;
                if (ImGui::Selectable(key.c_str(), index == sPropertyIndex)) sPropertyIndex = index;
                ++index;
            }
            ImGui::EndCombo();
            property = selected->properties.begin();
            std::advance(property, sPropertyIndex);
        }
        static std::string sEditedIdentity;
        static std::array<char, 256> sPropertyBuffer{};
        const std::string identity = selected->id + ":" + property->first;
        if (sEditedIdentity != identity) {
            sEditedIdentity = identity;
            std::snprintf(sPropertyBuffer.data(), sPropertyBuffer.size(), "%s", property->second.c_str());
        }
        ImGui::SetNextItemWidth(300.0f);
        if (ImGui::InputText(property->first.c_str(), sPropertyBuffer.data(), sPropertyBuffer.size(),
                ImGuiInputTextFlags_EnterReturnsTrue)) {
            std::string error;
            if (!service.SetNodeProperty(selected->id, property->first,
                    sPropertyBuffer.data(), error)) NotifyError(context.notifications, error);
            ImGui::EndDisabled();
            return;
        }
    }
    const auto& nodeTypes = service.Schema().NodeTypes();
    if (!nodeTypes.empty()) {
        sNodeTypeIndex = (std::clamp)(sNodeTypeIndex, 0, static_cast<std::int32_t>(nodeTypes.size() - 1));
        ImGui::SetNextItemWidth(210.0f);
        if (ImGui::BeginCombo("##vfxNodeType", nodeTypes[static_cast<std::size_t>(sNodeTypeIndex)].displayName.c_str())) {
            for (std::int32_t index = 0; index < static_cast<std::int32_t>(nodeTypes.size()); ++index) {
                if (ImGui::Selectable(nodeTypes[static_cast<std::size_t>(index)].displayName.c_str(),
                        index == sNodeTypeIndex)) sNodeTypeIndex = index;
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        if (ImGui::Button("Add Node")) {
            std::string error;
            if (!service.AddNode(nodeTypes[static_cast<std::size_t>(sNodeTypeIndex)].typeId,
                    40.0f, 140.0f + 30.0f * static_cast<float>(asset.graph.nodes.size()),
                    &sSelectedNodeId, error)) NotifyError(context.notifications, error);
            ImGui::EndDisabled();
            return;
        }
    }
    if (!sSelectedNodeId.empty()) {
        ImGui::SameLine();
        if (ImGui::Button("Delete Selected")) {
            std::string error;
            if (service.RemoveNode(sSelectedNodeId, error)) sSelectedNodeId.clear();
            else NotifyError(context.notifications, error);
            ImGui::EndDisabled();
            return;
        }
    }
    const std::vector<PinChoice> outputs = BuildPinChoices(asset, service.Schema(), EditorGraphPinDirection::kOutput);
    const std::vector<PinChoice> inputs = BuildPinChoices(asset, service.Schema(), EditorGraphPinDirection::kInput);
    static std::int32_t sOutputIndex = 0;
    static std::int32_t sInputIndex = 0;
    if (!outputs.empty() && !inputs.empty()) {
        sOutputIndex = (std::clamp)(sOutputIndex, 0, static_cast<std::int32_t>(outputs.size() - 1));
        sInputIndex = (std::clamp)(sInputIndex, 0, static_cast<std::int32_t>(inputs.size() - 1));
        ImGui::SetNextItemWidth(260.0f);
        if (ImGui::BeginCombo("From", outputs[static_cast<std::size_t>(sOutputIndex)].label.c_str())) {
            for (std::int32_t i = 0; i < static_cast<std::int32_t>(outputs.size()); ++i) {
                if (ImGui::Selectable(outputs[static_cast<std::size_t>(i)].label.c_str(), i == sOutputIndex)) sOutputIndex = i;
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        ImGui::SetNextItemWidth(260.0f);
        if (ImGui::BeginCombo("To", inputs[static_cast<std::size_t>(sInputIndex)].label.c_str())) {
            for (std::int32_t i = 0; i < static_cast<std::int32_t>(inputs.size()); ++i) {
                if (ImGui::Selectable(inputs[static_cast<std::size_t>(i)].label.c_str(), i == sInputIndex)) sInputIndex = i;
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        if (ImGui::Button("Connect")) {
            std::string error;
            const PinChoice& from = outputs[static_cast<std::size_t>(sOutputIndex)];
            const PinChoice& to = inputs[static_cast<std::size_t>(sInputIndex)];
            if (!service.Connect(from.nodeId, from.pinId, to.nodeId, to.pinId, error)) {
                NotifyError(context.notifications, error);
            }
            ImGui::EndDisabled();
            return;
        }
    }
    ImGui::EndDisabled();

    if (ImGui::BeginTabBar("##vfxGraphTabs")) {
        if (ImGui::BeginTabItem("Graph")) {
            DrawCanvas(asset, service.Schema(), sSelectedNodeId);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Diagnostics")) {
            if (artifact.diagnostics.empty()) ImGui::TextDisabled("No compile diagnostics.");
            for (const EditorVfxCompileDiagnostic& diagnostic : artifact.diagnostics) {
                ImGui::TextWrapped("[%s] %s: %s", diagnostic.code.c_str(),
                    diagnostic.nodeId.empty() ? "Graph" : diagnostic.nodeId.c_str(),
                    diagnostic.message.c_str());
            }
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Execution Program")) {
            ImGui::TextUnformatted(artifact.generatedProgram.c_str());
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Simulation HLSL")) {
            ImGui::TextUnformatted(artifact.simulationHlsl.c_str());
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
}

} // namespace editor
