import Foundation
import SwiftUI

public enum ShellAuxiliaryWindowDestination: String, CaseIterable, Identifiable {
    case overview
    case activity
    case diagnostics

    public var id: String { rawValue }

    public var title: String {
        switch self {
        case .overview:
            return "Overview"
        case .activity:
            return "Activity"
        case .diagnostics:
            return "Diagnostics"
        }
    }

    public var commandID: String {
        "window.open.\(rawValue)"
    }

    public var systemImage: String {
        switch self {
        case .overview:
            return "square.grid.2x2"
        case .activity:
            return "waveform.path.ecg"
        case .diagnostics:
            return "stethoscope"
        }
    }

    public var notificationName: Notification.Name {
        Notification.Name("swift-shell.open-\(rawValue)-window")
    }

    public var commandItem: ShellCommandItem {
        switch self {
        case .overview:
            return ShellCommandItem(
                id: commandID,
                title: "Open Overview Window",
                subtitle: "Open the auxiliary overview summary window."
            )
        case .activity:
            return ShellCommandItem(
                id: commandID,
                title: "Open Activity Window",
                subtitle: "Open the auxiliary runtime activity window."
            )
        case .diagnostics:
            return ShellCommandItem(
                id: commandID,
                title: "Open Diagnostics Window",
                subtitle: "Open the auxiliary diagnostics utility window."
            )
        }
    }
}

public extension ShellBottomPanel {
    var notificationName: Notification.Name {
        Notification.Name("swift-shell.show-\(rawValue)-panel")
    }

    var commandTitle: String {
        "Show \(title) Panel"
    }

    var commandSubtitle: String {
        switch self {
        case .overview:
            return "Show the workspace overview summary in the bounded bottom-panel deck."
        case .run:
            return "Show recent runtime activity and provider summaries in the bottom-panel deck."
        case .audit:
            return "Show filtered bridge and world-action activity in the bottom-panel deck."
        case .templates:
            return "Show the structured template registry and import/export tools in the bottom-panel deck."
        case .diagnostics:
            return "Show bridge roots, providers, and diagnostics summaries in the bottom-panel deck."
        }
    }
}

public struct ShellUtilityDestinationsControl: View {
    public var activeBottomPanel: ShellBottomPanel?
    public var panelDestinations: [ShellBottomPanel]
    public var windowDestinations: [ShellAuxiliaryWindowDestination]

    public init(
        activeBottomPanel: ShellBottomPanel? = nil,
        panelDestinations: [ShellBottomPanel] = ShellBottomPanel.allCases,
        windowDestinations: [ShellAuxiliaryWindowDestination] = ShellAuxiliaryWindowDestination.allCases
    ) {
        self.activeBottomPanel = activeBottomPanel
        self.panelDestinations = panelDestinations
        self.windowDestinations = windowDestinations
    }

    public var body: some View {
        ControlGroup {
            Menu {
                ForEach(panelDestinations) { panel in
                    Button {
                        NotificationCenter.default.post(name: panel.notificationName, object: nil)
                    } label: {
                        Label(panel.commandTitle, systemImage: panel.systemImage)
                    }
                    .disabled(activeBottomPanel == panel)
                }
            } label: {
                Label("Panels", systemImage: "rectangle.bottomthird.inset.filled")
            }

            Menu {
                ForEach(windowDestinations) { destination in
                    Button {
                        NotificationCenter.default.post(name: destination.notificationName, object: nil)
                    } label: {
                        Label(destination.commandItem.title, systemImage: destination.systemImage)
                    }
                }
            } label: {
                Label("Windows", systemImage: "macwindow.on.rectangle")
            }
        }
        .controlSize(.small)
        .frame(maxWidth: .infinity, alignment: .leading)
    }
}

public struct ShellUtilityDestinationsGroup: View {
    public var activeBottomPanel: ShellBottomPanel?
    public var title: String
    public var message: String

    public init(
        activeBottomPanel: ShellBottomPanel? = nil,
        title: String = "Utility Destinations",
        message: String = "Switch the bounded utility deck or open detached auxiliary windows from the same shell route family."
    ) {
        self.activeBottomPanel = activeBottomPanel
        self.title = title
        self.message = message
    }

    public var body: some View {
        GroupBox(title) {
            VStack(alignment: .leading, spacing: 8) {
                ShellUtilityDestinationsControl(activeBottomPanel: activeBottomPanel)

                if let activeBottomPanel {
                    LabeledContent("Current panel", value: activeBottomPanel.title)
                }

                Text(message)
                    .font(.caption)
                    .foregroundStyle(.secondary)
                    .fixedSize(horizontal: false, vertical: true)
            }
            .frame(maxWidth: .infinity, alignment: .leading)
        }
    }
}
