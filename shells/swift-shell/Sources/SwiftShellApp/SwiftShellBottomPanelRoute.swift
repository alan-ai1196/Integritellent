import Foundation

public enum SwiftShellBottomPanelRoute: CaseIterable {
    case diagnostics

    public var commandID: String {
        switch self {
        case .diagnostics:
            return "panel.show.diagnostics"
        }
    }

    public var notificationName: Notification.Name {
        switch self {
        case .diagnostics:
            return .swiftShellShowDiagnosticsPanel
        }
    }

    public var panelRawValue: String {
        switch self {
        case .diagnostics:
            return "diagnostics"
        }
    }

    public var presentationTitle: String {
        switch self {
        case .diagnostics:
            return "Diagnostics panel"
        }
    }

    public init?(commandID: String) {
        switch commandID {
        case Self.diagnostics.commandID:
            self = .diagnostics
        default:
            return nil
        }
    }
}
