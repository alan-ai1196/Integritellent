import KernelBridge
import Observation
import SwiftUI

public struct ShellHeaderSummaryView: View {
    @Bindable private var state: ShellSurfaceState
    public var workspaceTitle: String
    public var statusLine: String
    public var events: [KernelEnvelope]

    public init(
        state: ShellSurfaceState,
        workspaceTitle: String,
        statusLine: String,
        events: [KernelEnvelope]
    ) {
        self.state = state
        self.workspaceTitle = workspaceTitle
        self.statusLine = statusLine
        self.events = events
    }

    public var body: some View {
        VStack(alignment: .leading, spacing: 6) {
            Text(workspaceTitle)
                .font(.headline)
            Text(statusLine)
                .font(.caption)
                .foregroundStyle(.secondary)

            Picker("Header Activity Scope", selection: $state.headerActivityScope) {
                ForEach(KernelEventScope.allCases) { scope in
                    Text(scope.title)
                        .tag(scope)
                }
            }
            .pickerStyle(.segmented)
            .frame(maxWidth: 360)

            HStack(spacing: 14) {
                LabeledContent("Scope", value: state.headerActivityScope.title)
                LabeledContent("Count", value: "\(summary.acknowledgedEventCount)")
                LabeledContent("Latest", value: summary.latestEvent?.title ?? "None")
            }
            .font(.caption)
        }
        .frame(maxWidth: .infinity, alignment: .leading)
    }

    private var summary: KernelActivitySummary {
        KernelActivitySummary(events: events, scope: state.headerActivityScope)
    }
}
