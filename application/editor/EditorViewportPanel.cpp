#include <cstdint>
#include "EditorViewportPanel.h"

#include "CourseDocumentAdapter.h"
#include "EditorAuthoringMutationGuard.h"
#include "EditorContext.h"
#include "EditorLayoutPersistenceService.h"
#include "EditorPanelLayoutService.h"
#include "EditorPlaySessionState.h"
#include "EditorFramePacingService.h"
#include "EditorTransformGizmoService.h"
#include "EditorViewportInteractionService.h"
#include "EditorViewportOverlay.h"
#include "EditorViewportRealtimePolicy.h"
#include "EditorViewportSelectionBridge.h"
#include "EditorAssetSelection.h"
#include "EditorNotificationCenter.h"
#include "EditorTransactionStack.h"
#include "prefab/EditorPrefabService.h"
#include "world/EditorWorldMutationService.h"
#include "world/SceneWorldObjectProvider.h"
#include "tools/EditorToolManager.h"
#include "documents/EditorDocumentManager.h"
#include "course/CourseRailViewportEditTool.h"
#include "course/CourseRailTransformGizmo.h"
#include "course/CourseEnemyViewportEditTool.h"
#include "course/CourseEnemyTransformGizmo.h"
#include "../course/CourseActorAsset.h"

#include "../../externals/imgui/imgui.h"

#include <algorithm>
#include <filesystem>
#include <sstream>

