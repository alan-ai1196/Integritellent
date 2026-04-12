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

    public init(
        commandQuery: String = "",
        selectedCommandID: String? = nil,
        activeBottomPanel: ShellBottomPanel = .run,
        selectedTemplateID: String? = nil
    ) {
        self.commandQuery = commandQuery
        self.selectedCommandID = selectedCommandID
        self.activeBottomPanel = activeBottomPanel
        self.selectedTemplateID = selectedTemplateID
    }
}
