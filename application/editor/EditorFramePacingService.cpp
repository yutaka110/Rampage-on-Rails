#include "EditorFramePacingService.h"

#include <Windows.h>

#include <algorithm>
#include <memory>
#include <thread>

namespace editor {
namespace {

bool WaitForGameplayDeadline(std::chrono::steady_clock::time_point deadline) {
    // Each render thread reuses its own one-shot timer.
    thread_local const std::unique_ptr<void, decltype(&CloseHandle)> sTimer(
        CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
            TIMER_MODIFY_STATE | SYNCHRONIZE),
        CloseHandle);
    if (!sTimer) return false;

    const auto remaining = deadline - std::chrono::steady_clock::now();
    if (remaining <= std::chrono::steady_clock::duration::zero()) return true;

    // Negative due times are relative, in units of 100 nanoseconds.
    using TimerInterval = std::chrono::duration<LONGLONG, std::ratio<1, 10'000'000>>;
    LARGE_INTEGER dueTime{};
    dueTime.QuadPart = -std::chrono::ceil<TimerInterval>(remaining).count();
    return SetWaitableTimer(sTimer.get(), &dueTime, 0, nullptr, nullptr, FALSE) &&
        WaitForSingleObject(sTimer.get(), INFINITE) == WAIT_OBJECT_0;
}

uint32_t NormalizeFps(uint32_t value) {
    return (std::clamp)(value, 1u, 240u);
}

EditorFramePacingDecision MakeDecision(
    EditorFramePacingMode mode,
    uint32_t targetFps) {
    EditorFramePacingDecision decision{};
    decision.mode = mode;
    decision.targetFps = targetFps;
    decision.targetFrameMilliseconds =
        targetFps == 0 ? 0.0 : 1000.0 / static_cast<double>(targetFps);
    return decision;
}

} // namespace

void EditorFramePacingService::SetSettings(
    EditorFramePacingSettings settings) {
    settings.playFps = NormalizeFps(settings.playFps);
    settings.interactionFps = NormalizeFps(settings.interactionFps);
    settings.realtimeViewportFps =
        NormalizeFps(settings.realtimeViewportFps);
    settings.idleEditorFps = NormalizeFps(settings.idleEditorFps);
    settings.backgroundFps = NormalizeFps(settings.backgroundFps);
    settings.minimizedFps = NormalizeFps(settings.minimizedFps);
    settings_ = settings;
    Reset();
}

EditorFramePacingDecision EditorFramePacingService::Resolve(
    const EditorFramePacingInput& input,
    const EditorFramePacingSettings& settings) {
    if (!settings.enabled) {
        return MakeDecision(EditorFramePacingMode::kDisabled, 0);
    }
    if (input.profilingUncapped) {
        return MakeDecision(EditorFramePacingMode::kProfilingUncapped, 0);
    }
    if (input.minimized) {
        return MakeDecision(
            EditorFramePacingMode::kMinimized,
            NormalizeFps(settings.minimizedFps));
    }
    if (!input.applicationForeground) {
        return MakeDecision(
            EditorFramePacingMode::kBackground,
            NormalizeFps(settings.backgroundFps));
    }
    if (input.playSessionActive) {
        return MakeDecision(
            EditorFramePacingMode::kPlaySession,
            NormalizeFps(settings.playFps));
    }
    if (input.viewportInteractionActive) {
        return MakeDecision(
            EditorFramePacingMode::kViewportInteraction,
            NormalizeFps(settings.interactionFps));
    }
    if (input.viewportContinuous) {
        return MakeDecision(
            EditorFramePacingMode::kRealtimeViewport,
            NormalizeFps(settings.realtimeViewportFps));
    }
    return MakeDecision(
        EditorFramePacingMode::kIdleEditor,
        NormalizeFps(settings.idleEditorFps));
}

const EditorFramePacingSnapshot& EditorFramePacingService::Pace(
    const EditorFramePacingInput& input) {
    const EditorFramePacingDecision decision = Resolve(input, settings_);
    snapshot_.sleptMilliseconds = 0.0;

    if (decision.targetFps == 0) {
        deadlineInitialized_ = false;
        snapshot_.decision = decision;
        ++snapshot_.pacedFrameCount;
        return snapshot_;
    }

    const Clock::duration frameInterval =
        std::chrono::duration_cast<Clock::duration>(
            std::chrono::duration<double>(
                1.0 / static_cast<double>(decision.targetFps)));
    Clock::time_point now = Clock::now();
    const bool pacingModeChanged =
        snapshot_.decision.mode != decision.mode ||
        snapshot_.decision.targetFps != decision.targetFps;
    if (!deadlineInitialized_ || pacingModeChanged) {
        nextFrameDeadline_ = now + frameInterval;
        deadlineInitialized_ = true;
    } else {
        if (now < nextFrameDeadline_) {
            const Clock::time_point sleepStart = now;
            if (!input.playSessionActive || input.minimized || !WaitForGameplayDeadline(nextFrameDeadline_)) {
                std::this_thread::sleep_until(nextFrameDeadline_);
            }
            now = Clock::now();
            snapshot_.sleptMilliseconds =
                std::chrono::duration<double, std::milli>(
                    now - sleepStart).count();
        }
        if (now > nextFrameDeadline_ + frameInterval) {
            ++snapshot_.lateFrameCount;
        }
        do {
            nextFrameDeadline_ += frameInterval;
        } while (nextFrameDeadline_ <= now);
    }

    snapshot_.decision = decision;
    ++snapshot_.pacedFrameCount;
    return snapshot_;
}

void EditorFramePacingService::Reset() {
    deadlineInitialized_ = false;
    nextFrameDeadline_ = {};
    snapshot_ = {};
}

const char* ToString(EditorFramePacingMode mode) {
    switch (mode) {
    case EditorFramePacingMode::kDisabled: return "Disabled";
    case EditorFramePacingMode::kProfilingUncapped: return "Profiling Uncapped";
    case EditorFramePacingMode::kMinimized: return "Minimized";
    case EditorFramePacingMode::kBackground: return "Background";
    case EditorFramePacingMode::kPlaySession: return "Play / Sim";
    case EditorFramePacingMode::kViewportInteraction: return "Viewport Interaction";
    case EditorFramePacingMode::kRealtimeViewport: return "Realtime Viewport";
    case EditorFramePacingMode::kIdleEditor: return "Idle Editor";
    default: return "Unknown";
    }
}

} // namespace editor
