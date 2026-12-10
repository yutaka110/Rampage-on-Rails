#include "EditorToolManager.h"

#include "../../AppLogFile.h"
#include "../EditorTransactionStack.h"
#include "../core/EditorError.h"

#include <fstream>
#include <sstream>
#include <utility>

namespace editor {
namespace {

void TraceInteractiveToolEvent(
    std::string_view event,
    std::string_view toolId,
    std::string_view message,
    const EditorInteractiveToolEnvironment* environment = nullptr) {
    std::ofstream log = app::OpenRotatingLog("logs/editor_interactive_tools.log");
    if (!log) return;
    log << event << " tool=" << toolId;
    if (environment != nullptr) {
        log << " document=" << environment->activeDocumentKey
            << " viewport=" << (environment->viewportAvailable ? "ready" : "unavailable")
            << " authoring=" << (environment->canMutateAuthoring ? "open" : "locked")
            << " play=" << (environment->playSessionActive ? "active" : "stopped")
            << " editRevision=" << environment->documentEditRevision
            << " generation=" << environment->documentGeneration
            << " selectionRevision=" << environment->selectionRevision;
    }
    if (!message.empty()) log << " message=" << message;
    log << '\n';
}

} // namespace

const char* ToString(EditorInteractiveToolTransactionPolicy policy) {
    switch (policy) {
    case EditorInteractiveToolTransactionPolicy::kNone: return "None";
    case EditorInteractiveToolTransactionPolicy::kSingleCommandOnAccept:
        return "Single Command On Accept";
    }
    return "Unknown";
}

const char* ToString(EditorInteractiveToolEndReason reason) {
    switch (reason) {
    case EditorInteractiveToolEndReason::kAccepted: return "Accepted";
    case EditorInteractiveToolEndReason::kCancelledByUser: return "Cancelled";
    case EditorInteractiveToolEndReason::kModeChanged: return "Mode Changed";
    case EditorInteractiveToolEndReason::kRegistryChanged: return "Registry Changed";
    case EditorInteractiveToolEndReason::kSelectionChanged: return "Selection Changed";
    case EditorInteractiveToolEndReason::kDocumentSwitched: return "Document Switched";
    case EditorInteractiveToolEndReason::kDocumentEdited: return "Document Edited";
    case EditorInteractiveToolEndReason::kDocumentReloaded: return "Document Reloaded";
    case EditorInteractiveToolEndReason::kPlaySessionStarted: return "Play Session Started";
    case EditorInteractiveToolEndReason::kViewportUnavailable: return "Viewport Unavailable";
    case EditorInteractiveToolEndReason::kPointerCaptureLost: return "Pointer Capture Lost";
    case EditorInteractiveToolEndReason::kAuthoringLocked: return "Authoring Locked";
    case EditorInteractiveToolEndReason::kExternalTransaction: return "External Transaction";
    case EditorInteractiveToolEndReason::kShutdown: return "Shutdown";
    }
    return "Unknown";
}

const char* ToString(EditorToolManagerState state) {
    switch (state) {
    case EditorToolManagerState::kIdle: return "Idle";
    case EditorToolManagerState::kPreviewing: return "Previewing";
    }
    return "Unknown";
}

EditorToolManager::~EditorToolManager() {
    Shutdown();
}

bool EditorToolManager::Initialize(std::string_view defaultModeId, std::string* outError) {
    if (registry_.ModeCount() == 0) {
        if (outError != nullptr) *outError = "No editor modes are registered.";
        return false;
    }
    return ActivateMode(defaultModeId, outError);
}

void EditorToolManager::Shutdown() {
    CancelActiveTool(EditorInteractiveToolEndReason::kShutdown);
    activeModeId_.clear();
}

bool EditorToolManager::ActivateMode(std::string_view modeId, std::string* outError) {
    const EditorModeDescriptor* mode = registry_.FindMode(modeId);
    if (mode == nullptr) {
        if (outError != nullptr) *outError = "Editor mode is not registered.";
        return false;
    }
    if (activeModeId_ == mode->id) return true;
    CancelActiveTool(EditorInteractiveToolEndReason::kModeChanged);
    activeModeId_ = mode->id;
    lastMessage_ = "Mode changed to " + mode->label + ".";
    return true;
}

bool EditorToolManager::ValidateActivation(
    const EditorInteractiveToolDescriptor& descriptor,
    const EditorInteractiveToolEnvironment& environment,
    std::string& outError) const {
    if (descriptor.modeId != activeModeId_) {
        outError = "Tool does not belong to the active editor mode.";
        return false;
    }
    if (descriptor.requiresSelection &&
        (environment.selection == nullptr || environment.selection->Empty())) {
        outError = "This tool requires an editor selection.";
        return false;
    }
    if (descriptor.requiresViewport && !environment.viewportAvailable) {
        outError = "This tool requires an available editor viewport.";
        return false;
    }
    if (descriptor.requiresAuthoring && !environment.canMutateAuthoring) {
        outError = "Authoring is locked for the active document or play session.";
        return false;
    }
    if (environment.activeDocumentKey.empty()) {
        outError = "An active editor document is required.";
        return false;
    }
    return true;
}

bool EditorToolManager::StartTool(
    std::string_view toolId,
    const EditorInteractiveToolEnvironment& environment,
    EditorTransactionStack& transactions,
    std::string* outError) {
    const EditorInteractiveToolDescriptor* descriptor = registry_.FindTool(toolId);
    if (descriptor == nullptr) {
        if (outError != nullptr) *outError = "Interactive tool is not registered.";
        TraceInteractiveToolEvent(
            "start-rejected", toolId, "Interactive tool is not registered.", &environment);
        return false;
    }
    std::string error;
    if (!ValidateActivation(*descriptor, environment, error)) {
        lastMessage_ = error;
        if (outError != nullptr) *outError = error;
        TraceInteractiveToolEvent("start-rejected", toolId, error, &environment);
        return false;
    }
    CancelActiveTool(EditorInteractiveToolEndReason::kCancelledByUser);
    std::unique_ptr<IEditorInteractiveTool> tool = descriptor->build();
    if (tool == nullptr) {
        error = "Interactive tool builder returned no tool instance.";
        lastMessage_ = error;
        if (outError != nullptr) *outError = error;
        TraceInteractiveToolEvent("start-rejected", toolId, error, &environment);
        return false;
    }
    if (!tool->Activate(environment, error)) {
        if (error.empty()) error = "Interactive tool rejected activation.";
        lastMessage_ = error;
        if (outError != nullptr) *outError = error;
        TraceInteractiveToolEvent("start-rejected", toolId, error, &environment);
        return false;
    }
    activeToolId_ = descriptor->id;
    activeTool_ = std::move(tool);
    activationDocumentKey_ = environment.activeDocumentKey;
    activationDocumentEditRevision_ = environment.documentEditRevision;
    activationDocumentGeneration_ = environment.documentGeneration;
    activationSelectionRevision_ = environment.selectionRevision;
    activationHadPrimarySelection_ =
        environment.selection != nullptr && environment.selection->Primary() != nullptr;
    activationPrimarySelection_ = activationHadPrimarySelection_
        ? *environment.selection->Primary()
        : EditorObjectHandle{};
    activationTransactionRevision_ = transactions.Revision();
    activationRegistryRevision_ = registry_.Revision();
    activationUndoDepth_ = transactions.UndoDepth();
    acceptRequested_ = false;
    cancelRequested_ = false;
    ++activationSerial_;
    lastMessage_ = descriptor->label + " preview started.";
    TraceInteractiveToolEvent("start-succeeded", toolId, lastMessage_, &environment);
    return true;
}

EditorInteractiveToolEndReason EditorToolManager::BoundaryViolation(
    const EditorInteractiveToolEnvironment& environment,
    const EditorTransactionStack& transactions) const {
    if (registry_.Revision() != activationRegistryRevision_ ||
        ActiveToolDescriptor() == nullptr) {
        return EditorInteractiveToolEndReason::kRegistryChanged;
    }
    const EditorInteractiveToolDescriptor& descriptor = *ActiveToolDescriptor();
    if (environment.activeDocumentKey != activationDocumentKey_) {
        return EditorInteractiveToolEndReason::kDocumentSwitched;
    }
    if (environment.documentGeneration != activationDocumentGeneration_) {
        return EditorInteractiveToolEndReason::kDocumentReloaded;
    }
    if (environment.documentEditRevision != activationDocumentEditRevision_) {
        return EditorInteractiveToolEndReason::kDocumentEdited;
    }
    if (environment.playSessionActive) {
        return EditorInteractiveToolEndReason::kPlaySessionStarted;
    }
    if (descriptor.cancelOnSelectionChange &&
        environment.selectionRevision != activationSelectionRevision_) {
        if (descriptor.selectionBoundary ==
            EditorInteractiveToolSelectionBoundary::kAnySelectionChange) {
            return EditorInteractiveToolEndReason::kSelectionChanged;
        }
        const EditorObjectHandle* currentPrimary =
            environment.selection != nullptr ? environment.selection->Primary() : nullptr;
        const bool hasCurrentPrimary = currentPrimary != nullptr;
        if (activationHadPrimarySelection_ != hasCurrentPrimary ||
            (activationHadPrimarySelection_ &&
             !activationPrimarySelection_.SameObject(*currentPrimary))) {
            return EditorInteractiveToolEndReason::kSelectionChanged;
        }
    }
    if (descriptor.requiresViewport && !environment.viewportAvailable) {
        return EditorInteractiveToolEndReason::kViewportUnavailable;
    }
    if (descriptor.requiresAuthoring && !environment.canMutateAuthoring) {
        return EditorInteractiveToolEndReason::kAuthoringLocked;
    }
    if (transactions.Revision() != activationTransactionRevision_ ||
        transactions.UndoDepth() != activationUndoDepth_) {
        return EditorInteractiveToolEndReason::kExternalTransaction;
    }
    return EditorInteractiveToolEndReason::kAccepted;
}

void EditorToolManager::Tick(
    const EditorInteractiveToolEnvironment& environment,
    const EditorInteractiveToolFrameInput& input,
    EditorTransactionStack& transactions) {
    if (activeTool_ == nullptr) return;

    const EditorInteractiveToolEndReason boundary = BoundaryViolation(environment, transactions);
    if (boundary != EditorInteractiveToolEndReason::kAccepted) {
        CancelActiveTool(boundary);
        return;
    }
    if (input.viewportPrimaryCancelled) {
        CancelActiveTool(EditorInteractiveToolEndReason::kPointerCaptureLost);
        return;
    }
    activeTool_->Tick(environment, input);
    if (activeTool_->WantsAccept()) acceptRequested_ = true;
    Reconcile(environment, transactions);
}

void EditorToolManager::Reconcile(
    const EditorInteractiveToolEnvironment& environment,
    EditorTransactionStack& transactions) {
    if (activeTool_ == nullptr) return;
    const EditorInteractiveToolEndReason boundary = BoundaryViolation(environment, transactions);
    if (boundary != EditorInteractiveToolEndReason::kAccepted) {
        CancelActiveTool(boundary);
        return;
    }
    if (cancelRequested_) {
        cancelRequested_ = false;
        acceptRequested_ = false;
        CancelActiveTool(EditorInteractiveToolEndReason::kCancelledByUser);
        return;
    }
    if (acceptRequested_ && activeTool_ != nullptr) {
        acceptRequested_ = false;
        AcceptActiveTool(environment, transactions);
    }
}

bool EditorToolManager::AcceptActiveTool(
    const EditorInteractiveToolEnvironment& environment,
    EditorTransactionStack& transactions) {
    if (activeTool_ == nullptr) return false;

    const EditorInteractiveToolDescriptor* activeDescriptor = ActiveToolDescriptor();
    if (activeDescriptor == nullptr) {
        CancelActiveTool(EditorInteractiveToolEndReason::kRegistryChanged);
        return false;
    }

    EditorInteractiveToolAcceptResult result = activeTool_->BuildAccept(environment);
    if (!result.succeeded) {
        lastMessage_ = result.message.empty() ? "Tool accept failed." : result.message;
        return false;
    }
    const EditorInteractiveToolTransactionPolicy policy = activeDescriptor->transactionPolicy;
    if (policy == EditorInteractiveToolTransactionPolicy::kNone) {
        if (result.commit.command != nullptr ||
            transactions.Revision() != activationTransactionRevision_) {
            lastMessage_ = "Read-only tool attempted to create an authoring transaction.";
            CancelActiveTool(EditorInteractiveToolEndReason::kExternalTransaction);
            return false;
        }
    } else {
        if (!result.commit.Valid()) {
            lastMessage_ = "Authoring tool must return exactly one commit command on Accept.";
            return false;
        }
        EditorError error{};
        if (environment.execution == nullptr) {
            lastMessage_ = "Interactive authoring commit execution context is unavailable.";
            return false;
        }
        if (!transactions.CanPushCommand(
                result.commit.label,
                result.commit.target,
                result.commit.command,
                &error)) {
            lastMessage_ = error.message.empty()
                ? "Interactive tool transaction failed preflight."
                : error.message;
            return false;
        }
        const EditorUndoResult applied = result.commit.command->Apply(
            EditorTransactionApplyMode::kRedo, *environment.execution);
        if (!applied.succeeded) {
            lastMessage_ = applied.message.empty()
                ? "Interactive tool could not apply its authoring commit."
                : applied.message;
            return false;
        }
        if (!transactions.PushCommand(
                result.commit.label,
                result.commit.target,
                result.commit.command,
                &error)) {
            const EditorUndoResult rollback = result.commit.command->Apply(
                EditorTransactionApplyMode::kUndo, *environment.execution);
            lastMessage_ = error.message.empty()
                ? "Failed to register interactive tool transaction."
                : error.message;
            if (!rollback.succeeded) {
                lastMessage_ += " Rollback failed: " + rollback.message;
            }
            return false;
        }
        if (transactions.UndoDepth() != activationUndoDepth_ + 1) {
            lastMessage_ = "Interactive tool violated the single-transaction Accept contract.";
            return false;
        }
    }
    activeTool_->OnAccepted();
    Finish(
        EditorInteractiveToolEndReason::kAccepted,
        result.message.empty() ? "Interactive tool accepted." : std::move(result.message));
    return true;
}

bool EditorToolManager::CancelActiveTool(EditorInteractiveToolEndReason reason) {
    if (activeTool_ == nullptr) return false;
    activeTool_->Cancel(reason);
    Finish(reason, std::string("Interactive tool ended: ") + ToString(reason) + ".");
    return true;
}

void EditorToolManager::Finish(
    EditorInteractiveToolEndReason reason,
    std::string message) {
    const std::string finishedToolId = activeToolId_;
    activeTool_.reset();
    activeToolId_.clear();
    activationPrimarySelection_ = {};
    activationHadPrimarySelection_ = false;
    acceptRequested_ = false;
    cancelRequested_ = false;
    lastEndReason_ = reason;
    lastMessage_ = std::move(message);
    TraceInteractiveToolEvent(
        "finished",
        finishedToolId,
        std::string(ToString(reason)) + ": " + lastMessage_);
}

const EditorModeDescriptor* EditorToolManager::ActiveMode() const {
    return registry_.FindMode(activeModeId_);
}

const EditorInteractiveToolDescriptor* EditorToolManager::ActiveToolDescriptor() const {
    return activeToolId_.empty() ? nullptr : registry_.FindTool(activeToolId_);
}

EditorToolManagerSnapshot EditorToolManager::Snapshot() const {
    EditorToolManagerSnapshot snapshot;
    snapshot.state = HasActiveTool()
        ? EditorToolManagerState::kPreviewing
        : EditorToolManagerState::kIdle;
    snapshot.modeId = activeModeId_;
    if (const EditorModeDescriptor* mode = ActiveMode()) snapshot.modeLabel = mode->label;
    if (const EditorInteractiveToolDescriptor* descriptor = ActiveToolDescriptor()) {
        snapshot.toolId = descriptor->id;
        snapshot.toolLabel = descriptor->label;
    }
    snapshot.status = lastMessage_;
    snapshot.canAccept = HasActiveTool();
    snapshot.canCancel = HasActiveTool();
    snapshot.activationSerial = activationSerial_;
    return snapshot;
}

} // namespace editor
