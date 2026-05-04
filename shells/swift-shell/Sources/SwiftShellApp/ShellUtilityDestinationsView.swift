import SwiftUI

public struct ShellUtilityDestinationsView: View {
    @Environment(\.openWindow) private var openWindow

    private let panelRoutes: [SwiftShellBottomPanelRoute]
    private let windowRoutes: [SwiftShellAuxiliaryWindowRoute]

    public init(
        panelRoutes: [SwiftShellBottomPanelRoute],
        windowRoutes: [SwiftShellAuxiliaryWindowRoute]
    ) {
        self.panelRoutes = panelRoutes
        self.windowRoutes = windowRoutes
    }

    public var body: some View {
        GroupBox("Utility Destinations") {
            VStack(alignment: .leading, spacing: 10) {
                if !panelRoutes.isEmpty {
                    ControlGroup {
                        ForEach(panelRoutes, id: \.self) { route in
                            Button {
                                NotificationCenter.default.post(name: route.notificationName, object: nil)
                            } label: {
                                Label(route.destinationTitle, systemImage: route.destinationSystemImage)
                            }
                        }
                    }
                    .controlSize(.small)
                    .frame(maxWidth: .infinity, alignment: .leading)
                }

                if !panelRoutes.isEmpty && !windowRoutes.isEmpty {
                    Divider()
                }

                if !windowRoutes.isEmpty {
                    ControlGroup {
                        ForEach(windowRoutes, id: \.self) { route in
                            Button {
                                openWindow(id: route.sceneID)
                            } label: {
                                Label(route.destinationTitle, systemImage: route.destinationSystemImage)
                            }
                        }
                    }
                    .controlSize(.small)
                    .frame(maxWidth: .infinity, alignment: .leading)
                }
            }
            .frame(maxWidth: .infinity, alignment: .leading)
        }
        .padding(.horizontal)
        .padding(.top, 8)
        .padding(.bottom, 12)
        .background(.regularMaterial)
    }
}

private extension SwiftShellBottomPanelRoute {
    var destinationTitle: String {
        switch self {
        case .overview:
            return "Show Overview Panel"
        case .run:
            return "Show Run Panel"
        case .audit:
            return "Show Audit Panel"
        case .templates:
            return "Show Templates Panel"
        case .diagnostics:
            return "Show Diagnostics Panel"
        }
    }

    var destinationSystemImage: String {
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
}

private extension SwiftShellAuxiliaryWindowRoute {
    var destinationTitle: String {
        switch self {
        case .overview:
            return "Open Overview Window"
        case .activity:
            return "Open Activity Window"
        case .diagnostics:
            return "Open Diagnostics Window"
        }
    }

    var destinationSystemImage: String {
        switch self {
        case .overview:
            return "square.grid.2x2"
        case .activity:
            return "waveform.path.ecg"
        case .diagnostics:
            return "stethoscope"
        }
    }
}
