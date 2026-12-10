#include "EditorPanelRegistry.h"

#include <algorithm>
#include <utility>

namespace editor {

void EditorPanelRegistry::Clear() {
    if (panels_.empty()) {
        return;
    }
    panels_.clear();
    Touch();
}

bool EditorPanelRegistry::Register(EditorPanelDescriptor descriptor) {
    if (descriptor.id.empty() || descriptor.label.empty() || !descriptor.draw) {
        return false;
    }

    const auto found = std::find_if(
        panels_.begin(),
        panels_.end(),
        [&descriptor](const EditorPanelDescriptor& current) {
            return current.id == descriptor.id;
        });
    if (found != panels_.end()) {
        *found = std::move(descriptor);
        Touch();
        return true;
    }

    panels_.push_back(std::move(descriptor));
    Touch();
    return true;
}

std::vector<const EditorPanelDescriptor*> EditorPanelRegistry::Panels(
    EditorPanelHostArea area) const {
    std::vector<const EditorPanelDescriptor*> result;
    for (const EditorPanelDescriptor& panel : panels_) {
        if (panel.area == area && panel.visible) {
            result.push_back(&panel);
        }
    }
    return result;
}

std::size_t EditorPanelRegistry::Count(EditorPanelHostArea area) const {
    std::size_t count = 0;
    for (const EditorPanelDescriptor& panel : panels_) {
        if (panel.area == area && panel.visible) {
            ++count;
        }
    }
    return count;
}

void EditorPanelRegistry::Touch() {
    ++revision_;
}

const char* ToString(EditorPanelHostArea area) {
    switch (area) {
    case EditorPanelHostArea::kViewport:
        return "Viewport";
    case EditorPanelHostArea::kLeftSidebar:
        return "Left Sidebar";
    case EditorPanelHostArea::kRightInspector:
        return "Right Inspector";
    case EditorPanelHostArea::kBottomDock:
        return "Bottom Dock";
    case EditorPanelHostArea::kContentBrowser:
        return "Content Browser";
    case EditorPanelHostArea::kDiagnostics:
        return "Diagnostics";
    }
    return "Unknown";
}

const char* ToString(EditorBottomDockGroup group) {
    switch (group) {
    case EditorBottomDockGroup::kOutput:
        return "Output";
    case EditorBottomDockGroup::kProfiling:
        return "Profiling";
    case EditorBottomDockGroup::kAuthoring:
        return "Authoring";
    case EditorBottomDockGroup::kDeveloper:
        return "Developer";
    }
    return "Output";
}

bool EditorBottomDockGroupFromString(
    std::string_view text,
    EditorBottomDockGroup& outGroup) {
    if (text == "Output") {
        outGroup = EditorBottomDockGroup::kOutput;
        return true;
    }
    if (text == "Profiling") {
        outGroup = EditorBottomDockGroup::kProfiling;
        return true;
    }
    if (text == "Authoring") {
        outGroup = EditorBottomDockGroup::kAuthoring;
        return true;
    }
    if (text == "Developer") {
        outGroup = EditorBottomDockGroup::kDeveloper;
        return true;
    }
    return false;
}

} // namespace editor
