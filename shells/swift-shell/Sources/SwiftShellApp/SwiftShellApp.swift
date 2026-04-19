import ShellSurfaces
import SwiftUI

@main
public struct IntegritellentSwiftShellApp: App {
    private let environment = SwiftShellEnvironment.bootstrapPreview()

    public init() {}

    public var body: some Scene {
        // Composition root only. The shell coordinates native surfaces here,
        // but shared world semantics remain below the bridge.
        WindowGroup("Integritellent Swift Shell", id: SwiftShellSceneID.mainShell) {
            ShellRootView(environment: environment)
                .frame(minWidth: 1180, minHeight: 760)
        }
        .commands {
            SwiftShellCommands()
        }

        Window("Shell Overview", id: SwiftShellSceneID.overviewWindow) {
            ShellOverviewWindowView(environment: environment)
                .frame(minWidth: 540, minHeight: 520)
        }

        Window("Shell Activity", id: SwiftShellSceneID.activityWindow) {
            ShellActivityWindowView(environment: environment)
                .frame(minWidth: 560, minHeight: 560)
        }

        Window("Shell Diagnostics", id: SwiftShellSceneID.diagnosticsWindow) {
            ShellDiagnosticsWindowView(environment: environment)
                .frame(minWidth: 560, minHeight: 620)
        }

        Settings {
            SettingsPanelSurface(
                providerNames: environment.providerDisplayNames,
                fetchRuntimeSummary: environment.fetchRuntimeSummary,
                bridgeRuntimeSummaryLines: environment.bridgeRuntimeSummaryLines
            )
        }
    }
}
