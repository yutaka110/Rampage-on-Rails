#pragma once

#include <Windows.h>
#include <cstdint>
#include <d3d12.h>
#include <vector>

class EngineContext;
namespace ge3::core { class Device; }
namespace ge3::graphics { class SwapChain; }

// Owns frame-fence progression and presentation policy. AppRunLoop delegates
// frame pacing here so gameplay/editor orchestration cannot mutate fence state.
class AppFrameCoordinator final {
public:
    AppFrameCoordinator(
        ge3::graphics::SwapChain& swapChain,
        EngineContext& engineContext,
        ge3::core::Device& device,
        ID3D12CommandQueue* commandQueue,
        ID3D12Fence* fence,
        HANDLE fenceEvent);

    void Initialize();
    ~AppFrameCoordinator();
    // Shared upload buffers are not frame-buffered yet. Call before ANY scene
    // update/upload, not just before resetting the current command allocator.
    bool WaitBeforeSharedResourceWrites();
    bool WaitForFrameSlot(uint32_t frameIndex);
    bool SignalFrame(uint32_t frameIndex);
    bool FlushGpu();

    uint64_t CompletedFenceValue() const;
    uint64_t NextFenceValue() const { return nextFrameFenceValue_; }
    uint32_t PresentSyncInterval() const { return presentSyncInterval_; }
    uint32_t PresentMaxFrameLatency() const { return presentMaxFrameLatency_; }
    bool LowLatencyPresentEnabled() const { return lowLatencyPresentEnabled_; }
    bool PresentTearingAllowed() const { return presentTearingAllowed_; }

private:
    void ConfigurePresentPolicy();
    void LogPresentPolicy() const;
    void LogSharedResourceWaitStats(const char* reason) const;
    HRESULT DeviceRemovedReason(HRESULT fallback) const;

    ge3::graphics::SwapChain& swapChain_;
    EngineContext& engineContext_;
    ge3::core::Device& device_;
    ID3D12CommandQueue* commandQueue_ = nullptr;
    ID3D12Fence* fence_ = nullptr;
    HANDLE fenceEvent_ = nullptr;
    std::vector<uint64_t> frameFenceValues_;
    uint64_t nextFrameFenceValue_ = 1;
    uint32_t presentSyncInterval_ = 1;
    uint32_t presentMaxFrameLatency_ = 0;
    bool lowLatencyPresentEnabled_ = false;
    bool presentTearingAllowed_ = false;
    bool serializeSharedWrites_ = true;
    uint64_t sharedWriteFrames_ = 0;
    uint64_t sharedWritePendingFrames_ = 0;
    uint64_t sharedWriteWaits_ = 0;
    uint64_t sharedWriteFailures_ = 0;
    double sharedWriteWaitTotalMs_ = 0.0;
    double sharedWriteWaitMaxMs_ = 0.0;
};
