import ShellSurfaces
import SwiftUI

public struct ShellOverviewWindowView: View {
    @State private var controller: SwiftShellWorkspaceController

    public init(environment: SwiftShellEnvironment) {
        _controller = State(initialValue: SwiftShellWorkspaceController(environment: environment))
    }

    public var body: some View {
        OverviewPanelSurface(
            summary: ShellOverviewSummary(
                workspace: controller.workspace,
                capabilityCount: controller.capabilities.count,
                templates: controller.templates,
                events: controller.events
            )
        )
        .navigationTitle("Shell Overview")
        .safeAreaInset(edge: .bottom) {
            ShellUtilityDestinationsView(
                panelRoutes: [.overview, .diagnostics],
                windowRoutes: [.activity, .diagnostics]
            )
        }
        .task {
            await controller.bootstrapIfNeeded()
        }
    }
}
