#pragma once

#include <cstdint>

namespace editor {

enum class EditorPlaySessionMode {
    kStopped,
    kSimulating,
    kPlaying,
};

// Viewport control is deliberately independent from runtime advancement.
// A paused runtime may remain possessed for an exact gameplay-camera capture,
// or may be ejected so the editor camera can inspect the frozen world.
enum class EditorPlaySessionViewportMode {
    kEditorFree,
    kGameCamera,
    kEjectedFree,
};

class EditorPlaySessionState {
public:
    void Play();
    void Simulate();
    void Stop();
    void TickFrame();
    void PauseRuntime();
    void ResumeRuntime();
    void RequestRuntimeStep();
    void CompleteRuntimeFrameAdvance();
    void MarkRuntimeReset();
    bool EjectViewport();
    bool PossessViewport();

    EditorPlaySessionMode Mode() const { return mode_; }
    bool IsStopped() const { return mode_ == EditorPlaySessionMode::kStopped; }
    bool IsSimulating() const { return mode_ == EditorPlaySessionMode::kSimulating; }
    bool IsPlaying() const { return mode_ == EditorPlaySessionMode::kPlaying; }
    bool IsActive() const { return !IsStopped(); }
    bool RuntimePaused() const { return runtimePaused_; }
    bool RuntimeStepRequested() const { return runtimeStepRequested_; }
    EditorPlaySessionViewportMode ViewportMode() const { return viewportMode_; }
    bool ViewportPossessed() const {
        return viewportMode_ == EditorPlaySessionViewportMode::kGameCamera;
    }
    bool ViewportEjected() const {
        return viewportMode_ == EditorPlaySessionViewportMode::kEjectedFree;
    }
    bool UsesEditorFreeCamera() const {
        return viewportMode_ != EditorPlaySessionViewportMode::kGameCamera;
    }
    bool ShouldAdvanceRuntimeFrame() const;
    bool RuntimeIsolationPending() const { return runtimeIsolationPending_; }
    bool RuntimeIsolationSnapshotActive() const { return runtimeIsolationSnapshotActive_; }
    bool RuntimeIsolationRestored() const { return runtimeIsolationRestored_; }
    uint64_t SessionSerial() const { return sessionSerial_; }
    uint64_t FrameCount() const { return frameCount_; }
    uint64_t RuntimeFrameCount() const { return runtimeFrameCount_; }
    uint32_t RuntimeStepCount() const { return runtimeStepCount_; }
    uint32_t ViewportControlRevision() const { return viewportControlRevision_; }
    uint32_t EjectCount() const { return ejectCount_; }
    uint32_t PossessCount() const { return possessCount_; }
    uint32_t RuntimeResetCount() const { return runtimeResetCount_; }
    uint32_t Revision() const { return revision_; }

    void MarkRuntimeIsolationSnapshotActive();
    void MarkRuntimeIsolationRestored();

private:
    void Begin(EditorPlaySessionMode mode);
    void Touch();

    EditorPlaySessionMode mode_ = EditorPlaySessionMode::kStopped;
    EditorPlaySessionViewportMode viewportMode_ =
        EditorPlaySessionViewportMode::kEditorFree;
    bool runtimeIsolationPending_ = false;
    bool runtimeIsolationSnapshotActive_ = false;
    bool runtimeIsolationRestored_ = false;
    bool runtimePaused_ = false;
    bool runtimeStepRequested_ = false;
    uint64_t sessionSerial_ = 0;
    uint64_t frameCount_ = 0;
    uint64_t runtimeFrameCount_ = 0;
    uint32_t runtimeStepCount_ = 0;
    uint32_t viewportControlRevision_ = 0;
    uint32_t ejectCount_ = 0;
    uint32_t possessCount_ = 0;
    uint32_t runtimeResetCount_ = 0;
    uint32_t revision_ = 0;
};

const char* ToString(EditorPlaySessionMode mode);
const char* ToString(EditorPlaySessionViewportMode mode);

} // namespace editor