namespace editor {

EditorPanelRect ResolveEditorViewportRenderSurfaceRect(
    const EditorPanelRect& panelRect,
    const EditorViewportPanelRenderInput& renderInput) {
    if (!panelRect.Valid()) return {};
    if (!renderInput.preserveAspect) {
        return panelRect;
    }

    const float sourceWidth = renderInput.sourceWidth > 0.0f
        ? renderInput.sourceWidth
        : panelRect.width;
    const float sourceHeight = renderInput.sourceHeight > 0.0f
        ? renderInput.sourceHeight
        : panelRect.height;
    const float sourceAspect = sourceWidth / sourceHeight;
    const float targetAspect = panelRect.width / panelRect.height;
    float width = panelRect.width;
    float height = panelRect.height;
    if (sourceAspect > targetAspect) {
        height = panelRect.width / sourceAspect;
    } else {
        width = panelRect.height * sourceAspect;
    }
    return EditorPanelRect{
        panelRect.x + (panelRect.width - width) * 0.5f,
        panelRect.y + (panelRect.height - height) * 0.5f,
        width,
        height};
}

bool EditorViewportOverlayUiContains(
    const EditorPanelRect& panelRect,
    float displayX,
    float displayY,
    float controlHeight,
    bool courseRailToolVisible,
    bool courseRailToolActive) {
    if (!panelRect.Valid()) return false;
    const EditorPanelRect controls{
        panelRect.x + panelRect.width - 198.0f,
        panelRect.y + 8.0f,
        188.0f,
        (std::max)(controlHeight, 20.0f)};
    const bool insideRight = displayX >= controls.x && displayY >= controls.y &&
        displayX < controls.x + controls.width &&
        displayY < controls.y + controls.height;
    if (insideRight || !courseRailToolVisible) return insideRight;
    const EditorPanelRect railControls{
        panelRect.x + 8.0f,
        panelRect.y + 8.0f,
        courseRailToolActive ? 650.0f : 124.0f,
        (std::max)(controlHeight, 20.0f)};
    return displayX >= railControls.x && displayY >= railControls.y &&
        displayX < railControls.x + railControls.width &&
        displayY < railControls.y + railControls.height;
}

namespace {

void DrawViewportRenderSurface(
    const EditorPanelRect& rect,
    const EditorViewportPanelRenderInput& renderInput) {
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    const ImVec2 min(rect.x, rect.y);
    const ImVec2 max(rect.x + rect.width, rect.y + rect.height);
    drawList->AddRectFilled(min, max, IM_COL32(4, 6, 8, 255));

    if (renderInput.textureId == 0) {
        const char* label = "Viewport Render Target Unavailable";
        const ImVec2 textSize = ImGui::CalcTextSize(label);
        ImGui::SetCursorScreenPos(
            ImVec2(
                rect.x + (rect.width - textSize.x) * 0.5f,
                rect.y + (rect.height - textSize.y) * 0.5f));
        ImGui::TextDisabled("%s", label);
        drawList->AddRect(min, max, IM_COL32(96, 110, 124, 140));
        return;
    }

    const EditorPanelRect surfaceRect =
        ResolveEditorViewportRenderSurfaceRect(rect, renderInput);
    const ImVec2 imageSize(surfaceRect.width, surfaceRect.height);
    const ImVec2 imagePos(surfaceRect.x, surfaceRect.y);
    ImGui::SetCursorScreenPos(imagePos);
    ImGui::Image(
        reinterpret_cast<ImTextureID>(static_cast<uintptr_t>(renderInput.textureId)),
        imageSize);
    drawList->AddRect(min, max, IM_COL32(96, 110, 124, 140));
}

const char* DocumentLabel(const CourseDocumentAdapter* document) {
    if (document == nullptr) {
        return "Document Unknown";
    }

    const CourseDocumentState& state = document->State();
    if (!state.open) {
        return "Document Closed";
    }
    if (!state.hasCourse) {
        return "Document Empty";
    }
    return state.dirty ? "Document Dirty" : "Document Clean";
}

const char* PlaySessionLabel(const EditorPlaySessionState* playSession) {
    return playSession != nullptr ? ToString(playSession->Mode()) : "Unknown";
}

void SubmitViewportDiagnostics(EditorContext& context, const EditorPanelRect& rect) {
    if (context.viewportOverlay == nullptr) return;
    std::ostringstream text;
    text << "Viewport " << static_cast<std::int32_t>(rect.width) << 'x' << static_cast<std::int32_t>(rect.height)
         << "\nDocument  " << DocumentLabel(context.courseDocument)
         << "\nSession   " << PlaySessionLabel(context.playSession);
    if (context.viewportInteraction != nullptr) {
        text << "\nBoundary  " << context.viewportInteraction->BoundaryLabel()
             << "\nAuthoring " << context.viewportInteraction->AuthoringLabel()
             << "\nInput     " << context.viewportInteraction->ViewportInputLabel()
             << "\nOwner     "
             << ToString(context.viewportInteraction->State().pointerOwner);
        if (!context.viewportInteraction->CanUseViewportInput()) {
            const char* disabled = context.viewportInteraction->DisabledReason();
            if (disabled != nullptr && disabled[0] != '\0') {
                text << "\nBlocked   " << disabled;
            }
        }
    } else {
        const EditorAuthoringMutationGuard mutationGuard =
            MakeEditorAuthoringMutationGuard(context.playSession);
        text << "\nAuthoring " << mutationGuard.StateLabel();
    }
    if (context.viewportSelectionBridge != nullptr) {
        text << "\nSelection " << context.viewportSelectionBridge->CourseSelectionLabel()
             << "\nRequest   " << context.viewportSelectionBridge->RequestLabel();
    }
    if (context.transformGizmo != nullptr) {
        text << "\nGizmo     " << context.transformGizmo->ManipulationLabel()
             << "\nMode      " << context.transformGizmo->ModeLabel()
             << "\nAxis      " << context.transformGizmo->AxisLabel();
    }
    if (context.interactiveTools != nullptr) {
        const EditorToolManagerSnapshot tool = context.interactiveTools->Snapshot();
        text << "\nTool      " << tool.modeLabel;
        if (!tool.toolLabel.empty()) text << " / " << tool.toolLabel;
    }
    if (context.viewportRealtimePolicy != nullptr) {
        const EditorViewportRealtimeSnapshot realtime =
            context.viewportRealtimePolicy->Evaluate(
                EditorViewportRealtimeInput{
                    context.playSession != nullptr &&
                        context.playSession->IsActive(),
                    context.viewportInteraction != nullptr &&
                        context.viewportInteraction->HasAnyCapture(),
                    context.interactiveTools != nullptr &&
                        context.interactiveTools->HasActiveTool()});
        text << "\nRealtime  " << ToString(realtime.reason);
    }
    if (context.framePacing != nullptr) {
        const EditorFramePacingSnapshot& pacing =
            context.framePacing->Snapshot();
        text << "\nPacing    " << ToString(pacing.decision.mode);
        if (pacing.decision.targetFps != 0) {
            text << " @ " << pacing.decision.targetFps << " FPS";
        }
    }

    EditorViewportOverlayItemOptions options{};
    options.background = true;
    options.iconFallback = false;
    options.priority = 100;
    context.viewportOverlay->Sink(EditorViewportOverlayLayerId::kPerformance).Label(
        10.0f,
        10.0f,
        text.str(),
        IM_COL32(220, 230, 238, 230),
        options);
}

void DrawViewportOverlayControls(
    EditorViewportOverlayService& overlay,
    EditorLayoutPersistenceService* persistence,
    const EditorPanelRect& rect) {
    const ImVec2 buttonSize(82.0f, 0.0f);
    ImGui::SetCursorScreenPos(ImVec2(rect.x + rect.width - 92.0f, rect.y + 8.0f));
    if (ImGui::Button("Overlays", buttonSize)) {
        ImGui::OpenPopup("Viewport Overlay Layers");
    }
    if (!ImGui::BeginPopup("Viewport Overlay Layers")) return;

    bool gameplayVisible = overlay.GameplayVisible();
    if (ImGui::Checkbox("Gameplay HUD", &gameplayVisible)) {
        overlay.SetGameplayVisible(gameplayVisible);
        if (persistence != nullptr) persistence->SetOverlayOption("gameplay-visible", gameplayVisible);
    }
    bool editorVisible = overlay.EditorVisible();
    if (ImGui::Checkbox("Editor Overlays", &editorVisible)) {
        overlay.SetEditorVisible(editorVisible);
        if (persistence != nullptr) persistence->SetOverlayOption("editor-visible", editorVisible);
    }
    bool cleanCapture = overlay.ScreenshotSuppression();
    if (ImGui::Checkbox("Clean Screenshot Preview", &cleanCapture)) {
        overlay.SetScreenshotSuppression(cleanCapture);
    }

    ImGui::Separator();
    for (size_t index = 0; index < kEditorViewportOverlayLayerCount; ++index) {
        const EditorViewportOverlayLayerId layer =
            static_cast<EditorViewportOverlayLayerId>(index);
        bool visible = overlay.LayerSettings(layer).visible;
        ImGui::PushID(static_cast<std::int32_t>(index));
        if (ImGui::Checkbox(EditorViewportOverlayLayerLabel(layer), &visible)) {
            overlay.SetLayerVisible(layer, visible);
            if (persistence != nullptr) {
                persistence->SetOverlayOption(
                    std::string(EditorViewportOverlayLayerStableId(layer)) + ".visible",
                    visible);
            }
        }
        if (layer != EditorViewportOverlayLayerId::kGameplayHud &&
            ImGui::BeginPopupContextItem("LayerOptions")) {
            EditorViewportOverlayLayerSettings settings = overlay.LayerSettings(layer);
            bool selectedOnly = settings.selectedOnly;
            if (ImGui::Checkbox("Selected objects only", &selectedOnly)) {
                settings.selectedOnly = selectedOnly;
                overlay.SetLayerSettings(layer, settings);
                if (persistence != nullptr) {
                    persistence->SetOverlayOption(
                        std::string(EditorViewportOverlayLayerStableId(layer)) + ".selected-only",
                        selectedOnly);
                }
            }
            ImGui::TextDisabled("id=%s", EditorViewportOverlayLayerStableId(layer));
            ImGui::EndPopup();
        }
        ImGui::PopID();
    }
    ImGui::EndPopup();
}

void DrawViewportRealtimeControl(
    EditorViewportRealtimePolicy& policy,
    const EditorPanelRect& rect) {
    const bool enabled = policy.RealtimeEnabled();
    ImGui::SetCursorScreenPos(
        ImVec2(rect.x + rect.width - 198.0f, rect.y + 8.0f));
    if (enabled) {
        ImGui::PushStyleColor(
            ImGuiCol_Button,
            ImVec4(0.08f, 0.42f, 0.58f, 1.0f));
    }
    if (ImGui::Button(enabled ? "Realtime On" : "Realtime Off",
            ImVec2(98.0f, 0.0f))) {
        policy.ToggleRealtime();
    }
    if (enabled) {
        ImGui::PopStyleColor();
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip(
            "Toggle continuous Viewport updates (Ctrl+R).\n"
            "Play/Sim and active Viewport tools remain realtime.");
    }
}

void DrawCourseRailToolControls(
    EditorContext& context,
    const EditorPanelRect& rect) {
    CourseRailViewportEditTool& tool = *context.courseRailEditTool;
    CourseEnemyViewportEditTool* enemyTool = context.courseEnemyEditTool;
    ImGui::SetCursorScreenPos(ImVec2(rect.x + 8.0f, rect.y + 8.0f));
    const bool active = tool.Active();
    if (active) {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.10f, 0.43f, 0.55f, 1.0f));
    }
    if (ImGui::Button("Rail", ImVec2(50.0f, 0.0f))) {
        tool.SetActive(!active);
        if (!active && enemyTool != nullptr) enemyTool->SetActive(false);
        if (!active && context.interactiveTools != nullptr) {
            context.interactiveTools->RequestCancel();
        }
    }
    if (active) ImGui::PopStyleColor();
    if (!tool.Active() && ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Enable Course Rail viewport authoring.");
    }

