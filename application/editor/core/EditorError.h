#pragma once

#include <string>
#include <utility>

namespace editor {

enum class EditorErrorCode {
    kNone = 0,
    kInvalidArgument,
    kBusy,
    kNotAvailable,
    kMissingService,
    kMemoryBudgetExceeded,
    kApplyFailed,
};

struct EditorError final {
    EditorErrorCode code = EditorErrorCode::kNone;
    std::string message;

    bool HasError() const noexcept { return code != EditorErrorCode::kNone; }

    void Clear() {
        code = EditorErrorCode::kNone;
        message.clear();
    }

    void Set(EditorErrorCode newCode, std::string newMessage) {
        code = newCode;
        message = std::move(newMessage);
    }
};

inline void SetEditorError(
    EditorError* error,
    EditorErrorCode code,
    std::string message) {
    if (error != nullptr) {
        error->Set(code, std::move(message));
    }
}

inline void ClearEditorError(EditorError* error) {
    if (error != nullptr) {
        error->Clear();
    }
}

} // namespace editor
