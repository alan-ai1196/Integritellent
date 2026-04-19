import ShellSurfaces
import SwiftUI

public struct ShellDiagnosticsWindowView: View {
    private let environment: SwiftShellEnvironment

    public init(environment: SwiftShellEnvironment) {
        self.environment = environment
    }

    public var body: some View {
        SettingsPanelSurface(
            providerNames: environment.providerDisplayNames,
            fetchRuntimeSummary: environment.fetchRuntimeSummary,
            bridgeRuntimeSummaryLines: environment.bridgeRuntimeSummaryLines
        )
        .navigationTitle("Shell Diagnostics")
    }
}