    if (!tool.Active() && enemyTool != nullptr) {
        ImGui::SameLine();
        const bool enemyActive = enemyTool->Active();
        if (enemyActive) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.45f, 0.18f, 0.23f, 1.0f));
        }
        if (ImGui::Button("Enemy", ImVec2(58.0f, 0.0f))) {
            enemyTool->SetActive(!enemyActive);
            if (!enemyActive) {
                tool.SetActive(false);
                if (context.interactiveTools != nullptr) {
                    context.interactiveTools->RequestCancel();
                }
            }
        }
        if (enemyActive) ImGui::PopStyleColor();
        if (!enemyTool->Active()) {
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Enable Course Enemy viewport authoring.");
            }
            return;
        }

        const auto enemyModeButton = [enemyTool](const char* label, CourseEnemyEditMode mode) {
            ImGui::SameLine();
            const bool selected = enemyTool->State().mode == mode;
            if (selected) {
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.45f, 0.30f, 0.18f, 1.0f));
            }
            if (ImGui::Button(label)) enemyTool->SetMode(mode);
            if (selected) ImGui::PopStyleColor();
        };
        enemyModeButton("Move", CourseEnemyEditMode::kSelectMove);
        enemyModeButton("Add", CourseEnemyEditMode::kAdd);
        enemyModeButton("Duplicate", CourseEnemyEditMode::kDuplicate);
        enemyModeButton("Delete", CourseEnemyEditMode::kDelete);

        CourseEnemyViewportEditSettings settings = enemyTool->Settings();
        ImGui::SameLine();
        if (ImGui::Checkbox("Snap##Enemy", &settings.offsetSnap)) {
            enemyTool->SetSettings(settings);
            if (context.courseEnemyTransformGizmo != nullptr) {
                CourseEnemyTransformGizmoSettings gizmo =
                    context.courseEnemyTransformGizmo->Settings();
                gizmo.snapEnabled = settings.offsetSnap;
                gizmo.translationSnap = settings.offsetSnapSize;
                context.courseEnemyTransformGizmo->SetSettings(gizmo);
            }
        }
        return;
    }
    if (!tool.Active()) return;

    const auto modeButton = [&tool](const char* label, CourseRailEditMode mode) {
        ImGui::SameLine();
        const bool selected = tool.State().mode == mode;
        if (selected) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.20f, 0.48f, 0.26f, 1.0f));
        if (ImGui::Button(label)) tool.SetMode(mode);
        if (selected) ImGui::PopStyleColor();
    };
    modeButton("Move", CourseRailEditMode::kSelectMove);
    modeButton("Add", CourseRailEditMode::kAdd);
    modeButton("Tangent", CourseRailEditMode::kTangent);
    modeButton("Delete", CourseRailEditMode::kDelete);

    CourseRailViewportEditSettings settings = tool.Settings();
    ImGui::SameLine();
    if (ImGui::Checkbox("Snap", &settings.gridSnap)) {
        tool.SetSettings(settings);
        if (context.courseRailTransformGizmo != nullptr) {
            CourseRailTransformGizmoSettings gizmoSettings =
                context.courseRailTransformGizmo->Settings();
            gizmoSettings.snapEnabled = settings.gridSnap;
            gizmoSettings.gridSize = settings.gridSize;
            context.courseRailTransformGizmo->SetSettings(gizmoSettings);
        }
    }
    if (tool.State().mode == CourseRailEditMode::kTangent) {
        ImGui::SameLine();
        if (ImGui::Checkbox("Mirror", &settings.mirrorTangents)) tool.SetSettings(settings);
    }
}

