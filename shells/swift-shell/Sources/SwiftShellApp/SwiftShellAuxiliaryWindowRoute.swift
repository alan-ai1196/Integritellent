import Foundation

public enum SwiftShellAuxiliaryWindowRoute: CaseIterable {
    case overview
    case activity
    case diagnostics

    public var commandID: String {
        switch self {
        case .overview:
            return "window.open.overview"
        case .activity:
            return "window.open.activity"
        case .diagnostics:
            return "window.open.diagnostics"
        }
    }

    public var sceneID: String {
        switch self {
        case .overview:
            return SwiftShellSceneID.overviewWindow
        case .activity:
            return SwiftShellSceneID.activityWindow
        case .diagnostics:
            return SwiftShellSceneID.diagnosticsWindow
        }
    }

    public var notificationName: Notification.Name {
        switch self {
        case .overview:
            return .swiftShellOpenOverviewWindow
        case .activity:
            return .swiftShellOpenActivityWindow
        case .diagnostics:
            return .swiftShellOpenDiagnosticsWindow
        }
    }

    public var presentationTitle: String {
        switch self {
        case .overview:
            return "Shell Overview window"
        case .activity:
            return "Shell Activity window"
        case .diagnostics:
            return "Shell Diagnostics window"
        }
    }

    public init?(commandID: String) {
        switch commandID {
        case Self.overview.commandID:
            self = .overview
        case Self.activity.commandID:
            self = .activity
        case Self.diagnostics.commandID:
            self = .diagnostics
        default:
            return nil
        }
    }
}

