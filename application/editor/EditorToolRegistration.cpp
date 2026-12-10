#include "EditorToolRegistration.h"

#include "EditorContext.h"

#include <algorithm>
#include <exception>
#include <utility>

namespace editor {
namespace {

std::string DescriptorId(std::string_view explicitToolId, std::string_view fallbackId) {
    return explicitToolId.empty() ? std::string(fallbackId) : std::string(explicitToolId);
}

void AddDiagnosticTo(
    std::vector<EditorToolRegistrationDiagnostic>* diagnostics,
    EditorToolDiagnosticSeverity severity,
    EditorToolDescriptorKind kind,
    std::string_view id,
    std::string message) {
    if (diagnostics == nullptr) {
        return;
    }
    diagnostics->push_back(
        EditorToolRegistrationDiagnostic{
            severity,
            kind,
            std::string(id),
            std::move(message)});
}

bool IsSupportedVersionValue(EditorToolDescriptorVersion version) {
    return version.major == 1;
}

bool FeatureAllowsRegistration(const EditorToolFeatureGate& feature) {
    return feature.enabled && feature.state != EditorToolFeatureState::kDisabled;
}

bool FeatureAllowsPresentation(const EditorToolFeatureGate& feature) {
    return FeatureAllowsRegistration(feature) &&
        feature.state != EditorToolFeatureState::kHidden;
}

} // namespace

void EditorToolbarRegistry::Clear() {
    if (items_.empty()) {
        return;
    }
    items_.clear();
    Touch();
}

bool EditorToolbarRegistry::Register(
    EditorToolbarItemDescriptor descriptor,
    std::vector<EditorToolRegistrationDiagnostic>* diagnostics) {
    if (!FeatureAllowsRegistration(descriptor.feature)) {
        return true;
    }
    descriptor.visible = descriptor.visible && FeatureAllowsPresentation(descriptor.feature);
    if (!IsSupportedVersionValue(descriptor.version)) {
        AddDiagnosticTo(
            diagnostics,
            EditorToolDiagnosticSeverity::kError,
            EditorToolDescriptorKind::kToolbarItem,
            descriptor.id,
            "Unsupported toolbar descriptor version.");
        return false;
    }
    if (descriptor.id.empty()) {
        AddDiagnosticTo(
            diagnostics,
            EditorToolDiagnosticSeverity::kError,
            EditorToolDescriptorKind::kToolbarItem,
            descriptor.commandId,
            "Toolbar descriptor id is empty.");
        return false;
    }
    if (descriptor.commandId.empty()) {
        AddDiagnosticTo(
            diagnostics,
            EditorToolDiagnosticSeverity::kError,
            EditorToolDescriptorKind::kToolbarItem,
            descriptor.id,
            "Toolbar descriptor command id is empty.");
        return false;
    }
    if (descriptor.label.empty()) {
        descriptor.label = descriptor.commandId;
    }

    const auto found = std::find_if(
        items_.begin(),
        items_.end(),
        [&descriptor](const EditorToolbarItemDescriptor& current) {
            return current.id == descriptor.id;
        });
    if (found != items_.end()) {
        if (!descriptor.allowReplace) {
            AddDiagnosticTo(
                diagnostics,
                EditorToolDiagnosticSeverity::kError,
                EditorToolDescriptorKind::kToolbarItem,
                descriptor.id,
                "Duplicate toolbar descriptor id.");
            return false;
        }
        *found = std::move(descriptor);
        std::stable_sort(
            items_.begin(),
            items_.end(),
            [](const EditorToolbarItemDescriptor& lhs, const EditorToolbarItemDescriptor& rhs) {
                return lhs.sortOrder < rhs.sortOrder;
            });
        Touch();
        return true;
    }

    items_.push_back(std::move(descriptor));
    std::stable_sort(
        items_.begin(),
        items_.end(),
        [](const EditorToolbarItemDescriptor& lhs, const EditorToolbarItemDescriptor& rhs) {
            return lhs.sortOrder < rhs.sortOrder;
        });
    Touch();
    return true;
}

std::vector<const EditorToolbarItemDescriptor*> EditorToolbarRegistry::VisibleItems() const {
    std::vector<const EditorToolbarItemDescriptor*> result;
    for (const EditorToolbarItemDescriptor& item : items_) {
        if (item.visible) {
            result.push_back(&item);
        }
    }
    return result;
}

void EditorToolbarRegistry::Touch() {
    ++revision_;
}

void EditorMenuRegistry::Clear() {
    if (sections_.empty() && items_.empty()) {
        return;
    }
    sections_.clear();
    items_.clear();
    Touch();
}

bool EditorMenuRegistry::RegisterSection(
    EditorMenuSectionDescriptor descriptor,
    std::vector<EditorToolRegistrationDiagnostic>* diagnostics) {
    if (!FeatureAllowsRegistration(descriptor.feature)) {
        return true;
    }
    descriptor.visible = descriptor.visible && FeatureAllowsPresentation(descriptor.feature);
    if (!IsSupportedVersionValue(descriptor.version)) {
        AddDiagnosticTo(
            diagnostics,
            EditorToolDiagnosticSeverity::kError,
            EditorToolDescriptorKind::kMenuSection,
            descriptor.id,
            "Unsupported menu section descriptor version.");
        return false;
    }
    if (descriptor.id.empty() || descriptor.label.empty()) {
        AddDiagnosticTo(
            diagnostics,
            EditorToolDiagnosticSeverity::kError,
            EditorToolDescriptorKind::kMenuSection,
            descriptor.id,
            "Menu section descriptor requires an id and label.");
        return false;
    }

    const auto found = std::find_if(
        sections_.begin(),
        sections_.end(),
        [&descriptor](const EditorMenuSectionDescriptor& current) {
            return current.id == descriptor.id;
        });
    if (found != sections_.end()) {
        if (!descriptor.allowReplace) {
            AddDiagnosticTo(
                diagnostics,
                EditorToolDiagnosticSeverity::kError,
                EditorToolDescriptorKind::kMenuSection,
                descriptor.id,
                "Duplicate menu section descriptor id.");
            return false;
        }
        *found = std::move(descriptor);
        std::stable_sort(
            sections_.begin(),
            sections_.end(),
            [](const EditorMenuSectionDescriptor& lhs, const EditorMenuSectionDescriptor& rhs) {
                return lhs.sortOrder < rhs.sortOrder;
            });
        Touch();
        return true;
    }

    sections_.push_back(std::move(descriptor));
    std::stable_sort(
        sections_.begin(),
        sections_.end(),
        [](const EditorMenuSectionDescriptor& lhs, const EditorMenuSectionDescriptor& rhs) {
            return lhs.sortOrder < rhs.sortOrder;
        });
    Touch();
    return true;
}

bool EditorMenuRegistry::RegisterItem(
    EditorMenuItemDescriptor descriptor,
    std::vector<EditorToolRegistrationDiagnostic>* diagnostics) {
    if (!FeatureAllowsRegistration(descriptor.feature)) {
        return true;
    }
    descriptor.visible = descriptor.visible && FeatureAllowsPresentation(descriptor.feature);
    if (!IsSupportedVersionValue(descriptor.version)) {
        AddDiagnosticTo(
            diagnostics,
            EditorToolDiagnosticSeverity::kError,
            EditorToolDescriptorKind::kMenuItem,
            descriptor.id,
            "Unsupported menu item descriptor version.");
        return false;
    }
    if (descriptor.id.empty() || descriptor.sectionId.empty() || descriptor.commandId.empty()) {
        AddDiagnosticTo(
            diagnostics,
            EditorToolDiagnosticSeverity::kError,
            EditorToolDescriptorKind::kMenuItem,
            descriptor.id,
            "Menu item descriptor requires an id, section id, and command id.");
        return false;
    }
    if (descriptor.label.empty()) {
        descriptor.label = descriptor.commandId;
    }

    const auto found = std::find_if(
        items_.begin(),
        items_.end(),
        [&descriptor](const EditorMenuItemDescriptor& current) {
            return current.id == descriptor.id;
        });
    if (found != items_.end()) {
        if (!descriptor.allowReplace) {
            AddDiagnosticTo(
                diagnostics,
                EditorToolDiagnosticSeverity::kError,
                EditorToolDescriptorKind::kMenuItem,
                descriptor.id,
                "Duplicate menu item descriptor id.");
            return false;
        }
        *found = std::move(descriptor);
        std::stable_sort(
            items_.begin(),
            items_.end(),
            [](const EditorMenuItemDescriptor& lhs, const EditorMenuItemDescriptor& rhs) {
                if (lhs.sectionId != rhs.sectionId) {
                    return lhs.sectionId < rhs.sectionId;
                }
                return lhs.sortOrder < rhs.sortOrder;
            });
        Touch();
        return true;
    }

    items_.push_back(std::move(descriptor));
    std::stable_sort(
        items_.begin(),
        items_.end(),
        [](const EditorMenuItemDescriptor& lhs, const EditorMenuItemDescriptor& rhs) {
            if (lhs.sectionId != rhs.sectionId) {
                return lhs.sectionId < rhs.sectionId;
            }
            return lhs.sortOrder < rhs.sortOrder;
        });
    Touch();
    return true;
}

std::vector<const EditorMenuSectionDescriptor*> EditorMenuRegistry::VisibleSections() const {
    std::vector<const EditorMenuSectionDescriptor*> result;
    for (const EditorMenuSectionDescriptor& section : sections_) {
        if (section.visible) {
            result.push_back(&section);
        }
    }
    return result;
}

std::vector<const EditorMenuItemDescriptor*> EditorMenuRegistry::VisibleItems(std::string_view sectionId) const {
    std::vector<const EditorMenuItemDescriptor*> result;
    for (const EditorMenuItemDescriptor& item : items_) {
        if (item.visible && item.sectionId == sectionId) {
            result.push_back(&item);
        }
    }
    return result;
}

void EditorMenuRegistry::Touch() {
    ++revision_;
}

void EditorToolModuleRegistry::Clear() {
    modules_.clear();
    diagnostics_.clear();
}

bool EditorToolModuleRegistry::Register(
    EditorToolModuleRegistration registration,
    EditorToolRegistry* diagnostics) {
    if (!FeatureAllowsRegistration(registration.descriptor.feature)) {
        return true;
    }
    if (!IsSupportedVersionValue(registration.descriptor.version)) {
        AddDiagnostic(
            EditorToolDiagnosticSeverity::kError,
            EditorToolDescriptorKind::kModule,
            registration.descriptor.id,
            "Unsupported editor tool module descriptor version.",
            diagnostics);
        return false;
    }
    if (registration.descriptor.id.empty() || registration.descriptor.label.empty()) {
        AddDiagnostic(
            EditorToolDiagnosticSeverity::kError,
            EditorToolDescriptorKind::kModule,
            registration.descriptor.id,
            "Tool module descriptor requires an id and label.",
            diagnostics);
        return false;
    }
    if (!registration.registerFrame) {
        AddDiagnostic(
            EditorToolDiagnosticSeverity::kError,
            EditorToolDescriptorKind::kModule,
            registration.descriptor.id,
            "Tool module descriptor requires a frame registration callback.",
            diagnostics);
        return false;
    }

    const auto found = std::find_if(
        modules_.begin(),
        modules_.end(),
        [&registration](const EditorToolModuleRegistration& current) {
            return current.descriptor.id == registration.descriptor.id;
        });
    if (found != modules_.end()) {
        if (!registration.descriptor.allowReplace) {
            AddDiagnostic(
                EditorToolDiagnosticSeverity::kError,
                EditorToolDescriptorKind::kModule,
                registration.descriptor.id,
                "Duplicate editor tool module id.",
                diagnostics);
            return false;
        }
        *found = std::move(registration);
    } else {
        modules_.push_back(std::move(registration));
    }
    std::stable_sort(
        modules_.begin(),
        modules_.end(),
        [](const EditorToolModuleRegistration& lhs, const EditorToolModuleRegistration& rhs) {
            return lhs.descriptor.loadOrder < rhs.descriptor.loadOrder;
        });
    return true;
}

void EditorToolModuleRegistry::RunStartupRegistrations(EditorToolModuleRegistrationContext context) {
    RunFrameRegistrations(context);
}

void EditorToolModuleRegistry::RunFrameRegistrations(EditorToolModuleRegistrationContext context) {
    for (EditorToolModuleRegistration& registration : modules_) {
        if (!registration.registerFrame) {
            continue;
        }
        try {
            registration.registerFrame(context);
        } catch (const std::exception& exception) {
            AddDiagnostic(
                EditorToolDiagnosticSeverity::kError,
                EditorToolDescriptorKind::kModule,
                registration.descriptor.id,
                std::string("Tool module registration failed: ") + exception.what(),
                context.tools);
        } catch (...) {
            AddDiagnostic(
                EditorToolDiagnosticSeverity::kError,
                EditorToolDescriptorKind::kModule,
                registration.descriptor.id,
                "Tool module registration failed with an unknown exception.",
                context.tools);
        }
    }
}

uint32_t EditorToolModuleRegistry::ErrorCount() const {
    uint32_t count = 0;
    for (const EditorToolRegistrationDiagnostic& diagnostic : diagnostics_) {
        if (diagnostic.severity == EditorToolDiagnosticSeverity::kError) {
            ++count;
        }
    }
    return count;
}

uint32_t EditorToolModuleRegistry::WarningCount() const {
    uint32_t count = 0;
    for (const EditorToolRegistrationDiagnostic& diagnostic : diagnostics_) {
        if (diagnostic.severity == EditorToolDiagnosticSeverity::kWarning) {
            ++count;
        }
    }
    return count;
}

void EditorToolModuleRegistry::AddDiagnostic(
    EditorToolDiagnosticSeverity severity,
    EditorToolDescriptorKind kind,
    std::string_view id,
    std::string message,
    EditorToolRegistry* sink) {
    diagnostics_.push_back(
        EditorToolRegistrationDiagnostic{
            severity,
            kind,
            std::string(id),
            message});
    if (sink != nullptr) {
        sink->RecordDiagnostic(severity, kind, id, std::move(message));
    }
}

void EditorToolRegistry::BeginFrame() {
    diagnostics_.clear();
    toolbar_.Clear();
    menu_.Clear();
    assetProviders_.clear();
    propertyAccessors_.clear();
    validationAdapters_.clear();
    runtimeWatchProviders_.clear();
}

bool EditorToolRegistry::RegisterCommand(
    EditorCommandRegistrationDescriptor descriptor,
    EditorCommandRegistry& registry) {
    const std::string id = DescriptorId(descriptor.toolId, descriptor.command.id);
    if (!FeatureAllowsRegistration(descriptor.feature)) {
        return true;
    }
    if (!IsSupportedVersion(descriptor.version, EditorToolDescriptorKind::kCommand, id)) {
        return false;
    }
    if (descriptor.command.id.empty() || descriptor.command.displayName.empty()) {
        AddDiagnostic(
            EditorToolDiagnosticSeverity::kError,
            EditorToolDescriptorKind::kCommand,
            id,
            "Command descriptor requires a command id and display name.");
        return false;
    }
    if (!descriptor.allowReplace && registry.Find(descriptor.command.id) != nullptr) {
        AddDiagnostic(
            EditorToolDiagnosticSeverity::kError,
            EditorToolDescriptorKind::kCommand,
            descriptor.command.id,
            "Duplicate command descriptor id.");
        return false;
    }
    if (!descriptor.command.shortcut.empty()) {
        for (const EditorCommand& current : registry.Commands()) {
            if (current.id != descriptor.command.id &&
                current.shortcut == descriptor.command.shortcut) {
                AddDiagnostic(
                    EditorToolDiagnosticSeverity::kWarning,
                    EditorToolDescriptorKind::kCommand,
                    descriptor.command.id,
                    "Command shortcut conflicts with " + current.id + ".");
            }
        }
    }
    return registry.Register(std::move(descriptor.command));
}

bool EditorToolRegistry::RegisterPanel(
    EditorPanelRegistrationDescriptor descriptor,
    EditorPanelRegistry& registry) {
    const std::string id = DescriptorId(descriptor.toolId, descriptor.panel.id);
    if (!FeatureAllowsRegistration(descriptor.feature)) {
        return true;
    }
    descriptor.panel.visible = descriptor.panel.visible && FeatureAllowsPresentation(descriptor.feature);
    if (!IsSupportedVersion(descriptor.version, EditorToolDescriptorKind::kPanel, id)) {
        return false;
    }
    if (descriptor.panel.id.empty() || descriptor.panel.label.empty() || !descriptor.panel.draw) {
        AddDiagnostic(
            EditorToolDiagnosticSeverity::kError,
            EditorToolDescriptorKind::kPanel,
            id,
            "Panel descriptor requires an id, label, and draw callback.");
        return false;
    }
    if (!descriptor.allowReplace) {
        for (const EditorPanelDescriptor& current : registry.AllPanels()) {
            if (current.id == descriptor.panel.id) {
                AddDiagnostic(
                    EditorToolDiagnosticSeverity::kError,
                    EditorToolDescriptorKind::kPanel,
                    descriptor.panel.id,
                    "Duplicate panel descriptor id.");
                return false;
            }
        }
    }
    return registry.Register(std::move(descriptor.panel));
}

bool EditorToolRegistry::RegisterToolbarItem(EditorToolbarItemDescriptor descriptor) {
    return toolbar_.Register(std::move(descriptor), &diagnostics_);
}

bool EditorToolRegistry::RegisterMenuSection(EditorMenuSectionDescriptor descriptor) {
    return menu_.RegisterSection(std::move(descriptor), &diagnostics_);
}

bool EditorToolRegistry::RegisterMenuItem(EditorMenuItemDescriptor descriptor) {
    return menu_.RegisterItem(std::move(descriptor), &diagnostics_);
}

bool EditorToolRegistry::RegisterAssetProvider(EditorAssetProviderDescriptor descriptor) {
    const std::string id = descriptor.id;
    if (!FeatureAllowsRegistration(descriptor.feature)) {
        return true;
    }
    if (!IsSupportedVersion(descriptor.version, EditorToolDescriptorKind::kAssetProvider, id)) {
        return false;
    }
    if (descriptor.id.empty() || descriptor.label.empty()) {
        AddDiagnostic(
            EditorToolDiagnosticSeverity::kError,
            EditorToolDescriptorKind::kAssetProvider,
            id,
            "Asset provider descriptor requires an id and label.");
        return false;
    }
    const auto found = std::find_if(
        assetProviders_.begin(),
        assetProviders_.end(),
        [&descriptor](const EditorAssetProviderDescriptor& current) {
            return current.id == descriptor.id;
        });
    if (found != assetProviders_.end()) {
        if (!descriptor.allowReplace) {
            AddDiagnostic(
                EditorToolDiagnosticSeverity::kError,
                EditorToolDescriptorKind::kAssetProvider,
                descriptor.id,
                "Duplicate asset provider descriptor id.");
            return false;
        }
        *found = std::move(descriptor);
        return true;
    }
    assetProviders_.push_back(std::move(descriptor));
    return true;
}

bool EditorToolRegistry::RegisterPropertyAccessor(
    EditorPropertyAccessorRegistrationDescriptor descriptor,
    EditorCompositePropertyAccessor& composite) {
    const std::string id = descriptor.id;
    if (!FeatureAllowsRegistration(descriptor.feature)) {
        return true;
    }
    if (!IsSupportedVersion(descriptor.version, EditorToolDescriptorKind::kPropertyAccessor, id)) {
        return false;
    }
    if (descriptor.id.empty() || descriptor.accessor == nullptr) {
        AddDiagnostic(
            EditorToolDiagnosticSeverity::kError,
            EditorToolDescriptorKind::kPropertyAccessor,
            id,
            "Property accessor descriptor requires an id and accessor.");
        return false;
    }
    const auto found = std::find_if(
        propertyAccessors_.begin(),
        propertyAccessors_.end(),
        [&descriptor](const EditorPropertyAccessorRegistrationDescriptor& current) {
            return current.id == descriptor.id;
        });
    if (found != propertyAccessors_.end()) {
        if (!descriptor.allowReplace) {
            AddDiagnostic(
                EditorToolDiagnosticSeverity::kError,
                EditorToolDescriptorKind::kPropertyAccessor,
                descriptor.id,
                "Duplicate property accessor descriptor id.");
            return false;
        }
        *found = descriptor;
        composite.Add(descriptor.accessor);
        return true;
    }
    propertyAccessors_.push_back(descriptor);
    std::stable_sort(
        propertyAccessors_.begin(),
        propertyAccessors_.end(),
        [](const EditorPropertyAccessorRegistrationDescriptor& lhs,
           const EditorPropertyAccessorRegistrationDescriptor& rhs) {
            return lhs.priority < rhs.priority;
        });
    composite.Add(descriptor.accessor);
    return true;
}

bool EditorToolRegistry::RegisterValidationAdapter(
    EditorValidationAdapterRegistrationDescriptor descriptor,
    EditorValidationService& service) {
    const std::string id = descriptor.id;
    if (!FeatureAllowsRegistration(descriptor.feature)) {
        return true;
    }
    if (!IsSupportedVersion(descriptor.version, EditorToolDescriptorKind::kValidationAdapter, id)) {
        return false;
    }
    if (descriptor.id.empty() || descriptor.adapter == nullptr) {
        AddDiagnostic(
            EditorToolDiagnosticSeverity::kError,
            EditorToolDescriptorKind::kValidationAdapter,
            id,
            "Validation adapter descriptor requires an id and adapter.");
        return false;
    }
    const auto found = std::find_if(
        validationAdapters_.begin(),
        validationAdapters_.end(),
        [&descriptor](const EditorValidationAdapterRegistrationDescriptor& current) {
            return current.id == descriptor.id;
        });
    if (found != validationAdapters_.end()) {
        if (!descriptor.allowReplace) {
            AddDiagnostic(
                EditorToolDiagnosticSeverity::kError,
                EditorToolDescriptorKind::kValidationAdapter,
                descriptor.id,
                "Duplicate validation adapter descriptor id.");
            return false;
        }
        *found = descriptor;
        service.AddAdapter(descriptor.adapter);
        return true;
    }
    validationAdapters_.push_back(descriptor);
    std::stable_sort(
        validationAdapters_.begin(),
        validationAdapters_.end(),
        [](const EditorValidationAdapterRegistrationDescriptor& lhs,
           const EditorValidationAdapterRegistrationDescriptor& rhs) {
            return lhs.priority < rhs.priority;
        });
    service.AddAdapter(descriptor.adapter);
    return true;
}

bool EditorToolRegistry::RegisterRuntimeWatchProvider(EditorRuntimeWatchProviderDescriptor descriptor) {
    const std::string id = descriptor.id;
    if (!FeatureAllowsRegistration(descriptor.feature)) {
        return true;
    }
    if (!IsSupportedVersion(descriptor.version, EditorToolDescriptorKind::kRuntimeWatchProvider, id)) {
        return false;
    }
    if (descriptor.id.empty() || !descriptor.build) {
        AddDiagnostic(
            EditorToolDiagnosticSeverity::kError,
            EditorToolDescriptorKind::kRuntimeWatchProvider,
            id,
            "Runtime Watch provider descriptor requires an id and build callback.");
        return false;
    }
    const auto found = std::find_if(
        runtimeWatchProviders_.begin(),
        runtimeWatchProviders_.end(),
        [&descriptor](const EditorRuntimeWatchProviderDescriptor& current) {
            return current.id == descriptor.id;
        });
    if (found != runtimeWatchProviders_.end()) {
        if (!descriptor.allowReplace) {
            AddDiagnostic(
                EditorToolDiagnosticSeverity::kError,
                EditorToolDescriptorKind::kRuntimeWatchProvider,
                descriptor.id,
                "Duplicate Runtime Watch provider descriptor id.");
            return false;
        }
        *found = std::move(descriptor);
        return true;
    }
    runtimeWatchProviders_.push_back(std::move(descriptor));
    std::stable_sort(
        runtimeWatchProviders_.begin(),
        runtimeWatchProviders_.end(),
        [](const EditorRuntimeWatchProviderDescriptor& lhs,
           const EditorRuntimeWatchProviderDescriptor& rhs) {
            return lhs.priority < rhs.priority;
        });
    return true;
}

bool EditorToolRegistry::ValidateToolbarCommands(const EditorCommandRegistry& registry) {
    bool valid = true;
    for (const EditorToolbarItemDescriptor& item : toolbar_.Items()) {
        if (!item.visible) {
            continue;
        }
        if (registry.Find(item.commandId) == nullptr) {
            AddDiagnostic(
                EditorToolDiagnosticSeverity::kError,
                EditorToolDescriptorKind::kToolbarItem,
                item.id,
                "Toolbar item references an unknown command: " + item.commandId + ".");
            valid = false;
        }
    }
    return valid;
}

bool EditorToolRegistry::ValidateMenuCommands(const EditorCommandRegistry& registry) {
    bool valid = true;
    for (const EditorMenuItemDescriptor& item : menu_.Items()) {
        if (!item.visible) {
            continue;
        }
        if (registry.Find(item.commandId) == nullptr) {
            AddDiagnostic(
                EditorToolDiagnosticSeverity::kError,
                EditorToolDescriptorKind::kMenuItem,
                item.id,
                "Menu item references an unknown command: " + item.commandId + ".");
            valid = false;
        }
    }
    for (const EditorMenuItemDescriptor& item : menu_.Items()) {
        if (!item.visible) {
            continue;
        }
        const auto found = std::find_if(
            menu_.Sections().begin(),
            menu_.Sections().end(),
            [&item](const EditorMenuSectionDescriptor& section) {
                return section.visible && section.id == item.sectionId;
            });
        if (found == menu_.Sections().end()) {
            AddDiagnostic(
                EditorToolDiagnosticSeverity::kError,
                EditorToolDescriptorKind::kMenuItem,
                item.id,
                "Menu item references an unknown or hidden section: " + item.sectionId + ".");
            valid = false;
        }
    }
    return valid;
}

void EditorToolRegistry::BuildRuntimeWatch(const EditorRuntimeWatchBuildInput& input) const {
    if (input.inspector == nullptr) {
        return;
    }
    input.inspector->Clear();
    for (const EditorRuntimeWatchProviderDescriptor& provider : runtimeWatchProviders_) {
        if (provider.build) {
            provider.build(input);
        }
    }
}

void EditorToolRegistry::RecordDiagnostic(
    EditorToolDiagnosticSeverity severity,
    EditorToolDescriptorKind kind,
    std::string_view id,
    std::string message) {
    AddDiagnostic(severity, kind, id, std::move(message));
}

uint32_t EditorToolRegistry::ErrorCount() const {
    uint32_t count = 0;
    for (const EditorToolRegistrationDiagnostic& diagnostic : diagnostics_) {
        if (diagnostic.severity == EditorToolDiagnosticSeverity::kError) {
            ++count;
        }
    }
    return count;
}

uint32_t EditorToolRegistry::WarningCount() const {
    uint32_t count = 0;
    for (const EditorToolRegistrationDiagnostic& diagnostic : diagnostics_) {
        if (diagnostic.severity == EditorToolDiagnosticSeverity::kWarning) {
            ++count;
        }
    }
    return count;
}

bool EditorToolRegistry::IsSupportedVersion(
    EditorToolDescriptorVersion version,
    EditorToolDescriptorKind kind,
    std::string_view id) {
    if (IsSupportedVersionValue(version)) {
        return true;
    }
    AddDiagnostic(
        EditorToolDiagnosticSeverity::kError,
        kind,
        id,
        "Unsupported editor tool descriptor version.");
    return false;
}

void EditorToolRegistry::AddDiagnostic(
    EditorToolDiagnosticSeverity severity,
    EditorToolDescriptorKind kind,
    std::string_view id,
    std::string message) {
    diagnostics_.push_back(
        EditorToolRegistrationDiagnostic{
            severity,
            kind,
            std::string(id),
            std::move(message)});
}

bool RegisterEditorToolCommand(EditorContext& context, EditorCommand command, std::string_view toolId) {
    if (context.commands == nullptr) {
        return false;
    }
    if (context.tools != nullptr) {
        return context.tools->RegisterCommand(
            EditorCommandRegistrationDescriptor{
                {},
                DescriptorId(toolId, command.id),
                std::move(command),
                true, {}},
            *context.commands);
    }
    return context.commands->Register(std::move(command));
}

const char* ToString(EditorToolDescriptorKind kind) {
    switch (kind) {
    case EditorToolDescriptorKind::kCommand:
        return "Command";
    case EditorToolDescriptorKind::kPanel:
        return "Panel";
    case EditorToolDescriptorKind::kToolbarItem:
        return "ToolbarItem";
    case EditorToolDescriptorKind::kMenuSection:
        return "MenuSection";
    case EditorToolDescriptorKind::kMenuItem:
        return "MenuItem";
    case EditorToolDescriptorKind::kAssetProvider:
        return "AssetProvider";
    case EditorToolDescriptorKind::kPropertyAccessor:
        return "PropertyAccessor";
    case EditorToolDescriptorKind::kValidationAdapter:
        return "ValidationAdapter";
    case EditorToolDescriptorKind::kRuntimeWatchProvider:
        return "RuntimeWatchProvider";
    case EditorToolDescriptorKind::kModule:
        return "Module";
    }
    return "Unknown";
}

const char* ToString(EditorToolDiagnosticSeverity severity) {
    switch (severity) {
    case EditorToolDiagnosticSeverity::kInfo:
        return "Info";
    case EditorToolDiagnosticSeverity::kWarning:
        return "Warning";
    case EditorToolDiagnosticSeverity::kError:
        return "Error";
    }
    return "Unknown";
}

const char* ToString(EditorToolFeatureState state) {
    switch (state) {
    case EditorToolFeatureState::kProduction:
        return "Production";
    case EditorToolFeatureState::kExperimental:
        return "Experimental";
    case EditorToolFeatureState::kHidden:
        return "Hidden";
    case EditorToolFeatureState::kDisabled:
        return "Disabled";
    }
    return "Unknown";
}

void RegisterDefaultEditorRuntimeWatchProvider(EditorToolRegistry& registry) {
    registry.RegisterRuntimeWatchProvider(
        EditorRuntimeWatchProviderDescriptor{
            {},
            "editor.runtimeWatch.default",
            "Default Runtime Watch",
            0,
            [](const EditorRuntimeWatchBuildInput& input) {
                AppendDefaultEditorRuntimeWatch(input);
            },
            true, {}});
}

} // namespace editor