void AcceptSceneAssetDrop(EditorContext& context) {
    if (!ImGui::BeginDragDropTarget()) return;
    if (const ImGuiPayload* raw = ImGui::AcceptDragDropPayload(kEditorAssetDragDropPayloadId)) {
        if (raw->DataSize == sizeof(EditorAssetDragDropPayload)) {
            const auto& payload = *static_cast<const EditorAssetDragDropPayload*>(raw->Data);
            const EditorAssetRecord* droppedAsset = context.assets != nullptr
                ? context.assets->FindByGuid(payload.guid.data()) : nullptr;
            const std::filesystem::path droppedPath = droppedAsset != nullptr
                ? std::filesystem::path(
                    droppedAsset->sourcePath.empty()
                        ? droppedAsset->logicalPath : droppedAsset->sourcePath)
                : std::filesystem::path{};
            if (droppedAsset != nullptr &&
                droppedPath.extension() == ".actor") {
                CourseActorAsset actorAsset{};
                std::string actorError;
                const bool loaded = actorAsset.LoadFromFile(
                    droppedPath.string(), &actorError);
                CourseEnemyMutationResult placement{};
                if (loaded && context.courseEnemyEditTool != nullptr &&
                    context.viewportCoordinates != nullptr) {
                    const ImVec2 mouse = ImGui::GetIO().MousePos;
                    placement = context.courseEnemyEditTool->PlaceActorAssetAtDisplay(
                        actorAsset.id, *context.viewportCoordinates, mouse.x, mouse.y);
                    if (context.assetSelection != nullptr) {
                        context.assetSelection->SetPrimary(
                            MakeEditorAssetHandle(*droppedAsset, context.assets->Revision()));
                    }
                } else {
                    placement.message = loaded
                        ? "Enable Course Enemy viewport editing before dropping an ActorAsset."
                        : actorError;
                }
                if (context.notifications != nullptr) {
                    context.notifications->Push(
                        placement.succeeded
                            ? EditorNotificationSeverity::kInfo
                            : EditorNotificationSeverity::kWarning,
                        "ActorAsset Viewport Drop", placement.message);
                }
                ImGui::EndDragDropTarget();
                return;
            }
            if (context.transactions == nullptr ||
                context.sceneWorldProvider == nullptr) {
                ImGui::EndDragDropTarget();
                return;
            }
            if (payload.kind == EditorAssetKind::kPrefab && context.prefabs != nullptr) {
                const EditorPrefabOperationResult prefab = context.prefabs->Instantiate(payload.guid.data());
                if (prefab.succeeded && context.worldModel != nullptr) {
                    context.worldModel->Refresh();
                    if (const EditorWorldObjectRecord* created = context.worldModel->FindByObjectGuid(
                            context.sceneWorldProvider->ProviderId(), prefab.rootEntityGuid)) {
                        if (context.selection != nullptr) context.selection->SetPrimary(created->handle);
                    }
                }
                if (context.notifications != nullptr) {
                    context.notifications->Push(
                        prefab.succeeded
                            ? EditorNotificationSeverity::kInfo
                            : EditorNotificationSeverity::kError,
                        "Viewport Prefab Drop", prefab.message);
                }
                ImGui::EndDragDropTarget();
                return;
            }
            if (context.interactiveTools != nullptr &&
                context.assets != nullptr && context.assetSelection != nullptr) {
                const EditorAssetRecord* asset = context.assets->FindByGuid(payload.guid.data());
                if (asset == nullptr) {
                    if (context.notifications != nullptr) {
                        context.notifications->Push(
                            EditorNotificationSeverity::kError,
                            "Viewport Asset Drop",
                            "Dropped Asset GUID is no longer registered.");
                    }
                    ImGui::EndDragDropTarget();
                    return;
                }
                context.assetSelection->SetPrimary(
                    MakeEditorAssetHandle(*asset, context.assets->Revision()));
                EditorInteractiveToolEnvironment environment{};
                environment.selection = context.selection;
                environment.viewport = context.viewportInteraction;
                environment.coordinates = context.viewportCoordinates;
                environment.execution = context.interactiveExecution;
                environment.selectionRevision = context.selection != nullptr
                    ? context.selection->Revision() : 0;
                if (context.documentManager != nullptr) {
                    if (const EditorDocumentRecord* document = context.documentManager->Active()) {
                        environment.activeDocumentKey = document->id.Key();
                        environment.documentEditRevision = document->editRevision;
                        environment.documentGeneration = document->contentGeneration;
                    }
                }
                environment.playSessionActive = context.playSession != nullptr &&
                    context.playSession->IsActive();
                environment.canMutateAuthoring = context.viewportInteraction != nullptr &&
                    context.viewportInteraction->CanMutateAuthoring();
                environment.viewportAvailable = context.viewportInteraction != nullptr &&
                    context.viewportInteraction->ViewportAvailable();
                std::string error;
                const bool started =
                    context.interactiveTools->ActivateMode("editor.mode.place", &error) &&
                    context.interactiveTools->StartTool(
                        "editor.tool.placeSelectedAsset",
                        environment,
                        *context.transactions,
                        &error);
                if (context.notifications != nullptr) {
                    context.notifications->Push(
                        started
                            ? EditorNotificationSeverity::kInfo
                            : EditorNotificationSeverity::kWarning,
                        "Viewport Asset Drop",
                        started
                            ? "Placement preview started. Click to place; Escape cancels."
                            : (error.empty() ? "Placement Tool could not start." : error));
                }
                ImGui::EndDragDropTarget();
                return;
            }
            if (context.worldMutations == nullptr) {
                ImGui::EndDragDropTarget();
                return;
            }
            EditorWorldMutationRequest request{};
            request.kind = EditorWorldMutationKind::kCreate;
            request.targets = {context.sceneWorldProvider->RootHandle()};
            request.name = payload.displayName.data();
            request.assetGuid = payload.guid.data();
            request.assetType = ToString(payload.kind);
            const EditorWorldMutationResult result = context.worldMutations->Execute(
                request, *context.transactions,
                context.playSession == nullptr || !context.playSession->IsActive());
            if (result.succeeded) {
                if (context.selection != nullptr) context.selection->Set(result.resultingSelection);
                if (context.onWorldMutated) context.onWorldMutated(result);
            }
            if (context.notifications != nullptr) {
                context.notifications->Push(
                    result.succeeded ? EditorNotificationSeverity::kInfo : EditorNotificationSeverity::kError,
                    "Viewport Asset Drop", result.message);
            }
        }
    }
    ImGui::EndDragDropTarget();
}

} // namespace

