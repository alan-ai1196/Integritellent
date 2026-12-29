import KernelBridge
import Observation

public enum ShellBottomPanel: String, CaseIterable, Identifiable {
    case overview
    case run
    case audit
    case templates
    case diagnostics

    public var id: String { rawValue }

    public var title: String {
        switch self {
        case .overview:
            return "Overview"
        case .run:
            return "Run"
        case .audit:
            return "Audit"
        case .templates:
            return "Templates"
        case .diagnostics:
            return "Diagnostics"
        }
    }

    public var systemImage: String {
        switch self {
        case .overview:
            return "square.grid.2x2"
        case .run:
            return "play.circle"
        case .audit:
            return "checklist"
        case .templates:
            return "square.stack.3d.up"
        case .diagnostics:
            return "stethoscope"
        }
    }

    public var commandID: String {
        "panel.show.\(rawValue)"
    }
}

@Observable
public final class ShellSurfaceState {
    public var commandQuery: String
    public var selectedCommandID: String?
    public var activeBottomPanel: ShellBottomPanel
    public var isBottomPanelVisible: Bool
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
        activeBottomPanel: ShellBottomPanel = .overview,
        isBottomPanelVisible: Bool = false,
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
        self.isBottomPanelVisible = isBottomPanelVisible
        self.headerActivityScope = headerActivityScope
        self.runActivityScope = runActivityScope
        self.auditScope = auditScope
        self.selectedTemplateID = selectedTemplateID
        self.templateQuery = templateQuery
        self.templateSourceFilter = templateSourceFilter
        self.templateImportPreset = templateImportPreset
    }
}
