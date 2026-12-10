#include "EditorValidation.h"

#include <utility>

namespace editor {

void EditorValidationReport::AddIssue(EditorValidationIssue issue) {
    switch (issue.severity) {
    case EditorValidationSeverity::kInfo:
        ++infoCount;
        break;
    case EditorValidationSeverity::kWarning:
        ++warningCount;
        break;
    case EditorValidationSeverity::kError:
        ++errorCount;
        break;
    }
    issues.push_back(std::move(issue));
}

const char* ToString(EditorValidationSeverity severity) {
    switch (severity) {
    case EditorValidationSeverity::kInfo:
        return "Info";
    case EditorValidationSeverity::kWarning:
        return "Warning";
    case EditorValidationSeverity::kError:
        return "Error";
    }
    return "Unknown";
}

} // namespace editor
