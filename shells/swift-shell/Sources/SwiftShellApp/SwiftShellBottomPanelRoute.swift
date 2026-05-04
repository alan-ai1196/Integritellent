import Foundation
import SwiftUI

public enum SwiftShellBottomPanelRoute: String, CaseIterable {
    case overview
    case run
    case audit
    case templates
    case diagnostics

    public var commandID: String {
        "panel.show.\(rawValue)"
    }

    public var notificationName: Notification.Name {
        Notification.Name("swift-shell.show-\(rawValue)-panel")
    }

    public var panelRawValue: String {
        rawValue
    }

    public var presentationTitle: String {
        "\(rawValue.capitalized) panel"
    }

    public var commandMenuTitle: String {
        "Show \(rawValue.capitalized) Panel"
    }

    public var commandMenuShortcut: KeyEquivalent {
        switch self {
        case .overview:
            return "1"
        case .run:
            return "2"
        case .audit:
            return "3"
        case .templates:
            return "4"
        case .diagnostics:
            return "5"
        }
    }

    public init?(commandID: String) {
        guard let route = Self.allCases.first(where: { $0.commandID == commandID }) else {
            return nil
        }

        self = route
    }
}
