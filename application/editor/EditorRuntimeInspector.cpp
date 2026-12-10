#include "EditorRuntimeInspector.h"

#include <utility>

namespace editor {

void EditorRuntimeInspector::Clear() {
    if (records_.empty()) {
        return;
    }
    records_.clear();
    Touch();
}

void EditorRuntimeInspector::AddRecord(EditorRuntimeWatchRecord record) {
    records_.push_back(std::move(record));
    Touch();
}

void EditorRuntimeInspector::Touch() {
    ++revision_;
}

const char* ToString(EditorRuntimeWatchSeverity severity) {
    switch (severity) {
    case EditorRuntimeWatchSeverity::kInfo:
        return "Info";
    case EditorRuntimeWatchSeverity::kWarning:
        return "Warning";
    case EditorRuntimeWatchSeverity::kError:
        return "Error";
    }
    return "Unknown";
}

} // namespace editor
