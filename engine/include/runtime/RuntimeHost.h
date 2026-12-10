#pragma once

#include <cstdint>
#include <string>

namespace ge3::runtime {

enum class RuntimeFailureStage : uint8_t {
    kNone,
    kWindow,
    kDevice,
    kSwapChain,
    kCommandLists,
    kFenceEvent,
    kBeginFrame,
    kPresent,
    kGpuFence,
    kFrameLimit,
};

struct RuntimeConfig final {
    std::u16string title = u"GE3 Runtime";
    uint32_t width = 1280;
    uint32_t height = 720;
    uint32_t maximumFrames = 0;
    bool hidden = false;
    bool verticalSync = true;
    bool enableGraphicsDebugLayer = false;
};

struct RuntimeResult final {
    bool succeeded = false;
    std::int32_t exitCode = 1;
    uint32_t framesPresented = 0;
    RuntimeFailureStage failureStage = RuntimeFailureStage::kNone;
};

class RuntimeHost final {
public:
    [[nodiscard]] RuntimeResult Run(const RuntimeConfig& config) const;
};

[[nodiscard]] const char* RuntimeFailureStageName(RuntimeFailureStage stage) noexcept;

} // namespace ge3::runtime
