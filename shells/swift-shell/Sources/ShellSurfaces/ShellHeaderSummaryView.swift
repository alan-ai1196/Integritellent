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
        HStack(spacing: 12) {
            VStack(alignment: .leading, spacing: 2) {
                Text(workspaceTitle)
                    .font(.headline)
                    .lineLimit(1)
                Text(statusLine)
                    .font(.caption)
                    .foregroundStyle(.secondary)
                    .lineLimit(1)
                    .truncationMode(.middle)
            }
            .frame(maxWidth: 260, alignment: .leading)

            Picker("Header Activity Scope", selection: $state.headerActivityScope) {
                ForEach(KernelEventScope.allCases) { scope in
                    Text(scope.title)
                        .tag(scope)
                }
            }
            .pickerStyle(.segmented)
            .frame(width: 300)

            VStack(alignment: .leading, spacing: 2) {
                Text("\(summary.acknowledgedEventCount) events")
                Text(summary.latestEvent?.title ?? "No activity")
                    .foregroundStyle(.secondary)
            }
            .font(.caption)
            .lineLimit(1)
            .frame(width: 110, alignment: .leading)
        }
        .frame(maxWidth: 700, alignment: .leading)
    }

    private var summary: KernelActivitySummary {
        KernelActivitySummary(events: events, scope: state.headerActivityScope)
    }
}
