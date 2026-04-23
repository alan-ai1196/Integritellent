import ShellSurfaces
import SwiftUI

public struct ShellDiagnosticsWindowView: View {
    @State private var controller: SwiftShellWorkspaceController
    private let environment: SwiftShellEnvironment

    public init(environment: SwiftShellEnvironment) {
        self.environment = environment
        _controller = State(initialValue: SwiftShellWorkspaceController(environment: environment))
    }

    public var body: some View {
        DiagnosticsPanelSurface(
            summary: ShellDiagnosticsSummary(
                workspace: controller.workspace,
                fetchRuntimeSummary: environment.fetchRuntimeSummary,
                providerNames: environment.providerDisplayNames,
                bridgeRuntimeConfiguration: environment.bridgeRuntimeConfiguration,
                capabilityCount: controller.capabilities.count,
                templates: controller.templates,
                events: controller.events,
                bridgeDiagnostics: environment.bridgeDiagnostics
            )
        )
        .navigationTitle("Shell Diagnostics")
        .safeAreaInset(edge: .bottom) {
            ShellUtilityDestinationsView(
                panelRoutes: [.diagnostics, .overview],
                windowRoutes: [.overview, .activity]
            )
        }
        .task {
            await controller.bootstrapIfNeeded()
        }
    }
}