void DrawEditorViewportPanel(
    EditorContext& context,
    const EditorViewportPanelRenderInput& renderInput) {
    if (!context.developerToolsVisible || context.panelLayout == nullptr) {
        return;
    }

    const EditorPanelRect& rect = context.panelLayout->ViewportRect();
    if (!rect.Valid()) {
        return;
    }

    constexpr ImGuiWindowFlags kFlags =
        ImGuiWindowFlags_NoDecoration |
        ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoScrollWithMouse |
        ImGuiWindowFlags_NoInputs |
        ImGuiWindowFlags_NoBackground;

    ImGui::SetNextWindowPos(ImVec2(rect.x, rect.y), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(rect.width, rect.height), ImGuiCond_Always);
    if (!ImGui::Begin("Editor Viewport Panel", nullptr, kFlags)) {
        ImGui::End();
        return;
    }

    DrawEditorViewportPanelContent(context, rect, renderInput);
    ImGui::End();
}

void DrawEditorViewportPanelContent(
    EditorContext& context,
    const EditorPanelRect& rect,
    const EditorViewportPanelRenderInput& renderInput) {
    if (!context.developerToolsVisible || !rect.Valid()) {
        return;
    }

    DrawViewportRenderSurface(rect, renderInput);
    AcceptSceneAssetDrop(context);
    if (context.viewportRealtimePolicy != nullptr) {
        DrawViewportRealtimeControl(
            *context.viewportRealtimePolicy,
            rect);
    }

    ImDrawList* drawList = ImGui::GetWindowDrawList();
    if (context.viewportOverlay != nullptr) {
        if (renderInput.buildOverlay) {
            renderInput.buildOverlay(*context.viewportOverlay);
        }
        SubmitViewportDiagnostics(context, rect);
        if (context.interactiveTools != nullptr &&
            context.interactiveTools->HasActiveTool()) {
            const IEditorInteractiveTool* tool = context.interactiveTools->ActiveTool();
            if (tool != nullptr) tool->BuildViewportOverlay(*context.viewportOverlay);
            const std::string hint = tool != nullptr ? tool->ViewportHint() : std::string{};
            if (!hint.empty()) {
                EditorViewportOverlayItemOptions options{};
                options.background = true;
                options.iconFallback = false;
                options.priority = 250;
                context.viewportOverlay->Sink(
                    EditorViewportOverlayLayerId::kAuthoringHelpers).Label(
                        10.0f,
                        (std::max)(36.0f, rect.height - 34.0f),
                        hint,
                        IM_COL32(235, 245, 255, 245),
                        options);
            }
        }
        if (context.courseRailTransformGizmo != nullptr) {
            context.courseRailTransformGizmo->BuildViewportOverlay(*context.viewportOverlay);
        }
        if (context.courseEnemyTransformGizmo != nullptr) {
            context.courseEnemyTransformGizmo->BuildViewportOverlay(*context.viewportOverlay);
        }
        if (context.courseEnemyEditTool != nullptr) {
            context.courseEnemyEditTool->BuildViewportOverlay(*context.viewportOverlay);
        }
        context.viewportOverlay->Render(drawList);
        if (context.courseRailEditTool != nullptr) {
            std::string hint = context.courseRailEditTool->ViewportHint();
            uint32_t hintColor = IM_COL32(232, 244, 255, 245);
            if (hint.empty() && context.courseEnemyEditTool != nullptr) {
                hint = context.courseEnemyEditTool->ViewportHint();
                hintColor = IM_COL32(255, 235, 238, 245);
            }
            if (!hint.empty()) {
                drawList->AddText(
                    ImVec2(rect.x + 12.0f, rect.y + rect.height - 26.0f),
                    hintColor, hint.c_str());
            }
            DrawCourseRailToolControls(context, rect);
        }
        DrawViewportOverlayControls(*context.viewportOverlay, context.layoutPersistence, rect);
    }
}

} // namespace editor
