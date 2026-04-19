import KernelBridge
import Observation

public enum ShellBottomPanel: String, CaseIterable, Identifiable {
    case overview
    case run
    case audit
    case templates
    case diagnostics

    public var id: String { rawValue }
}

@Observable
public final class ShellSurfaceState {
    public var commandQuery: String
    public var selectedCommandID: String?
    public var activeBottomPanel: ShellBottomPanel
    public var headerActivityScope: KernelEventScope
    public var runActivityScope: KernelEventScope
    public var auditScope: KernelEventScope
    public var selectedTemplateID: String?
    public var templateQuery: String
    public var templateSourceFilter: TemplateRegistrySourceFilter
    public var templateImportPreset: TemplateImportPreset

    public init(
        commandQuery: String = "",
        selectedCommandID: String? = nil,
        activeBottomPanel: ShellBottomPanel = .run,
        headerActivityScope: KernelEventScope = .all,
        runActivityScope: KernelEventScope = .all,
        auditScope: KernelEventScope = .all,
        selectedTemplateID: String? = nil,
        templateQuery: String = "",
        templateSourceFilter: TemplateRegistrySourceFilter = .all,
        templateImportPreset: TemplateImportPreset = .full
    ) {
        self.commandQuery = commandQuery
        self.selectedCommandID = selectedCommandID
        self.activeBottomPanel = activeBottomPanel
        self.headerActivityScope = headerActivityScope
        self.runActivityScope = runActivityScope
        self.auditScope = auditScope
        self.selectedTemplateID = selectedTemplateID
        self.templateQuery = templateQuery
        self.templateSourceFilter = templateSourceFilter
        self.templateImportPreset = templateImportPreset
    }
}
