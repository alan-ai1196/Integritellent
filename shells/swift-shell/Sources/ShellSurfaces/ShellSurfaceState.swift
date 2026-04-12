import KernelBridge
import Observation

public enum ShellBottomPanel: String, CaseIterable, Identifiable {
    case run
    case audit
    case templates

    public var id: String { rawValue }
}

@Observable
public final class ShellSurfaceState {
    public var commandQuery: String
    public var selectedCommandID: String?
    public var activeBottomPanel: ShellBottomPanel
    public var selectedTemplateID: String?
    public var templateQuery: String
    public var templateSourceFilter: TemplateRegistrySourceFilter

    public init(
        commandQuery: String = "",
        selectedCommandID: String? = nil,
        activeBottomPanel: ShellBottomPanel = .run,
        selectedTemplateID: String? = nil,
        templateQuery: String = "",
        templateSourceFilter: TemplateRegistrySourceFilter = .all
    ) {
        self.commandQuery = commandQuery
        self.selectedCommandID = selectedCommandID
        self.activeBottomPanel = activeBottomPanel
        self.selectedTemplateID = selectedTemplateID
        self.templateQuery = templateQuery
        self.templateSourceFilter = templateSourceFilter
    }
}
